/* Drawing: everything goes to the back buffer (640x480, full colour),
 * which gfx_flip() shows. */
#include "game.h"


/* Clear the back buffer to black. */
void gfx_clear(void) { surface_fill(g_back, 0, 0, g_back->w, g_back->h, 0); }

/* Show the back buffer. */
void gfx_flip(void) {
    g_world.frame_count++;
    video_flip();
}

void gfx_fill_rect(int x, int y, int w, int h, uint32_t rgb) {
    surface_fill(g_back, x, y, x + w, y + h, rgb);
}

/* Copy a w x h block from (sx, sy) of a surface to (dx, dy). */
void gfx_blit(Surface *s, int sx, int sy, int w, int h, int dx, int dy, bool transparent) {
    if (s) surface_blit(g_back, dx, dy, s, sx, sy, sx + w, sy + h, transparent);
}

/* Source rectangle and on-screen box of a sprite frame. */
typedef struct { int left, top, right, bottom, x, y, w, h; } SpriteBox;

static SpriteBox sprite_box(const SpriteSheet *sheet, int frame, int x, int y) {
    const int16_t *r = sheet->rects[frame], *off = sheet->offsets[frame], *size = sheet->sizes[frame];
    return (SpriteBox){r[0], r[2], r[1], r[3], x + off[0], y + off[1], size[0], size[1]};
}

static void sprite_blit(const SpriteSheet *sheet, const SpriteBox *b, bool transparent) {
    if (sheet->surface) surface_blit(g_back, b->x, b->y, sheet->surface, b->left, b->top, b->right, b->bottom, transparent);
}

void sprite_mark_dirty(const SpriteSheet *sheet, int frame, int x, int y, int frames) {
    if (frame < 0 || frame >= sheet->frames) return;
    SpriteBox b = sprite_box(sheet, frame, x, y);
    for (int row = b.y >> 4; row <= (b.y + b.h - 1) >> 4; row++)
        for (int col = b.x >> 4; col <= (b.x + b.w - 1) >> 4; col++) dirty_mark(col, row, frames);
}

/* Draw a frame at (x, y), clipped to [clip_left, clip_right)
 * horizontally and to the screen vertically. */
void sprite_draw(const SpriteSheet *sheet, int frame, int x, int y, int clip_left, int clip_right, bool transparent) {
    if (frame < 0 || frame >= sheet->frames) return;
    SpriteBox b = sprite_box(sheet, frame, x, y);
    if (clip_right <= b.x || b.y >= SCREEN_H) return;
    if (b.x + b.w < clip_left || b.y + b.h < 0) return;
    if (b.y < 0) {
        b.top -= b.y;
        b.y = 0;
    }
    if (b.y + b.h > SCREEN_H) b.bottom += SCREEN_H - b.y - b.h;
    if (clip_left > b.x) {
        b.left += clip_left - b.x;
        b.x = clip_left;
    }
    if (b.x + b.w > clip_right) b.right += clip_right - b.w - b.x;
    sprite_blit(sheet, &b, transparent);
}

/* The same, clipped to a rectangle. */
void sprite_draw_clipped(const SpriteSheet *sheet, int frame, int x, int y, int clip_left, int clip_right, int clip_top,
                         int clip_bottom, bool transparent) {
    if (frame < 0 || frame >= sheet->frames) return;
    SpriteBox b = sprite_box(sheet, frame, x, y);
    if (clip_right <= b.x || clip_bottom <= b.y) return;
    if (b.x + b.w < clip_left || b.y + b.h < clip_top) return;
    if (clip_top > b.y) {
        b.top += clip_top - b.y;
        b.y = clip_top;
    }
    if (b.y + b.h > clip_bottom) b.bottom += clip_bottom - b.y - b.h;
    if (clip_left > b.x) {
        b.left += clip_left - b.x;
        b.x = clip_left;
    }
    if (b.x + b.w > clip_right) b.right += clip_right - b.x - b.w;
    sprite_blit(sheet, &b, transparent);
}

