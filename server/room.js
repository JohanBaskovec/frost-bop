/* An online room: the host (who created it, player 1) and a guest (player
 * 2), each on a WebSocket. Until the game starts, the room is a lobby: the
 * host can change its settings, the guest says when they're ready, and the
 * host starts the game once they are. A guest who leaves before the start
 * frees the place for another. Once started, the room relays the game's
 * data from one player to the other, and closes when either leaves.
 *
 * Messages from the room (text, JSON):
 *   {"t":"room","code":"KXQTM","role":"host"|"guest","level":N,"difficulty":D,"n":S}
 *        on connecting: the room's settings (level 0-based, difficulty 0..3)
 *        and their number S (it goes up by one each time they change)
 *   {"t":"settings","level":N,"difficulty":D,"n":S}
 *        the host changed the settings (sent to both)
 *   {"t":"players","players":[{"ready":B}, ...]}
 *        who's in the room, in player order (the host first, always ready),
 *        each time that or someone's readiness changes
 *   {"t":"ping","n":i}   answer {"t":"pong","n":i} (PINGS of them, one at a time)
 *   {"t":"start","seed":S,"delay":F}
 *        the host started the game: play. S: random seed (0 .. 2^32 - 1); F:
 *        input delay in frames (MIN_DELAY..MAX_DELAY), from the two pings
 *   {"t":"left"}         the host left before the start, or the other player
 *                        after it (or lost the connection); the room closes
 *   {"t":"away","away":true|false}
 *        the other player's game went to the background / came back
 *   {"t":"error","error":"introuvable"|"pleine"|"version"}
 *        no such room (any more) / it already has two players / the host's
 *        game is another version; the room closes the socket (code 4004 /
 *        4009 / 4026)
 * Messages to the room (text, JSON), before the start:
 *   {"t":"settings","level":N,"difficulty":D}   the host's new settings; the
 *        guest isn't ready any more (they haven't seen them)
 *   {"t":"ready","ready":B,"n":S}   the guest is ready (or not) to play with
 *        settings number S: ignored if they've changed since
 *   {"t":"start"}        the host starts the game: once the guest is ready
 *        and both have been pinged
 * and at any time pongs, and {"t":"away","away":B}, passed on to the other
 * player. Messages from the wrong player, or out of place, are ignored.
 * Binary messages (up to MAX_BINARY bytes) are the game's: once the game has
 * started, each goes as it is to the other player, in order. The room doesn't
 * read them.
 *
 * The object hibernates between messages (WebSocket Hibernation API): what it
 * knows is in each socket's attachment (the settings in the host's), and its
 * tag says who it is. */
import { DurableObject } from "cloudflare:workers";

import { CLOSE_FULL, CLOSE_LEFT, CLOSE_NOT_FOUND, CLOSE_VERSION, MAX_BINARY, MAX_LEVEL, PINGS, inputDelay } from "./protocol.js";

