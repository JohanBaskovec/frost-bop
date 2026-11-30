/* The web version's on-screen buttons (web/shell.html) on emulated phones:
 * where they are (never over the picture), and that touching them presses
 * the game's keys (fb_key_held: what the game sees). Also the menu by
 * touch, and the cross quitting back to the start screen.
 *   node --test tests/web/touch.test.mjs   (see online.test.mjs for what it needs) */
import { test, before, after } from "node:test";
import assert from "node:assert/strict";

import { sleep } from "./browser.mjs";
import { startSite } from "./site.mjs";

let site, browser, base;

before(async () => {
    site = await startSite();
    ({ browser, base } = site);
});

after(() => site?.stop());

const KEY = { RIGHT: 79, LEFT: 80, DOWN: 81, UP: 82, SPACE: 44, ESCAPE: 41 };
const PHONE_LANDSCAPE = { width: 844, height: 390 }, PHONE_PORTRAIT = { width: 390, height: 844 };
const TABLET_LANDSCAPE = { width: 1180, height: 820 };

async function openGame(mobile, query = "?autostart") {
    const page = await browser.newPage(`${base}/${query}`, { mobile });
    if (query.includes("autostart")) {
        await page.waitFor("document.body.classList.contains('playing')", 30_000, "the game to start");
        await sleep(1500);   /* (its menu loading) */
    }
    return page;
}

const overlap = (a, b) => a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
const inside = (r, w, h) => r.left >= 0 && r.top >= 0 && r.right <= w + 0.5 && r.bottom <= h + 0.5;
const centre = r => ({ x: (r.left + r.right) / 2, y: (r.top + r.bottom) / 2 });

/* The keys the game sees held, of those in KEY. */
async function held(page) {
    const names = [];
    for (const [name, key] of Object.entries(KEY)) if (await page.eval(`Module._fb_key_held(${key})`)) names.push(name);
    return names.sort();
}

async function waitHeld(page, want, ms = 2000) {
    const deadline = Date.now() + ms;
    let got;
    while (JSON.stringify((got = await held(page))) !== JSON.stringify([...want].sort())) {
        if (Date.now() > deadline) assert.fail(`keys held: ${got}, want ${[...want].sort()}`);
        await sleep(30);
    }
}

for (const [name, size] of [["phone, landscape", PHONE_LANDSCAPE], ["phone, portrait", PHONE_PORTRAIT],
                            ["tablet, landscape", TABLET_LANDSCAPE]]) {
    test(`${name}: the buttons are on screen, off the picture`, { timeout: 60_000 }, async () => {
        const page = await openGame(size);
        const canvas = await page.rect("#canvas");
        assert.ok(canvas && canvas.width > 0);
        assert.ok(Math.abs(canvas.width / canvas.height - 4 / 3) < 0.02, "the picture keeps its shape");
        for (const id of ["#t-full", "#t-quit", "#t-pad", "#t-fire"]) {
            const r = await page.rect(id);
            assert.ok(r, `${id} is shown`);
            assert.ok(inside(r, size.width, size.height), `${id} is on screen`);
            assert.ok(!overlap(r, canvas), `${id} is off the picture`);
        }
        const pad = await page.rect("#t-pad"), fire = await page.rect("#t-fire");
        assert.ok(pad.width >= 120 && fire.width >= 80, `big enough (${pad.width}, ${fire.width})`);
        assert.ok(centre(pad).x < size.width / 2 && centre(fire).x > size.width / 2, "pad on the left, fire on the right");
        const full = await page.rect("#t-full"), quit = await page.rect("#t-quit");
        assert.ok(full.left < size.width / 4 && full.top < 60, "fullscreen top left");
        assert.ok(quit.right > size.width * 3 / 4 && quit.top < 60, "quit top right");
        assert.ok(quit.width < pad.width / 3, "the quit button is small");
        if (size.width > size.height) {   /* it shrinks only as much as the buttons need: sides of 190 pixels at most */
            const best = Math.min(size.height * 4 / 3, size.width - 2 * 190);
            assert.ok(canvas.width >= best - 1, `the picture is as big as it can be (${canvas.width}, ${best})`);
        }
        await page.close();
    });
}

