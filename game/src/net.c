/* Online play: copies of the game, one in each player's browser (2 to 4),
 * kept in lockstep. The game is deterministic (everything follows from the
 * input, see fb/frame.h), so if all copies start the same and see the same
 * input every frame, they play the same game; only the input crosses the
 * network.
 *
 * The room (server/room.js) is a lobby until the game starts: the host
 * (player 1) changes its settings (its size among them: the players its game
 * needs), each guest says when they're ready, and the host starts it once the
 * room is full (text messages, net_set_settings, net_set_ready, net_start).
 * The room then starts them all with a seed and an input delay D, and tells
 * each its player number. Online frames count from the start of the game.
 * Before frame f, each side reads its own player's keys (player 1's keys
 * and the first gamepad) and sends them as the input for frame f + D. Frame f
 * runs once every player's input for it is known; until then the game waits
 * (stalls), showing what it showed. The first D frames have no input.
 *
 * Messages between them (binary, relayed in order by the room to all the
 * others, after a byte it adds: the sender's player number):
 *   INPUT  u8 1, u32 first, n x u8 bits   the sender's input for frames first .. first + n - 1
 *   HASH   u8 2, u32 frame, u32 hash      game_state_hash() after that frame (every NET_HASH_PERIOD)
 *   BYE    u8 3, u32 frame                the sender's game ended normally after that frame
 * (u32 little-endian). Input goes NET_BATCH frames at a time, which is why
 * the delay used is one frame more than the room's. A player who leaves
 * after their BYE leaves the others to play on to the same end; one who
 * leaves before it ends the game for all.
 *
 * The platform (game/platform/net_link.c) opens the WebSocket, answers the
 * room's pings, and calls net_on_*() between frames. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"

enum { MSG_INPUT = 1, MSG_HASH = 2, MSG_BYE = 3 };
enum {
    NET_RING = 256,              /* frames of input kept per player (far more than the two sides can drift apart) */
    NET_MAX_DELAY = 64,
    NET_STALL_LIMIT = 30 * 60,   /* waiting this long (30 s) for the other player: the connection is lost */
    NET_AWAY_LIMIT = 3 * 60 * 60,   /* ...or this long (3 min) when they switched to another app */
    NET_CHECKS = 8,              /* hash checks kept (the other side is at most a period ahead) */
    NET_NOTICE_FRAMES = 30,      /* waiting this long (0.5 s): say so */
};

typedef struct {
    uint32_t frame;
    uint32_t hash[NET_PLAYERS];   /* each player's */
    uint8_t have;                 /* bit i: player i's */
} Check;

static struct {
    int state;                  /* NET_* */
    int end;                    /* NET_END_*, once NET_ENDED */
    int role;                   /* this player's number: 0 the host (player 1), 1 .. 3 a guest */
    char code[8];
    int level, difficulty;      /* the room's: start level (0-based), difficulty */
    int size;                   /* ...and the players its game needs */
    int settings_n;             /* the level and difficulty's number (the room counts their changes) */
    int players;                /* in the room (player 1 first); in the game, how many play */
    uint8_t ready;              /* bit i: player i + 1 is ready */
    uint32_t seed;
    int delay;                  /* frames between reading input and using it */
    uint32_t frame;             /* the online frame running or about to run */
    uint32_t known[NET_PLAYERS];   /* per player: input is known for frames 0 .. known - 1 */
    uint8_t input[NET_PLAYERS][NET_RING];
    uint8_t outbox[NET_BATCH];  /* our input not sent yet, from frame known[role] - out_n */
    int out_n;
    uint32_t levels;            /* level seeds handed out */
    uint32_t stalled;           /* frames waited in a row */
    bool in_game;               /* between net_game_begin and net_game_end */
    uint8_t away;               /* bit i: player i's game is hidden (another app or tab) */
    uint8_t done;               /* bit i: player i sent BYE */
    Check checks[NET_CHECKS];
    Session saved;              /* the menu's choices, while the online game uses its own */
} net;

/* ----------------------------------------------------------------- state */
int net_state(void) { return net.state; }
int net_end_reason(void) { return net.state == NET_ENDED ? net.end : NET_END_NONE; }
const char *net_code(void) { return net.code; }
int net_role(void) { return net.role; }
int net_level(void) { return net.level; }
int net_difficulty(void) { return net.difficulty; }
int net_size(void) { return net.size; }
int net_delay(void) { return net.delay; }
int net_players(void) { return net.state == NET_WAITING ? net.players : 0; }
bool net_ready(int player) { return player >= 0 && net_players() > player && (net.ready >> player & 1); }
bool net_can_start(void) {
    if (net.state != NET_WAITING || net.role != 0 || net.players != net.size) return false;
    for (int i = 1; i < net.players; i++)
        if (!net_ready(i)) return false;
    return true;
}
bool net_playing(void) { return net.state == NET_PLAYING; }
bool net_waiting(void) { return net.state == NET_PLAYING && net.stalled > 0; }

