/* Online play's lockstep (game/src/net.c): one side of an online game,
 * with the other side's messages made up and the connection replaced by
 * stubs.c, which keeps what's sent. */
#include "fb/input.h"
#include "fb/keys.h"
#include "game.h"
#include "test.h"
#include "tests.h"

enum { ROOM_DELAY = 3, DELAY = ROOM_DELAY + NET_BATCH - 1, SEED = 0x12345678 };

static void key(int k, bool down) { input_apply(&(InputEvent){EV_KEY, (uint8_t)k, (uint16_t)down, 0}); }

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

static int other;   /* the other player, in a game of two: the one remote_*() speak for */

/* Player `from`'s input for frames first .. first + n - 1 (as the room passes it on: after their number). */
static void input_from(int from, uint32_t first, int n, const uint8_t *bits) {
    uint8_t msg[6 + 256] = {(uint8_t)from, 1};
    put32(msg + 2, first);
    for (int i = 0; i < n; i++) msg[6 + i] = bits ? bits[i] : 0;
    net_on_data(msg, 6 + n);
}
static void hash_from(int from, uint32_t frame, uint32_t hash) {
    uint8_t msg[10] = {(uint8_t)from, 2};
    put32(msg + 2, frame);
    put32(msg + 6, hash);
    net_on_data(msg, 10);
}
static void bye_from(int from, uint32_t frame) {
    uint8_t msg[6] = {(uint8_t)from, 3};
    put32(msg + 2, frame);
    net_on_data(msg, 6);
}
static void remote_input(uint32_t first, int n, const uint8_t *bits) { input_from(other, first, n, bits); }
static void remote_hash(uint32_t frame, uint32_t hash) { hash_from(other, frame, hash); }
static void remote_bye(uint32_t frame) { bye_from(other, frame); }

/* In a started room of `players` as player `you` (0 the host), the menu's
 * choices being 1 player, normal, level 0, cheat on. */
static void started_of(int players, int you) {
    net_leave();
    stub_net_reset();
    input_reset();
    g_session = (Session){.num_players = 1, .difficulty = 1, .cheat = 1, .high_score = 500};
    if (you == 0) net_create(14, 3);
    else net_join("KXQTM");
    net_on_room(you ? 1 : 0, "KXQTM", 14, 3, players, 0);
    net_on_start(SEED, ROOM_DELAY, players, you);
    other = 1 - you;
}
static void started(int role) { started_of(2, role); }

static void playing(int role) {
    started(role);
    net_game_begin();
}

/* One frame: false if it had to wait. */
static bool frame(void) {
    if (!net_frame_begin()) return false;
    net_frame_end();
    return true;
}

/* The online input messages sent: their first frame and bytes, in `out`. */
static int sent_input(int i, uint32_t *first, uint8_t *bits) {
    if (stub_net_sent[i][0] != 1) return -1;
    *first = get32(stub_net_sent[i] + 1);
    int n = stub_net_sent_len[i] - 5;
    for (int k = 0; k < n; k++) bits[k] = stub_net_sent[i][5 + k];
    return n;
}

/* ------------------------------------------------------------- the room */
void net_create_and_join_connect_to_their_rooms(void) {
    net_leave();
    stub_net_reset();
    net_create(14, 3);
    CHECK_INT(net_state(), NET_CONNECTING);
    CHECK_STR(stub_net_path, "/api/salle?niveau=14&difficulte=3");
    net_on_room(0, "KXQTM", 14, 3, 2, 0);
    CHECK_INT(net_state(), NET_WAITING);
    CHECK_INT(net_size(), 2);
    CHECK_STR(net_code(), "KXQTM");
    CHECK_INT(net_role(), 0);
    net_leave();
    CHECK_INT(net_state(), NET_OFF);
    CHECK_INT(stub_net_closes, 1);

    net_join("ABCDE");
    CHECK_STR(stub_net_path, "/api/salle/ABCDE");
    net_on_room(1, "ABCDE", 4, 0, 3, 0);
    CHECK_INT(net_role(), 1);
    CHECK_INT(net_size(), 3);
    CHECK_INT(net_level(), 4);
    CHECK_INT(net_difficulty(), 0);
    net_leave();
}

