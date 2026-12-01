/* The shared host modules: input events (host/src/input.c), files
 * (host/src/vfs.c) and the frame log's hashes (fb/framelog.h); and the
 * game's key bindings with controls.json (game/src/input.c). */
#include <stdio.h>
#include <stdlib.h>

#include "fb/framelog.h"
#include "fb/input.h"
#include "fb/keys.h"
#include "fb/vfs.h"
#include "game.h"
#include "test.h"
#include "tests.h"

static void key(int k, int flags) { input_apply(&(InputEvent){EV_KEY, (uint8_t)k, (uint16_t)flags, 0}); }

/* The next queued event, or one with type 0. */
static InputEvent next(void) {
    InputEvent e = {0};
    input_next(&e);
    return e;
}

/* ----------------------------------------------------------- keyboard */
void key_down_and_up(void) {
    input_reset();
    key(KEY_LEFT, 1);
    CHECK(key_down(KEY_LEFT));
    CHECK(!key_down(KEY_RIGHT));
    CHECK_INT(next().type, 0);   /* arrows type no character */
    key(KEY_LEFT, 1 | 2);        /* auto-repeat */
    CHECK(key_down(KEY_LEFT));
    key(KEY_LEFT, 0);
    CHECK(!key_down(KEY_LEFT));
    CHECK(!key_down(0));
    CHECK(!key_down(-1));
    CHECK(!key_down(KEY_COUNT));
}

void some_keys_also_type_a_character(void) {
    input_reset();
    key(KEY_RETURN, 1);
    key(KEY_KP_ENTER, 1);
    key(KEY_BACKSPACE, 1);
    key(KEY_BACKSPACE, 1 | 2);   /* auto-repeat types again */
    key(KEY_ESCAPE, 1);
    key(KEY_ESCAPE, 0);          /* releases type nothing */
    input_apply(&(InputEvent){EV_CHAR, 'q', 0, 0});
    const int want[] = {'\r', '\r', '\b', '\b', 0x1b, 'q'};
    for (size_t i = 0; i < sizeof want / sizeof *want; i++) {
        InputEvent e = next();
        CHECK_INT(e.type, EV_CHAR);
        CHECK_INT(e.a, want[i]);
    }
    CHECK_INT(next().type, 0);
}

void key_zero_is_ignored(void) {
    input_reset();
    key(0, 1);
    CHECK_INT(next().type, 0);
    CHECK(!key_down(0));
}

/* -------------------------------------------------------------- mouse */
void mouse_moves_are_coalesced(void) {
    input_reset();
    input_apply(&(InputEvent){EV_MOUSE_MOVE, 0, 0, 10 | 20u << 16});
    input_apply(&(InputEvent){EV_MOUSE_MOVE, 0, 0, 30 | 40u << 16});
    InputEvent e = next();
    CHECK_INT(e.type, EV_MOUSE_MOVE);
    CHECK_INT(e.c, 30 | 40u << 16);   /* the latest position */
    CHECK_INT(next().type, 0);

    /* not across other events */
    input_apply(&(InputEvent){EV_MOUSE_MOVE, 0, 0, 1});
    input_apply(&(InputEvent){EV_MOUSE_BUTTON, 1, 1, 1});
    input_apply(&(InputEvent){EV_MOUSE_MOVE, 0, 0, 2});
    e = next();
    CHECK(e.type == EV_MOUSE_MOVE && e.c == 1);
    CHECK_INT(next().type, EV_MOUSE_BUTTON);
    e = next();
    CHECK(e.type == EV_MOUSE_MOVE && e.c == 2);
}

void mouse_buttons(void) {
    input_reset();
    input_apply(&(InputEvent){EV_MOUSE_BUTTON, 1, 1, 5 | 6u << 16});
    input_apply(&(InputEvent){EV_MOUSE_BUTTON, 1, 0, 5 | 6u << 16});
    input_apply(&(InputEvent){EV_MOUSE_BUTTON, 3, 1, 0});   /* the middle button: ignored */
    input_apply(&(InputEvent){EV_MOUSE_BUTTON, 2, 1, 0});
    InputEvent e = next();
    CHECK(e.type == EV_MOUSE_BUTTON && e.a == 1 && e.b == 1 && e.c == (5 | 6u << 16));
    e = next();
    CHECK(e.type == EV_MOUSE_BUTTON && e.a == 1 && e.b == 0);
    e = next();
    CHECK(e.type == EV_MOUSE_BUTTON && e.a == 2 && e.b == 1);
    CHECK_INT(next().type, 0);
}