const wholeIn = (n, min, max) => Number.isInteger(n) && n >= min && n <= max;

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
                n: 0,
            };
            const ws = this.accept("host", settings);
            this.sendPlayers();
            return ws;
        }

        /* /join: refusals go over the socket, as a browser can't see why an upgrade failed */
        if (!host) return this.refuse("introuvable", CLOSE_NOT_FOUND, "no such room");
        if (guest) return this.refuse("pleine", CLOSE_FULL, "room full");
        const settings = host.deserializeAttachment().settings;
        if ((url.searchParams.get("version") ?? "") !== settings.version) return this.refuse("version", CLOSE_VERSION, "another version");
        const ws = this.accept("guest", settings);
        this.sendPlayers();
        return ws;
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
        server.serializeAttachment({ role, settings: role === "host" ? settings : null, pings: 0, rtt: Infinity, sentAt: 0,
                                     started: false, ready: role === "host", startWanted: false });
        server.send(JSON.stringify({ t: "room", role, code: settings.code, level: settings.level, difficulty: settings.difficulty, n: settings.n }));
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

    /* The players still here (`leaving`: one that's going), host first. */
    players(leaving = null) {
        return ["host", "guest"].map(tag => this.ctx.getWebSockets(tag).find(s => s !== leaving)).filter(Boolean);
    }

    sendPlayers(leaving = null) {
        const players = this.players(leaving);
        const msg = JSON.stringify({ t: "players", players: players.map(s => ({ ready: s.deserializeAttachment().ready })) });
        for (const s of players) s.send(msg);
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
        const a = ws.deserializeAttachment();
        switch (msg?.t) {
        case "away":
            this.other(ws)?.send(JSON.stringify({ t: "away", away: msg.away === true }));
            break;
        case "pong":
            if (msg.n !== a.pings || a.pings >= PINGS) return;
            a.rtt = Math.min(a.rtt, Date.now() - a.sentAt);
            a.pings++;
            ws.serializeAttachment(a);
            if (a.pings < PINGS) this.ping(ws);
            else this.maybeStart();
            break;
        case "settings":
            if (a.role !== "host" || a.started || !wholeIn(msg.level, 0, MAX_LEVEL) || !wholeIn(msg.difficulty, 0, 3)) return;
            a.settings = { ...a.settings, level: msg.level, difficulty: msg.difficulty, n: a.settings.n + 1 };
            a.startWanted = false;
            ws.serializeAttachment(a);
            for (const s of this.players()) s.send(JSON.stringify({ t: "settings", level: msg.level, difficulty: msg.difficulty, n: a.settings.n }));
            this.setReady(this.ctx.getWebSockets("guest")[0], false);
            break;
        case "ready": {
            const host = this.ctx.getWebSockets("host")[0];
            if (a.role !== "guest" || a.started || !host || msg.n !== host.deserializeAttachment().settings.n) return;
            this.setReady(ws, msg.ready === true);
            break;
        }
        case "start":
            if (a.role !== "host" || a.started) return;
            a.startWanted = true;
            ws.serializeAttachment(a);
            this.maybeStart();
            break;
        }
    }

    setReady(ws, ready) {
        if (!ws) return;
        const a = ws.deserializeAttachment();
        if (a.ready === ready) return;
        a.ready = ready;
        ws.serializeAttachment(a);
        if (!ready) this.unwant();
        this.sendPlayers();
    }

    /* The host's start waits for the guest's being ready again. */
    unwant() {
        const host = this.ctx.getWebSockets("host")[0];
        if (!host) return;
        const h = host.deserializeAttachment();
        h.startWanted = false;
        host.serializeAttachment(h);
    }

    /* The host asked to start, the guest is ready, and both are pinged: start. */
    maybeStart() {
        const [host] = this.ctx.getWebSockets("host"), [guest] = this.ctx.getWebSockets("guest");
        if (!host || !guest) return;
        const h = host.deserializeAttachment(), g = guest.deserializeAttachment();
        if (!h.startWanted || !g.ready || h.pings < PINGS || g.pings < PINGS || h.started) return;
        const start = JSON.stringify({ t: "start", seed: crypto.getRandomValues(new Uint32Array(1))[0], delay: inputDelay(h.rtt, g.rtt) });
        for (const [ws, a] of [[host, h], [guest, g]]) {
            a.started = true;
            ws.serializeAttachment(a);
            ws.send(start);
        }
    }

    async webSocketClose(ws) {
        this.leave(ws);
    }

    async webSocketError(ws) {
        this.leave(ws);
    }

    /* A player left. Before the start, a guest's place is free again; else
     * the other player is told, and the room closes. */
    leave(ws) {
        let a = null;
        try {
            a = ws.deserializeAttachment();
        } catch {
            /* (gone) */
        }
        try {
            ws.close(CLOSE_LEFT, "left");
        } catch {
            /* already closed */
        }
        if (a?.role === "guest" && !a.started) {
            this.unwant();
            this.sendPlayers(ws);
            return;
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
