/* Online play end to end: the web version in headless Chrome, two or
 * three pages playing through a local `wrangler dev` of the room server.
 * The pages run with FB_NET_TRACE, so each logs the hash checks that
 * matched (net.c); the test compares what both logged.
 *   cmake --preset web && cmake --build --preset web     (the game, in build-web/)
 *   node --test tests/web/*.test.mjs
 * Needs Node 22+, npx (Wrangler) and Chrome (CHROME=path). FB_WEB_BUILD=dir
 * takes the game from another build directory. */
import { test, before, after } from "node:test";
import assert from "node:assert/strict";
import { sleep } from "./browser.mjs";
import { ROOM, createRoom, guestInRoom, holdKey, joinByCode, line, readyAndStart } from "./menu.mjs";
import { startSite } from "./site.mjs";

let site, browser, base;

before(async () => {
    site = await startSite();
    ({ browser, base } = site);
});

after(() => site?.stop());

/* ------------------------------------------------------------- helpers */
const STARTED = /online game in room ([A-Z]{5}) as player (\d), input delay (\d+)/;
const CHECK = /online check (\d+) ([0-9a-f]{8}) ok/;
const OVER = /online game over after frame (\d+)/;
const ENDED = /online play ended: (.*)/;
const DIFFER = /online games differ/;

