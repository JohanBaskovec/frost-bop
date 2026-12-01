/* The room server (server/worker.js, room.js) against a local `wrangler dev`.
 *   node --test server/test/*.test.mjs      (needs Node 22+ and npx; downloads Wrangler 4 the first time)
 * FB_SERVER_URL=http://host:port tests a server that's already running instead. */
import { test, before, after } from "node:test";
import assert from "node:assert/strict";
import { request as httpRequest } from "node:http";
import { request as httpsRequest } from "node:https";

import { startServer } from "../../tests/web/wrangler.mjs";
import { inputDelay, MIN_DELAY, MAX_DELAY, PINGS } from "../protocol.js";

let base, server;

before(async () => {
    server = await startServer();
    base = server.base;
});

after(() => server?.stop());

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

async function createRoom(level = 14, difficulty = 1, version = "") {
    const host = new Player(`/api/salle?niveau=${level}&difficulte=${difficulty}${version && `&v=${version}`}`);
    const room = await host.type("room");
    return { host, room };
}

/* A guest says they're ready (for the settings they were last told about). */
async function ready(guest) {
    const settings = guest.messages.filter(m => m.t === "room" || m.t === "settings").at(-1) ?? await guest.type("room");
    guest.send(JSON.stringify({ t: "ready", ready: true, n: settings.n }));
}

/* The guests say they're ready, the host starts: each one's "start". */
async function start(host, ...guests) {
    for (const guest of guests) await ready(guest);
    await host.next(m => m.t === "players" && m.players.length === guests.length + 1 && m.players.every(p => p.ready), "the guests ready");
    host.send(JSON.stringify({ t: "start" }));
    return Promise.all([host, ...guests].map(p => p.type("start")));
}

/* A room for `size` players, all there, started. */
async function startedRoomOf(size) {
    const { host, room } = await createRoom();
    host.send(JSON.stringify({ t: "settings", level: room.level, difficulty: room.difficulty, size }));
    await host.next(m => m.t === "settings" && m.size === size, "the new size");
    const guests = [];
    for (let i = 1; i < size; i++) {
        guests.push(new Player(`/api/salle/${room.code}`));
        await host.next(m => m.t === "players" && m.players.length === i + 1, `player ${i + 1}`);
    }
    const starts = await start(host, ...guests);
    return { host, guests, room, starts };
}

/* The game's data as the others get it: after the sender's player number. */
const from = (player, bytes) => new Uint8Array([player, ...bytes]);

async function startedRoom() {
    const { host, room } = await createRoom();
    const guest = new Player(`/api/salle/${room.code}`);
    const [hs, gs] = await start(host, guest);
    return { host, guest, room, hs, gs };
}

/* The last "players" message: each player's readiness. */
const lastPlayers = p => p.messages.filter(m => m.t === "players").at(-1)?.players.map(q => q.ready);

const quietly = p => p.catch(() => {});