void full_queue_drops_new_events(void) {
    input_reset();
    for (int i = 0; i < 300; i++) input_apply(&(InputEvent){EV_CHAR, (uint8_t)i, 0, 0});
    InputEvent e;
    int n = 0, in_order = 1;
    while (input_next(&e)) in_order &= e.a == (uint8_t)n++;
    CHECK_INT(n, 255);   /* a ring of 256 keeps one slot empty */
    CHECK(in_order);
}

void input_reset_clears_everything(void) {
    input_reset();
    key(KEY_SPACE, 1);
    input_apply(&(InputEvent){EV_CHAR, 'a', 0, 0});
    input_apply(&(InputEvent){EV_PAD, 0, 0x8000, 0});
    input_reset();
    CHECK(!key_down(KEY_SPACE));
    CHECK_INT(next().type, 0);
    CHECK(pad_state(0) == NULL);
}

void gamepad_state(void) {
    input_reset();
    input_apply(&(InputEvent){EV_PAD, 1, 0x8000 | 0x5, 100 | 65535u << 16});
    const PadState *p = pad_state(1);
    CHECK(p != NULL);
    if (p) {
        CHECK_INT(p->buttons, 5);
        CHECK_INT(p->x, 100);
        CHECK_INT(p->y, 65535);
    }
    CHECK(pad_state(0) == NULL);
    input_apply(&(InputEvent){EV_PAD, 1, 0, 0});
    CHECK(pad_state(1) == NULL);
    input_apply(&(InputEvent){EV_PAD, INPUT_MAX_PADS, 0x8000, 0});   /* out of range: ignored */
    for (int i = -1; i <= INPUT_MAX_PADS; i++) CHECK(pad_state(i) == NULL);
}

void key_names(void) {
    CHECK_STR(key_name(KEY_A), "A");
    CHECK_STR(key_name(KEY_0), "0");
    CHECK_STR(key_name(KEY_1), "1");
    CHECK_STR(key_name(KEY_F12), "F12");
    CHECK_STR(key_name(KEY_KP_0), "Keypad 0");
    CHECK_STR(key_name(KEY_LSHIFT), "Left Shift");
    CHECK(key_name(KEY_NONE) == NULL);
    CHECK_INT(key_from_name("left shift"), KEY_LSHIFT);
    CHECK_INT(key_from_name("SPACE"), KEY_SPACE);
    CHECK_INT(key_from_name("keypad 7"), KEY_KP_1 + 6);
    CHECK_INT(key_from_name("Left"), KEY_LEFT);
    CHECK_INT(key_from_name("Shift"), KEY_NONE);   /* left or right: say which */
    CHECK_INT(key_from_name(""), KEY_NONE);
    /* every name leads back to its key */
    for (int k = 1; k < KEY_COUNT; k++)
        if (key_name(k)) CHECK_INT(key_from_name(key_name(k)), k);
}

/* ------------------------------------------------------------ bindings */
static void hold(int k) {
    input_reset();
    if (k) key(k, 1);
}

void default_bindings(void) {
    controls_reset();
    hold(KEY_LEFT);
    CHECK_INT(input_read(0), INPUT_LEFT);
    CHECK_INT(input_read(1), 0);
    hold(KEY_RSHIFT);
    CHECK_INT(input_read(1), INPUT_FIRE);
    hold(KEY_KP_ENTER);
    CHECK_INT(input_read(0), INPUT_ENTER);
    hold(KEY_I);
    CHECK_INT(input_read(2), INPUT_UP);    /* player 3: I J K L, H */
    hold(KEY_H);
    CHECK_INT(input_read(2), INPUT_FIRE);
    hold(KEY_KP_1 + 3);
    CHECK_INT(input_read(3), INPUT_LEFT);  /* player 4: the keypad's 8 4 5 6, 0 */
    hold(KEY_KP_0);
    CHECK_INT(input_read(3), INPUT_FIRE);
    hold(KEY_O);
    CHECK_INT(input_cheat(), INPUT_FIRE);  /* the cheat's: O and P, nobody's */
    for (int p = 0; p < MAX_PLAYERS; p++) CHECK_INT(input_read(p), 0);
    hold(KEY_P);
    CHECK_INT(input_cheat(), INPUT_ENTER);
    hold(KEY_ESCAPE);
    CHECK_INT(input_read(0) & input_read(1) & input_read(2) & input_read(3), INPUT_ESCAPE);
    hold(0);
    input_apply(&(InputEvent){EV_PAD, 1, 0x8000 | 1, 0x8000 | 0u << 16});   /* stick up, a button */
    CHECK_INT(input_read(1), INPUT_UP | INPUT_FIRE);
    CHECK_INT(input_read(0), 0);
    input_apply(&(InputEvent){EV_PAD, 3, 0x8000 | 1, 0x8000 | 0xffffu << 16});   /* gamepad 4: down, a button */
    CHECK_INT(input_read(3), INPUT_DOWN | INPUT_FIRE);
}

