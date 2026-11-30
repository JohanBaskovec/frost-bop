/* Online play end to end: the web version in headless Chrome, two (or
 * three) pages playing through a local `wrangler dev` of the room server.
 * The pages run with FB_NET_TRACE, so each logs the hash checks that
 * matched (net.c); the test compares what both logged.
 *   cmake --preset web && cmake --build --preset web     (the game, in build-web/)
 *   node --test tests/web/*.test.mjs
 * Needs Node 22+, npx (Wrangler) and Chrome (CHROME=path). FB_WEB_BUILD=dir
 * takes the game from another build directory. */
import { test, before, after } from "node:test";
import assert from "node:assert/strict";
import { copyFileSync, existsSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

import { Browser, sleep } from "./browser.mjs";
import { ROOT, startServer } from "./wrangler.mjs";

const BUILD = process.env.FB_WEB_BUILD ?? join(ROOT, "build-web");
let site, server, browser, base;

before(async () => {
    for (const f of ["frostbop.html", "frostbop-data.js"])
        if (!existsSync(join(BUILD, f))) throw new Error(`${join(BUILD, f)} is missing: build the web version first`);
    site = mkdtempSync(join(tmpdir(), "fb-site-"));
    copyFileSync(join(BUILD, "frostbop.html"), join(site, "index.html"));
    copyFileSync(join(BUILD, "frostbop-data.js"), join(site, "frostbop-data.js"));
    server = await startServer({ assets: site });
    base = server.base;
    browser = await Browser.launch();
});

after(async () => {
    await browser?.close();
    server?.stop();
    if (site) rmSync(site, { recursive: true, force: true });
});

/* ------------------------------------------------------------- helpers */
const STARTED = /online game in room ([A-Z]{5}) as player (\d), input delay (\d+)/;
const CHECK = /online check (\d+) ([0-9a-f]{8}) ok/;
const OVER = /online game over after frame (\d+)/;
const ENDED = /online play ended: (.*)/;
const DIFFER = /online games differ/;

/* A page with the game running, at its menu. */
async function openGame(query = "") {
    const page = await browser.newPage(`${base}/?autostart&env=FB_NET_TRACE=1${query}`);
    await page.waitFor("document.body.classList.contains('playing')", 30_000, "the game to start");
    await sleep(1500);   /* (its menu's picture loading) */
    return page;
}

/* Menu item n: they're 24 pixels apart, from y = 284. */
const clickItem = (page, n) => page.click(320, 296 + 24 * n);

async function toOnlineScreen(page) {
    await clickItem(page, 1);   /* players: DEUX JOUEURS */
    await clickItem(page, 1);   /* EN LIGNE */
    await clickItem(page, 0);   /* NOUVELLE PARTIE: the online screen */
}

async function createRoom(page) {
    await toOnlineScreen(page);
    await clickItem(page, 3);   /* CREER UNE SALLE */
    await page.waitFor("Module.fbNet.room && Module.fbNet.room.code", 10_000, "the room's code");
    return page.eval("Module.fbNet.room.code");
}

/* Random play (seeded): arrows and fire, held and let go, until `ms` is up or the game is over. */
async function play(page, seed, ms) {
    let s = seed;
    const random = () => (s = (s * 1103515245 + 12345) & 0x7fffffff) / 0x7fffffff;
    const keys = ["ArrowLeft", "ArrowRight", " ", " "];
    const held = new Set();
    const end = Date.now() + ms;
    while (Date.now() < end && !page.logged(OVER).length && !page.logged(ENDED).length) {
        const k = keys[Math.floor(random() * keys.length)];
        if (held.has(k)) {
            await page.key(k, "up");
            held.delete(k);
        } else {
            await page.key(k, "down");
            held.add(k);
        }
        await sleep(60 + random() * 200);
    }
    for (const k of held) await page.key(k, "up");
}

/* The checks both pages logged: frame -> hash, per page. */
function checks(page) {
    return new Map(page.logged(CHECK).map(m => [Number(m[1]), m[2]]));
}

/* ------------------------------------------------------------- tests */
test("two players, one joining by code, play the same game to its end", { timeout: 180_000 }, async t => {
    const host = await openGame();
    const code = await createRoom(host);
    const guest = await openGame();
    await toOnlineScreen(guest);
    await clickItem(guest, 4);   /* REJOINDRE UNE SALLE */
    await guest.type(code.toLowerCase());   /* (typed in lowercase: it's taken as capitals) */
    await guest.key("Enter");

    const [hs, gs] = await Promise.all([host.waitForLog(STARTED, 15_000), guest.waitForLog(STARTED, 15_000)]);
    assert.deepEqual([hs[1], hs[2]], [code, "1"]);
    assert.deepEqual([gs[1], gs[2]], [code, "2"]);
    assert.equal(hs[3], gs[3]);   /* the same input delay */

    await Promise.all([play(host, 1, 25_000), play(guest, 2, 25_000)]);
    if (!host.logged(OVER).length) await host.key("Escape");   /* either player's Escape ends it for both */
    const [ho, go] = await Promise.all([host.waitForLog(OVER, 15_000), guest.waitForLog(OVER, 15_000)]);
    assert.equal(ho[1], go[1], "both games ended on the same frame");

    for (const p of [host, guest]) {
        assert.deepEqual(p.logged(ENDED), [], "no error");
        assert.deepEqual(p.logged(DIFFER), []);
    }
    const hc = checks(host), gc = checks(guest);
    assert.ok(hc.size >= 15 && gc.size >= 15, `at least 15 checks each (${hc.size}, ${gc.size})`);
    for (const [frame, hash] of hc) if (gc.has(frame)) assert.equal(gc.get(frame), hash, `frame ${frame}`);
    assert.ok(new Set(hc.values()).size > 10, "the game moved on between checks");
    t.diagnostic(`input delay ${hs[3]} frames; game over after frame ${ho[1]}; ${hc.size} and ${gc.size} hash checks matched`);
    await host.close();
    await guest.close();
});

test("the copied link joins the room; the other player leaving is reported", { timeout: 120_000 }, async () => {
    const host = await openGame();
    const code = await createRoom(host);
    await host.eval(`window.copied = [];
                     navigator.clipboard.writeText = text => (window.copied.push(text), Promise.resolve());`);
    await clickItem(host, 5);   /* COPIER LE LIEN */
    const link = await host.eval("window.copied[0]");
    assert.equal(link, `${base}/?salle=${code}`);

    const guest = await openGame(`&salle=${code}`);
    await Promise.all([host.waitForLog(STARTED, 15_000), guest.waitForLog(STARTED, 15_000)]);
    assert.equal(await guest.eval("location.search.includes('salle=')"), false, "the code is out of the address");
    await play(host, 3, 3000);
    await guest.close();   /* the guest closes the tab */
    assert.equal((await host.waitForLog(ENDED, 15_000))[1], "the other player left");
    await host.close();
});

test("a room that doesn't exist, and a full one", { timeout: 120_000 }, async () => {
    const lost = await openGame("&salle=ZZZZZ");
    assert.equal((await lost.waitForLog(ENDED, 15_000))[1], "no such room");
    await lost.close();

    const host = await openGame();
    const code = await createRoom(host);
    const guest = await openGame(`&salle=${code}`);
    await Promise.all([host.waitForLog(STARTED, 15_000), guest.waitForLog(STARTED, 15_000)]);
    const third = await openGame(`&salle=${code}`);
    assert.equal((await third.waitForLog(ENDED, 15_000))[1], "room full");
    await sleep(1000);
    assert.deepEqual(host.logged(ENDED), [], "the game goes on");
    for (const p of [third, guest, host]) await p.close();
});