void net_without_online_play_ends_at_once(void) {
    net_leave();
    stub_net_reset();
    stub_net_available = false;
    net_create(0, 1);
    CHECK_INT(net_state(), NET_ENDED);
    CHECK_INT(net_end_reason(), NET_END_UNAVAILABLE);
    CHECK_INT(stub_net_connects, 0);
    net_leave();
    CHECK_INT(net_end_reason(), NET_END_NONE);
}

void net_room_refusals_end_with_their_reason(void) {
    net_leave();
    stub_net_reset();
    net_join("ZZZZZ");
    net_on_closed(NET_END_NOT_FOUND);
    CHECK_INT(net_state(), NET_ENDED);
    CHECK_INT(net_end_reason(), NET_END_NOT_FOUND);
    net_on_closed(NET_END_LOST);   /* the first reason stays */
    CHECK_INT(net_end_reason(), NET_END_NOT_FOUND);
    net_leave();
}

/* ------------------------------------------------------------ the lobby */
void net_the_host_changes_the_settings_and_starts_once_the_guest_is_ready(void) {
    net_leave();
    stub_net_reset();
    net_create(0, 1);
    net_on_room(0, "KXQTM", 0, 1, 2, 0);
    net_on_players(1, 1, 0);
    CHECK_INT(net_players(), 1);
    CHECK(net_ready(0));
    CHECK(!net_can_start());   /* alone */
    net_start();
    CHECK_INT(stub_net_texts, 0);

    net_on_players(2, 1, 0);   /* the guest, not ready */
    CHECK_INT(net_players(), 2);
    CHECK(!net_ready(1));
    CHECK(!net_can_start());
    net_set_ready(true);    /* (the host can't) */
    CHECK_INT(stub_net_texts, 0);

    net_set_settings(14, 3, 2);
    CHECK_INT(stub_net_texts, 1);
    CHECK_STR(stub_net_text[0], "{\"t\":\"settings\",\"level\":14,\"difficulty\":3,\"size\":2}");
    CHECK_INT(net_level(), 14);
    CHECK_INT(net_difficulty(), 3);

    net_on_players(2, 3, 0);   /* ready */
    CHECK(net_can_start());
    net_set_settings(9, 3, 2);   /* they haven't seen these yet */
    CHECK(!net_ready(1));
    CHECK(!net_can_start());
    net_on_players(2, 3, 0);
    net_start();
    CHECK_INT(stub_net_texts, 3);
    CHECK_STR(stub_net_text[2], "{\"t\":\"start\"}");

    net_on_players(1, 1, 0);   /* the guest left */
    CHECK(!net_can_start());
    net_on_players(9, 0xff, 0);   /* nonsense from the room: kept to what fits */
    CHECK_INT(net_players(), NET_PLAYERS);
    CHECK(net_ready(0));
    net_on_start(SEED, ROOM_DELAY, 2, 0);
    CHECK_INT(net_state(), NET_READY);
    CHECK_INT(net_players(), 0);   /* (the lobby's over) */
    net_set_settings(1, 1, 2);
    net_start();
    CHECK_INT(stub_net_texts, 3);
    net_leave();
}

void net_the_guest_says_when_they_are_ready_for_the_settings_they_saw(void) {
    net_leave();
    stub_net_reset();
    net_join("KXQTM");
    net_on_room(1, "KXQTM", 0, 1, 2, 4);
    net_on_players(2, 1, 1);
    CHECK_INT(net_players(), 2);
    CHECK(!net_ready(1));
    net_set_settings(3, 3, 2);   /* (only the host can) */
    net_start();
    CHECK_INT(stub_net_texts, 0);
    CHECK(!net_can_start());

    net_set_ready(true);
    CHECK(net_ready(1));   /* at once, before the room says so */
    CHECK_STR(stub_net_text[0], "{\"t\":\"ready\",\"ready\":true,\"n\":4}");
    net_on_settings(14, 2, 2, 5);   /* the host changed them */
    CHECK_INT(net_level(), 14);
    CHECK_INT(net_difficulty(), 2);
    net_on_players(2, 1, 1);
    CHECK(!net_ready(1));
    net_set_ready(true);
    CHECK_STR(stub_net_text[1], "{\"t\":\"ready\",\"ready\":true,\"n\":5}");
    net_set_ready(false);
    CHECK(!net_ready(1));
    CHECK_STR(stub_net_text[2], "{\"t\":\"ready\",\"ready\":false,\"n\":5}");
    net_leave();
    CHECK_INT(net_players(), 0);
    CHECK(!net_ready(0));
}

