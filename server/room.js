/* An online room: the host (who created it, player 1) and guests (players 2
 * to 4), each on a WebSocket. The room has a size, 2 to 4 (the host sets
 * it): the players its game needs. Until the game starts, the room is a
 * lobby: the host can change its settings, each guest says when they're
 * ready, and the host starts the game once the room is full and they all
 * are. A guest who leaves before the start frees the place for another (the
 * players after them move up). Once started, the room relays the game's data
 * from each player to the others.
 *
 * Messages from the room (text, JSON):
 *   {"t":"room","code":"KXQTM","role":"host"|"guest","level":N,"difficulty":D,"size":P,"n":S}
 *        on connecting: the room's settings (level 0-based, difficulty 0..3,
 *        size 2..4) and their number S (it goes up by one each time the level
 *        or difficulty changes)
 *   {"t":"settings","level":N,"difficulty":D,"size":P,"n":S}
 *        the host changed the settings (sent to all)
 *   {"t":"players","players":[{"ready":B}, ...],"you":I}
 *        who's in the room, in player order (the host first, always ready),
 *        and which of them this player is (0-based), each time that or
 *        someone's readiness changes
 *   {"t":"ping","n":i}   answer {"t":"pong","n":i} (PINGS of them, one at a time)
 *   {"t":"start","seed":S,"delay":F,"players":P,"you":I}
 *        the host started the game: play, P players, this one player I
 *        (0-based). S: random seed (0 .. 2^32 - 1); F: input delay in frames
 *        (MIN_DELAY..MAX_DELAY), from the pings
 *   {"t":"left"}         the host left before the start; the room closes
 *   {"t":"left","player":I}
 *        player I left the game (or lost the connection); the room goes on
 *        for the others (whose game may be ending too)
 *   {"t":"away","away":true|false,"player":I}
 *        player I's game went to the background / came back
 *   {"t":"error","error":"introuvable"|"pleine"|"version"}
 *        no such room (any more) / it has all its players, or its game has
 *        started / the host's game is another version; the room closes the
 *        socket (code 4004 / 4009 / 4026)
 * Messages to the room (text, JSON), before the start:
 *   {"t":"settings","level":N,"difficulty":D,"size":P}   the host's new
 *        settings (the size: not fewer than the players there); a new level
 *        or difficulty: the guests aren't ready any more (they haven't seen it)
 *   {"t":"ready","ready":B,"n":S}   a guest is ready (or not) to play with
 *        settings number S: ignored if they've changed since
 *   {"t":"start"}        the host starts the game: once the room is full,
 *        every guest ready, and all of them pinged
 * and at any time pongs, and {"t":"away","away":B}, passed on to the others.
 * Messages from the wrong player, or out of place, are ignored.
 * Binary messages (up to MAX_BINARY bytes) are the game's: once the game has
 * started, each goes to the other players, in order, after a byte: the
 * sender's player number (0-based). The room doesn't read them.
 *
 * The object hibernates between messages (WebSocket Hibernation API): what it
 * knows is in each socket's attachment (the settings in the host's), and its
 * tag says who it is. */
import { DurableObject } from "cloudflare:workers";

import { CLOSE_FULL, CLOSE_LEFT, CLOSE_NOT_FOUND, CLOSE_VERSION, MAX_BINARY, MAX_LEVEL, MAX_PLAYERS, MIN_PLAYERS, PINGS,
         inputDelay } from "./protocol.js";

const wholeIn = (n, min, max) => Number.isInteger(n) && n >= min && n <= max;

