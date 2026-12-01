/* Loading maps (JSON) and pictures (PNG, which become surfaces) from the
 * game directory. A missing or broken file stops the game with a message. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fb/host.h"
#include "game.h"
#include "json.h"

/* Stop the game: a data file is missing. */
FB_NORETURN static void missing(const char *name) {
    char msg[0x500];
    snprintf(msg, sizeof msg, "%s is missing from the game directory (%s).", name, vfs_game_dir());
    message_box(msg, "Frost Bop: missing file");
    fb_exit(1);
}

/* A map, <name>.json: {"width": 40, "height": h, "background": [[cell, ...],
 * ...], "foreground": [...] (optional)}, h >= 30 rows of 40 cells (the screen
 * and more), whose cells are tiles 0 .. tiles - 1, turned into the game's map
 * layout (game.h). */
static uint8_t *map_from_json(const char *name, int tiles) {
    size_t n;
    char *text = (char *)vfs_read(name, &n);
    if (!text) missing(name);
    char error[200] = "can't read the file";
    Json *j = json_parse(text, n, error, sizeof error);
    free(text);
    long w = json_int(json_get(j, "width"), -1), h = json_int(json_get(j, "height"), -1);
    const Json *layers[2] = {json_get(j, "background"), json_get(j, "foreground")};
    bool bad = !j;   /* (error holds the parser's message) */
    /* The game draws and animates the screen's 40 x 30 cells straight from the map. */
    if (!bad && (w != DIRTY_W || h < DIRTY_H || h > 1024)) {
        snprintf(error, sizeof error, "'width' must be %d and 'height' a whole number from %d to 1024 (the screen is %d x %d tiles)",
                 DIRTY_W, DIRTY_H, DIRTY_W, DIRTY_H);
        bad = true;
    }
    if (!bad && !layers[0]) {
        snprintf(error, sizeof error, "'background' is missing");
        bad = true;
    }
    for (int l = 0; l < 2 && !bad && layers[l]; l++) {
        bad = layers[l]->type != JSON_ARRAY || layers[l]->count != h;
        for (int r = 0; r < h && !bad; r++) {
            const Json *row = json_at(layers[l], r);
            bad = row->type != JSON_ARRAY || row->count != w;
            for (int c = 0; c < w && !bad; c++) bad = json_int(json_at(row, c), -1) < 0 || json_int(json_at(row, c), -1) >= tiles;
        }
        if (bad)
            snprintf(error, sizeof error, "'%s' must be %ld rows of %ld tile numbers from 0 to %d (tiles.json has %d)",
                     l ? "foreground" : "background", h, w, tiles - 1, tiles);
    }
    if (!bad && json_get(j, "attributes")) {
        snprintf(error, sizeof error, "'attributes' belong in tiles.json now (one per tile, the same in every level)");
        bad = true;
    }
    if (bad) {
        char msg[0x500];
        snprintf(msg, sizeof msg, "%s: %s", name, error);
        message_box(msg, "Frost Bop: bad map");
        json_free(j);
        fb_exit(1);
    }
    int nl = layers[1] ? 2 : 1;
    size_t words = 2 + (size_t)(w * h * nl);

    uint16_t *bin = calloc(words + (size_t)(w * h) + 0x4000, sizeof *bin);
    bin[0] = (uint16_t)w;
    bin[1] = (uint16_t)(h | (nl == 2 ? 0x8000 : 0));
    uint16_t *p = bin + 2;
    for (int l = 0; l < nl; l++)
        for (int r = 0; r < h; r++)
            for (int c = 0; c < w; c++) *p++ = (uint16_t)json_int(json_at(json_at(layers[l], r), c), 0);
    json_free(j);
    if (fb_trace) fprintf(stderr, "  map %s\n", name);
    return (uint8_t *)bin;
}

/* ------------------------------------------------------------------ maps */
/* Map <name> ("l01.json") of `tiles` tiles. */
uint8_t *map_load(const char *name, int tiles) { return map_from_json(name, tiles); }

/* Free it (NULL is fine); returns NULL, to clear the caller's pointer. */
uint8_t *map_free(uint8_t *data) {
    free(data);
    return NULL;
}

/* ---------------------------------------------------------------- images */
/* Picture <name> ("logo.png") on a new surface (magenta is see-through, as is a PNG's alpha);
 * stops the game if it's missing or broken. */
static Surface *picture_open(const char *name) {
    bool absent;
    Surface *s = png_load(name, &absent);
    if (s) return s;
    if (absent) missing(name);
    char msg[0x500];
    snprintf(msg, sizeof msg, "%s can't be read: it isn't a valid PNG.", name);
    message_box(msg, "Frost Bop: bad picture");
    fb_exit(1);
}

Surface *picture_load(const char *name) {
    if (fb_trace) fprintf(stderr, "  image %s\n", name);
    return picture_open(name);
}

/* The tile set's picture: 640 pixels wide (40 tiles a row), with room for
 * all its tiles. */
Surface *tileset_load(void) {
    Surface *s = picture_load(g_tileset.image);
    int rows = (g_tileset.count + 39) / 40;
    if (s->w == SCREEN_W && s->h >= rows * 16) return s;
    char msg[0x500];
    snprintf(msg, sizeof msg, "%s must be %d pixels wide (40 tiles of 16x16 a row) and at least %d high, for the %d tiles in tiles.json.",
             g_tileset.image, SCREEN_W, rows * 16, g_tileset.count);
    message_box(msg, "Frost Bop: bad picture");
    fb_exit(1);
}

Step screen_picture_load(PictureLoad *load, const char *name, Surface **out) {
    switch (load->frames) {
    case 0:
        load->picture = picture_open(name);
        gfx_clear();
        gfx_flip();
        load->frames = 1;
        return STEP_WAIT;
    case 1:
        gfx_clear();
        gfx_flip();
        load->frames = 2;
        return STEP_WAIT;
    default:
        if (fb_trace) fprintf(stderr, "  image %s\n", name);
        *out = load->picture;
        *load = (PictureLoad){0};
        return STEP_DONE;
    }
}

/* A loaded level map: width, height, then the layers. Its width and its
 * foreground (taken to be there: without one, it reads the zeros after the
 * background). */
const uint16_t *map_front(const uint8_t *file, int16_t *width) {
    const uint16_t *cells = (const uint16_t *)(file + 4);
    int height = cells[-1] & 0x7fff;
    *width = cells[-2];
    return cells + *width * height;
}

/* Release a surface; returns NULL. */
Surface *surface_release(Surface *s) {
    surface_free(s);
    return NULL;
}