/* ------------------------------------------------------------- the game */
void net_online_game_uses_the_rooms_settings_then_the_menus_again(void) {
    started(0);
    CHECK_INT(net_state(), NET_READY);
    CHECK_INT(net_delay(), DELAY);
    net_game_begin();
    CHECK(net_playing());
    CHECK_INT(g_session.num_players, 2);
    CHECK_INT(g_session.difficulty, 3);
    CHECK_INT(g_session.start_level, 14);
    CHECK_INT(g_session.cheat, 0);
    g_session.high_score = 9000;
    g_session.difficulty = 2;   /* (as after the last level) */
    net_game_end();
    CHECK_INT(net_state(), NET_OFF);
    CHECK_INT(g_session.num_players, 1);
    CHECK_INT(g_session.difficulty, 1);
    CHECK_INT(g_session.start_level, 0);
    CHECK_INT(g_session.cheat, 1);
    CHECK_INT(g_session.high_score, 9000);   /* that stays */
}

void net_game_end_does_nothing_offline(void) {
    net_leave();
    g_session = (Session){.num_players = 1, .difficulty = 2};
    net_game_end();
    CHECK_INT(g_session.num_players, 1);
    CHECK_INT(g_session.difficulty, 2);
    CHECK(net_frame_begin());   /* offline, every frame runs */
}

void net_first_frames_run_without_the_other_players_input(void) {
    playing(0);
    for (int f = 0; f < DELAY; f++) {
        CHECK(net_frame_begin());
        CHECK_INT(net_input(0), 0);
        CHECK_INT(net_input(1), 0);
        net_frame_end();
    }
    CHECK(!frame());   /* frame DELAY: needs their input */
    CHECK(net_waiting());
    CHECK(!frame());
    remote_input(DELAY, 1, (const uint8_t[]){INPUT_RIGHT | INPUT_FIRE});
    CHECK(net_frame_begin());
    CHECK(!net_waiting());
    CHECK_INT(net_input(1), INPUT_RIGHT | INPUT_FIRE);
    net_frame_end();
}

void net_local_input_is_sent_for_a_later_frame_two_at_a_time(void) {
    playing(0);
    key(KEY_LEFT, true);
    CHECK(frame());        /* frame 0: reads the input for frame DELAY */
    key(KEY_LEFT, false);
    key(KEY_SPACE, true);
    CHECK(frame());        /* frame 1: for DELAY + 1 */
    uint32_t first;
    uint8_t bits[8];
    CHECK_INT(stub_net_sent_n, 2);   /* the hash of frame 0, then the input */
    CHECK_INT(stub_net_sent[0][0], 2);
    CHECK_INT(sent_input(1, &first, bits), 2);
    CHECK_INT(first, DELAY);
    CHECK_INT(bits[0], INPUT_LEFT);
    CHECK_INT(bits[1], INPUT_FIRE);
    for (int f = 2; f < DELAY; f++) CHECK(frame());
    remote_input(DELAY, 2, NULL);
    CHECK(net_frame_begin());   /* frame DELAY: what was pressed at frame 0 */
    CHECK_INT(net_input(0), INPUT_LEFT);
    CHECK_INT(input_read(0), INPUT_LEFT);
    net_frame_end();
    CHECK(net_frame_begin());
    CHECK_INT(input_read(0), INPUT_FIRE);
    net_frame_end();
}

