/* The platform layer under the native game (game/platform/): video,
 * sound, CD music, input, time and files, on SDL3 and the shared host
 * modules (host/: frame scheduler, mixer, file lookup).
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SCREEN_W 640
#define SCREEN_H 480

/* ------------------------------------------------------------------ video */
/* Surfaces hold full-colour pixels, 0xTTRRGGBB: TT is how see-through the
 * pixel is, 0 opaque (the screen's pixels always are) .. 255 (PIXEL_CLEAR)
 * not drawn at all; in between, a keyed blit blends it with what's under it. */
#define PIXEL_CLEAR 0xff000000u
#define PICTURE_KEY 0xff00ffu   /* magenta: see-through in a picture */

typedef struct Surface {
    int w, h, pitch;     /* pitch: pixels from one row to the next */
    uint32_t *pixels;
} Surface;

extern Surface *g_front;   /* what's on screen */
extern Surface *g_back;    /* where everything is drawn; video_flip() shows it */

void video_init(void);
void video_shutdown(void);
Surface *surface_create(int w, int h);   /* black */
void surface_free(Surface *s);           /* NULL is fine */
/* Fill [l, r) x [t, b), clipped to the surface. */
void surface_fill(Surface *d, int l, int t, int r, int b, uint32_t rgb);
/* Copy the source rectangle [l, r) x [t, b) to (x, y), clipped to both
 * surfaces; if `keyed`, see-through pixels are skipped or blended. What's
 * drawn is opaque. */
void surface_blit(Surface *d, int x, int y, const Surface *s, int l, int t, int r, int b, bool keyed);
/* The same keyed, `opacity` 0..255, and darker clockwise from 12 o'clock
 * round the rectangle's middle, `wipe` (0..1) of the way round. */
/* The same keyed, `scale` times the size, the rectangle's middle at (cx, cy), `opacity` 0..255 (smooth). */
void surface_blit_scaled(Surface *d, double cx, double cy, const Surface *s, int l, int t, int r, int b, double scale,
                         int opacity);
void surface_blit_shaded(Surface *d, int x, int y, const Surface *s, int l, int t, int r, int b, int opacity, double wipe);
/* Show the back buffer (swap with the front). That ends the frame: at most
 * once per frame, and game_frame() returns right after it. */
void video_flip(void);
void video_frame_begin(void);         /* host side: a frame starts */
void video_present_if_dirty(void);    /* host side: show the front buffer if it changed */

/* Picture `name` of the game directory (a PNG) on a new surface: magenta
 * (#ff00ff) and pixels less than half opaque are see-through. NULL if it's
 * missing or broken (*missing tells which). */
Surface *png_load(const char *name, bool *missing);
/* Decode a PNG file in memory (png.c), any colour type and bit depth: w*h
 * colours 0xAARRGGBB (alpha 255 opaque .. 0 clear, from the alpha channel
 * or tRNS), rows top-down. NULL if it's broken; free() the result. */
uint32_t *png_decode(const uint8_t *buf, size_t n, int *w, int *h);

/* ------------------------------------------------------------------ sound */
/* A sound buffer: 8- or 16-bit PCM, mono or stereo. Returns -1 when out of voices. */
int voice_create(int channels, int bits, int freq, const uint8_t *samples, uint32_t bytes);
void voice_free(int v);
void voice_play(int v, bool loop);
void voice_stop(int v);
void voice_rewind(int v);

/* Music: music/<name>.ogg or .wav in the game directory, looping. */
bool music_exists(const char *name);
void music_audio_play(const char *name);   /* from the start; replaces the tune playing */
void music_audio_stop(void);

/* ------------------------------------------------------------------ input */
/* Keys, gamepads, typed characters and the mouse: fb/input.h (key_down,
 * pad_state, input_next) and fb/keys.h. */
#include "fb/input.h"
#include "fb/keys.h"

/* ------------------------------------------------------------------ online */
/* The connection to an online room (net_link.c; net.c uses it): a WebSocket
 * to `path` on the page's server, whose control messages the platform
 * handles (answering pings) and reports with net_on_room/settings/players/
 * start/closed; the lobby's messages to the room are text (JSON,
 * net_platform_send_text); binary messages go both ways (net_platform_send,
 * net_on_data). Only the web version has it. */
bool net_platform_available(void);
void net_platform_connect(const char *path);
void net_platform_send(const uint8_t *data, int n);
void net_platform_send_text(const char *text);
void net_platform_close(void);   /* no more net_on_*() calls after this */
/* The room code in the page's link (?salle=CODE), once; false if none. */
bool net_platform_take_link(char *code, int size);
void net_platform_copy_link(const char *code);   /* to the clipboard: the link that joins this room */
void net_platform_waiting(bool waiting);         /* show or hide "waiting for the other player" */
bool net_platform_link_shares(void);             /* net_platform_copy_link opens the phone's share menu */

/* ------------------------------------------------------------- the device */
void device_vibrate(int ms);              /* a phone's vibration; nothing elsewhere */
/* The menu is taking typed text (a password, a room code): on a touch
 * screen, the page offers a text field for the phone's keyboard. */
void device_text_entry(bool on);
/* The shot this device's player fires now (FIRE_*): the page's fire button shows it. */
enum { FIRE_HARPOON = 0, FIRE_LASER = 1 };
void device_fire_button(int fire);
/* A file was written in the save directory: the web version keeps it in the browser at once. */
void device_saved(void);

/* ------------------------------------------------------------------ system */
int32_t clock_ms(void);   /* CRT clock(): virtual milliseconds since startup (frames x 1000 / 60) */
void message_box(const char *text, const char *caption);
/* Files: vfs_read("logo.png", &size) and the rest of fb/vfs.h. */
#include "fb/vfs.h"
