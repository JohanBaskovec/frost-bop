/* The web version as an app: the service worker keeping it for offline
 * starts, the version check between players, the other player away (in
 * another app), the screen kept on, and the keys changed in the menu kept
 * in the browser.
 *   node --test tests/web/app.test.mjs   (see online.test.mjs for what it needs) */
import { test, before, after } from "node:test";
import assert from "node:assert/strict";

import { sleep } from "./browser.mjs";
import { createRoom, line, readyAndStart } from "./menu.mjs";
import { startSite } from "./site.mjs";

let site, browser, base;

before(async () => {
    site = await startSite();
    ({ browser, base } = site);
});

after(() => site?.stop());

const STARTED = /online game in room ([A-Z]{5}) as player (\d)/;
const CHECK = /online check (\d+) ([0-9a-f]{8}) ok/;
const OVER = /online game over after frame (\d+)/;
const ENDED = /online play ended: (.*)/;

/* { env: "FB_X=1,..." } adds to the game's environment (FB_SPLASH=0: no splash screen). */
async function openGame(query = "", options = {}) {
    const env = "FB_NET_TRACE=1,FB_SPLASH=0" + (options.env ? "," + options.env : "");
    const page = await browser.newPage(`${base}/?autostart&env=${env}${query}`, options);
    await page.waitFor("document.body.classList.contains('playing')", 30_000, "the game to start");
    await sleep(1500);
    return page;
}

/* Escape, held a while: a quick press can fall in a pause (waiting for the other player), when no frame sees it. */
async function holdEscape(page) {
    await page.key("Escape", "down");
    await sleep(400);
    await page.key("Escape", "up");
}

test("installable, and once loaded it starts offline", { timeout: 120_000 }, async () => {
    const page = await browser.newPage(`${base}/`);
    const manifest = await page.eval(`fetch(document.querySelector("link[rel=manifest]").href).then(r => r.json())`);
    assert.equal(manifest.name, "Frost Bop");
    for (const icon of manifest.icons)
        assert.equal(await page.eval(`fetch(${JSON.stringify(icon.src)}).then(r => r.headers.get("content-type"))`), "image/png");
    await page.waitFor(`caches.open("frostbop-${site.version}").then(c => c.keys()).then(k => k.length >= 6)`, 30_000, "the game in the cache");
    await page.waitFor("!!navigator.serviceWorker.controller", 10_000, "the service worker in charge");
    const play = await page.rect("#play");
    await page.eval(`dispatchEvent(Object.assign(new Event("beforeinstallprompt"), { prompt() { window.prompted = true; },
                                                                                   userChoice: Promise.resolve({ outcome: "accepted" }) }))`);
    const install = await page.rect("#install");
    assert.ok(install, "an install button");
    assert.deepEqual(await page.rect("#play"), play, "the Play button stays where it was");
    await page.eval("document.getElementById('install').click()");
    await page.waitFor("window.prompted && document.getElementById('install').hidden", 2000, "the browser's install prompt");

    await page.offline(true);
    await page.reload();
    await page.waitFor("!document.getElementById('play').disabled", 30_000, "the game loaded offline");
    assert.ok(await page.eval("Module.dataLoaded"));
    await page.eval("document.getElementById('play').click()");
    await page.waitFor("document.body.classList.contains('playing')", 10_000, "the game to start");
    await page.offline(false);
    await page.close();
});

test("another version of the game can't join", { timeout: 120_000 }, async () => {
    const host = await openGame();
    const code = await createRoom(host);
    /* an older page: another version in its room requests */
    const old = await openGame(`&salle=${code}`, { script: `{ const W = WebSocket;
        window.WebSocket = function (url) { return new W(url.replace(/v=[^&]*/, "v=0ld0ld0ld0l")); };
        window.WebSocket.prototype = W.prototype; Object.assign(window.WebSocket, { OPEN: 1, CLOSED: 3 }); }` });
    assert.equal((await old.waitForLog(ENDED, 15_000))[1], "another version");
    await sleep(500);
    assert.deepEqual(host.logged(STARTED), [], "the host still waits");
    const same = await openGame(`&salle=${code}`);
    await readyAndStart(host, same);
    await Promise.all([host.waitForLog(STARTED, 15_000), same.waitForLog(STARTED, 15_000)]);
    for (const p of [old, same, host]) await p.close();
});

/* The waits for the other player, shortened (net.c): 30 s -> 3 s, and 3 min -> 20 s when they're away. */
const SHORT_WAITS = { env: "FB_NET_STALL=3,FB_NET_AWAY=20" };

