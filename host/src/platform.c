/* SDL3 platform layer: the window, presenting frames, collecting input. SDL
 * runs the program's loop (SDL_App* callbacks in game/platform/system.c). */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fb/host.h"
#include "fb/platform.h"

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;   /* the screen, 640x480 */
static SDL_Texture *sharp;     /* FB_SCALE_MODE sharp: the screen at sharp_k times its size */
static int sharp_k;
static enum { SCALE_SHARP, SCALE_INTEGER, SCALE_NEAREST } scale_mode;
static bool presented;         /* `frame` holds a picture */
static uint32_t frame[FB_SCREEN_W * FB_SCREEN_H];
#define MAX_PADS INPUT_MAX_PADS
static SDL_Gamepad *pads[MAX_PADS];
static PadState pad_sent[MAX_PADS];     /* last state handed to the game */

#define MAX_PENDING 1024
static InputEvent pending[MAX_PENDING];
static int npending;

bool plat_init(void) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "fb: SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    const char *env = getenv("FB_SCALE");
    int scale = env ? atoi(env) : 2;
    if (scale < 1) scale = 1;
    window = SDL_CreateWindow("Frost Bop", FB_SCREEN_W * scale, FB_SCREEN_H * scale, SDL_WINDOW_RESIZABLE);
    renderer = window ? SDL_CreateRenderer(window, NULL) : NULL;
    if (!renderer) {
        fprintf(stderr, "fb: cannot create window/renderer: %s\n", SDL_GetError());
        return false;
    }
    /* Scaling the 640x480 picture to the window (FB_SCALE_MODE): "sharp"
     * (the default) makes every pixel the same size, blending only at their
     * edges; "integer" only scales by whole numbers (with borders);
     * "nearest" stretches as is (uneven pixels at most sizes). */
    const char *mode = getenv("FB_SCALE_MODE");
    if (!mode) mode = "sharp";
    scale_mode = !strcmp(mode, "integer") ? SCALE_INTEGER : !strcmp(mode, "nearest") ? SCALE_NEAREST : SCALE_SHARP;
    SDL_SetRenderLogicalPresentation(renderer, FB_SCREEN_W, FB_SCREEN_H,
                                     scale_mode == SCALE_INTEGER ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
                                                                 : SDL_LOGICAL_PRESENTATION_LETTERBOX);
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                FB_SCREEN_W, FB_SCREEN_H);
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    SDL_StartTextInput(window);
    SDL_HideCursor();
    return true;
}

void plat_shutdown(void) {
    for (int i = 0; i < MAX_PADS; i++)
        if (pads[i]) SDL_CloseGamepad(pads[i]);
    SDL_DestroyTexture(sharp);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
}

uint64_t plat_ticks_ns(void) { return SDL_GetTicksNS(); }
void plat_sleep_ns(uint64_t ns) { SDL_DelayPrecise(ns); }

/* The whole number of times the window's pixels fit the screen, rounded up. */
static int sharp_factor(void) {
    int w = 0, h = 0;
    SDL_GetCurrentRenderOutputSize(renderer, &w, &h);
    float fit = SDL_min((float)w / FB_SCREEN_W, (float)h / FB_SCREEN_H);
    int k = (int)SDL_ceilf(fit - 0.001f);
    return SDL_clamp(k, 1, 8);
}

/* Show `frame` again (also after the window was resized or uncovered). */
static void redraw(void) {
    if (!presented) return;
    SDL_Texture *shown = texture;
    if (scale_mode == SCALE_SHARP) {
        int k = sharp_factor();
        if (k != sharp_k) {
            SDL_DestroyTexture(sharp);
            sharp = k > 1 ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET,
                                              FB_SCREEN_W * k, FB_SCREEN_H * k)
                          : NULL;
            if (sharp) SDL_SetTextureScaleMode(sharp, SDL_SCALEMODE_LINEAR);
            sharp_k = k;
        }
        if (sharp && SDL_SetRenderTarget(renderer, sharp)) {
            SDL_RenderTexture(renderer, texture, NULL, NULL);   /* whole pixels, nearest */
            SDL_SetRenderTarget(renderer, NULL);
            shown = sharp;
        }
    }
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_RenderTexture(renderer, shown, NULL, NULL);
    SDL_RenderPresent(renderer);
}

void plat_present(const uint32_t *pixels, int pitch, int w, int h) {
    if (w > FB_SCREEN_W) w = FB_SCREEN_W;
    if (h > FB_SCREEN_H) h = FB_SCREEN_H;
    for (int y = 0; y < h; y++) memcpy(frame + y * FB_SCREEN_W, pixels + (size_t)y * pitch, (size_t)w * sizeof *frame);
    SDL_UpdateTexture(texture, NULL, frame, FB_SCREEN_W * 4);
    presented = true;
    redraw();
}