/* FB_NET_TRACE=1: log each hash check that matched (the web tests compare them). */
static bool tracing(void) {
    static int trace = -1;
    if (trace < 0) trace = getenv("FB_NET_TRACE") != NULL;
    return trace;
}

/* Frames to wait for the other player before giving up: NET_STALL_LIMIT, or NET_AWAY_LIMIT while they're
 * away. FB_NET_STALL=s and FB_NET_AWAY=s (seconds) change them, for tests that can't wait minutes. */
static int stall_limit(bool away) {
    static int limits[2] = {-1, -1};
    int *limit = &limits[away];
    if (*limit < 0) {
        const char *s = getenv(away ? "FB_NET_AWAY" : "FB_NET_STALL");
        int seconds = s ? atoi(s) : 0;
        *limit = seconds > 0 ? seconds * 60 : away ? NET_AWAY_LIMIT : NET_STALL_LIMIT;
    }
    return *limit;
}

static const char *const end_names[] = {
    "none", "no online play here", "no such room", "room full", "a player left",
    "connection lost", "the games differ", "bad message", "another version",
};

/* The online session is over (`why`: NET_END_*): the game in progress, if
 * any, ends (g_session.quit), and the menu can say why. */
static void net_end(int why) {
    if (net.state == NET_OFF || net.state == NET_ENDED) return;
    fprintf(stderr, "fb: online play ended: %s\n", why >= 0 && why <= NET_END_VERSION ? end_names[why] : "?");
    if (net.stalled >= NET_NOTICE_FRAMES) net_platform_waiting(false);
    if (net.state == NET_PLAYING) g_session.quit = 1;
    net.state = NET_ENDED;
    net.end = why;
    net_platform_close();
}

static void reset(int state) {
    memset(&net, 0, sizeof net);
    net.state = state;
}

void net_create(int level, int difficulty) {
    if (net.state != NET_OFF && net.state != NET_ENDED) return;
    reset(NET_CONNECTING);
    if (!net_platform_available()) {
        net_end(NET_END_UNAVAILABLE);
        return;
    }
    char path[64];
    snprintf(path, sizeof path, "/api/salle?niveau=%d&difficulte=%d", level, difficulty);
    net_platform_connect(path);
}

void net_join(const char *code) {
    if (net.state != NET_OFF && net.state != NET_ENDED) return;
    reset(NET_CONNECTING);
    if (!net_platform_available()) {
        net_end(NET_END_UNAVAILABLE);
        return;
    }
    char path[64];
    snprintf(path, sizeof path, "/api/salle/%.7s", code);
    net_platform_connect(path);
}

void net_leave(void) {
    if (net.stalled >= NET_NOTICE_FRAMES) net_platform_waiting(false);
    if (net.state != NET_OFF && net.state != NET_ENDED) net_platform_close();
    reset(NET_OFF);
}

/* ------------------------------------------------------------- the lobby */
void net_set_settings(int level, int difficulty, int size) {
    if (net.state != NET_WAITING || net.role != 0 || size < net.players || size < 2 || size > NET_PLAYERS) return;
    if (level != net.level || difficulty != net.difficulty) net.ready &= 1;   /* a new game: the others haven't seen it (the room says so too) */
    net.level = level;
    net.difficulty = difficulty;
    net.size = size;
    char msg[96];
    snprintf(msg, sizeof msg, "{\"t\":\"settings\",\"level\":%d,\"difficulty\":%d,\"size\":%d}", level, difficulty, size);
    net_platform_send_text(msg);
}

void net_set_ready(bool ready) {
    if (net.state != NET_WAITING || net.role == 0) return;   /* (the host always is) */
    net.ready = (uint8_t)(ready ? net.ready | 1 << net.role : net.ready & ~(1 << net.role));
    char msg[80];
    snprintf(msg, sizeof msg, "{\"t\":\"ready\",\"ready\":%s,\"n\":%d}", ready ? "true" : "false", net.settings_n);
    net_platform_send_text(msg);
}

void net_start(void) {
    if (net_can_start()) net_platform_send_text("{\"t\":\"start\"}");
}

/* --------------------------------------------------------------- sending */
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void flush_input(void) {
    if (!net.out_n) return;
    uint8_t msg[5 + NET_BATCH];
    msg[0] = MSG_INPUT;
    put32(msg + 1, net.known[net.role] - (uint32_t)net.out_n);
    memcpy(msg + 5, net.outbox, (size_t)net.out_n);
    net_platform_send(msg, 5 + net.out_n);
    net.out_n = 0;
}

