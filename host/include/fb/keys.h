/* Keyboard keys, by position: USB HID usage numbers (the same as SDL's
 * scancodes), so a key is the same wherever the keyboard layout puts its
 * letter. Names as SDL spells them ("Left", "Right Shift", "A", "Keypad Enter"). */
#pragma once

enum {
    KEY_NONE = 0,
    KEY_A = 4, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O,
    KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z,
    KEY_1 = 30, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_0,
    KEY_RETURN = 40, KEY_ESCAPE = 41, KEY_BACKSPACE = 42, KEY_TAB = 43, KEY_SPACE = 44,
    KEY_F1 = 58, KEY_F12 = 69,
    KEY_PAUSE = 72, KEY_INSERT = 73, KEY_HOME = 74, KEY_PAGEUP = 75, KEY_DELETE = 76, KEY_END = 77,
    KEY_PAGEDOWN = 78, KEY_RIGHT = 79, KEY_LEFT = 80, KEY_DOWN = 81, KEY_UP = 82,
    KEY_KP_ENTER = 88, KEY_KP_1 = 89, KEY_KP_9 = 97, KEY_KP_0 = 98,
    KEY_LCTRL = 224, KEY_LSHIFT = 225, KEY_LALT = 226, KEY_RCTRL = 228, KEY_RSHIFT = 229, KEY_RALT = 230,
    KEY_COUNT = 256
};

/* A key's name, or NULL for one the game doesn't know. */
const char *key_name(int key);
/* The key with that name (any case), or KEY_NONE. */
int key_from_name(const char *name);
