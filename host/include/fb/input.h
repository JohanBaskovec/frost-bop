/* The input the game sees. The host collects InputEvents at any time, but
 * they only reach the game at frame boundaries (frame.c), in a fixed order,
 * so a recorded event list reproduces a run exactly. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    EV_KEY = 1,        /* a = key (KEY_*, fb/keys.h), b = bit0 down, bit1 auto-repeat */
    EV_CHAR,           /* a = typed character (Latin-1) */
    EV_MOUSE_MOVE,     /* c = x | y << 16 (screen pixels) */
    EV_MOUSE_BUTTON,   /* a = 1 left / 2 right, b = down, c = x | y << 16 */
    EV_PAD,            /* a = index, b = buttons | connected << 15, c = x | y << 16 (0..65535) */
};

typedef struct {
    uint8_t type, a;
    uint16_t b;
    uint32_t c;
} InputEvent;

#define INPUT_MAX_PADS 4
typedef struct { int connected; uint32_t x, y, buttons; } PadState;

/* Apply one event (at a frame boundary): keys and pads change at once;
 * characters and the mouse go into a queue the game reads in order. Return,
 * Backspace and Escape (also when auto-repeated) type a character too, as
 * Windows' TranslateMessage did. */
void input_apply(const InputEvent *e);
void input_reset(void);                      /* nothing held, the queue empty */

bool key_down(int key);                      /* KEY_* */
const PadState *pad_state(int index);        /* NULL if there's no gamepad `index` */
/* The next character or mouse event (EV_CHAR, EV_MOUSE_MOVE, EV_MOUSE_BUTTON),
 * oldest first; false when there's none. Consecutive mouse moves are merged. */
bool input_next(InputEvent *e);
