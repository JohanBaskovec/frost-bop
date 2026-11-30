/* An online room: two players, the host (who created it, player 1) and the
 * guest (player 2), each on a WebSocket. The room pairs them, measures their
 * ping, starts the game, and relays the game's data from one to the other.
 * It's for one game: when either player leaves, the room closes.
 *
 * Messages from the room (text, JSON):
 *   {"t":"room","code":"KXQTM","role":"host"|"guest","level":N,"difficulty":D}
 *        on connecting: the room's settings (level 0-based, difficulty 0..3)
 *   {"t":"ping","n":i}   answer {"t":"pong","n":i} (PINGS of them, one at a time)
 *   {"t":"start","seed":S,"delay":F}
 *        both are here and pinged: play. S: random seed (0 .. 2^32 - 1); F:
 *        input delay in frames (MIN_DELAY..MAX_DELAY), from the two pings
 *   {"t":"left"}         the other player left (or lost the connection); the room closes
 *   {"t":"away","away":true|false}
 *        the other player's game went to the background / came back
 *   {"t":"error","error":"introuvable"|"pleine"|"version"}
 *        no such room (any more) / it already has two players / the host's
 *        game is another version; the room closes the socket (code 4004 /
 *        4009 / 4026)
 * Messages to the room (text, JSON): pongs, and {"t":"away","away":B}, passed
 * on to the other player.
 * Binary messages (up to MAX_BINARY bytes) are the game's: once the game has
 * started, each goes as it is to the other player, in order. The room doesn't
 * read them.
 *
 * The object hibernates between messages (WebSocket Hibernation API): what it
 * knows is in each socket's attachment, and its tag says who it is. */
import { DurableObject } from "cloudflare:workers";

import { CLOSE_FULL, CLOSE_LEFT, CLOSE_NOT_FOUND, CLOSE_VERSION, MAX_BINARY, PINGS, inputDelay } from "./protocol.js";

export class Room extends DurableObject {
    async fetch(request) {
        const url = new URL(request.url);
        const host = this.ctx.getWebSockets("host")[0];
        const guest = this.ctx.getWebSockets("guest")[0];

        if (url.pathname === "/create") {
            if (host || guest) return new Response("code in use", { status: 409 });
            const settings = {
                code: url.searchParams.get("code"),
                level: Number(url.searchParams.get("level")),
                difficulty: Number(url.searchParams.get("difficulty")),
                version: url.searchParams.get("version") ?? "",
            };
            return this.accept("host", settings);
        }

        /* /join: refusals go over the socket, as a browser can't see why an upgrade failed */
        if (!host) return this.refuse("introuvable", CLOSE_NOT_FOUND, "no such room");
        if (guest) return this.refuse("pleine", CLOSE_FULL, "room full");
        const settings = host.deserializeAttachment().settings;
        if ((url.searchParams.get("version") ?? "") !== settings.version) return this.refuse("version", CLOSE_VERSION, "another version");
        return this.accept("guest", settings);
    }

    refuse(error, code, reason) {
        const [client, server] = Object.values(new WebSocketPair());
        server.accept();
        server.send(JSON.stringify({ t: "error", error }));
        server.close(code, reason);
        return new Response(null, { status: 101, webSocket: client });
    }

    accept(role, settings) {
        const [client, server] = Object.values(new WebSocketPair());
        this.ctx.acceptWebSocket(server, [role]);
        server.serializeAttachment({ role, settings, pings: 0, rtt: Infinity, sentAt: 0, started: false });
        server.send(JSON.stringify({ t: "room", role, code: settings.code, level: settings.level, difficulty: settings.difficulty }));
        this.ping(server);
        return new Response(null, { status: 101, webSocket: client });
    }

    ping(ws) {
        const a = ws.deserializeAttachment();
        a.sentAt = Date.now();
        ws.serializeAttachment(a);
        ws.send(JSON.stringify({ t: "ping", n: a.pings }));
    }

    other(ws) {
        return this.ctx.getWebSockets().find(s => s !== ws);
    }

    async webSocketMessage(ws, message) {
        if (typeof message !== "string") {
            const other = this.other(ws);
            if (other && message.byteLength <= MAX_BINARY && ws.deserializeAttachment().started) other.send(message);
            return;
        }
        let msg;
        try {
            msg = JSON.parse(message);
        } catch {
            return;
        }
        if (msg?.t === "away") {
            this.other(ws)?.send(JSON.stringify({ t: "away", away: msg.away === true }));
            return;
        }
        const a = ws.deserializeAttachment();
        if (msg?.t !== "pong" || msg.n !== a.pings || a.pings >= PINGS) return;
        a.rtt = Math.min(a.rtt, Date.now() - a.sentAt);
        a.pings++;
        ws.serializeAttachment(a);
        if (a.pings < PINGS) this.ping(ws);
        else this.maybeStart();
    }

    /* Both here and pinged: start. */
    maybeStart() {
        const [host] = this.ctx.getWebSockets("host"), [guest] = this.ctx.getWebSockets("guest");
        if (!host || !guest) return;
        const h = host.deserializeAttachment(), g = guest.deserializeAttachment();
        if (h.pings < PINGS || g.pings < PINGS || h.started) return;
        const start = JSON.stringify({ t: "start", seed: crypto.getRandomValues(new Uint32Array(1))[0], delay: inputDelay(h.rtt, g.rtt) });
        for (const [ws, a] of [[host, h], [guest, g]]) {
            a.started = true;
            ws.serializeAttachment(a);
            ws.send(start);
        }
    }

    /* A player left: tell the other one, and close the room. */
    async webSocketClose(ws) {
        this.leave(ws);
    }

    async webSocketError(ws) {
        this.leave(ws);
    }

    leave(ws) {
        try {
            ws.close(CLOSE_LEFT, "left");
        } catch {
            /* already closed */
        }
        for (const other of this.ctx.getWebSockets()) {
            if (other === ws) continue;
            try {
                other.send(JSON.stringify({ t: "left" }));
                other.close(CLOSE_LEFT, "the other player left");
            } catch {
                /* already closed */
            }
        }
    }
}
