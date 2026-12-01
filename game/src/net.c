/* Online play: two copies of the game, one in each player's browser, kept
 * in lockstep. The game is deterministic (everything follows from the
 * input, see fb/frame.h), so if both copies start the same and see the same
 * input every frame, they play the same game; only the input crosses the
 * network.
 *
 * The room (server/room.js) is a lobby until the game starts: the host
 * (player 1) changes its settings, the guest (player 2) says when they're
 * ready, and the host starts it (text messages, net_set_settings,
 * net_set_ready, net_start). The room then starts both with a seed and an
 * input delay D. Online frames count from the start of the game.
 * Before frame f, each side reads its own player's keys (player 1's keys
 * and the first gamepad) and sends them as the input for frame f + D. Frame f
 * runs once both players' input for it is known; until then the game waits
 * (stalls), showing what it showed. The first D frames have no input.
 *
 * Messages between the two (binary, relayed in order by the room):
 *   INPUT  u8 1, u32 first, n x u8 bits   the sender's input for frames first .. first + n - 1
 *   HASH   u8 2, u32 frame, u32 hash      game_state_hash() after that frame (every NET_HASH_PERIOD)
 *   BYE    u8 3, u32 frame                the sender's game ended normally after that frame
 * (u32 little-endian). Input goes NET_BATCH frames at a time, which is why
 * the delay used is one frame more than the room's.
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
    uint32_t hash[2];   /* [0] ours, [1] theirs */
    uint8_t have;       /* bit 0: ours, bit 1: theirs */
} Check;