void net_input_is_read_once_per_frame_while_waiting(void) {
    playing(0);
    for (int f = 0; f < DELAY; f++) CHECK(frame());   /* sent: inputs for DELAY .. 2 DELAY - 1, two at a time */
    int before = stub_net_sent_n;
    key(KEY_UP, true);
    CHECK(!frame());       /* reads the input for 2 DELAY, sends it at once (they may be waiting too) */
    key(KEY_UP, false);
    key(KEY_DOWN, true);
    CHECK(!frame());       /* not again */
    CHECK(!frame());
    CHECK_INT(stub_net_sent_n, before + 1);
    uint32_t first;
    uint8_t bits[8];
    CHECK_INT(sent_input(before, &first, bits), 1);
    CHECK_INT(first, 2 * DELAY);
    CHECK_INT(bits[0], INPUT_UP);
    remote_input(DELAY, 1, NULL);
    CHECK(frame());        /* frame DELAY ran; the next reads the input for 2 DELAY + 1 */
    remote_input(DELAY + 1, 1, NULL);
    CHECK(frame());
    CHECK(!frame());       /* frame DELAY + 2 waits; the inputs for 2 DELAY + 1 and + 2 went together */
    CHECK_INT(sent_input(stub_net_sent_n - 1, &first, bits), 2);
    CHECK_INT(first, 2 * DELAY + 1);   /* no frame skipped or sent twice */
    CHECK_INT(bits[0], INPUT_DOWN);
    CHECK_INT(bits[1], INPUT_DOWN);
}

void net_host_is_player_1_and_guest_player_2(void) {
    playing(1);
    key(KEY_LEFT, true);   /* this computer's player 1 keys... */
    for (int f = 0; f < DELAY; f++) CHECK(frame());
    remote_input(DELAY, 1, (const uint8_t[]){INPUT_RIGHT});
    CHECK(net_frame_begin());
    CHECK_INT(input_read(1), INPUT_LEFT);    /* ...play player 2 for the guest */
    CHECK_INT(input_read(0), INPUT_RIGHT);   /* the host's */
    net_frame_end();
}

void net_no_cheat_keys_online(void) {
    playing(0);
    key(KEY_O, true);   /* the cheat's keys */
    key(KEY_P, true);
    CHECK(net_frame_begin());
    CHECK_INT(input_cheat(), 0);
    CHECK_INT(input_read(2), 0);
    net_frame_end();
}

void net_input_from_before_the_game_begins_is_kept(void) {
    started(0);
    remote_input(DELAY, 3, (const uint8_t[]){INPUT_UP, 0, INPUT_DOWN});   /* they began first */
    net_game_begin();
    for (int f = 0; f < DELAY; f++) CHECK(frame());
    CHECK(net_frame_begin());
    CHECK_INT(net_input(1), INPUT_UP);
    net_frame_end();
    CHECK(frame());
    CHECK(net_frame_begin());
    CHECK_INT(net_input(1), INPUT_DOWN);
    net_frame_end();
}

void net_input_out_of_order_ends_the_game(void) {
    playing(0);
    g_session.quit = 0;
    remote_input(DELAY + 1, 1, NULL);   /* DELAY is missing */
    CHECK_INT(net_state(), NET_ENDED);
    CHECK_INT(net_end_reason(), NET_END_PROTOCOL);
    CHECK_INT(g_session.quit, 1);
    CHECK_INT(stub_net_closes, 1);
    CHECK(!net_playing());
    CHECK(frame());   /* the game runs on, offline, to its end */
    net_game_end();
    CHECK_INT(g_session.num_players, 1);   /* the menu's choices are back */
    CHECK_INT(net_end_reason(), NET_END_PROTOCOL);   /* for the menu to say */
}

void net_input_too_far_ahead_ends_the_game(void) {
    playing(0);
    uint8_t zeros[50] = {0};
    for (int i = 0; i < 5; i++) remote_input(DELAY + 50 * (uint32_t)i, 50, zeros);   /* 250 + DELAY frames: too many */
    CHECK_INT(net_end_reason(), 0);
    remote_input(DELAY + 250, 10, zeros);
    CHECK_INT(net_end_reason(), NET_END_PROTOCOL);
}

