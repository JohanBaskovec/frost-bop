/* The game's data tables (levels, sprite frames, fonts) and sound effects,
 * from the game directory:
 *
 *   sprites.json  sprite frames, ball and bonus frames, font glyphs
 *   tiles.json    the tiles the levels are made of: picture, attributes, animations
 *   levels.json   levels and passwords
 *   sound_n.ogg   the sound effects */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fb/host.h"
#include "game.h"
#include "json.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

/* small tables, kept in the source */
const int32_t ball_radius[6] = {0, 8, 8, 16, 32, 64};
const int16_t ball_tiles[6] = {0, 2, 2, 3, 5, 9};
const int32_t ball_bounce[6] = {0, 9, 10, 11, 13, 15};
const int32_t popup_points[4] = {10000, 20000, 30000, 60000};
const int16_t g_level_sounds[] = {1, 2, 3, 4, 5, 6, 7, 8, 0};

TileSet g_tileset;
Level *g_levels;
const char *g_passwords[10];
const int16_t *g_ball_frames, *g_bonus_frames;
SpriteSheet *g_players_sheet, *g_bobbles, *g_freeze_sheet, *g_hat_sheet, *g_font, *g_big_font, *g_explode, *g_bonus_hud, *g_logo_parts;
const int16_t *g_font_frames, *g_big_glyphs;

static SpriteSheet sheets[9];

/* -------------------------------------------------------- the JSON files */
static const char *json_file;   /* for messages */
static bool json_failed;

/* Report the first problem in a data file (later ones are usually caused by it). */
static void complain(const Json *at, const char *fmt, ...) {
    if (json_failed) return;
    json_failed = true;
    char what[256], text[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(what, sizeof what, fmt, ap);
    va_end(ap);
    snprintf(text, sizeof text, "%s, line %d: %s", json_file, at ? at->line : 0, what);
    message_box(text, "Frost Bop: bad data file");
}

/* A whole JSON file from the game directory, parsed. NULL if it isn't there
 * (or is broken: json_failed). */
static Json *read_json(const char *name) {
    size_t n;
    char *text = (char *)vfs_read(name, &n);
    if (!text) return NULL;
    json_file = name;
    char error[160] = "can't read the file";
    Json *j = json_parse(text, n, error, sizeof error);
    free(text);
    if (!j) {
        json_failed = true;
        char msg[300];
        snprintf(msg, sizeof msg, "%s: %s", name, error);
        message_box(msg, "Frost Bop: bad data file");
    } else if (j->type != JSON_OBJECT) {
        complain(j, "expected an object { ... }");
    }
    if (fb_trace && j) fprintf(stderr, "  data %s\n", name);
    return j;
}

/* An integer in [lo, hi]. */
static long int_value(const Json *v, const Json *parent, const char *what, long lo, long hi) {
    if (!v) {
        complain(parent, "'%s' is missing", what);
        return lo;
    }
    if (!json_is_int(v) || json_int(v, 0) < lo || json_int(v, 0) > hi) {
        complain(v, "'%s' must be a whole number from %ld to %ld", what, lo, hi);
        return lo;
    }
    return json_int(v, 0);
}
static int16_t get_i16(const Json *obj, const char *key, long lo, long hi) {
    return (int16_t)int_value(json_get(obj, key), obj, key, lo, hi);
}

/* An optional true / false; def if it's left out. */
static bool get_bool(const Json *obj, const char *key, bool def) {
    const Json *v = json_get(obj, key);
    if (!v) return def;
    if (v->type != JSON_BOOL) {
        complain(v, "'%s' must be true or false", key);
        return def;
    }
    return v->number != 0;
}

/* v as an array (of exactly n items unless n < 0); NULL if it isn't one. */
static const Json *check_array(const Json *v, const Json *parent, const char *what, int n) {
    if (!v) complain(parent, "'%s' is missing", what);
    else if (v->type != JSON_ARRAY) complain(v, "'%s' must be a list [ ... ]", what);
    else if (n >= 0 && v->count != n) complain(v, "'%s' must have %d items", what, n);
    else return v;
    return NULL;
}
static const Json *get_array(const Json *obj, const char *key, int n) { return check_array(json_get(obj, key), obj, key, n); }

/* n int16 values of an array, appended to out. */
static void i16_items(const Json *arr, const char *what, int16_t *out, int n, long lo, long hi) {
    for (int i = 0; i < n; i++) out[i] = (int16_t)int_value(json_at(arr, i), arr, what, lo, hi);
}

/* A UTF-8 string as Latin-1 (the game's character set), newly allocated. */
static char *latin1(const Json *v, const Json *parent, const char *what) {
    const char *s = json_string(v);
    if (!s) {
        if (v) complain(v, "'%s' must be a string \"...\"", what);
        else complain(parent, "'%s' is missing", what);
        return calloc(1, 1);
    }
    char *out = malloc(strlen(s) + 1), *o = out;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        unsigned c = *p++;
        if (c >= 0xc0 && c < 0xe0 && (*p & 0xc0) == 0x80) c = (c & 0x1f) << 6 | (*p++ & 0x3f);
        else if (c >= 0x80) c = 0x100;   /* longer sequences: beyond Latin-1 */
        if (c > 0xff) {
            complain(v, "'%s' has a character the game can't show (only Latin-1)", what);
            while ((*p & 0xc0) == 0x80) p++;
            c = '?';
        }
        *o++ = (char)c;
    }
    *o = 0;
    return out;
}
static char *get_text(const Json *obj, const char *key) { return latin1(json_get(obj, key), obj, key); }