/* ------------------------------------------------------------ hash checks */
/* Player `who`'s hash after `frame`; once every player's is in, they must be the same. */
static void check_put(uint32_t frame, int who, uint32_t hash) {
    Check *c = &net.checks[frame / NET_HASH_PERIOD % NET_CHECKS];
    if (c->frame != frame || !c->have) *c = (Check){.frame = frame};
    c->hash[who] = hash;
    c->have |= (uint8_t)(1 << who);
    if (c->have != (1 << net.players) - 1) return;
    for (int p = 0; p < net.players; p++) {
        if (c->hash[p] == c->hash[net.role]) continue;
        fprintf(stderr, "fb: online games differ after frame %lu (%08lx here, %08lx for player %d)\n", (unsigned long)frame,
                (unsigned long)c->hash[net.role], (unsigned long)c->hash[p], p + 1);
        net_end(NET_END_DESYNC);
        return;
    }
    if (tracing()) fprintf(stderr, "fb: online check %lu %08lx ok\n", (unsigned long)frame, (unsigned long)hash);
}

/* ------------------------------------------------- from the platform layer */
static int clamp_size(int size) { return size < 2 ? 2 : size > NET_PLAYERS ? NET_PLAYERS : size; }

void net_on_room(int role, const char *code, int level, int difficulty, int size, int settings_n) {
    if (net.state != NET_CONNECTING) return;
    net.role = role ? 1 : 0;   /* (a guest's number comes with the players) */
    snprintf(net.code, sizeof net.code, "%s", code);
    net.level = level;
    net.difficulty = difficulty;
    net.size = clamp_size(size);
    net.settings_n = settings_n;
    net.players = net.role + 1;
    net.ready = 1;
    net.state = NET_WAITING;
}

void net_on_settings(int level, int difficulty, int size, int settings_n) {
    if (net.state != NET_WAITING) return;
    net.level = level;
    net.difficulty = difficulty;
    net.size = clamp_size(size);
    net.settings_n = settings_n;
}

void net_on_players(int players, unsigned ready, int you) {
    if (net.state != NET_WAITING) return;
    net.players = players < 1 ? 1 : players > NET_PLAYERS ? NET_PLAYERS : players;
    net.ready = (uint8_t)(ready & ((1u << net.players) - 1));
    if (you >= 0 && you < net.players && (you == 0) == (net.role == 0)) net.role = you;
}

void net_on_start(uint32_t seed, int delay, int players, int you) {
    if (net.state != NET_WAITING) return;
    if (players < 2 || players > NET_PLAYERS || you < 0 || you >= players || (you == 0) != (net.role == 0)) {
        net_end(NET_END_PROTOCOL);
        return;
    }
    if (delay < 1) delay = 1;
    if (delay > NET_MAX_DELAY) delay = NET_MAX_DELAY;
    net.seed = seed;
    net.delay = delay + NET_BATCH - 1;
    net.players = players;
    net.role = you;
    for (int p = 0; p < players; p++) net.known[p] = (uint32_t)net.delay;   /* the first frames: no input (zeros) */
    net.state = NET_READY;
}

/* A message from player data[0] (the room puts the sender first). */
void net_on_data(const uint8_t *msg, int len) {
    if (net.state != NET_READY && net.state != NET_PLAYING) return;
    int them = len > 0 ? msg[0] : -1;
    const uint8_t *data = msg + 1;
    int n = len - 1;
    if (them < 0 || them >= net.players || them == net.role) {
        net_end(NET_END_PROTOCOL);
    } else if (n >= 6 && data[0] == MSG_INPUT) {
        uint32_t first = get32(data + 1), count = (uint32_t)n - 5;
        if (first != net.known[them]) {
            fprintf(stderr, "fb: online input for frames %lu.. out of order (expected %lu)\n", (unsigned long)first,
                    (unsigned long)net.known[them]);
            net_end(NET_END_PROTOCOL);
            return;
        }
        if (first + count - net.frame > NET_RING) {
            fprintf(stderr, "fb: online input for frame %lu, too far ahead of frame %lu\n",
                    (unsigned long)(first + count - 1), (unsigned long)net.frame);
            net_end(NET_END_PROTOCOL);
            return;
        }
        for (uint32_t i = 0; i < count; i++) net.input[them][(first + i) % NET_RING] = data[5 + i] & INPUT_ALL;
        net.known[them] += count;
    } else if (n == 9 && data[0] == MSG_HASH) {
        check_put(get32(data + 1), them, get32(data + 5));
    } else if (n == 5 && data[0] == MSG_BYE) {
        net.done |= (uint8_t)(1 << them);
    } else {
        net_end(NET_END_PROTOCOL);
    }
}

