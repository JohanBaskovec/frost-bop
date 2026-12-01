
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fb/frame.h"
#include "fb/framelog.h"
#include "fb/platform.h"
#include "fb/vfs.h"
#include "platform.h"

Surface *g_front, *g_back;

static bool dirty;     /* the front buffer changed since it was last shown */
static bool flipped;   /* this frame has flipped */

/* ---------------------------------------------------------------- surfaces */
Surface *surface_create(int w, int h) {
    Surface *s = calloc(1, sizeof *s);
    s->w = w;
    s->h = h;
    s->pitch = w;
    s->pixels = calloc((size_t)w * (size_t)h, sizeof *s->pixels);
    return s;
}

void surface_free(Surface *s) {
    if (!s) return;
    free(s->pixels);
    free(s);
}

static void modified(const Surface *s) {
    if (s == g_front) dirty = true;
}

/* Clip a w x h rectangle at (dx, dy) from (sx, sy) against both surfaces. */
static bool clip(const Surface *d, const Surface *s, int *dx, int *dy, int *sx, int *sy, int *w, int *h) {
    if (*dx < 0) { *sx -= *dx; *w += *dx; *dx = 0; }
    if (*dy < 0) { *sy -= *dy; *h += *dy; *dy = 0; }
    if (*sx < 0) { *dx -= *sx; *w += *sx; *sx = 0; }
    if (*sy < 0) { *dy -= *sy; *h += *sy; *sy = 0; }
    if (*dx + *w > d->w) *w = d->w - *dx;
    if (*dy + *h > d->h) *h = d->h - *dy;
    if (s) {
        if (*sx + *w > s->w) *w = s->w - *sx;
        if (*sy + *h > s->h) *h = s->h - *sy;
    }
    return *w > 0 && *h > 0;
}

void surface_fill(Surface *d, int l, int t, int r, int b, uint32_t rgb) {
    int x = l, y = t, w = r - l, h = b - t, sx = 0, sy = 0;
    if (!clip(d, NULL, &x, &y, &sx, &sy, &w, &h)) return;
    rgb &= 0xffffff;
    for (int row = 0; row < h; row++) {
        uint32_t *dst = d->pixels + (size_t)(y + row) * d->pitch + x;
        for (int i = 0; i < w; i++) dst[i] = rgb;
    }
    modified(d);
}

/* `src` (TT not 0 or 255) over `dst`. */
static uint32_t blend(uint32_t dst, uint32_t src) {
    uint32_t a = 255 - (src >> 24), out = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        uint32_t s = src >> shift & 0xff, d = dst >> shift & 0xff;
        out |= (s * a + d * (255 - a) + 127) / 255 << shift;
    }
    return out;
}

void surface_blit(Surface *d, int x, int y, const Surface *s, int l, int t, int r, int b, bool keyed) {
    int sx = l, sy = t, w = r - l, h = b - t;
    if (!clip(d, s, &x, &y, &sx, &sy, &w, &h)) return;
    for (int row = 0; row < h; row++) {
        uint32_t *dst = d->pixels + (size_t)(y + row) * d->pitch + x;
        const uint32_t *src = s->pixels + (size_t)(sy + row) * s->pitch + sx;
        if (keyed) {
            for (int i = 0; i < w; i++) {
                uint32_t see_through = src[i] >> 24;
                if (see_through == 0) dst[i] = src[i];
                else if (see_through != 255) dst[i] = blend(dst[i], src[i]);
            }
        } else {
            memmove(dst, src, (size_t)w * sizeof *dst);
            for (int i = 0; i < w; i++) dst[i] &= 0xffffff;   /* drawn: no longer see-through */
        }
    }
    modified(d);
}

/* A keyed blit with two effects: everything `opacity` (0 not drawn .. 255
 * as usual), and the part of a clock face around the rectangle's middle,
 * clockwise from 12 to `wipe` of the way round (0 .. 1), darker. */