/* A glyph table: {"A": frame, ...} for characters first..last; the others are -1. */
static int16_t *glyph_table(const Json *obj, const char *key, int first, int last, int frames, int extra) {
    int16_t *table = malloc(256 * sizeof *table);
    for (int i = 0; i < 256; i++) table[i] = -1;
    const Json *map = json_get(obj, key);
    if (!map || map->type != JSON_OBJECT) {
        complain(map ? map : obj, "'%s' must be an object {\"A\": frame, ...}", key);
        return table;
    }
    for (int i = 0; i < map->count; i++) {
        Json k = {.type = JSON_STRING, .string = map->keys[i], .line = map->items[i]->line};
        char *ch = latin1(&k, map, key);
        int c = (unsigned char)ch[0];
        if (strlen(ch) != 1 || c < first || c > last)
            complain(map->items[i], "'%s': \"%s\" isn't a single character from '%c' to '%c'%s", key, map->keys[i],
                     first, last > 0x7f ? '~' : last, last > 0x7f ? " or Latin-1" : "");
        else
            table[c] = (int16_t)int_value(map->items[i], map, key, -1, frames - 1 - extra);
        free(ch);
    }
    return table;
}

/* A sprite sheet: {"image": file, "frames": [{"rect": [l, t, r, b], "offset": [x, y], "size": [w, h]}, ...]}
 * ("size" is optional: the rect's by default) */
static SpriteSheet *sheet_json(int i, const Json *all, const char *key) {
    SpriteSheet *s = &sheets[i];
    const Json *j = json_get(all, key);
    if (!j || j->type != JSON_OBJECT) {
        complain(j ? j : all, "sheet '%s' is missing", key);
        return s;
    }
    s->name = get_text(j, "image");
    const Json *frames = get_array(j, "frames", -1);
    int n = json_count(frames);
    if (frames && (n < 1 || n > 0x7fff)) complain(frames, "'frames' must have 1 to 32767 items");
    int16_t (*rects)[4] = calloc((size_t)n + 1, sizeof *rects), (*offsets)[2] = calloc((size_t)n + 1, sizeof *offsets),
            (*sizes)[2] = calloc((size_t)n + 1, sizeof *sizes);
    for (int f = 0; f < n; f++) {
        const Json *fr = json_at(frames, f);
        int16_t r[4];
        i16_items(get_array(fr, "rect", 4), "rect", r, 4, -32768, 32767);
        rects[f][0] = r[0];   /* stored as left, right, top, bottom */
        rects[f][1] = r[2];
        rects[f][2] = r[1];
        rects[f][3] = r[3];
        i16_items(get_array(fr, "offset", 2), "offset", offsets[f], 2, -32768, 32767);
        if (json_get(fr, "size")) {
            i16_items(get_array(fr, "size", 2), "size", sizes[f], 2, -32768, 32767);
        } else {   /* the rect's */
            sizes[f][0] = (int16_t)(r[2] - r[0]);
            sizes[f][1] = (int16_t)(r[3] - r[1]);
        }
    }
    s->frames = (int16_t)n;
    s->rects = (const int16_t (*)[4])rects;
    s->offsets = (const int16_t (*)[2])offsets;
    s->sizes = (const int16_t (*)[2])sizes;
    return s;
}