export class Room extends DurableObject {
    async fetch(request) {
        const url = new URL(request.url);
        const host = this.ctx.getWebSockets("host")[0];

        if (url.pathname === "/create") {
            if (this.ctx.getWebSockets().length) return new Response("code in use", { status: 409 });
            const settings = {
                code: url.searchParams.get("code"),
                level: Number(url.searchParams.get("level")),
                difficulty: Number(url.searchParams.get("difficulty")),
                size: MIN_PLAYERS,
                version: url.searchParams.get("version") ?? "",
                n: 0,
                joins: 0,   /* guests so far: their order */
            };
            const ws = this.accept("host", settings, 0);
            this.sendPlayers();
            return ws;
        }

        /* /join: refusals go over the socket, as a browser can't see why an upgrade failed */
        if (!host) return this.refuse("introuvable", CLOSE_NOT_FOUND, "no such room");
        const h = host.deserializeAttachment(), settings = h.settings;
        if (h.started || this.players().length >= settings.size) return this.refuse("pleine", CLOSE_FULL, "room full");
        if ((url.searchParams.get("version") ?? "") !== settings.version) return this.refuse("version", CLOSE_VERSION, "another version");
        settings.joins++;
        host.serializeAttachment(h);
        const ws = this.accept("guest", settings, settings.joins);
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

    accept(role, settings, order) {
        const [client, server] = Object.values(new WebSocketPair());
        this.ctx.acceptWebSocket(server, [role]);
        server.serializeAttachment({ role, order, settings: role === "host" ? settings : null, pings: 0, rtt: Infinity, sentAt: 0,
                                     started: false, player: -1, ready: role === "host", startWanted: false });
        server.send(JSON.stringify({ t: "room", role, code: settings.code, level: settings.level, difficulty: settings.difficulty,
                                     size: settings.size, n: settings.n }));
        this.ping(server);
        return new Response(null, { status: 101, webSocket: client });
    }

    ping(ws) {
        const a = ws.deserializeAttachment();
        a.sentAt = Date.now();
        ws.serializeAttachment(a);
        ws.send(JSON.stringify({ t: "ping", n: a.pings }));
    }

    /* The players still here (`leaving`: one that's going), in player order: the host, then the guests as they came. */
    players(leaving = null) {
        return this.ctx.getWebSockets().filter(s => s !== leaving)
            .map(s => [s, s.deserializeAttachment()]).sort((x, y) => x[1].order - y[1].order).map(([s]) => s);
    }

    host() {
        return this.ctx.getWebSockets("host")[0];
    }

    sendPlayers(leaving = null) {
        const players = this.players(leaving);
        const list = players.map(s => ({ ready: s.deserializeAttachment().ready }));
        players.forEach((s, you) => s.send(JSON.stringify({ t: "players", players: list, you })));
    }

    async webSocketMessage(ws, message) {
        const a = ws.deserializeAttachment();
        if (typeof message !== "string") {
            if (!a.started || message.byteLength > MAX_BINARY) return;
            const data = new Uint8Array(message.byteLength + 1);
            data[0] = a.player;
            data.set(new Uint8Array(message), 1);
            for (const s of this.ctx.getWebSockets()) if (s !== ws && s.deserializeAttachment().started) s.send(data);
            return;
        }
        let msg;
        try {
            msg = JSON.parse(message);
        } catch {
            return;
        }
        switch (msg?.t) {
        case "away": {
            const player = a.started ? a.player : this.players().indexOf(ws);
            const away = JSON.stringify({ t: "away", away: msg.away === true, player });
            for (const s of this.ctx.getWebSockets()) if (s !== ws) s.send(away);
            break;
        }
        case "pong":
            if (msg.n !== a.pings || a.pings >= PINGS) return;
            a.rtt = Math.min(a.rtt, Date.now() - a.sentAt);
            a.pings++;
            ws.serializeAttachment(a);
            if (a.pings < PINGS) this.ping(ws);
            else this.maybeStart();
            break;
        case "settings": {
            if (a.role !== "host" || a.started || !wholeIn(msg.level, 0, MAX_LEVEL) || !wholeIn(msg.difficulty, 0, 3) ||
                !wholeIn(msg.size, Math.max(MIN_PLAYERS, this.players().length), MAX_PLAYERS))
                return;
            const s = a.settings, seen = msg.level === s.level && msg.difficulty === s.difficulty;
            a.settings = { ...s, level: msg.level, difficulty: msg.difficulty, size: msg.size, n: s.n + (seen ? 0 : 1) };
            a.startWanted = false;
            ws.serializeAttachment(a);
            const settings = JSON.stringify({ t: "settings", level: msg.level, difficulty: msg.difficulty, size: msg.size, n: a.settings.n });
            for (const p of this.players()) p.send(settings);
            if (!seen) for (const guest of this.ctx.getWebSockets("guest")) this.setReady(guest, false);
            this.sendPlayers();
            break;
        }
        case "ready": {
            const host = this.host();
            if (a.role !== "guest" || a.started || !host || msg.n !== host.deserializeAttachment().settings.n) return;
            if (this.setReady(ws, msg.ready === true)) this.sendPlayers();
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

    /* A guest ready or not; true if that changed. Not ready: the host's start waits for them again. */
    setReady(ws, ready) {
        const a = ws.deserializeAttachment();
        if (a.ready === ready) return false;
        a.ready = ready;
        ws.serializeAttachment(a);
        if (!ready) this.unwant();
        return true;
    }

    unwant() {
        const host = this.host();
        if (!host) return;
        const h = host.deserializeAttachment();
        h.startWanted = false;
        host.serializeAttachment(h);
    }

    /* The host asked to start, the room is full, the guests are ready, and all are pinged: start. */
    maybeStart() {
        const host = this.host();
        if (!host) return;
        const h = host.deserializeAttachment();
        const players = this.players(), all = players.map(s => s.deserializeAttachment());
        if (!h.startWanted || h.started || players.length !== h.settings.size || all.some(p => !p.ready || p.pings < PINGS)) return;
        const seed = crypto.getRandomValues(new Uint32Array(1))[0], delay = inputDelay(...all.map(p => p.rtt));
        players.forEach((ws, you) => {
            const a = ws === host ? h : all[you];
            a.started = true;
            a.player = you;
            ws.serializeAttachment(a);
            ws.send(JSON.stringify({ t: "start", seed, delay, players: players.length, you }));
        });
    }

    async webSocketClose(ws) {
        this.leave(ws);
    }

    async webSocketError(ws) {
        this.leave(ws);
    }

    /* A player left. Before the start, a guest's place is free again, and
     * the host's leaving closes the room; after it, the others are told. */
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
        if (!a) return;
        const others = this.ctx.getWebSockets().filter(s => s !== ws);
        if (a.started) {
            const left = JSON.stringify({ t: "left", player: a.player });
            for (const s of others) {
                try {
                    s.send(left);
                } catch {
                    /* already closed */
                }
            }
        } else if (a.role === "guest") {
            this.unwant();
            this.sendPlayers(ws);
        } else {
            for (const s of others) {
                try {
                    s.send(JSON.stringify({ t: "left" }));
                    s.close(CLOSE_LEFT, "the host left");
                } catch {
                    /* already closed */
                }
            }
        }
    }
}