void a_key_changed_does_only_that_and_is_saved(void) {
    controls_reset();
    CHECK_INT(input_key(1, ACTION_FIRE), KEY_LSHIFT);
    input_set_key(2, ACTION_FIRE, KEY_SPACE);   /* player 1's fire, now player 3's */
    CHECK_INT(input_key(2, ACTION_FIRE), KEY_SPACE);
    CHECK_INT(input_key(0, ACTION_FIRE), KEY_NONE);
    hold(KEY_SPACE);
    CHECK_INT(input_read(0), 0);
    CHECK_INT(input_read(2), INPUT_FIRE);
    hold(KEY_H);
    CHECK_INT(input_read(2), 0);   /* replaced */
    input_set_key(1, ACTION_FIRE, KEY_G);   /* both shifts go */
    hold(KEY_RSHIFT);
    CHECK_INT(input_read(1), 0);
    input_set_key(0, ACTION_LEFT, KEY_ESCAPE);   /* not Escape, nor enter, nor beyond player 4 */
    input_set_key(0, ACTION_ENTER, KEY_A);
    input_set_key(MAX_PLAYERS, ACTION_FIRE, KEY_A);
    CHECK_INT(input_key(0, ACTION_LEFT), KEY_LEFT);
    CHECK_INT(input_key(0, ACTION_ENTER), KEY_RETURN);

    const char *dir = scratch_dir("controls_saved");
    stub_use_game_dir(dir, dir);
    CHECK(controls_save());
    char p[1200];
    snprintf(p, sizeof p, "%s/controls.json", dir);
    size_t n;
    char *text = (char *)vfs_read_save("controls.json", &n);
    CHECK(text != NULL);
    CHECK_HAS(text, "\"player1\": {\"left\": \"Left\", \"right\": \"Right\", \"up\": \"Up\", \"down\": \"Down\", \"fire\": null}");
    CHECK_HAS(text, "\"player2\": {\"left\": \"S\", \"right\": \"F\", \"up\": \"E\", \"down\": \"D\", \"fire\": \"G\"}");
    CHECK_HAS(text, "\"player3\": {\"left\": \"J\", \"right\": \"L\", \"up\": \"I\", \"down\": \"K\", \"fire\": \"Space\"}");
    CHECK_HAS(text, "\"player4\": {\"left\": \"Keypad 4\"");
    free(text);

    controls_reset();   /* and back, from the file */
    CHECK_INT(input_key(2, ACTION_FIRE), KEY_H);
    controls_load();
    CHECK_INT(stub_messages, 0);
    CHECK_INT(input_key(2, ACTION_FIRE), KEY_SPACE);
    CHECK_INT(input_key(0, ACTION_FIRE), KEY_NONE);
    CHECK_INT(input_key(1, ACTION_FIRE), KEY_G);
    CHECK_INT(input_key(0, ACTION_ENTER), KEY_RETURN);   /* (not saved: as it was) */
    controls_reset();

    stub_use_game_dir(dir, "");   /* no save directory: nowhere to save */
    CHECK(!controls_save());
    char deep[1300];
    snprintf(deep, sizeof deep, "%s/not/yet", dir);   /* one that isn't there yet: made */
    stub_use_game_dir(dir, deep);
    CHECK(controls_save());
}

void controls_json_rebinds_players_1_and_2(void) {
    controls_reset();
    const char *dir = scratch_dir("controls_ok");
    char p[1200];
    snprintf(p, sizeof p, "%s/controls.json", dir);
    write_file(p, "{\"player1\": {\"fire\": [\"left ctrl\", \"Space\"], \"enter\": null},\n"
                  " \"player2\": {\"left\": \"J\", \"right\": \"L\"}}");
    stub_use_game_dir(dir, dir);
    controls_load();
    CHECK_INT(stub_messages, 0);
    hold(KEY_LCTRL);
    CHECK_INT(input_read(0), INPUT_FIRE);
    hold(KEY_RETURN);
    CHECK_INT(input_read(0), 0);   /* unbound */
    hold(KEY_J);
    CHECK_INT(input_read(1), INPUT_LEFT);
    hold(KEY_S);
    CHECK_INT(input_read(1), 0);   /* replaced */
    hold(KEY_D);
    CHECK_INT(input_read(1), INPUT_DOWN);   /* left as it was */
    controls_reset();
}