/* All the other players sent BYE. */
static bool others_done(void) { return (net.done | 1 << net.role) == (1 << net.players) - 1; }

/* The connection closed (NET_END_*). After the others' BYE that's
 * expected: their games are over, and ours ends on the same frame with the
 * input they sent. */
void net_on_closed(int why) {
    if (net.state == NET_PLAYING && others_done() && (why == NET_END_LEFT || why == NET_END_LOST)) return;
    net_end(why);
}

/* Player `player` left the game. After their BYE that's expected (as above). */
void net_on_left(int player) {
    if (net.state != NET_READY && net.state != NET_PLAYING) return;
    if (player >= 0 && player < net.players && (net.done >> player & 1)) return;
    net_end(NET_END_LEFT);
}

void net_on_away(int player, bool away) {
    if (net.state != NET_READY && net.state != NET_PLAYING) return;
    if (player < 0 || player >= NET_PLAYERS) return;
    bool was = net.away != 0;
    net.away = (uint8_t)(away ? net.away | 1 << player : net.away & ~(1 << player));
    /* all back: the usual wait for them counts from now (their game's data comes after this message) */
    if (was && !net.away && net.stalled > NET_NOTICE_FRAMES) net.stalled = NET_NOTICE_FRAMES;
}

/* ------------------------------------------------------------- the game */
void net_game_begin(void) {
    if (net.state != NET_READY) return;
    net.saved = g_session;
    g_session.num_players = (int16_t)net.players;
    g_session.difficulty = (int16_t)net.difficulty;
    g_session.start_level = (int16_t)net.level;
    g_session.cheat = 0;
    net.in_game = true;
    net.frame = 0;
    net.state = NET_PLAYING;
    fprintf(stderr, "fb: online game in room %s as player %d, input delay %d frames\n", net.code, net.role + 1, net.delay);
}

void net_game_end(void) {
    if (!net.in_game) return;   /* wasn't online */
    net.in_game = false;
    if (net.state == NET_PLAYING) {
        if (net.stalled >= NET_NOTICE_FRAMES) net_platform_waiting(false);
        flush_input();
        uint8_t bye[5] = {MSG_BYE};
        put32(bye + 1, net.frame);
        net_platform_send(bye, 5);
        net_platform_close();
        net.state = NET_OFF;
        fprintf(stderr, "fb: online game over after frame %lu\n", (unsigned long)net.frame);
    }
    /* back to the menu's choices (the high score stays) */
    g_session.num_players = net.saved.num_players;
    g_session.difficulty = net.saved.difficulty;
    g_session.start_level = net.saved.start_level;
    g_session.password = net.saved.password;
    g_session.cheat = net.saved.cheat;
}

bool net_frame_begin(void) {
    if (net.state != NET_PLAYING) return true;
    int us = net.role;
    if (net.known[us] == net.frame + (uint32_t)net.delay) {   /* our input for frame + delay, once */
        uint8_t bits = input_read_local(0) & INPUT_ALL;
        net.input[us][net.known[us] % NET_RING] = bits;
        net.known[us]++;
        net.outbox[net.out_n++] = bits;
        if (net.out_n == NET_BATCH) flush_input();
    }
    uint8_t missing = 0, done = 0;   /* the players whose input for this frame isn't here, and of those, the ones whose game ended */
    for (int p = 0; p < net.players; p++)
        if (net.known[p] <= net.frame) missing |= (uint8_t)(1 << p), done |= net.done & 1 << p;
    if (!missing) {
        if (net.stalled >= NET_NOTICE_FRAMES) net_platform_waiting(false);
        net.stalled = 0;
        return true;
    }
    flush_input();   /* the others may be waiting for it too */
    if (net.stalled + 1 == NET_NOTICE_FRAMES) net_platform_waiting(true);
    if (done || ++net.stalled > (uint32_t)stall_limit((net.away & missing) != 0)) {
        /* a game ended before this frame, or they're gone */
        net_end(done ? NET_END_DESYNC : NET_END_LOST);
        return true;   /* (the game now runs on, offline, to its end) */
    }
    return false;
}

uint8_t net_input(int player) {
    if (net.state != NET_PLAYING || player < 0 || player >= net.players) return 0;
    return net.input[player][net.frame % NET_RING];
}

void net_frame_end(void) {
    if (net.state != NET_PLAYING) return;
    if (net.frame % NET_HASH_PERIOD == 0) {
        uint32_t hash = game_state_hash();
        uint8_t msg[9] = {MSG_HASH};
        put32(msg + 1, net.frame);
        put32(msg + 5, hash);
        net_platform_send(msg, 9);
        check_put(net.frame, net.role, hash);
    }
    net.frame++;
}

uint64_t net_level_seed(void) { return (uint64_t)net.seed << 32 | net.levels++; }