void net_nonsense_message_ends_the_game(void) {
    playing(0);
    net_on_data((const uint8_t[]){1, 9, 1, 2}, 4);
    CHECK_INT(net_end_reason(), NET_END_PROTOCOL);
    playing(0);
    net_on_data((const uint8_t[]){0, 3, 0, 0, 0, 0}, 6);   /* from ourselves? */
    CHECK_INT(net_end_reason(), NET_END_PROTOCOL);
    playing(0);
    net_on_data((const uint8_t[]){2, 3, 0, 0, 0, 0}, 6);   /* from a player not in the game */
    CHECK_INT(net_end_reason(), NET_END_PROTOCOL);
}

void net_matching_hashes_go_on_and_different_ones_end_the_game(void) {
    playing(0);
    uint8_t zeros[60] = {0};
    remote_input(DELAY, 60, zeros);
    remote_input(DELAY + 60, 60, zeros);
    stub_state_hash = 0xabcd;
    CHECK(frame());                      /* frame 0: hashed and sent */
    CHECK_INT(stub_net_sent[0][0], 2);
    CHECK_INT(get32(stub_net_sent[0] + 1), 0);
    CHECK_INT(get32(stub_net_sent[0] + 5), 0xabcd);
    remote_hash(0, 0xabcd);              /* theirs, after ours: the same */
    CHECK(net_playing());
    remote_hash(NET_HASH_PERIOD, 0x1111);   /* theirs, before ours */
    for (int f = 1; f < NET_HASH_PERIOD; f++) CHECK(frame());
    CHECK(net_playing());
    stub_state_hash = 0x2222;
    g_session.quit = 0;
    CHECK(frame());                      /* frame NET_HASH_PERIOD: they differ */
    CHECK_INT(net_end_reason(), NET_END_DESYNC);
    CHECK_INT(g_session.quit, 1);
}

void net_other_player_leaving_ends_the_game(void) {
    playing(0);
    g_session.quit = 0;
    net_on_left(1);
    CHECK_INT(net_end_reason(), NET_END_LEFT);
    CHECK_INT(g_session.quit, 1);
}

void net_their_game_ending_first_on_the_same_frame_is_normal(void) {
    playing(0);
    uint8_t zeros[8] = {0};
    remote_input(DELAY, 6, zeros);   /* all they need from us... */
    remote_bye(5);                   /* ...for their game, which ended after frame 5 */
    net_on_left(1);                  /* and the room tells us they're gone */
    net_on_closed(NET_END_LOST);     /* (or closes) */
    CHECK(net_playing());
    for (int f = 0; f < 6; f++) CHECK(frame());
    int before = stub_net_closes;
    net_game_end();                  /* ours ends after frame 5 too */
    CHECK_INT(net_state(), NET_OFF);
    CHECK_INT(net_end_reason(), NET_END_NONE);
    CHECK_INT(stub_net_closes, before + 1);
    CHECK_INT(stub_net_sent[stub_net_sent_n - 1][0], 3);   /* our BYE, after frame 6's... */
    CHECK_INT(get32(stub_net_sent[stub_net_sent_n - 1] + 1), 6);   /* (the frame count) */
}

void net_their_game_ending_before_ours_is_a_desync(void) {
    playing(0);
    remote_input(DELAY, 2, NULL);
    remote_bye(DELAY + 1);
    net_on_left(1);
    for (int f = 0; f < DELAY + 2; f++) CHECK(frame());
    CHECK(net_playing());
    CHECK(net_frame_begin());   /* no input for this frame, and there won't be */
    CHECK_INT(net_end_reason(), NET_END_DESYNC);
}