void surface_blit_shaded(Surface *d, int x, int y, const Surface *s, int l, int t, int r, int b, int opacity, double wipe) {
    double cx = (l + r) / 2.0, cy = (t + b) / 2.0;
    int sx = l, sy = t, w = r - l, h = b - t;
    if (opacity <= 0 || !clip(d, s, &x, &y, &sx, &sy, &w, &h)) return;
    if (opacity > 255) opacity = 255;
    for (int row = 0; row < h; row++) {
        uint32_t *dst = d->pixels + (size_t)(y + row) * d->pitch + x;
        const uint32_t *src = s->pixels + (size_t)(sy + row) * s->pitch + sx;
        for (int i = 0; i < w; i++) {
            uint32_t px = src[i], see_through = px >> 24;
            if (see_through == 255) continue;
            if (wipe > 0) {
                double dx = sx + i + 0.5 - cx, dy = sy + row + 0.5 - cy;
                double turn = atan2(dx, -dy) / (2 * M_PI);   /* clockwise from 12: -0.5 .. 0.5 */
                if (turn < 0) turn += 1;
                if (turn < wipe) {
                    uint32_t dark = 0;
                    for (int shift = 0; shift < 24; shift += 8) dark |= (px >> shift & 0xff) * 90 / 256 << shift;
                    px = dark;
                }
            }
            uint32_t alpha = (255 - see_through) * (uint32_t)opacity / 255;
            if (alpha == 255) dst[i] = px & 0xffffff;
            else if (alpha) dst[i] = blend(dst[i], (px & 0xffffff) | (255 - alpha) << 24);
        }
    }
    modified(d);
}

/* ------------------------------------------------------------------ screen */
void video_present_if_dirty(void) {
    if (!dirty || !g_front || !frame_should_present()) return;
    plat_present(g_front->pixels, g_front->pitch, g_front->w, g_front->h);
    dirty = false;
}

void video_frame_begin(void) { flipped = false; }

void video_init(void) {
    g_front = surface_create(SCREEN_W, SCREEN_H);
    g_back = surface_create(SCREEN_W, SCREEN_H);
}

void video_shutdown(void) {
    surface_free(g_back);
    surface_free(g_front);
    g_front = g_back = NULL;
}

void video_flip(void) {
    /* A flip ends the frame: the game must return from game_frame() right after it. */
    assert(!flipped && "two flips in one frame");
    flipped = true;
    uint32_t *t = g_front->pixels;
    g_front->pixels = g_back->pixels;
    g_back->pixels = t;
    dirty = true;
}

uint32_t video_hash(void) {
    if (!g_front) return 0;
    return framelog_video_hash(g_front->pixels, g_front->pitch, g_front->w, g_front->h);
}

/* The screen as a 24-bit BMP (FB_SCREENSHOT). */
void video_screenshot(const char *path) {
    if (!g_front) return;
    const Surface *p = g_front;
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "fb: cannot write %s\n", path);
        return;
    }
    uint32_t row = (uint32_t)(p->w * 3 + 3) & ~3u, size = 54 + row * (uint32_t)p->h;
    uint8_t h[54] = {'B', 'M'};
    uint32_t fields[] = {size, 0, 54, 40, (uint32_t)p->w, (uint32_t)p->h};
    memcpy(h + 2, fields, sizeof fields);
    h[26] = 1;
    h[28] = 24;
    fwrite(h, 1, 54, f);
    uint8_t line[SCREEN_W * 3 + 4] = {0};
    for (int y = p->h - 1; y >= 0; y--) {
        const uint32_t *src = p->pixels + (size_t)y * p->pitch;
        for (int x = 0; x < p->w && x < SCREEN_W; x++) {
            uint32_t c = src[x];
            line[3 * x] = (uint8_t)c;
            line[3 * x + 1] = (uint8_t)(c >> 8);
            line[3 * x + 2] = (uint8_t)(c >> 16);
        }
        fwrite(line, 1, row, f);
    }
    fclose(f);
}

/* ---------------------------------------------------------------- pictures */
Surface *png_load(const char *name, bool *missing) {
    size_t n;
    uint8_t *buf = vfs_read(name, &n);
    *missing = !buf;
    if (!buf) return NULL;
    int w = 0, h = 0;
    uint32_t *argb = png_decode(buf, n, &w, &h);
    free(buf);
    if (!argb) return NULL;
    Surface *s = surface_create(w, h);
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
        uint32_t rgb = argb[i] & 0xffffff, alpha = argb[i] >> 24;
        s->pixels[i] = rgb == PICTURE_KEY ? rgb | PIXEL_CLEAR : rgb | (255 - alpha) << 24;
    }
    free(argb);
    return s;
}
