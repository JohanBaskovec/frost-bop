/* The room server (server/worker.js, room.js) against a local `wrangler dev`.
 *   node --test server/test/*.test.mjs      (needs Node 22+ and npx; downloads Wrangler 4 the first time)
 * FB_SERVER_URL=http://host:port tests a server that's already running instead. */
import { test, before, after } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { mkdtempSync } from "node:fs";
import { request as httpRequest } from "node:http";
import { createServer } from "node:net";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

import { inputDelay, MIN_DELAY, MAX_DELAY, PINGS } from "../protocol.js";

const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..", "..");
let base, wrangler;

function freePort() {
    return new Promise((resolve, reject) => {
        const s = createServer().listen(0, "127.0.0.1", () => {
            const { port } = s.address();
            s.close(() => resolve(port));
        });
        s.on("error", reject);
    });
}

before(async () => {
    if (process.env.FB_SERVER_URL) {
        base = process.env.FB_SERVER_URL.replace(/\/$/, "");
        return;
    }
    const port = await freePort();
    const assets = mkdtempSync(join(tmpdir(), "fb-assets-"));   /* the site needn't be built for these tests */
    wrangler = spawn("npx", ["--yes", "wrangler@4", "dev", "--ip", "127.0.0.1", "--port", String(port), "--assets", assets,
                             "--show-interactive-dev-session=false", "--persist-to", join(assets, ".state")],
                     { cwd: ROOT, stdio: ["ignore", "pipe", "pipe"], detached: true });
    let output = "";
    wrangler.stdout.on("data", d => (output += d));
    wrangler.stderr.on("data", d => (output += d));
    base = `http://127.0.0.1:${port}`;
    const deadline = Date.now() + 120_000;
    for (;;) {
        if (wrangler.exitCode !== null) throw new Error(`wrangler dev exited:\n${output}`);
        try {
            await fetch(`${base}/api/salle`);
            return;
        } catch {
            if (Date.now() > deadline) throw new Error(`wrangler dev didn't start:\n${output}`);
            await new Promise(r => setTimeout(r, 250));
        }
    }
});

after(() => {
    if (wrangler && wrangler.exitCode === null) process.kill(-wrangler.pid, "SIGTERM");   /* npx and everything it started */
});

/* A player: a WebSocket that answers pings, and lets a test wait for messages. */
class Player {
    constructor(path) {
        this.ws = new WebSocket(base.replace(/^http/, "ws") + path);
        this.ws.binaryType = "arraybuffer";
        this.messages = [];
        this.waiting = [];
        this.closed = new Promise(resolve => this.ws.addEventListener("close", e => resolve(e.code)));
        this.ws.addEventListener("message", e => {
            const msg = typeof e.data === "string" ? JSON.parse(e.data) : new Uint8Array(e.data);
            if (msg.t === "ping") this.ws.send(JSON.stringify({ t: "pong", n: msg.n }));
            this.messages.push(msg);
            this.waiting = this.waiting.filter(w => !w(msg));
        });
    }
    /* The first message (already here or to come) that `match` accepts. */
    next(match, what = "a message", ms = 10_000) {
        const found = this.messages.find(match);
        if (found) return Promise.resolve(found);
        return new Promise((resolve, reject) => {
            const timer = setTimeout(() => reject(new Error(`timed out waiting for ${what}`)), ms);
            this.waiting.push(msg => match(msg) && (clearTimeout(timer), resolve(msg), true));
        });
    }
    type(t, ms) { return this.next(m => m.t === t, `"${t}"`, ms); }
    binary(ms) { return this.next(m => m instanceof Uint8Array, "binary data", ms); }
    send(data) { this.ws.send(data); }
    close() { this.ws.close(); return this.closed; }
}

async function createRoom(level = 14, difficulty = 1) {
    const host = new Player(`/api/salle?niveau=${level}&difficulte=${difficulty}`);
    const room = await host.type("room");
    return { host, room };
}