/* A page with the game running, at its menu (FB_SPLASH=0: without the splash screen). */
async function openGame(query = "") {
    const page = await browser.newPage(`${base}/?autostart&env=FB_NET_TRACE=1,FB_SPLASH=0${query}`);
    await page.waitFor("document.body.classList.contains('playing')", 30_000, "the game to start");
    await sleep(1500);   /* (its menu's picture loading) */
    return page;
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

/* Escape, held a while: a quick press can fall in a pause (waiting for the other player), when no frame sees it. */
async function holdEscape(page) {
    await page.key("Escape", "down");
    await sleep(400);
    await page.key("Escape", "up");
}

/* ------------------------------------------------------------- tests */
test("two players, one joining by code, play the same game to its end", { timeout: 180_000 }, async t => {
    const host = await openGame();
    const code = await createRoom(host);
    const guest = await openGame();
    await joinByCode(guest, code);
    await readyAndStart(host, guest);

    const [hs, gs] = await Promise.all([host.waitForLog(STARTED, 15_000), guest.waitForLog(STARTED, 15_000)]);
    assert.deepEqual([hs[1], hs[2]], [code, "1"]);
    assert.deepEqual([gs[1], gs[2]], [code, "2"]);
    assert.equal(hs[3], gs[3]);   /* the same input delay */

    await Promise.all([play(host, 1, 10_000), play(guest, 2, 10_000)]);
    if (!host.logged(OVER).length) await holdEscape(host);   /* either player's Escape ends it for both */
    const [ho, go] = await Promise.all([host.waitForLog(OVER, 15_000), guest.waitForLog(OVER, 15_000)]);
    assert.equal(ho[1], go[1], "both games ended on the same frame");

    for (const p of [host, guest]) {
        assert.deepEqual(p.logged(ENDED), [], "no error");
        assert.deepEqual(p.logged(DIFFER), []);
    }
    const hc = checks(host), gc = checks(guest);
    assert.ok(hc.size >= 8 && gc.size >= 8, `at least 8 checks each (${hc.size}, ${gc.size})`);
    for (const [frame, hash] of hc) if (gc.has(frame)) assert.equal(gc.get(frame), hash, `frame ${frame}`);
    assert.ok(new Set(hc.values()).size > 6, "the game moved on between checks");
    t.diagnostic(`input delay ${hs[3]} frames; game over after frame ${ho[1]}; ${hc.size} and ${gc.size} hash checks matched`);
    await host.close();
    await guest.close();
});

test("the copied link joins the room; the other player leaving is reported", { timeout: 120_000 }, async () => {
    const host = await openGame();
    const code = await createRoom(host);
    await host.eval(`window.copied = [];
                     navigator.clipboard.writeText = text => (window.copied.push(text), Promise.resolve());`);
    await host.click(...line(ROOM.LINK));   /* COPIER LE LIEN */
    const link = await host.eval("window.copied[0]");
    assert.equal(link, `${base}/?salle=${code}`);

    const guest = await openGame(`&salle=${code}`);
    await readyAndStart(host, guest);
    await Promise.all([host.waitForLog(STARTED, 15_000), guest.waitForLog(STARTED, 15_000)]);
    assert.equal(await guest.eval("location.search.includes('salle=')"), false, "the code is out of the address");
    await play(host, 3, 3000);
    await guest.close();   /* the guest closes the tab */
    assert.equal((await host.waitForLog(ENDED, 15_000))[1], "a player left");
    await host.close();
});

test("a room that doesn't exist, and a full one", { timeout: 120_000 }, async () => {
    const lost = await openGame("&salle=ZZZZZ");
    assert.equal((await lost.waitForLog(ENDED, 15_000))[1], "no such room");
    await lost.close();

    const host = await openGame();
    const code = await createRoom(host);
    const guest = await openGame(`&salle=${code}`);
    await readyAndStart(host, guest);
    await Promise.all([host.waitForLog(STARTED, 15_000), guest.waitForLog(STARTED, 15_000)]);
    const third = await openGame(`&salle=${code}`);
    assert.equal((await third.waitForLog(ENDED, 15_000))[1], "room full");
    await sleep(1000);
    assert.deepEqual(host.logged(ENDED), [], "the game goes on");
    for (const p of [third, guest, host]) await p.close();
});

test("the room before the game: settings, ready, start; a guest leaving frees the place", { timeout: 150_000 }, async () => {
    const host = await openGame();
    const code = await createRoom(host);
    const room = expr => host.eval(`Module.fbNet.room.${expr}`);
    assert.deepEqual([await room("level"), await room("difficulty")], [0, 1]);   /* level 1, normal (the menu's) */
    await host.click(...line(ROOM.GO));   /* COMMENCER, alone: greyed */

    const first = await openGame(`&salle=${code}`);
    await first.waitFor("Module.fbNet.players.length === 2", 15_000, "the guest in the room");
    await first.key("Escape");   /* RETOUR: back out of the room */
    await host.waitFor("Module.fbNet.players.length === 1", 10_000, "the place free again");
    assert.deepEqual(host.logged(ENDED), [], "the room stays");

    const guest = await openGame(`&salle=${code}`);
    await guestInRoom(guest);
    await holdKey(guest, " ");   /* PRET (selected at first), by key */
    await host.waitFor("Module.fbNet.players[1] === true", 10_000, "the guest ready");

    await host.click(...line(ROOM.DIFFICULTY));   /* NIVEAU : DIFFICILE: the guest isn't ready any more */
    await guest.waitFor("Module.fbNet.room.difficulty === 2 && Module.fbNet.players[1] === false", 10_000, "the new difficulty");
    await host.click(...line(ROOM.PASSWORD));   /* MOT DE PASSE: CRITIQUE, level 15 */
    await host.type("critique");
    await host.key("Enter");
    await guest.waitFor("Module.fbNet.room.level === 14", 10_000, "the new start");
    await host.click(...line(ROOM.GO));   /* COMMENCER: greyed, the guest isn't ready */
    await sleep(1000);
    assert.deepEqual([...host.logged(STARTED), ...guest.logged(STARTED)], [], "not started");

    await readyAndStart(host, guest);
    await Promise.all([host.waitForLog(STARTED, 15_000), guest.waitForLog(STARTED, 15_000)]);
    await holdEscape(host);
    await Promise.all([host.waitForLog(OVER, 15_000), guest.waitForLog(OVER, 15_000)]);
    for (const p of [first, guest, host]) await p.close();
});

test("three players: the host sets the room's size, never below the players there; the game starts once it's full", { timeout: 240_000 }, async t => {
    const host = await openGame();
    const code = await createRoom(host);
    const size = () => host.eval("Module.fbNet.room.size");
    await host.click(...line(ROOM.SIZE));   /* JOUEURS : 3 */
    await host.waitFor("Module.fbNet.room.size === 3", 10_000, "a room of three");

    const first = await openGame(`&salle=${code}`);
    await guestInRoom(first, 2);
    assert.equal(await first.eval("Module.fbNet.room.size"), 3);
    await first.click(...line(ROOM.GO));   /* PRET */
    await host.waitFor("Module.fbNet.players[1] === true", 10_000, "the guest ready");
    await host.click(...line(ROOM.GO));    /* COMMENCER: greyed, the room isn't full */
    await sleep(1000);
    assert.deepEqual([...host.logged(STARTED), ...first.logged(STARTED)], [], "not started");

    const second = await openGame(`&salle=${code}`);
    await guestInRoom(second, 3);
    await host.click(...line(ROOM.SIZE));   /* JOUEURS : 4 */
    await host.waitFor("Module.fbNet.room.size === 4", 10_000, "a room of four");
    await host.click(...line(ROOM.SIZE));   /* back to 3, not 2: three are there */
    await host.waitFor("Module.fbNet.room.size === 3", 10_000, "a room of three again");
    await sleep(500);
    assert.equal(await size(), 3);
    assert.equal(await first.eval("Module.fbNet.players[1]"), true, "the first guest is still ready");

    await second.click(...line(ROOM.GO));
    await host.waitFor("Module.fbNet.players.length === 3 && Module.fbNet.players.every(r => r)", 10_000, "all ready");
    await host.click(...line(ROOM.GO));
    const pages = [host, first, second];
    const started = await Promise.all(pages.map(p => p.waitForLog(STARTED, 15_000)));
    assert.deepEqual(started.map(m => m[2]), ["1", "2", "3"]);
    assert.equal(new Set(started.map(m => m[3])).size, 1, "the same input delay");

    await Promise.all(pages.map((p, i) => play(p, 10 + i, 8000)));
    if (!host.logged(OVER).length) await holdEscape(host);
    const over = await Promise.all(pages.map(p => p.waitForLog(OVER, 15_000)));
    assert.equal(new Set(over.map(m => m[1])).size, 1, "all games ended on the same frame");
    for (const p of pages) {
        assert.deepEqual(p.logged(ENDED), [], "no error");
        assert.deepEqual(p.logged(DIFFER), []);
    }
    const [hc, ac, bc] = pages.map(checks);
    assert.ok(hc.size >= 6, `hash checks (${hc.size})`);
    for (const c of [ac, bc]) for (const [frame, hash] of c) if (hc.has(frame)) assert.equal(hc.get(frame), hash, `frame ${frame}`);
    t.diagnostic(`input delay ${started[0][3]} frames; game over after frame ${over[0][1]}; ${hc.size} checks`);
    for (const p of pages) await p.close();
});