/* A table of rows x cols frame numbers of a sheet, flattened. */
static const int16_t *frame_grid(const Json *obj, const char *key, int rows, int cols, const SpriteSheet *sheet) {
    int16_t *out = calloc((size_t)(rows * cols), sizeof *out);
    const Json *grid = get_array(obj, key, rows);
    for (int r = 0; r < rows && grid; r++)
        i16_items(check_array(json_at(grid, r), grid, key, cols), key, out + r * cols, cols, 0, sheet->frames - 1);
    return out;
}

static bool sprites_json(const Json *j) {
    const Json *all = json_get(j, "sheets");
    g_players_sheet = sheet_json(0, all, "players");
    g_bobbles = sheet_json(1, all, "bobbles");
    g_freeze_sheet = sheet_json(2, all, "freeze");
    g_hat_sheet = sheet_json(3, all, "hat");
    g_font = sheet_json(4, all, "game_font");
    g_big_font = sheet_json(5, all, "menu_font");
    g_explode = sheet_json(6, all, "explode");
    g_bonus_hud = sheet_json(7, all, "bonus_hud");
    g_logo_parts = sheet_json(8, all, "logo_parts");
    if (json_failed) return false;
    g_ball_frames = frame_grid(j, "ball_frames", 4, 5, g_bobbles);
    g_bonus_frames = frame_grid(j, "bonus_frames", 14, 7, g_bobbles);
    g_font_frames = glyph_table(j, "game_font", '!', 'Z', g_font->frames, 0);
    /* (the menu font adds 1, or 43 for the highlighted glyphs) */
    g_big_glyphs = glyph_table(j, "menu_font", '!', 'Z', g_big_font->frames, 43);
    return !json_failed;
}

/* Tile animations: [{"tile": n, "period": p, "tiles": [...]}, ...], of
 * `count` tiles; ends with tile == 0. */
static TileAnim *tile_animations(const Json *anims, int count) {
    int na = json_count(anims);
    TileAnim *a = calloc((size_t)na + 1, sizeof *a);
    for (int k = 0; k < na; k++) {
        const Json *an = json_at(anims, k);
        a[k].tile = get_i16(an, "tile", 1, count - 1);
        a[k].period = get_i16(an, "period", 0, 32767);
        const Json *tiles = get_array(an, "tiles", -1);
        int nt = json_count(tiles);
        if (tiles && (nt < 1 || nt > 0x7fff)) complain(tiles, "'tiles' must have 1 to 32767 items");
        int16_t *t = calloc((size_t)nt + 1, sizeof *t);
        i16_items(tiles, "tiles", t, nt, 0, count - 1);
        a[k].tiles = t;
        a[k].frames = (int16_t)nt;
        if (json_get(an, "frame")) a[k].frame = get_i16(an, "frame", 0, nt - 1);
        if (json_get(an, "timer")) a[k].timer = get_i16(an, "timer", -32768, 32767);
    }
    return a;
}

/* tiles.json: {"image": file, "attributes": [bits, ...] (one per tile),
 * "animations": [...] (optional)}. */
static bool tiles_json(const Json *j) {
    g_tileset.image = get_text(j, "image");
    const Json *attrs = get_array(j, "attributes", -1);
    int n = json_count(attrs);
    if (attrs && (n < 1 || n > 1024)) complain(attrs, "'attributes' must have 1 to 1024 items (one per tile)");
    if (json_failed) return false;
    uint16_t *a = calloc(0x4000, sizeof *a);   /* zero past the tiles (maps index it by cell & 0x3fff) */
    for (int i = 0; i < n; i++) a[i] = (uint16_t)int_value(json_at(attrs, i), attrs, "attributes", 0, 0xffff);
    g_tileset.count = (int16_t)n;
    g_tileset.attrs = a;
    const Json *anims = json_get(j, "animations");
    if (anims && get_array(j, "animations", -1)) g_tileset.anims = tile_animations(anims, n);
    return !json_failed;
}

/* A level's own copy of the tile set's animations (their state carries over
 * from one play of the level to the next); NULL if there are none. */
static TileAnim *level_animations(void) {
    if (!g_tileset.anims || !g_tileset.anims[0].tile) return NULL;
    int n = 0;
    while (g_tileset.anims[n].tile) n++;
    TileAnim *a = calloc((size_t)n + 1, sizeof *a);
    memcpy(a, g_tileset.anims, (size_t)n * sizeof *a);
    return a;
}