async function startedRoom() {
    const { host, room } = await createRoom();
    const guest = new Player(`/api/salle/${room.code}`);
    const [hs, gs] = await Promise.all([host.type("start"), guest.type("start")]);
    return { host, guest, room, hs, gs };
}

const quietly = p => p.catch(() => {});

/* The HTTP status of a WebSocket upgrade request to `path` (fetch won't send Upgrade). */
function upgradeStatus(path) {
    return new Promise((resolve, reject) => {
        const req = httpRequest(base + path, { headers: { Connection: "Upgrade", Upgrade: "websocket", "Sec-WebSocket-Version": "13",
                                                          "Sec-WebSocket-Key": "dGhlIHNhbXBsZSBub25jZQ==" } });
        req.on("response", res => (res.resume(), resolve(res.statusCode)));
        req.on("upgrade", (res, socket) => (socket.destroy(), resolve(res.statusCode)));
        req.on("error", reject);
        req.end();
    });
}

/* ---------------------------------------------------------------- unit */
test("input delay: half of each round trip, plus a frame, within limits", () => {
    assert.equal(inputDelay(0, 0), MIN_DELAY);
    assert.equal(inputDelay(100, 100), 7);    /* 100 ms one way: 6 frames, + 1 */
    assert.equal(inputDelay(30, 70), 4);
    assert.equal(inputDelay(5000, 5000), MAX_DELAY);
});

/* ---------------------------------------------------------------- HTTP */
test("plain requests get HTTP errors", async () => {
    assert.equal((await fetch(`${base}/api/salle?niveau=0&difficulte=0`)).status, 426);   /* not a WebSocket */
    assert.equal((await fetch(`${base}/api/salle`, { method: "POST" })).status, 405);
    assert.equal((await fetch(`${base}/api/autre`)).status, 404);
    assert.equal(await upgradeStatus("/api/salle?niveau=100&difficulte=0"), 400);
    assert.equal(await upgradeStatus("/api/salle?niveau=0&difficulte=4"), 400);
    assert.equal(await upgradeStatus("/api/salle?niveau=-1&difficulte=0"), 400);
    assert.equal(await upgradeStatus("/api/salle?difficulte=0"), 400);
    assert.equal(await upgradeStatus("/api/salle/AB1"), 404);
    assert.equal(await upgradeStatus("/api/salle/ABCDEF"), 404);
    assert.equal(await upgradeStatus("/api/salle/ABCDI"), 404);   /* no I in codes */
});

/* ---------------------------------------------------------------- rooms */
test("creating a room: a code and the settings", async () => {
    const { host, room } = await createRoom(14, 3);
    assert.match(room.code, /^[A-HJ-NP-Z]{5}$/);
    assert.deepEqual({ ...room, code: 0 }, { t: "room", role: "host", code: 0, level: 14, difficulty: 3 });
    await host.close();
});

test("joining: the guest gets the host's settings; both start with the same seed and delay", async () => {
    const { host, guest, room, hs, gs } = await startedRoom();
    const groom = await guest.type("room");
    assert.deepEqual(groom, { ...room, role: "guest" });
    assert.deepEqual(hs, gs);
    assert.ok(Number.isInteger(hs.seed) && hs.seed >= 0 && hs.seed < 2 ** 32);
    assert.ok(hs.delay >= MIN_DELAY && hs.delay <= MAX_DELAY);
    assert.equal(host.messages.filter(m => m.t === "ping").length, PINGS);
    assert.equal(guest.messages.filter(m => m.t === "ping").length, PINGS);
    host.close();
    await guest.closed;
});

test("codes can be typed in lowercase", async () => {
    const { host, room } = await createRoom();
    const guest = new Player(`/api/salle/${room.code.toLowerCase()}`);
    assert.equal((await guest.type("room")).role, "guest");
    host.close();
    await guest.closed;
});

