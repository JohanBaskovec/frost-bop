/* The input the game sees, changed only by input_apply() at frame boundaries;
 * key names. */
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "fb/input.h"
#include "fb/keys.h"

static uint8_t keys[KEY_COUNT];
static PadState pads[INPUT_MAX_PADS];

#define QSIZE 256   /* a ring: holds QSIZE - 1 events; when full, new ones are dropped */
static InputEvent queue[QSIZE];
static unsigned qhead, qtail;

static void queue_put(InputEvent e) {
    /* merge mouse moves, as Windows does */
    if (e.type == EV_MOUSE_MOVE && qhead != qtail) {
        InputEvent *last = &queue[(qtail - 1) % QSIZE];
        if (last->type == EV_MOUSE_MOVE) {
            last->c = e.c;
            return;
        }
    }
    if ((qtail + 1) % QSIZE == qhead) return;
    queue[qtail] = e;
    qtail = (qtail + 1) % QSIZE;
}

bool input_next(InputEvent *e) {
    if (qhead == qtail) return false;
    *e = queue[qhead];
    qhead = (qhead + 1) % QSIZE;
    return true;
}

void input_reset(void) {
    memset(keys, 0, sizeof keys);
    memset(pads, 0, sizeof pads);
    qhead = qtail = 0;
}

bool key_down(int key) { return key > 0 && key < KEY_COUNT && keys[key]; }

const PadState *pad_state(int index) {
    return index >= 0 && index < INPUT_MAX_PADS && pads[index].connected ? &pads[index] : NULL;
}

void input_apply(const InputEvent *e) {
    switch (e->type) {
    case EV_KEY: {
        int down = e->b & 1;
        if (!e->a) break;
        keys[e->a] = (uint8_t)down;
        if (!down) break;
        /* the control characters these keys type */
        int ch = e->a == KEY_RETURN || e->a == KEY_KP_ENTER ? '\r' : e->a == KEY_BACKSPACE ? '\b'
               : e->a == KEY_ESCAPE ? 0x1b : 0;
        if (ch) queue_put((InputEvent){EV_CHAR, (uint8_t)ch, 0, 0});
        break;
    }
    case EV_CHAR:
    case EV_MOUSE_MOVE:
        queue_put(*e);
        break;
    case EV_MOUSE_BUTTON:
        if (e->a == 1 || e->a == 2) queue_put(*e);
        break;
    case EV_PAD:
        if (e->a < INPUT_MAX_PADS) {
            PadState *p = &pads[e->a];
            p->connected = (e->b & 0x8000) != 0;
            p->buttons = e->b & 0x7FFF;
            p->x = e->c & 0xFFFF;
            p->y = e->c >> 16;
        }
        break;
    default:
        break;
    }
}

/* ----------------------------------------------------------------- names */
static const struct { int key; const char *name; } names[] = {
    {KEY_RETURN, "Return"}, {KEY_ESCAPE, "Escape"}, {KEY_BACKSPACE, "Backspace"}, {KEY_TAB, "Tab"},
    {KEY_SPACE, "Space"}, {KEY_PAUSE, "Pause"}, {KEY_INSERT, "Insert"}, {KEY_HOME, "Home"},
    {KEY_PAGEUP, "PageUp"}, {KEY_DELETE, "Delete"}, {KEY_END, "End"}, {KEY_PAGEDOWN, "PageDown"},
    {KEY_RIGHT, "Right"}, {KEY_LEFT, "Left"}, {KEY_DOWN, "Down"}, {KEY_UP, "Up"}, {KEY_KP_ENTER, "Keypad Enter"},
    {KEY_LCTRL, "Left Ctrl"}, {KEY_LSHIFT, "Left Shift"}, {KEY_LALT, "Left Alt"}, {KEY_RCTRL, "Right Ctrl"},
    {KEY_RSHIFT, "Right Shift"}, {KEY_RALT, "Right Alt"},
};

const char *key_name(int key) {
    static char buf[KEY_COUNT][12];   /* the generated names: "A", "7", "F11", "Keypad 3" */
    if (key >= KEY_A && key <= KEY_Z) snprintf(buf[key], sizeof buf[key], "%c", 'A' + (key - KEY_A));
    else if (key >= KEY_1 && key <= KEY_0) snprintf(buf[key], sizeof buf[key], "%d", (key - KEY_1 + 1) % 10);
    else if (key >= KEY_F1 && key <= KEY_F12) snprintf(buf[key], sizeof buf[key], "F%d", key - KEY_F1 + 1);
    else if (key >= KEY_KP_1 && key <= KEY_KP_0) snprintf(buf[key], sizeof buf[key], "Keypad %d", (key - KEY_KP_1 + 1) % 10);
    else {
        for (size_t i = 0; i < sizeof names / sizeof *names; i++)
            if (names[i].key == key) return names[i].name;
        return NULL;
    }
    return buf[key];
}

static bool same_name(const char *a, const char *b) {
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    return *a == *b;
}

int key_from_name(const char *name) {
    for (int key = 1; key < KEY_COUNT; key++) {
        const char *n = key_name(key);
        if (n && same_name(n, name)) return key;
    }
    return KEY_NONE;
}