static bool levels_json(const Json *j) {
    const Json *levels = get_array(j, "levels", -1);
    int n = json_count(levels);
    if (levels && n < 1) complain(levels, "there must be at least one level");
    g_levels = calloc((size_t)n + 1, sizeof *g_levels);
    for (int i = 0; i < n && !json_failed; i++) {
        const Json *lv = json_at(levels, i);
        Level *l = &g_levels[i];
        l->name = get_text(lv, "map");
        l->kind = get_i16(lv, "kind", -32768, 32767);
        l->no_ufo = get_bool(lv, "no_ufo", false);
        const Json *balls = get_array(lv, "balls", -1);
        int nb = json_count(balls);
        LevelBall *b = calloc((size_t)nb + 1, sizeof *b);   /* ends with x == 0 */
        for (int k = 0; k < nb; k++) {
            const Json *ball = json_at(balls, k);
            b[k].x = get_i16(ball, "x", -32768, 32767);
            if (!b[k].x) complain(json_get(ball, "x"), "a ball's x can't be 0 (it ends the list)");
            b[k].y = get_i16(ball, "y", -32768, 32767);
            b[k].type = get_i16(ball, "size", 0, 4);
        }
        l->balls = b;
        if (json_get(lv, "tile_animations"))
            complain(json_get(lv, "tile_animations"), "tile animations belong in tiles.json now (the same for every level)");
        l->anims = level_animations();
    }
    const Json *passwords = get_array(j, "passwords", -1);
    int np = json_count(passwords);
    if (np > 9) complain(passwords, "there can be at most 9 passwords (levels 5, 10, ... 45)");
    for (int i = 0; i < 10; i++) {
        char *p = i < np && i < 9 ? latin1(json_at(passwords, i), passwords, "passwords") : NULL;
        size_t len = p ? strlen(p) : 0;
        if (p && (len < 1 || len > 16 || strspn(p, "ABCDEFGHIJKLMNOPQRSTUVWXYZ ") != len))
            complain(json_at(passwords, i), "a password must be 1 to 16 letters A-Z or spaces (what the menu lets you type)");
        g_passwords[i] = p ? p : "";
    }
    return !json_failed;
}

/* --------------------------------------------------------------- sounds */
/* Sound <id>: sound_<id>.ogg, decoded once and kept. */
bool data_sound(int id, SoundData *out) {
    static struct { int id; SoundData sound; } loaded[16];
    static int nloaded;
    for (int i = 0; i < nloaded; i++)
        if (loaded[i].id == id) {
            *out = loaded[i].sound;
            return true;
        }
    if (nloaded >= 16) return false;
    char path[32];
    snprintf(path, sizeof path, "sound_%d.ogg", id);
    size_t n;
    uint8_t *data = vfs_read(path, &n);
    if (!data) return false;
    int channels = 0, rate = 0;
    short *pcm = NULL;
    int frames = stb_vorbis_decode_memory(data, (int)n, &channels, &rate, &pcm);
    free(data);
    if (frames <= 0 || channels < 1 || channels > 2) {
        free(pcm);
        fprintf(stderr, "fb: %s isn't an Ogg Vorbis file (mono or stereo): that sound is silent\n", path);
        return false;
    }
    SoundData s = {channels, rate, pcm, (uint32_t)frames};
    loaded[nloaded].id = id;
    loaded[nloaded].sound = s;
    nloaded++;
    *out = s;
    return true;
}

/* ----------------------------------------------------------------- init */
bool data_init(void) {
    static const struct { const char *file; bool (*load)(const Json *); } parts[] = {
        {"sprites.json", sprites_json},
        {"tiles.json", tiles_json},     /* (before the levels, which copy its animations) */
        {"levels.json", levels_json},
    };
    for (size_t i = 0; i < sizeof parts / sizeof *parts; i++) {
        Json *j = read_json(parts[i].file);
        if (!j && !json_failed) {
            char text[200];
            snprintf(text, sizeof text, "%s is missing from the game directory.", parts[i].file);
            message_box(text, "Frost Bop");
            return false;
        }
        if (j && !json_failed) parts[i].load(j);
        json_free(j);
        if (json_failed) return false;
    }
    return true;
}
