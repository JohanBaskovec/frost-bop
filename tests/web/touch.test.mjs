/* The web version's on-screen buttons (web/shell.html) on emulated phones:
 * where they are (never over the picture), and that touching them presses
 * the game's keys (fb_key_held: what the game sees). Also the menu by
 * touch, the cross (two taps) quitting back to the start screen, the
 * buttons' settings, the rotation hint, typing with the phone's keyboard
 * and sharing a room's link.
 *   node --test tests/web/touch.test.mjs   (see online.test.mjs for what it needs) */
import { test, before, after } from "node:test";
import assert from "node:assert/strict";

import { sleep } from "./browser.mjs";
import { ROOM, createRoom, line, toOnline } from "./menu.mjs";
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

/* (FB_SPLASH=0: straight to the menu, without the splash screen) */
async function openGame(mobile, query = "?autostart&env=FB_SPLASH=0") {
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
    await createRoom(page, (x, y) => page.tapGame(x, y));
    await page.close();
});

test("the menu works by the on-screen buttons: the pad moves, fire picks", { timeout: 60_000 }, async () => {
    const page = await openGame(PHONE_LANDSCAPE);
    const pad = await page.rect("#t-pad"), c = centre(pad), reach = pad.width * 0.4;
    const fire = centre(await page.rect("#t-fire"));
    const press = async (x, y) => {
        await page.touch("touchStart", [{ x, y }]);
        await sleep(150);   /* (a frame or more) */
        await page.touch("touchEnd", []);
        await sleep(150);
    };
    await press(c.x, c.y + reach);   /* down: MULTIJOUEUR */
    await press(fire.x, fire.y);
    await press(c.x, c.y + reach);   /* down: EN LIGNE */
    await press(fire.x, fire.y);
    await press(fire.x, fire.y);     /* CREER UNE SALLE (the first item) */
    await page.waitFor("Module.fbNet.room && Module.fbNet.room.code", 10_000, "a room");
    await page.close();
});

test("the cross quits from the menu, back to the start screen", { timeout: 90_000 }, async () => {
    const page = await openGame(PHONE_LANDSCAPE, "?env=FB_SPLASH=0");
    await page.waitFor("!document.getElementById('play').disabled", 30_000, "the Play button");
    const play = centre(await page.rect("#play"));
    await page.tap(play.x, play.y);
    await page.waitFor("document.body.classList.contains('playing')", 30_000, "the game to start");
    await sleep(1500);
    const quit = centre(await page.rect("#t-quit"));
    await page.tap(quit.x, quit.y);
    await sleep(500);
    assert.ok(await page.eval("document.body.classList.contains('playing')"), "one tap only asks");
    await page.tap(quit.x, quit.y);
    await sleep(1000);
    await page.waitFor("document.readyState === 'complete' && !document.body.classList.contains('playing') && !!document.getElementById('play')",
                       20_000, "the start screen again");
    await page.close();
});

/* Keys the page gives the game from now on: [key, down]. */
const recordKeys = page => page.eval(`window.keys = []; const k = Module._fb_key;
                                      Module._fb_key = (key, down) => (window.keys.push([key, down]), k(key, down));`);

for (const [name, size] of [["landscape", PHONE_LANDSCAPE], ["portrait", PHONE_PORTRAIT]]) {
    test(`${name}: one tap on the cross shows a hint, off the picture`, { timeout: 60_000 }, async () => {
        const page = await openGame(size);
        const quit = centre(await page.rect("#t-quit"));
        await page.tap(quit.x, quit.y);
        const hint = await page.rect("#t-quit-hint");
        assert.ok(hint, "it says to tap again");
        assert.ok(inside(hint, size.width, size.height), "on screen");
        for (const id of ["#canvas", "#t-quit", "#t-gear"]) assert.ok(!overlap(hint, await page.rect(id)), `not over ${id}`);
        await page.close();
    });
}

test("one tap on the cross only asks; it forgets after a while", { timeout: 60_000 }, async () => {
    const page = await openGame(PHONE_LANDSCAPE);
    await recordKeys(page);
    const quit = centre(await page.rect("#t-quit"));
    await page.tap(quit.x, quit.y);
    assert.ok(await page.eval("document.getElementById('t-quit').classList.contains('armed')"));
    assert.ok(await page.rect("#t-quit-hint"), "it says to tap again");
    await sleep(2800);
    assert.equal(await page.eval("document.getElementById('t-quit').classList.contains('armed')"), false);
    assert.equal(await page.rect("#t-quit-hint"), null);
    await page.tap(quit.x, quit.y);   /* a new first tap */
    await sleep(300);
    assert.deepEqual(await page.eval("window.keys"), []);
    await page.close();
});