test("a player who stops answering is given up on", { timeout: 60_000 }, async () => {
    const host = await openGame("", SHORT_WAITS);
    const code = await createRoom(host);
    const guest = await openGame(`&salle=${code}`, SHORT_WAITS);
    await readyAndStart(host, guest);
    await Promise.all([host.waitForLog(STARTED, 15_000), guest.waitForLog(STARTED, 15_000)]);
    await sleep(1000);
    await guest.eval("Module.fbNet.send = () => {}");   /* its game's data stops coming, but it's still connected */
    await host.waitFor("document.body.classList.contains('waiting')", 5000, "the host to wait");
    assert.equal(await host.eval("document.getElementById('waiting').textContent"), "En attente de l'autre joueur…");
    assert.equal((await host.waitForLog(ENDED, 10_000))[1], "connection lost");
    await host.close();
    await guest.close();
});

test("the other player away: they're waited for longer, and the game goes on when they're back", { timeout: 90_000 }, async t => {
    const host = await openGame("", SHORT_WAITS);
    const code = await createRoom(host);
    const guest = await openGame(`&salle=${code}`, SHORT_WAITS);
    await readyAndStart(host, guest);
    await Promise.all([host.waitForLog(STARTED, 15_000), guest.waitForLog(STARTED, 15_000)]);
    await sleep(2000);

    /* the guest's phone goes to another app: the page is hidden, and its game stops (no more frames) */
    await guest.setHidden(true);
    await guest.eval("Module.pauseMainLoop()");
    await host.waitFor("document.body.classList.contains('waiting')", 5000, "the host to wait");
    assert.equal(await host.eval("document.getElementById('waiting').textContent"), "L'autre joueur s'est absenté…");
    await sleep(6000);   /* twice the (shortened) usual wait */
    assert.deepEqual(host.logged(ENDED), [], "still waiting");

    await guest.eval("Module.resumeMainLoop()");
    await guest.setHidden(false);
    await host.waitFor("!document.body.classList.contains('waiting')", 5000, "the game to go on");
    await sleep(2000);
    await holdEscape(host);
    const [ho, go] = await Promise.all([host.waitForLog(OVER, 15_000), guest.waitForLog(OVER, 15_000)]);
    assert.equal(ho[1], go[1], "the same game");
    for (const p of [host, guest]) assert.deepEqual(p.logged(ENDED), []);
    const hc = new Map(host.logged(CHECK).map(m => [m[1], m[2]]));
    const matched = guest.logged(CHECK).filter(m => hc.get(m[1]) === m[2]).length;
    assert.ok(matched >= 3, `hash checks matched (${matched})`);
    t.diagnostic(`game over after frame ${ho[1]}, ${matched} checks matched`);
    await host.close();
    await guest.close();
});

test("the screen is kept on while the game is open", { timeout: 60_000 }, async () => {
    const page = await openGame("", { script: `window.wakeLocks = [];
        Object.defineProperty(navigator, "wakeLock", { value: { request: async type => {
            const lock = new EventTarget(); lock.type = type; window.wakeLocks.push(lock); return lock; } } });` });
    assert.equal(await page.eval("window.wakeLocks.length"), 1);
    assert.equal(await page.eval("window.wakeLocks[0].type"), "screen");
    /* the browser lets it go when the page is hidden; it's asked for again when it's back */
    await page.eval(`window.wakeLocks[0].dispatchEvent(new Event("release"));
                     document.dispatchEvent(new Event("visibilitychange"));`);
    await page.waitFor("window.wakeLocks.length === 2", 2000, "the lock asked for again");
    await page.close();
});

test("keys changed in the menu are kept in the browser for next time", { timeout: 90_000 }, async () => {
    const page = await openGame();
    const saved = `(() => { try { return new TextDecoder().decode(Module.FS.readFile("/save/controls.json")); }
                            catch { return ""; } })()`;
    await page.click(...line(2));       /* OPTIONS */
    await page.click(...line(2));       /* CONFIGURATION DES TOUCHES */
    await page.click(...line(0));       /* JOUEUR 1 */
    await page.click(...line(5));   /* TIR: waits for a key */
    await page.key("g");
    await page.waitFor(`${saved}.includes('"fire": "G"')`, 5000, "controls.json");
    await page.reload();   /* (straight away: it was put in the browser's storage when written) */
    await page.waitFor("document.body.classList.contains('playing')", 30_000, "the game to start again");
    assert.match(await page.eval(saved), /"player1": \{[^}]*"fire": "G"/);
    await page.eval(`Module.FS.unlink("/save/controls.json"); Module.fbSaved()`);   /* (as it was, for the other tests) */
    await page.close();
});
