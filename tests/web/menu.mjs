/* The game's menu (game/src/menu.c) as the tests use it: where its lines
 * are, in the game's pixels, and the ways to a room and into a game. A
 * `press(x, y)` is a click or a tap; by default, a click. */

/* The middle of line n: 28 pixels apart, from y = 132. */
export const line = n => [320, 146 + 28 * n];
/* The room's lines: the host's password, difficulty, number of players (JOUEURS), link and COMMENCER; the
 * guests' PRET is where COMMENCER is. */
export const ROOM = { PASSWORD: 1, DIFFICULTY: 3, SIZE: 4, LINK: 9, GO: 10, BACK: 11 };

import { sleep } from "./browser.mjs";

const clicks = page => (x, y) => page.click(x, y);

/* From the main screen: MULTIJOUEUR, EN LIGNE. */
export async function toOnline(page, press = clicks(page)) {
    await press(...line(1));
    await press(...line(1));
}

/* CREER UNE SALLE: the room's code. */
export async function createRoom(page, press = clicks(page)) {
    await toOnline(page, press);
    await press(...line(0));
    await page.waitFor("Module.fbNet.room && Module.fbNet.room.code", 10_000, "the room's code");
    return page.eval("Module.fbNet.room.code");
}

/* REJOINDRE UNE SALLE, and the code typed (in lowercase: it's taken as capitals). */
export async function joinByCode(page, code) {
    await toOnline(page);
    await page.click(...line(1));
    await page.type(code.toLowerCase());
    await page.key("Enter");
}

/* The guest in the room, its items on screen: the game shows them a frame
 * after its page has the room (on a slow machine, a while; till then, only
 * RETOUR). */
export async function guestInRoom(guest, players = 2) {
    await guest.waitFor(`Module.fbNet.room?.role === 'guest' && Module.fbNet.players.length === ${players}`, 15_000, "the guest in the room");
    await sleep(500);
}

/* A key held long enough for a frame to see it, however slow. */
export async function holdKey(page, key) {
    await page.key(key, "down");
    await sleep(300);
    await page.key(key, "up");
}

/* Once the guests are in the room: they say they're ready (PRET), the host starts (COMMENCER). */
export async function readyAndStart(host, ...guests) {
    for (const guest of guests) {
        await guestInRoom(guest, guests.length + 1);
        await guest.click(...line(ROOM.GO));
    }
    await host.waitFor(`Module.fbNet.players.length === ${guests.length + 1} && Module.fbNet.players.every(r => r)`, 10_000, "the guests ready");
    await host.click(...line(ROOM.GO));
}
