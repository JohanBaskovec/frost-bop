/* Host platform layer (SDL3): window, presentation, input collection, time.
 * Nothing here is visible to the game directly: input goes through frame.c. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "fb/input.h"

#define FB_SCREEN_W 640
#define FB_SCREEN_H 480

union SDL_Event;

bool plat_init(void);
void plat_shutdown(void);

/* An SDL event: window handling here, input into a pending list. False
 * when the window was closed. */
bool plat_event(const union SDL_Event *e);
/* A key (KEY_*) pressed or let go other than on the keyboard (the web
 * version's on-screen buttons): pending input like the rest. */
void plat_queue_key(int key, bool down);
void plat_queue_char(int ch);   /* a typed character (Latin-1), likewise (the page's text field) */
/* Take the pending input (plus gamepad changes) collected since the last call. */
int plat_take_input(InputEvent *out, int max);

/* Show a frame: w x h colours 0x00RRGGBB, rows `pitch` pixels apart. */
void plat_present(const uint32_t *pixels, int pitch, int w, int h);

uint64_t plat_ticks_ns(void);   /* host time; never pass it to the game */
void plat_sleep_ns(uint64_t ns);