test("the buttons' settings: left-handed, size and opacity, kept for next time", { timeout: 90_000 }, async () => {
    const page = await openGame(PHONE_LANDSCAPE);
    await page.eval("localStorage.removeItem('frostbop.touch')");
    const gear = await page.rect("#t-gear");
    assert.ok(gear && gear.top < 60 && centre(gear).x < PHONE_LANDSCAPE.width / 3, "the gear is top left");
    const before = await page.rect("#t-pad");
    await page.tap(centre(gear).x, centre(gear).y);
    assert.ok(await page.rect("#t-settings"), "the settings are open");
    const lefty = centre(await page.rect("#s-lefty"));
    await page.tap(lefty.x, lefty.y);
    await page.eval(`for (const [id, v] of [["s-scale", 120], ["s-alpha", 50]]) {
                       const e = document.getElementById(id); e.value = v; e.dispatchEvent(new Event("input")); }`);
    const ok = centre(await page.rect("#s-close"));
    await page.tap(ok.x, ok.y);
    assert.equal(await page.rect("#t-settings"), null, "closed");

    const check = async () => {
        const pad = await page.rect("#t-pad"), fire = await page.rect("#t-fire"), canvas = await page.rect("#canvas");
        assert.ok(centre(pad).x > PHONE_LANDSCAPE.width / 2 && centre(fire).x < PHONE_LANDSCAPE.width / 2, "pad on the right, fire on the left");
        assert.ok(pad.width > before.width * 1.1, `bigger (${pad.width}, ${before.width})`);
        for (const r of [pad, fire]) {
            assert.ok(!overlap(r, canvas), "still off the picture");
            assert.ok(inside(r, PHONE_LANDSCAPE.width, PHONE_LANDSCAPE.height), "still on screen");
        }
        assert.equal(await page.eval("getComputedStyle(document.getElementById('t-pad')).opacity"), "0.5");
    };
    await check();
    const loads = page.loads;
    await page.reload();
    await page.waitFor("!document.getElementById('play').disabled", 30_000, "the Play button");
    await page.eval("document.getElementById('play').click()");
    await page.waitFor("document.body.classList.contains('playing')", 30_000, "the game to start");
    assert.equal(page.loads, loads + 1, "reloaded once (the game quitting as the page goes doesn't reload it again)");
    await check();
    await page.eval("localStorage.removeItem('frostbop.touch')");
    await page.close();
});

test("held upright, a hint says to turn the phone; a tap puts it away", { timeout: 60_000 }, async () => {
    const page = await openGame(PHONE_PORTRAIT);
    const hint = await page.rect("#t-rotate");
    assert.ok(hint, "the hint is shown");
    for (const id of ["#t-full", "#t-gear", "#t-quit", "#canvas"]) assert.ok(!overlap(hint, await page.rect(id)), `not over ${id}`);
    await page.tap(centre(hint).x, centre(hint).y);
    assert.equal(await page.rect("#t-rotate"), null);
    await page.close();
    const wide = await openGame(PHONE_LANDSCAPE);
    assert.equal(await wide.rect("#t-rotate"), null, "not when sideways");
    await wide.close();
});

const taps = page => (x, y) => page.tapGame(x, y);

test("the room's code typed with the phone's keyboard; the link goes to the share sheet", { timeout: 90_000 }, async () => {
    const host = await openGame(PHONE_LANDSCAPE);
    await toOnline(host, taps(host));
    assert.equal(await host.rect("#t-text"), null, "no text field on a screen without typing");
    await host.tapGame(...line(0));   /* CREER UNE SALLE */
    await host.waitFor("Module.fbNet.room && Module.fbNet.room.code", 10_000, "a room");
    const code = await host.eval("Module.fbNet.room.code");
    await host.eval(`window.shared = []; navigator.share = data => (window.shared.push(data), Promise.resolve());`);
    await host.tapGame(...line(ROOM.LINK));   /* PARTAGER LE LIEN */
    await host.waitFor("window.shared.length", 5000, "the share sheet");
    const shared = await host.eval("window.shared[0]");
    assert.equal(shared.url, `${base}/?salle=${code}`);
    assert.match(shared.text, new RegExp(code));

    const guest = await openGame(PHONE_LANDSCAPE);
    await toOnline(guest, taps(guest));
    await guest.tapGame(...line(1));   /* REJOINDRE UNE SALLE */
    await guest.waitFor("document.getElementById('t-text').getClientRects().length > 0", 5000, "the text field");
    const field = await guest.rect("#t-text");
    for (const id of ["#t-full", "#t-gear", "#t-quit"]) assert.ok(!overlap(field, await guest.rect(id)), `not over ${id}`);
    await guest.eval("document.getElementById('t-text').focus()");
    await guest.insertText(code.slice(0, 3).toLowerCase() + "x");   /* a wrong letter... */
    await guest.eval(`const t = document.getElementById("t-text"); t.value = t.value.slice(0, -1); t.dispatchEvent(new Event("input"));`);   /* ...rubbed out */
    await guest.insertText(code.slice(3).toLowerCase());
    await sleep(500);
    await guest.key("Enter");
    await guest.waitFor("Module.fbNet.room && Module.fbNet.room.role === 'guest'", 10_000, "joining the room");
    assert.equal(await guest.eval("Module.fbNet.room.code"), code);
    await guest.waitFor("!document.getElementById('t-text').getClientRects().length", 5000, "the text field to go");
    await guest.close();
    await host.close();
});
test("the fire button shows the shot: the harpoon, or the laser while the player has it", { timeout: 60_000 }, async () => {
    const page = await openGame(PHONE_LANDSCAPE);
    const fire = await page.rect("#t-fire"), harpoon = await page.rect("#t-fire .f-harpoon");
    assert.ok(harpoon, "the harpoon");
    assert.equal(await page.rect("#t-fire .f-laser"), null);
    assert.ok(harpoon.width > fire.width * 0.6 && harpoon.left > fire.left && harpoon.right < fire.right, "big, inside the button");
    await page.eval("Module.fbFireButton(1)");   /* (what the game says when the laser bonus is picked up: game.h's FIRE_LASER) */
    assert.ok(await page.rect("#t-fire .f-laser"), "the laser");
    assert.equal(await page.rect("#t-fire .f-harpoon"), null);
    assert.equal(await page.eval("document.getElementById('t-fire').getAttribute('aria-label')"), "Tir (laser)");
    await page.eval("Module.fbFireButton(0)");
    assert.ok(await page.rect("#t-fire .f-harpoon"), "the harpoon again");
    await page.close();
});
