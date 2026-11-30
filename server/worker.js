/* Frost Bop's server on Cloudflare: online rooms under /api/; everything
 * else is the game's static files (wrangler.jsonc: assets, run_worker_first).
 *
 *   GET /api/salle?niveau=N&difficulte=D&v=V   create a room (WebSocket): start at
 *                                              level N (0-based), difficulty D (0..3)
 *   GET /api/salle/CODE?v=V                    join room CODE (WebSocket)
 * V (optional) is the game's version: only the same versions can play together.
 *
 * Each room is a Durable Object (room.js, which describes the messages). */
import { CODE_LENGTH, CODE_LETTERS, MAX_LEVEL, VERSION_RE } from "./protocol.js";
import { Room } from "./room.js";

export { Room };

const CODE_RE = new RegExp(`^[${CODE_LETTERS}]{${CODE_LENGTH}}$`);
const CREATE_TRIES = 8;   /* codes tried before giving up (they're almost never taken) */

function newCode() {
    const bytes = crypto.getRandomValues(new Uint8Array(CODE_LENGTH));
    return Array.from(bytes, b => CODE_LETTERS[b % CODE_LETTERS.length]).join("");
}

/* A whole number from `text` in min..max, else null. */
function wholeNumber(text, min, max) {
    if (text === null || !/^\d{1,3}$/.test(text)) return null;
    const n = Number(text);
    return n >= min && n <= max ? n : null;
}

function plain(status, text) {
    return new Response(text + "\n", { status, headers: { "content-type": "text/plain; charset=utf-8" } });
}

/* The room's Durable Object, asked over an internal URL (the outside can't
 * reach it any other way, so it trusts what it's told). */
function roomFetch(env, code, path, request) {
    const stub = env.ROOMS.get(env.ROOMS.idFromName(code));
    return stub.fetch(new Request(`https://room${path}`, { headers: { Upgrade: "websocket" }, signal: request.signal }));
}

async function api(request, env, url) {
    if (request.method !== "GET") return plain(405, "GET only");
    const parts = url.pathname.split("/").filter(Boolean);   /* ["api", "salle", CODE?] */
    if (parts[1] !== "salle" || parts.length > 3) return plain(404, "not found");
    if (request.headers.get("Upgrade")?.toLowerCase() !== "websocket") return plain(426, "expected a WebSocket");
    const version = url.searchParams.get("v") ?? "";
    if (version && !VERSION_RE.test(version)) return plain(400, "bad version");

    if (parts.length === 2) {   /* create */
        const level = wholeNumber(url.searchParams.get("niveau"), 0, MAX_LEVEL);
        const difficulty = wholeNumber(url.searchParams.get("difficulte"), 0, 3);
        if (level === null || difficulty === null)
            return plain(400, `niveau must be 0..${MAX_LEVEL} and difficulte 0..3`);
        for (let i = 0; i < CREATE_TRIES; i++) {
            const code = newCode();
            const response = await roomFetch(env, code, `/create?code=${code}&level=${level}&difficulty=${difficulty}&version=${version}`, request);
            if (response.status !== 409) return response;   /* 409: that code is in use */
        }
        return plain(503, "no free room code, try again");
    }

    const code = parts[2].toUpperCase();
    if (!CODE_RE.test(code)) return plain(404, "no such room");
    return roomFetch(env, code, `/join?version=${version}`, request);
}

export default {
    async fetch(request, env) {
        const url = new URL(request.url);
        if (url.pathname === "/api" || url.pathname.startsWith("/api/")) return api(request, env, url);
        return env.ASSETS.fetch(request);   /* (assets are normally served before the Worker runs) */
    },
};