static struct {
    int state;                  /* NET_* */
    int end;                    /* NET_END_*, once NET_ENDED */
    int role;                   /* 0 host (player 1), 1 guest (player 2) */
    char code[8];
    int level, difficulty;      /* the room's: start level (0-based), difficulty */
    int settings_n;             /* their number (the room counts their changes) */
    int players;                /* in the room (player 1 first) */
    uint8_t ready;              /* bit i: player i + 1 is ready */
    uint32_t seed;
    int delay;                  /* frames between reading input and using it */
    uint32_t frame;             /* the online frame running or about to run */
    uint32_t known[2];          /* per player: input is known for frames 0 .. known - 1 */
    uint8_t input[2][NET_RING];
    uint8_t outbox[NET_BATCH];  /* our input not sent yet, from frame known[role] - out_n */
    int out_n;
    uint32_t levels;            /* level seeds handed out */
    uint32_t stalled;           /* frames waited in a row */
    bool in_game;               /* between net_game_begin and net_game_end */
    bool remote_away;           /* the other player's game is hidden (another app or tab) */
    bool remote_done;           /* the other side sent BYE */
    uint32_t remote_done_frame;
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
int net_delay(void) { return net.delay; }
int net_players(void) { return net.state == NET_WAITING ? net.players : 0; }
bool net_ready(int player) { return net_players() > player && (net.ready >> player & 1); }
bool net_can_start(void) {
    if (net.state != NET_WAITING || net.role != 0 || net.players < 2) return false;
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
    "none", "no online play here", "no such room", "room full", "the other player left",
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
void net_set_settings(int level, int difficulty) {
    if (net.state != NET_WAITING || net.role != 0) return;
    net.level = level;
    net.difficulty = difficulty;
    net.ready &= 1;   /* the others haven't seen these (the room says so too) */
    char msg[80];
    snprintf(msg, sizeof msg, "{\"t\":\"settings\",\"level\":%d,\"difficulty\":%d}", level, difficulty);
    net_platform_send_text(msg);
}

void net_set_ready(bool ready) {
    if (net.state != NET_WAITING || net.role == 0) return;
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
static void check_put(uint32_t frame, int who, uint32_t hash) {
    Check *c = &net.checks[frame / NET_HASH_PERIOD % NET_CHECKS];
    if (c->frame != frame || !c->have) *c = (Check){.frame = frame};
    c->hash[who] = hash;
    c->have |= (uint8_t)(1 << who);
    if (c->have == 3 && c->hash[0] == c->hash[1] && tracing())
        fprintf(stderr, "fb: online check %lu %08lx ok\n", (unsigned long)frame, (unsigned long)c->hash[0]);
    if (c->have == 3 && c->hash[0] != c->hash[1]) {
        fprintf(stderr, "fb: online games differ after frame %lu (%08lx here, %08lx there)\n", (unsigned long)frame,
                (unsigned long)c->hash[0], (unsigned long)c->hash[1]);
        net_end(NET_END_DESYNC);
    }
}

/* ------------------------------------------------- from the platform layer */
void net_on_room(int role, const char *code, int level, int difficulty, int settings_n) {
    if (net.state != NET_CONNECTING) return;
    net.role = role ? 1 : 0;
    snprintf(net.code, sizeof net.code, "%s", code);
    net.level = level;
    net.difficulty = difficulty;
    net.settings_n = settings_n;
    net.players = net.role + 1;
    net.ready = 1;
    net.state = NET_WAITING;
}

void net_on_settings(int level, int difficulty, int settings_n) {
    if (net.state != NET_WAITING) return;
    net.level = level;
    net.difficulty = difficulty;
    net.settings_n = settings_n;
}

void net_on_players(int players, unsigned ready) {
    if (net.state != NET_WAITING) return;
    net.players = players < 1 ? 1 : players > NET_PLAYERS ? NET_PLAYERS : players;
    net.ready = (uint8_t)(ready & ((1u << net.players) - 1));
}

void net_on_start(uint32_t seed, int delay) {
    if (net.state != NET_WAITING) return;
    if (delay < 1) delay = 1;
    if (delay > NET_MAX_DELAY) delay = NET_MAX_DELAY;
    net.seed = seed;
    net.delay = delay + NET_BATCH - 1;
    net.known[0] = net.known[1] = (uint32_t)net.delay;   /* the first frames: no input (zeros) */
    net.state = NET_READY;
}

void net_on_data(const uint8_t *data, int n) {
    if (net.state != NET_READY && net.state != NET_PLAYING) return;
    int them = 1 - net.role;
    if (n >= 6 && data[0] == MSG_INPUT) {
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
        check_put(get32(data + 1), 1, get32(data + 5));
    } else if (n == 5 && data[0] == MSG_BYE) {
        net.remote_done = true;
        net.remote_done_frame = get32(data + 1);
    } else {
        net_end(NET_END_PROTOCOL);
    }
}

/* The connection closed (NET_END_*). After the other side's BYE that's
 * expected: its game is over, and ours ends on the same frame with the input
 * it sent. */
void net_on_closed(int why) {
    if (net.state == NET_PLAYING && net.remote_done && (why == NET_END_LEFT || why == NET_END_LOST)) return;
    net_end(why);
}

void net_on_away(bool away) {
    if (net.state != NET_READY && net.state != NET_PLAYING) return;
    net.remote_away = away;
    /* back: the usual wait for them counts from now (their game's data comes after this message) */
    if (!away && net.stalled > NET_NOTICE_FRAMES) net.stalled = NET_NOTICE_FRAMES;
}

/* ------------------------------------------------------------- the game */
void net_game_begin(void) {
    if (net.state != NET_READY) return;
    net.saved = g_session;
    g_session.num_players = 2;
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
    int us = net.role, them = 1 - us;
    if (net.known[us] == net.frame + (uint32_t)net.delay) {   /* our input for frame + delay, once */
        uint8_t bits = input_read_local(0) & INPUT_ALL;
        net.input[us][net.known[us] % NET_RING] = bits;
        net.known[us]++;
        net.outbox[net.out_n++] = bits;
        if (net.out_n == NET_BATCH) flush_input();
    }
    if (net.known[them] > net.frame) {
        if (net.stalled >= NET_NOTICE_FRAMES) net_platform_waiting(false);
        net.stalled = 0;
        return true;
    }
    flush_input();   /* the other side may be waiting for it too */
    if (net.stalled + 1 == NET_NOTICE_FRAMES) net_platform_waiting(true);
    if (net.remote_done || ++net.stalled > (uint32_t)stall_limit(net.remote_away)) {
        /* their game ended before this frame, or they're gone */
        net_end(net.remote_done ? NET_END_DESYNC : NET_END_LOST);
        return true;   /* (the game now runs on, offline, to its end) */
    }
    return false;
}

uint8_t net_input(int player) {
    if (net.state != NET_PLAYING || player < 0 || player > 1) return 0;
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
        check_put(net.frame, 0, hash);
    }
    net.frame++;
}

uint64_t net_level_seed(void) { return (uint64_t)net.seed << 32 | net.levels++; }