void net_long_waits_are_shown(void) {
    playing(0);
    for (int f = 0; f < DELAY; f++) CHECK(frame());
    for (int i = 0; i < 29; i++) CHECK(!frame());
    CHECK(!stub_net_waiting);   /* short waits aren't */
    CHECK(!frame());
    CHECK(stub_net_waiting);    /* half a second is */
    remote_input(DELAY, 1, NULL);
    CHECK(frame());
    CHECK(!stub_net_waiting);
    for (int i = 0; i < 30; i++) CHECK(!frame());
    CHECK(stub_net_waiting);
    net_on_closed(NET_END_LEFT);   /* and gone when it ends */
    CHECK(!stub_net_waiting);
}

void net_waiting_too_long_means_the_connection_is_lost(void) {
    playing(0);
    for (int f = 0; f < DELAY; f++) CHECK(frame());
    int waits = 0;
    while (!net_frame_begin() && waits < 100000) waits++;
    CHECK_INT(waits, 30 * 60);
    CHECK_INT(net_end_reason(), NET_END_LOST);
}

void net_the_other_player_away_gets_longer_to_come_back(void) {
    playing(0);
    for (int f = 0; f < DELAY; f++) CHECK(frame());
    net_on_away(1, true);           /* they switched to another app */
    int waits = 0;
    while (!net_frame_begin() && waits < 1000000) waits++;
    CHECK_INT(waits, 3 * 60 * 60);
    CHECK_INT(net_end_reason(), NET_END_LOST);

    playing(0);                  /* and back: the usual wait again */
    for (int f = 0; f < DELAY; f++) CHECK(frame());
    net_on_away(1, true);
    net_on_away(1, false);
    waits = 0;
    while (!net_frame_begin() && waits < 1000000) waits++;
    CHECK_INT(waits, 30 * 60);

    playing(0);                  /* back after longer than the usual wait: it counts from their return */
    for (int f = 0; f < DELAY; f++) CHECK(frame());
    net_on_away(1, true);
    for (int f = 0; f < 40 * 60; f++) CHECK(!net_frame_begin());
    net_on_away(1, false);
    CHECK(stub_net_waiting);     /* (still waiting, and still shown) */
    waits = 1;
    while (!net_frame_begin() && waits < 1000000) waits++;
    CHECK_INT(net_end_reason(), NET_END_LOST);
    CHECK(waits > 29 * 60 && waits <= 30 * 60);
}

void net_level_seeds_are_the_rooms_seed_and_a_count(void) {
    playing(0);
    CHECK(net_level_seed() == ((uint64_t)SEED << 32 | 0));
    CHECK(net_level_seed() == ((uint64_t)SEED << 32 | 1));
    playing(1);
    CHECK(net_level_seed() == ((uint64_t)SEED << 32 | 0));   /* the same on the other side */
}

/* ------------------------------------------------------- more players */
void net_the_rooms_size_is_the_hosts_and_the_start_waits_for_it(void) {
    net_leave();
    stub_net_reset();
    net_create(0, 1);
    net_on_room(0, "KXQTM", 0, 1, 2, 0);
    net_on_players(2, 3, 0);   /* a guest, ready */
    CHECK(net_can_start());
    net_set_settings(0, 1, 3);
    CHECK_STR(stub_net_text[0], "{\"t\":\"settings\",\"level\":0,\"difficulty\":1,\"size\":3}");
    CHECK_INT(net_size(), 3);
    CHECK(net_ready(1));       /* the same game: still ready */
    CHECK(!net_can_start());   /* the room isn't full */
    net_on_players(3, 3, 0);
    CHECK(!net_can_start());   /* the third isn't ready */
    net_on_players(3, 7, 0);
    CHECK(net_can_start());
    net_set_settings(0, 1, 2);   /* fewer than are there: no */
    net_set_settings(0, 1, 5);   /* more than can play: no */
    CHECK_INT(stub_net_texts, 1);
    CHECK_INT(net_size(), 3);
    net_set_settings(0, 1, 4);
    CHECK_INT(net_size(), 4);
    CHECK(!net_can_start());
    net_on_players(4, 15, 0);
    CHECK(net_can_start());
    net_on_settings(0, 1, 9, 0);   /* nonsense from the room: kept to what can play */
    CHECK_INT(net_size(), NET_PLAYERS);
    net_leave();
}