test("binary data is relayed both ways, unchanged and in order", async () => {
    const { host, guest } = await startedRoom();
    for (let i = 0; i < 50; i++) host.send(new Uint8Array([1, i, 0, 0, 0, i & 0x7f]));
    guest.send(new Uint8Array([2, 9, 8, 7]));
    await guest.next(m => m instanceof Uint8Array && m[1] === 49, "the last packet");
    const got = guest.messages.filter(m => m instanceof Uint8Array);
    assert.deepEqual(got.map(m => m[1]), Array.from({ length: 50 }, (_, i) => i));
    assert.deepEqual(got[7], new Uint8Array([1, 7, 0, 0, 0, 7]));
    assert.deepEqual(await host.binary(), new Uint8Array([2, 9, 8, 7]));
    host.close();
    await guest.closed;
});

test("binary data before the start, or too big, isn't relayed", async () => {
    const { host, room } = await createRoom();
    host.send(new Uint8Array([1, 1, 1]));   /* nobody to send it to yet */
    const guest = new Player(`/api/salle/${room.code}`);
    await guest.type("room");
    guest.send(new Uint8Array([7]));        /* joined, but still being pinged: not started */
    await Promise.all([host.type("start"), guest.type("start")]);
    host.send(new Uint8Array(1025));        /* too big */
    host.send(new Uint8Array([5]));
    guest.send(new Uint8Array([8]));
    assert.deepEqual(await guest.binary(), new Uint8Array([5]));
    assert.deepEqual(await host.binary(), new Uint8Array([8]));
    assert.equal(guest.messages.filter(m => m instanceof Uint8Array).length, 1);
    assert.equal(host.messages.filter(m => m instanceof Uint8Array).length, 1);
    host.close();
    await guest.closed;
});

test("a third player is turned away: room full", async () => {
    const { host, guest, room } = await startedRoom();
    const third = new Player(`/api/salle/${room.code}`);
    assert.deepEqual(await third.type("error"), { t: "error", error: "pleine" });
    assert.equal(await third.closed, 4009);
    assert.equal(guest.messages.some(m => m.t === "left"), false);   /* the game goes on */
    host.close();
    await guest.closed;
});

test("an unknown code: room not found", async () => {
    const p = new Player("/api/salle/ZZZZZ");
    assert.deepEqual(await p.type("error"), { t: "error", error: "introuvable" });
    assert.equal(await p.closed, 4004);
});

test("when the guest leaves, the host is told and the room closes", async () => {
    const { host, guest, room } = await startedRoom();
    await guest.close();
    await host.type("left");
    assert.equal(await host.closed, 4000);
    const late = new Player(`/api/salle/${room.code}`);
    assert.equal((await late.type("error")).error, "introuvable");
    await quietly(late.closed);
});

test("when the host leaves, the guest is told", async () => {
    const { host, guest } = await startedRoom();
    await host.close();
    await guest.type("left");
    assert.equal(await guest.closed, 4000);
});

test("a room whose host left before anyone joined is gone", async () => {
    const { host, room } = await createRoom();
    await host.close();
    const late = new Player(`/api/salle/${room.code}`);
    assert.equal((await late.type("error")).error, "introuvable");
    await quietly(late.closed);
});

test("rooms are separate", async () => {
    const a = await startedRoom(), b = await startedRoom();
    assert.notEqual(a.room.code, b.room.code);
    a.host.send(new Uint8Array([0xaa]));
    b.host.send(new Uint8Array([0xbb]));
    assert.deepEqual(await a.guest.binary(), new Uint8Array([0xaa]));
    assert.deepEqual(await b.guest.binary(), new Uint8Array([0xbb]));
    assert.equal(a.guest.messages.filter(m => m instanceof Uint8Array).length, 1);
    for (const r of [a, b]) r.host.close();
    await Promise.all([a.guest.closed, b.guest.closed]);
});