/* ------------------------------------------------------------------ input */
static void add(uint8_t type, uint8_t a, uint16_t b, uint32_t c) {
    /* coalesce mouse moves, like Windows does */
    if (type == EV_MOUSE_MOVE && npending && pending[npending - 1].type == EV_MOUSE_MOVE) {
        pending[npending - 1].c = c;
        return;
    }
    if (npending == MAX_PENDING) return;  /* full: drop */
    pending[npending++] = (InputEvent){type, a, b, c};
}

static uint32_t mouse_position(float wx, float wy) {
    float x = wx, y = wy;
    SDL_RenderCoordinatesFromWindow(renderer, wx, wy, &x, &y);
    int ix = (int)x, iy = (int)y;
    if (ix < 0) ix = 0;
    if (iy < 0) iy = 0;
    if (ix >= FB_SCREEN_W) ix = FB_SCREEN_W - 1;
    if (iy >= FB_SCREEN_H) iy = FB_SCREEN_H - 1;
    return (uint32_t)ix | ((uint32_t)iy << 16);
}

static void pad_added(SDL_JoystickID id) {
    for (int i = 0; i < MAX_PADS; i++)
        if (!pads[i]) { pads[i] = SDL_OpenGamepad(id); return; }
}

static void pad_removed(SDL_JoystickID id) {
    for (int i = 0; i < MAX_PADS; i++)
        if (pads[i] && SDL_GetGamepadID(pads[i]) == id) { SDL_CloseGamepad(pads[i]); pads[i] = NULL; }
}

static PadState pad_read(int index) {
    PadState p = {0};
    SDL_Gamepad *g = pads[index];
    if (!g) return p;
    int ax = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), ay = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
    if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) ax = -32768;
    if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) ax = 32767;
    if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_UP)) ay = -32768;
    if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) ay = 32767;
    p.connected = 1;
    p.x = (uint32_t)(ax + 32768);
    p.y = (uint32_t)(ay + 32768);
    p.buttons = (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_SOUTH) ? 1u : 0) |
                (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_EAST) ? 2u : 0) |
                (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_WEST) ? 4u : 0) |
                (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_NORTH) ? 8u : 0);
    return p;
}

void plat_queue_key(int key, bool down) {
    if (key > 0 && key < 256) add(EV_KEY, (uint8_t)key, (uint16_t)(down ? 1 : 0), 0);
}

void plat_queue_char(int ch) {
    if (ch > 0 && ch < 256) add(EV_CHAR, (uint8_t)ch, 0, 0);
}

int plat_take_input(InputEvent *out, int max) {
    for (int i = 0; i < MAX_PADS; i++) {
        PadState p = pad_read(i);
        if (memcmp(&p, &pad_sent[i], sizeof p) == 0) continue;
        pad_sent[i] = p;
        add(EV_PAD, (uint8_t)i, (uint16_t)(p.buttons & 0x7FFF) | (p.connected ? 0x8000u : 0), p.x | p.y << 16);
    }
    int n = npending < max ? npending : max;
    memcpy(out, pending, sizeof *out * (size_t)n);
    npending = 0;
    return n;
}

bool plat_event(const SDL_Event *e) {
    switch (e->type) {
    case SDL_EVENT_QUIT: return false;
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: redraw(); break;
    case SDL_EVENT_GAMEPAD_ADDED: pad_added(e->gdevice.which); break;
    case SDL_EVENT_GAMEPAD_REMOVED: pad_removed(e->gdevice.which); break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        int down = e->type == SDL_EVENT_KEY_DOWN;
        if (down && e->key.scancode == SDL_SCANCODE_RETURN && (e->key.mod & SDL_KMOD_ALT)) {
            SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN));
            break;
        }
        if (e->key.scancode > 0 && e->key.scancode < 256)   /* (KEY_* are SDL scancodes) */
            add(EV_KEY, (uint8_t)e->key.scancode, (uint16_t)(down | (e->key.repeat ? 2 : 0)), 0);
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        for (const unsigned char *p = (const unsigned char *)e->text.text; *p; p++)
            if (*p >= 0x20 && *p < 0x80) add(EV_CHAR, *p, 0, 0);
        break;
    case SDL_EVENT_MOUSE_MOTION: add(EV_MOUSE_MOVE, 0, 0, mouse_position(e->motion.x, e->motion.y)); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        int down = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        int b = e->button.button == SDL_BUTTON_LEFT ? 1 : e->button.button == SDL_BUTTON_RIGHT ? 2 : 0;
        if (b) add(EV_MOUSE_BUTTON, (uint8_t)b, (uint16_t)down, mouse_position(e->button.x, e->button.y));
        break;
    }
    default: break;
    }
    return true;
}