void net_a_guest_is_told_their_number(void) {
    net_leave();
    stub_net_reset();
    net_join("KXQTM");
    net_on_room(1, "KXQTM", 0, 1, 4, 0);
    net_on_players(3, 1, 2);
    CHECK_INT(net_role(), 2);
    net_set_ready(true);
    CHECK(net_ready(2));
    CHECK(!net_ready(1));
    net_on_players(2, 1, 1);   /* player 2 left: we're player 2 now */
    CHECK_INT(net_role(), 1);
    net_on_players(2, 1, 0);   /* (a guest isn't the host) */
    CHECK_INT(net_role(), 1);
    net_on_start(SEED, ROOM_DELAY, 4, 3);
    CHECK_INT(net_role(), 3);
    net_game_begin();
    CHECK_INT(g_session.num_players, 4);
    net_game_end();

    net_join("KXQTM");
    net_on_room(1, "KXQTM", 0, 1, 2, 0);
    net_on_start(SEED, ROOM_DELAY, 2, 0);   /* as the host? */
    CHECK_INT(net_end_reason(), NET_END_PROTOCOL);
    net_leave();
    net_join("KXQTM");
    net_on_room(1, "KXQTM", 0, 1, 2, 0);
    net_on_start(SEED, ROOM_DELAY, 5, 1);   /* too many */
    CHECK_INT(net_end_reason(), NET_END_PROTOCOL);
    net_leave();
}

void net_three_players_each_frame_waits_for_everyones_input(void) {
    started_of(3, 1);
    net_game_begin();
    CHECK_INT(g_session.num_players, 3);
    key(KEY_LEFT, true);   /* this computer's keys: player 2's */
    for (int f = 0; f < DELAY; f++) CHECK(frame());
    CHECK(!frame());
    input_from(0, DELAY, 1, (const uint8_t[]){INPUT_RIGHT});
    CHECK(!frame());       /* player 3's is missing */
    input_from(2, DELAY, 1, (const uint8_t[]){INPUT_FIRE});
    CHECK(net_frame_begin());
    CHECK_INT(input_read(0), INPUT_RIGHT);
    CHECK_INT(input_read(1), INPUT_LEFT);
    CHECK_INT(input_read(2), INPUT_FIRE);
    CHECK_INT(input_read(3), 0);
    net_frame_end();
}

void net_three_players_hashes_are_checked_once_all_are_in(void) {
    started_of(3, 0);
    net_game_begin();
    uint8_t zeros[60] = {0};
    for (int p = 1; p < 3; p++) input_from(p, DELAY, 60, zeros), input_from(p, DELAY + 60, 60, zeros);
    stub_state_hash = 0xabcd;
    hash_from(1, 0, 0xabcd);
    CHECK(frame());
    hash_from(2, 0, 0xabcd);
    CHECK(net_playing());
    for (int f = 1; f < NET_HASH_PERIOD; f++) CHECK(frame());
    hash_from(1, NET_HASH_PERIOD, 0xabcd);
    hash_from(2, NET_HASH_PERIOD, 0x9999);   /* player 3's game went another way */
    CHECK(frame());
    CHECK_INT(net_end_reason(), NET_END_DESYNC);
}

void net_three_players_one_leaving_after_their_game_ended_is_normal(void) {
    started_of(3, 0);
    net_game_begin();
    uint8_t zeros[8] = {0};
    input_from(1, DELAY, 6, zeros);
    bye_from(1, 5);
    net_on_left(1);        /* gone, as expected */
    CHECK(net_playing());
    for (int f = 0; f < DELAY; f++) CHECK(frame());
    CHECK(!frame());       /* player 3 is behind: waited for */
    input_from(2, DELAY, 6, zeros);
    for (int f = DELAY; f < 6; f++) CHECK(frame());
    net_on_left(2);        /* player 3 leaves without their game's end: the game can't go on */
    CHECK_INT(net_end_reason(), NET_END_LEFT);
}