test("no on-screen buttons with a mouse", { timeout: 60_000 }, async () => {
    const page = await openGame(undefined);
    assert.equal(await page.rect("#t-pad"), null);
    assert.ok(await page.rect("#bar"), "the keyboard help is there instead");
    await page.close();
});

test("the buttons press the game's keys", { timeout: 60_000 }, async () => {
    const page = await openGame(PHONE_LANDSCAPE);
    const pad = await page.rect("#t-pad"), fire = centre(await page.rect("#t-fire"));
    const c = centre(pad), reach = pad.width * 0.4;

    await page.touch("touchStart", [{ id: 1, x: c.x - reach, y: c.y }]);   /* left */
    await waitHeld(page, ["LEFT"]);
    await page.touch("touchMove", [{ id: 1, x: c.x - reach * 0.7, y: c.y - reach * 0.7 }]);   /* slide to up-left */
    await waitHeld(page, ["LEFT", "UP"]);
    await page.touch("touchMove", [{ id: 1, x: c.x, y: c.y + reach }]);   /* down */
    await waitHeld(page, ["DOWN"]);
    await page.touch("touchMove", [{ id: 1, x: c.x + reach, y: c.y + reach * 0.2 }]);   /* right (nearly level) */
    await waitHeld(page, ["RIGHT"]);
    /* and fire with another finger, at the same time */
    await page.touch("touchStart", [{ id: 1, x: c.x + reach, y: c.y + reach * 0.2 }, { id: 2, x: fire.x, y: fire.y }]);
    await waitHeld(page, ["RIGHT", "SPACE"]);
    await page.touch("touchEnd", []);
    await waitHeld(page, []);
    await page.close();
});

test("a quick tap still reaches the game", { timeout: 60_000 }, async () => {
    const page = await openGame(PHONE_LANDSCAPE);
    await page.eval(`window.keys = []; const k = Module._fb_key; Module._fb_key = (key, down) => (window.keys.push([key, down]), k(key, down));`);
    const fire = centre(await page.rect("#t-fire"));
    await page.touch("touchStart", [{ x: fire.x, y: fire.y }]);
    await page.touch("touchEnd", []);
    await sleep(300);
    const t = await page.eval("window.keys");
    assert.deepEqual(t, [[KEY.SPACE, 1], [KEY.SPACE, 0]]);
    await page.close();
});

test("the menu works by touch: creating a room", { timeout: 60_000 }, async () => {
    const page = await openGame(PHONE_LANDSCAPE);
    const item = n => page.tapGame(320, 296 + 24 * n);
    await item(1);   /* DEUX JOUEURS */
    await item(1);   /* EN LIGNE */
    await item(0);   /* the online screen */
    await item(3);   /* CREER UNE SALLE */
    await page.waitFor("Module.fbNet.room && Module.fbNet.room.code", 10_000, "a room");
    await page.close();
});

test("the cross quits from the menu, back to the start screen", { timeout: 90_000 }, async () => {
    const page = await openGame(PHONE_LANDSCAPE, "");
    await page.waitFor("!document.getElementById('play').disabled", 30_000, "the Play button");
    const play = centre(await page.rect("#play"));
    await page.tap(play.x, play.y);
    await page.waitFor("document.body.classList.contains('playing')", 30_000, "the game to start");
    await sleep(1500);
    const quit = centre(await page.rect("#t-quit"));
    await page.tap(quit.x, quit.y);
    await sleep(1000);
    await page.waitFor("document.readyState === 'complete' && !document.body.classList.contains('playing') && !!document.getElementById('play')",
                       20_000, "the start screen again");
    await page.close();
});