/* The HTTP status of a WebSocket upgrade request to `path` (fetch won't send Upgrade). */
function upgradeStatus(path) {
    return new Promise((resolve, reject) => {
        const req = (base.startsWith("https:") ? httpsRequest : httpRequest)(base + path, { headers: { Connection: "Upgrade", Upgrade: "websocket", "Sec-WebSocket-Version": "13",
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
    assert.equal(inputDelay(10, 100, 100, 20), 7);   /* more players: the two slowest */
    assert.equal(inputDelay(0, 70, 30), 4);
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
    assert.equal(await upgradeStatus("/api/salle?niveau=0&difficulte=0&v=a%20b"), 400);
});

/* ---------------------------------------------------------------- rooms */
test("creating a room: a code and the settings", async () => {
    const { host, room } = await createRoom(14, 3);
    assert.match(room.code, /^[A-HJ-NP-Z]{5}$/);
    assert.deepEqual({ ...room, code: 0 }, { t: "room", role: "host", code: 0, level: 14, difficulty: 3, size: 2, n: 0 });
    assert.deepEqual(await host.type("players"), { t: "players", players: [{ ready: true }], you: 0 });   /* (the host's always ready) */
    await host.close();
});

test("joining: the guest gets the host's settings; both start with the same seed and delay", async () => {
    const { host, guest, room, hs, gs } = await startedRoom();
    const groom = await guest.type("room");
    assert.deepEqual(groom, { ...room, role: "guest" });
    assert.equal((await guest.type("players")).you, 1);
    assert.deepEqual({ ...hs, you: 0 }, { ...gs, you: 0 });
    assert.deepEqual([hs.players, hs.you, gs.you], [2, 0, 1]);
    assert.ok(Number.isInteger(hs.seed) && hs.seed >= 0 && hs.seed < 2 ** 32);
    assert.ok(hs.delay >= MIN_DELAY && hs.delay <= MAX_DELAY);
    assert.equal(host.messages.filter(m => m.t === "ping").length, PINGS);
    assert.equal(guest.messages.filter(m => m.t === "ping").length, PINGS);
    host.close();
    await guest.close();
});

test("codes can be typed in lowercase", async () => {
    const { host, room } = await createRoom();
    const guest = new Player(`/api/salle/${room.code.toLowerCase()}`);
    assert.equal((await guest.type("room")).role, "guest");
    host.close();
    await guest.close();
});

test("binary data is relayed both ways, unchanged and in order, after the sender's number", async () => {
    const { host, guest } = await startedRoom();
    for (let i = 0; i < 50; i++) host.send(new Uint8Array([1, i, 0, 0, 0, i & 0x7f]));
    guest.send(new Uint8Array([2, 9, 8, 7]));
    await guest.next(m => m instanceof Uint8Array && m[2] === 49, "the last packet");
    const got = guest.messages.filter(m => m instanceof Uint8Array);
    assert.deepEqual(got.map(m => m[2]), Array.from({ length: 50 }, (_, i) => i));
    assert.deepEqual(got[7], from(0, [1, 7, 0, 0, 0, 7]));
    assert.deepEqual(await host.binary(), from(1, [2, 9, 8, 7]));
    host.close();
    await guest.close();
});

test("binary data before the start, or too big, isn't relayed", async () => {
    const { host, room } = await createRoom();
    host.send(new Uint8Array([1, 1, 1]));   /* nobody to send it to yet */
    const guest = new Player(`/api/salle/${room.code}`);
    await guest.type("room");
    guest.send(new Uint8Array([7]));        /* joined, not started */
    await start(host, guest);
    host.send(new Uint8Array(1025));        /* too big */
    host.send(new Uint8Array([5]));
    guest.send(new Uint8Array([8]));
    assert.deepEqual(await guest.binary(), from(0, [5]));
    assert.deepEqual(await host.binary(), from(1, [8]));
    assert.equal(guest.messages.filter(m => m instanceof Uint8Array).length, 1);
    assert.equal(host.messages.filter(m => m instanceof Uint8Array).length, 1);
    host.close();
    await guest.close();
});

test("a third player is turned away: room full", async () => {
    const { host, guest, room } = await startedRoom();
    const third = new Player(`/api/salle/${room.code}`);
    assert.deepEqual(await third.type("error"), { t: "error", error: "pleine" });
    assert.equal(await third.closed, 4009);
    assert.equal(guest.messages.some(m => m.t === "left"), false);   /* the game goes on */
    host.close();
    await guest.close();
});

test("an unknown code: room not found", async () => {
    const p = new Player("/api/salle/ZZZZZ");
    assert.deepEqual(await p.type("error"), { t: "error", error: "introuvable" });
    assert.equal(await p.closed, 4004);
});

test("when the guest leaves a started game, the host is told; nobody joins it", async () => {
    const { host, guest, room } = await startedRoom();
    await guest.close();
    assert.deepEqual(await host.type("left"), { t: "left", player: 1 });
    const late = new Player(`/api/salle/${room.code}`);
    assert.equal((await late.type("error")).error, "pleine");   /* (its game has started) */
    await quietly(late.closed);
    await host.close();
    const later = new Player(`/api/salle/${room.code}`);
    assert.equal((await later.type("error")).error, "introuvable");
    await quietly(later.closed);
});

test("when the host leaves a started game, the guest is told", async () => {
    const { host, guest } = await startedRoom();
    await host.close();
    assert.deepEqual(await guest.type("left"), { t: "left", player: 0 });
    await guest.close();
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
    assert.deepEqual(await a.guest.binary(), from(0, [0xaa]));
    assert.deepEqual(await b.guest.binary(), from(0, [0xbb]));
    assert.equal(a.guest.messages.filter(m => m instanceof Uint8Array).length, 1);
    for (const r of [a, b]) r.host.close();
    await Promise.all([a.guest.close(), b.guest.close()]);
});

test("only the same game version can join", async () => {
    const { host, room } = await createRoom(0, 0, "abc123");
    const other = new Player(`/api/salle/${room.code}?v=def456`);
    assert.deepEqual(await other.type("error"), { t: "error", error: "version" });
    assert.equal(await other.closed, 4026);
    const none = new Player(`/api/salle/${room.code}`);   /* (an old page, sending none) */
    assert.equal((await none.type("error")).error, "version");
    await quietly(none.closed);
    const same = new Player(`/api/salle/${room.code}?v=abc123`);
    await start(host, same);
    host.close();
    await same.close();
});

test("away and back are passed on to the other player", async () => {
    const { host, guest } = await startedRoom();
    guest.send(JSON.stringify({ t: "away", away: true }));
    assert.deepEqual(await host.type("away"), { t: "away", away: true, player: 1 });
    guest.send(JSON.stringify({ t: "away", away: false, extra: "x".repeat(100) }));
    await host.next(m => m.t === "away" && m.away === false, "back");
    assert.equal(guest.messages.some(m => m.t === "away"), false, "not sent back to the sender");
    host.close();
    await guest.close();
});

/* ---------------------------------------------------------------- the lobby */
const sleepMs = ms => new Promise(r => setTimeout(r, ms));

test("the game starts when the host starts it, once the guest is ready", async () => {
    const { host, room } = await createRoom();
    const guest = new Player(`/api/salle/${room.code}`);
    await guest.type("room");
    await host.next(m => m.t === "players" && m.players.length === 2, "the guest");
    assert.deepEqual(lastPlayers(host), [true, false]);
    host.send(JSON.stringify({ t: "start" }));   /* too early: the guest isn't ready */
    await sleepMs(500);
    guest.send(JSON.stringify({ t: "ready", ready: true, n: 0 }));
    await host.next(m => m.t === "players" && m.players[1]?.ready, "the guest ready");
    await sleepMs(300);
    assert.equal(host.messages.some(m => m.t === "start") || guest.messages.some(m => m.t === "start"), false,
                 "the early start isn't kept");
    guest.send(JSON.stringify({ t: "ready", ready: false, n: 0 }));
    await host.next(m => m.t === "players" && m.players[1]?.ready === false && host.messages.filter(x => x.t === "players").length >= 4,
                    "the guest not ready again");
    guest.send(JSON.stringify({ t: "start" }));   /* only the host starts */
    await sleepMs(300);
    assert.equal(guest.messages.some(m => m.t === "start"), false);
    const [hs, gs] = await start(host, guest);
    assert.deepEqual({ ...hs, you: 1 }, gs);
    host.close();
    await guest.close();
});

test("the host changes the settings: both are told, and the guest isn't ready any more", async () => {
    const { host, room } = await createRoom(0, 1);
    const guest = new Player(`/api/salle/${room.code}`);
    await guest.type("room");
    guest.send(JSON.stringify({ t: "ready", ready: true, n: 0 }));
    await host.next(m => m.t === "players" && m.players[1]?.ready, "the guest ready");
    host.send(JSON.stringify({ t: "settings", level: 14, difficulty: 3, size: 2 }));
    for (const p of [host, guest])
        assert.deepEqual(await p.type("settings"), { t: "settings", level: 14, difficulty: 3, size: 2, n: 1 });
    await guest.next(m => m.t === "players" && m.players[1]?.ready === false, "not ready");
    guest.send(JSON.stringify({ t: "ready", ready: true, n: 0 }));   /* ready for the old settings: ignored */
    guest.send(JSON.stringify({ t: "settings", level: 2, difficulty: 0, size: 2 }));   /* only the host's count */
    for (const bad of [{ level: 100, difficulty: 0 }, { level: 1, difficulty: 4 }, { level: -1, difficulty: 0 }, { level: "1", difficulty: 0 },
                       { level: 1, difficulty: 0, size: 5 }, { level: 1, difficulty: 0, size: 1 }, { level: 1, difficulty: 0, size: "3" }])
        host.send(JSON.stringify({ size: 2, t: "settings", ...bad }));
    await sleepMs(500);
    assert.deepEqual(lastPlayers(host), [true, false]);
    assert.equal(guest.messages.filter(m => m.t === "settings").length, 1);
    const [hs] = await start(host, guest);   /* ready for settings 1 */
    assert.ok(hs.seed >= 0);
    host.send(JSON.stringify({ t: "settings", level: 3, difficulty: 0, size: 2 }));   /* started: too late */
    await sleepMs(300);
    assert.equal(guest.messages.filter(m => m.t === "settings").length, 1);
    host.close();
    await guest.close();
});

test("a guest who leaves before the start frees the place for another", async () => {
    const { host, room } = await createRoom();
    const first = new Player(`/api/salle/${room.code}`);
    await first.type("room");
    first.send(JSON.stringify({ t: "ready", ready: true, n: 0 }));
    await host.next(m => m.t === "players" && m.players[1]?.ready, "the guest ready");
    host.send(JSON.stringify({ t: "start" }));
    await first.close();
    await host.next(m => m.t === "players" && m.players.length === 1 && host.messages.filter(x => x.t === "players").length >= 3,
                    "the guest gone");
    assert.equal(host.messages.some(m => m.t === "left"), false, "the room stays");
    const second = new Player(`/api/salle/${room.code}`);
    assert.equal((await second.type("room")).role, "guest");
    await host.next(m => m.t === "players" && m.players.length === 2 && host.messages.filter(x => x.t === "players").length >= 4,
                    "the new guest");
    assert.deepEqual(lastPlayers(host), [true, false]);
    await sleepMs(300);
    assert.equal(second.messages.some(m => m.t === "start"), false, "the host's start was for the guest who left");
    await start(host, second);
    host.close();
    await second.close();
});

test("when the host leaves before the start, the guest is told", async () => {
    const { host, room } = await createRoom();
    const guest = new Player(`/api/salle/${room.code}`);
    await guest.type("room");
    await host.close();
    await guest.type("left");
    assert.equal(await guest.closed, 4000);
});

/* ---------------------------------------------------------------- more players */
test("the room's size: 2 to 4, never fewer than the players there; when it's full, others are turned away", async () => {
    const { host, room } = await createRoom(0, 1);
    const size = (n, level = 0) => host.send(JSON.stringify({ t: "settings", level, difficulty: 1, size: n }));
    const first = new Player(`/api/salle/${room.code}`);
    await first.type("room");
    await ready(first);
    await host.next(m => m.t === "players" && m.players[1]?.ready, "the guest ready");
    size(3);
    for (const p of [host, first])
        assert.deepEqual(await p.type("settings"), { t: "settings", level: 0, difficulty: 1, size: 3, n: 0 });   /* (the same game: n stays) */
    const second = new Player(`/api/salle/${room.code}`);
    assert.equal((await second.type("room")).size, 3);
    assert.equal((await second.type("players")).you, 2);
    await host.next(m => m.t === "players" && m.players.length === 3, "three players");
    assert.deepEqual(lastPlayers(host), [true, true, false], "the first guest is still ready");
    size(2);   /* fewer than the players there: ignored */
    const fourth = new Player(`/api/salle/${room.code}`);
    assert.deepEqual(await fourth.type("error"), { t: "error", error: "pleine" });
    await quietly(fourth.closed);
    size(4);
    await host.next(m => m.t === "settings" && m.size === 4, "size 4");
    assert.deepEqual(host.messages.filter(m => m.t === "settings").map(m => m.size), [3, 4]);
    const fifth = new Player(`/api/salle/${room.code}`);
    assert.equal((await fifth.type("players")).you, 3);
    size(4, 9);   /* a new level: nobody's ready any more */
    await host.next(m => m.t === "players" && m.players.length === 4 && m.players.slice(1).every(p => !p.ready), "nobody ready");
    host.close();
    await Promise.all([first.close(), second.close(), fifth.close()]);
});

test("three players: the start waits for the room to be full; each has their number, and gets the others' data", async () => {
    const { host, room } = await createRoom();
    host.send(JSON.stringify({ t: "settings", level: 0, difficulty: 1, size: 3 }));
    await host.type("settings");
    const a = new Player(`/api/salle/${room.code}`);
    await ready(a);
    await host.next(m => m.t === "players" && m.players.length === 2 && m.players[1].ready, "the guest ready");
    host.send(JSON.stringify({ t: "start" }));   /* not full: no start */
    await sleepMs(500);
    assert.equal(a.messages.some(m => m.t === "start"), false);
    const b = new Player(`/api/salle/${room.code}`);
    await b.type("room");
    const starts = await start(host, a, b);
    assert.deepEqual(starts.map(s => s.you), [0, 1, 2]);
    assert.deepEqual(new Set(starts.map(s => JSON.stringify({ ...s, you: 0 }))).size, 1, "the same seed and delay");
    assert.equal(starts[0].players, 3);
    a.send(new Uint8Array([7, 7]));
    assert.deepEqual(await host.binary(), from(1, [7, 7]));
    assert.deepEqual(await b.binary(), from(1, [7, 7]));
    assert.equal(a.messages.some(m => m instanceof Uint8Array), false, "not back to the sender");
    host.close();
    a.close();
    await b.close();
});

test("a player leaving a started game: the others are told who, and the room goes on for them", async () => {
    const { host, guests: [a, b] } = await startedRoomOf(3);
    await a.close();
    for (const p of [host, b]) assert.deepEqual(await p.type("left"), { t: "left", player: 1 });
    host.send(new Uint8Array([1]));
    assert.deepEqual(await b.binary(), from(0, [1]));
    host.close();
    assert.deepEqual(await b.next(m => m.t === "left" && m.player === 0, "the host gone"), { t: "left", player: 0 });
    await b.close();
});

test("a guest leaving before the start: those after move up", async () => {
    const { host, room } = await createRoom();
    host.send(JSON.stringify({ t: "settings", level: 0, difficulty: 1, size: 3 }));
    const a = new Player(`/api/salle/${room.code}`), b = new Player(`/api/salle/${room.code}`);
    await host.next(m => m.t === "players" && m.players.length === 3, "three players");
    const second = (await b.next(m => m.t === "players" && m.players.length === 3, "three")).you;
    await a.close();
    assert.equal((await b.next(m => m.t === "players" && m.players.length === 2, "two")).you, second - 1);
    host.close();
    await b.close();
});
