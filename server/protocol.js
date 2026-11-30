/* The room protocol's constants (room.js describes the messages), shared by
 * the server and its tests. */
export const CODE_LETTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ";   /* no I or O (1 and 0 lookalikes) */
export const CODE_LENGTH = 5;
export const MAX_LEVEL = 99;
export const PINGS = 5;
export const MIN_DELAY = 2, MAX_DELAY = 12;
export const MAX_BINARY = 1024;
const FRAME_MS = 1000 / 60;

export const CLOSE_LEFT = 4000, CLOSE_NOT_FOUND = 4004, CLOSE_FULL = 4009, CLOSE_VERSION = 4026;

/* A game version (v= in the room URLs): what the page was built from. */
export const VERSION_RE = /^[0-9A-Za-z._-]{1,40}$/;

/* Frames of input delay for these two round-trip times: a player's input
 * goes to the room and on to the other one (half of each), plus a frame of
 * slack. */
export function inputDelay(rttA, rttB) {
    const frames = Math.ceil((rttA + rttB) / 2 / FRAME_MS) + 1;
    return Math.min(MAX_DELAY, Math.max(MIN_DELAY, frames));
}
