/* Player input: keyboard and gamepads, as a bit mask of INPUT_*. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"
#include "json.h"

enum { PLAYERS = 3, KEYS_PER_ACTION = 2 };

/* The keys for each player and action, [player][action]: player 1 the arrows,
 * Space to fire, Return; player 2 E S D F and Shift; "player 3" only O and P,
 * leftovers of a 4-player mode that the cheat uses (more lives, skip the
 * level). Escape for everyone. controls.json can change players 1 and 2. */
static uint8_t keys[PLAYERS][INPUT_ACTIONS][KEYS_PER_ACTION] = {
    {{KEY_LEFT}, {KEY_RIGHT}, {KEY_UP}, {KEY_DOWN}, {KEY_SPACE}, {KEY_RETURN, KEY_KP_ENTER}, {KEY_ESCAPE}},
    {{KEY_S}, {KEY_F}, {KEY_E}, {KEY_D}, {KEY_LSHIFT, KEY_RSHIFT}, {0}, {KEY_ESCAPE}},
    {{0}, {0}, {0}, {0}, {KEY_O}, {KEY_P}, {KEY_ESCAPE}},
};
static const char *const action_names[INPUT_ACTIONS] = {"left", "right", "up", "down", "fire", "enter", "escape"};

static void input_bind(int player, int action, const uint8_t new_keys[2]) {
    keys[player][action][0] = new_keys[0];
    keys[player][action][1] = new_keys[1];
}

/* What player `player` (0..2) is pressing on this computer (INPUT_* bits):
 * their keys, and gamepad number `player` if there is one (stick or d-pad,
 * any button fires). */
uint8_t input_read_local(int player) {
    uint8_t bits = 0;
    const PadState *pad = pad_state(player);
    if (pad) {
        if (pad->x < 0x3fff) bits |= INPUT_LEFT;
        if (pad->x > 0xc000) bits |= INPUT_RIGHT;
        if (pad->y < 0x3fff) bits |= INPUT_UP;
        if (pad->y > 0xc000) bits |= INPUT_DOWN;
        if (pad->buttons) bits |= INPUT_FIRE;
    }
    if (player < 0 || player >= PLAYERS) return bits;
    for (int action = 0; action < INPUT_ACTIONS; action++)
        for (int k = 0; k < KEYS_PER_ACTION; k++)
            if (key_down(keys[player][action][k])) bits |= (uint8_t)(1 << action);
    return bits;
}

uint8_t input_read(int player) {
    if (net_playing()) return net_input(player);   /* 0 for player 2: no cheat online */
    return input_read_local(player);
}

/* ------------------------------------------------------------ controls.json */
/* The save directory's controls.json changes players 1 and 2's keys:
 *
 *   {"player1": {"fire": "Left Ctrl", "enter": ["Return", "Keypad Enter"]},
 *    "player2": {"left": "J", "right": "L", "up": "I", "down": "K"}}
 *
 * An action takes a key name (keys.h: "A", "7", "F1", "Space", "Left Shift",
 * "Keypad 3", ...), a list of up to two, or null for none. Actions left out
 * keep their keys. Mistakes are reported, and that entry is ignored. */
#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
static void controls_error(char *first, size_t size, const char *fmt, ...) {
    char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    fprintf(stderr, "fb: controls.json: %s\n", msg);
    if (!*first) snprintf(first, size, "%s", msg);
}

static void controls_player(int player, const Json *obj, const char *pname, char *first, size_t size) {
    if (obj->type != JSON_OBJECT) {
        controls_error(first, size, "'%s' must be an object {\"left\": \"S\", ...}", pname);
        return;
    }
    for (int i = 0; i < obj->count; i++) {
        const char *aname = obj->keys[i];
        int action = 0;
        while (action < INPUT_ACTIONS && strcmp(action_names[action], aname)) action++;
        if (action == INPUT_ACTIONS) {
            controls_error(first, size, "%s: unknown action '%s' (left right up down fire enter escape)", pname, aname);
            continue;
        }
        const Json *v = obj->items[i];
        int n = v->type == JSON_ARRAY ? v->count : v->type == JSON_NULL ? 0 : 1;
        uint8_t k[KEYS_PER_ACTION] = {KEY_NONE, KEY_NONE};
        bool ok = n <= KEYS_PER_ACTION;
        for (int j = 0; j < n && ok; j++) {
            const char *name = json_string(v->type == JSON_ARRAY ? json_at(v, j) : v);
            int key = name ? key_from_name(name) : KEY_NONE;
            if (key == KEY_NONE) {
                controls_error(first, size, "%s.%s: unknown key \"%s\"", pname, aname,
                               name ? name : "(not a string)");
                ok = false;
            }
            k[j] = (uint8_t)key;
        }
        if (n > KEYS_PER_ACTION) controls_error(first, size, "%s.%s: at most two keys", pname, aname);
        if (ok) input_bind(player, action, k);
    }
}

void controls_load(void) {
    size_t n;
    char *text = (char *)vfs_read_save("controls.json", &n);
    if (!text) return;
    char error[160] = "", first[200] = "";
    Json *j = json_parse(text, n, error, sizeof error);
    free(text);
    if (!j || j->type != JSON_OBJECT) {
        controls_error(first, sizeof first, "%s", j ? "expected an object {\"player1\": ...}" : error);
    } else {
        for (int i = 0; i < j->count; i++) {
            if (!strcmp(j->keys[i], "player1")) controls_player(0, j->items[i], "player1", first, sizeof first);
            else if (!strcmp(j->keys[i], "player2")) controls_player(1, j->items[i], "player2", first, sizeof first);
            else controls_error(first, sizeof first, "unknown entry '%s' (player1, player2)", j->keys[i]);
        }
    }
    json_free(j);
    if (*first) {
        char msg[400];
        snprintf(msg, sizeof msg, "%s/controls.json: %s\n\nThe other controls work.", vfs_save_dir(), first);
        message_box(msg, "Frost Bop: controls.json");
    }
}