void sprite_draw_shaded(const SpriteSheet *sheet, int frame, int x, int y, int opacity, double wipe) {
    if (frame < 0 || frame >= sheet->frames || !sheet->surface) return;
    SpriteBox b = sprite_box(sheet, frame, x, y);
    surface_blit_shaded(g_back, b.x, b.y, sheet->surface, b.left, b.top, b.right, b.bottom, opacity, wipe);
}

void sprite_draw_scaled(const SpriteSheet *sheet, int frame, int x, int y, double dx, double dy, double scale, int opacity) {
    if (frame < 0 || frame >= sheet->frames || !sheet->surface) return;
    SpriteBox b = sprite_box(sheet, frame, x, y);
    surface_blit_scaled(g_back, b.x + (b.right - b.left) / 2.0 + dx, b.y + (b.bottom - b.top) / 2.0 + dy, sheet->surface, b.left,
                        b.top, b.right, b.bottom, scale, opacity);
}

/* Draw a string in the game font (12 pixels per character),
 * marking the cells under it dirty for 3 frames. Only '!'..'Z' have glyphs. */
void text_draw(const char *s, int x, int y, int flags) {
    int width = (int)strlen(s) * 12;
    if (flags & TEXT_CENTRE) x -= width >> 1;
    int cx = x >> 4, cy = y >> 4;
    int cols = (width >> 4) + 2;
    for (int row = 0; row < 2; row++)
        for (int col = 0; col < cols; col++)
            dirty_mark(cx + col, cy + row, 3);
    x += 8;
    y += 14;
    for (; *s; s++, x += 12) {
        signed char ch = (signed char)*s;
        if (ch < '!' || ch > 'Z') continue;
        int frame = FONT_FRAME(ch);
        if (frame != -1) sprite_draw(g_font, frame, x, y, 0, SCREEN_W, true);
    }
}


/* ------------------------------------------------------------ transitions */

Step screen_transition(Transition *t) {
    enum { SLIDING, BLACK_1, BLACK_2, OVER };
    switch (t->phase) {
    case SLIDING:
        pump_messages();
        surface_blit(g_back, 0, 8, g_front, 0, 0, SCREEN_W, SCREEN_H - 8, false);
        t->step += 8;
        gfx_fill_rect(0, 0, SCREEN_W, t->step, 0);
        if (t->step >= SCREEN_H) t->phase = BLACK_1;
        gfx_flip();
        return STEP_WAIT;
    case BLACK_1:
    case BLACK_2:
        gfx_clear();
        gfx_flip();
        t->phase++;
        return STEP_WAIT;
    default:
        *t = (Transition){0};
        return STEP_DONE;
    }
}

/* ------------------------------------------------------------------ tiles */
/* Tile sets are 640-pixel-wide pictures of 16x16 tiles, 40 per row. */
static void tile_blit(int tile, Surface *tileset, int x, int y, int clip_left, int clip_right, bool transparent) {
    int sx = (tile % 40) << 4, sy = (tile / 40) << 4;
    int left = sx, top = sy, right = sx + 16, bottom = sy + 16;
    if (x < clip_left) {
        left += clip_left - x;
        x = clip_left;
    }
    if (x + 16 > clip_right) right += clip_right - x - 16;
    if (y < 0) {
        top -= y;
        y = 0;
    }
    if (y + 16 > SCREEN_H) bottom += SCREEN_H - 16 - y;
    if (tileset) surface_blit(g_back, x, y, tileset, left, top, right, bottom, transparent);
}

/* Draw map cell (col, row) of a row-major map at (x, y), with the cell
 * translated through a table. Transparent drawing skips tile 0. */
void tile_draw_mapped(const uint16_t *map, const int16_t *table, int width, int col, int row, int clip_left,
                      int clip_right, Surface *tileset, int x, int y, bool transparent) {
    if (x >= clip_right || y >= SCREEN_H) return;
    int cell = map[width * row + col] & 0x3FFF;
    int tile = (uint16_t)table[cell];
    if (transparent && tile == 0) return;
    tile_blit(tile, tileset, x, y, clip_left, clip_right, transparent);
}