void controls_json_mistakes_are_reported(void) {
    const char *dir = scratch_dir("controls_bad");
    char p[1200];
    snprintf(p, sizeof p, "%s/controls.json", dir);
    write_file(p, "{\"player1\": {\"jump\": \"A\", \"fire\": \"Nope\", \"left\": [\"A\", \"B\", \"C\"],"
                  " \"right\": \"K\"}, \"player5\": {}}");
    stub_use_game_dir(dir, dir);
    controls_load();
    CHECK_INT(stub_messages, 1);   /* one message, with the first mistake */
    CHECK_HAS(stub_last_message, "controls.json: player1: unknown action 'jump'");
    hold(KEY_SPACE);
    CHECK_INT(input_read(0), INPUT_FIRE);   /* mistaken entries keep their keys */
    hold(KEY_LEFT);
    CHECK_INT(input_read(0), INPUT_LEFT);
    hold(KEY_K);
    CHECK_INT(input_read(0), INPUT_RIGHT);  /* the rest still apply */

    write_file(p, "{\"player1\": ");
    stubs_reset();
    controls_load();
    CHECK_INT(stub_messages, 1);
    CHECK_HAS(stub_last_message, "line 1");
}

void no_controls_json_is_fine(void) {
    const char *dir = scratch_dir("controls_none");
    stub_use_game_dir(dir, dir);
    controls_load();
    stub_use_game_dir(dir, "");   /* no save directory at all */
    controls_load();
    CHECK_INT(stub_messages, 0);
}

/* -------------------------------------------------------------- files */
void vfs_reads_whole_files(void) {
    const char *root = scratch_dir("vfs_read");
    char game[1100], p[1200];
    snprintf(game, sizeof game, "%s/game", root);
    snprintf(p, sizeof p, "%s/music/menu.ogg", game);
    write_file(p, "tune");
    snprintf(p, sizeof p, "%s/empty.json", game);
    write_file(p, "");
    stub_use_game_dir(game, "");
    CHECK_STR(vfs_game_dir(), game);
    CHECK_STR(vfs_save_dir(), "");
    size_t n = 99;
    uint8_t *data = vfs_read("music/menu.ogg", &n);
    CHECK(data != NULL);
    CHECK_INT(n, 4);
    if (data) CHECK_STR((char *)data, "tune");   /* NUL-terminated */
    free(data);
    data = vfs_read("empty.json", &n);
    CHECK(data != NULL);
    CHECK_INT(n, 0);
    free(data);
    CHECK(vfs_exists("music/menu.ogg"));
    CHECK(!vfs_exists("music/game.ogg"));
    CHECK(vfs_read("nothing.png", &n) == NULL);
}

void vfs_save_dir_is_separate(void) {
    const char *root = scratch_dir("vfs_save");
    char game[1100], save[1100], p[1200];
    snprintf(game, sizeof game, "%s/game", root);
    snprintf(save, sizeof save, "%s/save", root);
    snprintf(p, sizeof p, "%s/controls.json", game);
    write_file(p, "game");
    snprintf(p, sizeof p, "%s/controls.json", save);
    write_file(p, "save");
    stub_use_game_dir(game, save);
    size_t n;
    char *a = (char *)vfs_read("controls.json", &n), *b = (char *)vfs_read_save("controls.json", &n);
    CHECK_STR(a, "game");
    CHECK_STR(b, "save");
    free(a);
    free(b);
    stub_use_game_dir(game, "");
    CHECK(vfs_read_save("controls.json", &n) == NULL);
}

/* ---------------------------------------------------------- frame log */
void framelog_video_hash_sees_colours(void) {
    static uint32_t px[8 * 4];
    uint32_t h0 = framelog_video_hash(px, 8, 8, 4);
    CHECK(h0 != 0);
    CHECK_INT(framelog_video_hash(px, 8, 8, 4), h0);   /* a pure function */
    px[13] = 0x123456;
    uint32_t h1 = framelog_video_hash(px, 8, 8, 4);
    CHECK(h1 != h0);
    px[13] = 0xff123456;   /* the top byte doesn't count */
    CHECK_INT(framelog_video_hash(px, 8, 8, 4), h1);
    px[13] = 0;
    px[8 * 3 + 7] = 1;   /* the last pixel counts */
    CHECK(framelog_video_hash(px, 8, 8, 4) != h0);
    px[8 * 3 + 7] = 0;
    uint32_t h7 = framelog_video_hash(px, 8, 7, 4);
    px[7] = 0x10;   /* past the width: doesn't count */
    CHECK_INT(framelog_video_hash(px, 8, 7, 4), h7);
}

void framelog_data_hash_depends_on_bytes_and_length(void) {
    const uint8_t a[] = {1, 2, 3, 4}, b[] = {1, 2, 3, 5};
    CHECK(framelog_data_hash(a, 4) != framelog_data_hash(b, 4));
    CHECK(framelog_data_hash(a, 3) != framelog_data_hash(a, 4));
    CHECK_INT(framelog_data_hash(a, 4), framelog_data_hash(a, 4));
}
