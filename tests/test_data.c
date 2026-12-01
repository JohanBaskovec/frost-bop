/* Loading the game data: the shipped files in data/ (data.c,
 * files.c), and the messages for broken ones. data_init can only run once
 * per process, so those tests are ISOLATED (main.c). */
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include "fb/vfs.h"
#include "game.h"
#include "test.h"
#include "tests.h"

#ifndef FB_SOURCE_DIR
#error "FB_SOURCE_DIR (the repository) must be defined"
#endif
#define REAL_GAME_DIR FB_SOURCE_DIR "/data"

static void use_real_data(void) { stub_use_game_dir(REAL_GAME_DIR, scratch_dir("real_data_save")); }

/* <name>.<ext> (or name itself if ext is NULL). */
static void data_path(char *out, size_t size, const char *name, const char *ext) {
    if (ext) snprintf(out, size, "%s.%s", name, ext);
    else snprintf(out, size, "%s", name);
}

static int exists(const char *name) { return vfs_exists(name); }

/* Load a map of `tiles` tiles with map_load; 0 (and a failed check) if the game would have stopped. */
static const uint16_t *load_map(const char *name, int tiles, int *exit_code) {
    jmp_buf jump;
    int code = setjmp(jump);
    if (code) {
        stub_exit_jump = NULL;
        if (exit_code) *exit_code = code - 1000;
        return NULL;
    }
    stub_exit_jump = &jump;
    const uint16_t *m = (const uint16_t *)map_load(name, tiles);
    stub_exit_jump = NULL;
    if (exit_code) *exit_code = -1;
    return m;
}

/* -------------------------------------------------------- shipped data */
void shipped_data_loads(void) {
    use_real_data();
    CHECK(data_init());
    CHECK_INT(stub_messages, 0);
    if (stub_messages) fprintf(stderr, "    message: %s\n", stub_last_message);

    int n = 0;
    while (g_levels && g_levels[n].name) n++;
    CHECK_INT(n, 50);
    CHECK_STR(g_passwords[0], "BATON");
    CHECK_STR(g_passwords[9], "");   /* the list's end */

    /* every level: starting balls on screen, of a real size */
    int bad_balls = 0, empty_levels = 0;
    for (int i = 0; i < n; i++) {
        const LevelBall *b = g_levels[i].balls;
        if (!b[0].x) empty_levels++;
        for (; b->x; b++)
            if (b->x < 0 || b->x > 639 || b->y < 0 || b->y > 479 || b->type < 0 || b->type > 4) bad_balls++;
    }
    CHECK_INT(empty_levels, 0);
    CHECK_INT(bad_balls, 0);

    /* sprite tables point at real frames */
    SpriteSheet *sheets[] = {g_players_sheet, g_bobbles, g_freeze_sheet, g_hat_sheet, g_font, g_big_font};
    for (int i = 0; i < 6; i++) CHECK(sheets[i]->frames > 0);
    int bad_frames = 0;
    for (int k = 0; k < 4; k++)
        for (int t = 0; t < 5; t++) bad_frames += BALL_FRAME(k, t) < 0 || BALL_FRAME(k, t) >= g_bobbles->frames;
    for (int t = 0; t < 14; t++)
        for (int f = 0; f < 7; f++) bad_frames += BONUS_FRAME(t, f) < 0 || BONUS_FRAME(t, f) >= g_bobbles->frames;
    CHECK_INT(bad_frames, 0);
    CHECK_INT(g_logo_parts->frames, LOGO_FRAMES);   /* (tools/logo_parts.py's puffs and balls) */
    CHECK(FONT_FRAME('A') >= 0);
    CHECK(FONT_FRAME('0') >= 0);
    CHECK_INT(FONT_FRAME('a'), -1);   /* only '!'..'Z' */

    /* frames without a "size" are the size of their rect */
    CHECK_INT(g_players_sheet->sizes[0][0], 56);
    CHECK_INT(g_players_sheet->sizes[0][1], 66);
}

/* With 1 to 4 players, each starts every level on the floor, inside the
 * walls (player_start_x). */
void every_player_starts_clear_of_walls(void) {
    use_real_data();
    CHECK(data_init());
    for (int i = 0; g_levels[i].name; i++) {
        char name[64];
        snprintf(name, sizeof name, "%s.json", g_levels[i].name);
        uint8_t *file = (uint8_t *)load_map(name, g_tileset.count, NULL);
        CHECK(file != NULL);
        if (!file) continue;
        int16_t width;
        const uint16_t *front = map_front(file, &width);
        g_map.front = front, g_map.width = width, g_map.attrs = g_tileset.attrs;   /* (where player_start_x looks) */
        for (int n = 1; n <= MAX_PLAYERS; n++)
            for (int p = 0; p < n; p++) {
                int x = player_start_x(g_levels[i].kind, p, n);
                if (x < PLAYER_MIN_X || x > PLAYER_MAX_X || (tile_attr_at(front, width, g_tileset.attrs, x, PLAYER_FLOOR_Y) & TILE_SOLID))
                    t_fail(__FILE__, __LINE__, "level %d (%s): player %d of %d starts in a wall, x %d", i + 1, name, p + 1, n, x);
                for (int q = 0; q < p; q++)
                    if (abs(player_start_x(g_levels[i].kind, q, n) - x) < 40)
                        t_fail(__FILE__, __LINE__, "level %d: players %d and %d of %d start on top of each other", i + 1, q + 1, p + 1, n);
            }
        map_free(file);
    }
}

void shipped_files_are_all_there(void) {
    use_real_data();
    CHECK(data_init());
    char path[256];
    SpriteSheet *sheets[] = {g_players_sheet, g_bobbles, g_freeze_sheet, g_hat_sheet, g_font, g_big_font, g_explode, g_bonus_hud, g_logo_parts};
    for (size_t i = 0; i < sizeof sheets / sizeof *sheets; i++) {
        data_path(path, sizeof path, sheets[i]->name, NULL);
        if (!exists(path)) t_fail(__FILE__, __LINE__, "sprite sheet %s is missing", path);
    }
    if (!exists(g_tileset.image)) t_fail(__FILE__, __LINE__, "the tile set's %s is missing", g_tileset.image);
    const char *others[] = {"menu_bg.png", "logo.png", "game_1.png", "game_2.png", "game_3.png", "game_4.png"};
    for (size_t i = 0; i < sizeof others / sizeof *others; i++)
        if (!exists(others[i])) t_fail(__FILE__, __LINE__, "%s is missing", others[i]);

    int16_t ids[16], n = 0;   /* the levels' sounds, and the menu's own (menu.c: and sound_4) */
    for (int i = 0; g_level_sounds[i]; i++) ids[n++] = g_level_sounds[i];
    ids[n++] = 9;
    ids[n++] = 10;
    for (int i = 0; i < n; i++) {
        SoundData s = {0};
        CHECK(data_sound(ids[i], &s));
        CHECK_INT(s.channels, 1);
        CHECK_INT(s.rate, 22050);
        CHECK(s.samples && s.frames > 1000);
    }
    SoundData s;
    CHECK(!data_sound(99, &s));
}

void shipped_maps_load(void) {
    use_real_data();
    CHECK(data_init());
    char path[256];
    for (int i = 0; g_levels[i].name; i++) {
        data_path(path, sizeof path, g_levels[i].name, "json");
        char name[256];
        snprintf(name, sizeof name, "%s.json", g_levels[i].name);   /* as level_load asks for it */
        int code;
        const uint16_t *m = load_map(name, g_tileset.count, &code);
        if (!m) {
            t_fail(__FILE__, __LINE__, "level %d: %s doesn't load: %s", i + 1, path, stub_last_message);
            continue;
        }
        /* 40 tiles wide (the screen), at least 30 high, with a foreground
         * layer: that's the one balls and players collide with */
        if (m[0] != 40 || (m[1] & 0x7fff) < 30 || !(m[1] & 0x8000))
            t_fail(__FILE__, __LINE__, "level %d: %s is %dx%d%s", i + 1, path, m[0], m[1] & 0x7fff,
                   m[1] & 0x8000 ? "" : " with no foreground");
        map_free((uint8_t *)m);
    }
    CHECK_INT(stub_messages, 0);
}

/* Every level starts sensibly: each player (of one or two) in open space,
 * standing on something, and no ball inside a solid tile. */
void shipped_levels_start_sensibly(void) {
    use_real_data();
    CHECK(data_init());
    for (int i = 0; g_levels[i].name; i++) {
        char name[256];
        snprintf(name, sizeof name, "%s.json", g_levels[i].name);
        const uint16_t *m = load_map(name, g_tileset.count, NULL);
        if (!m) continue;   /* (shipped_maps_load reports it) */
        int w = m[0];
        const uint16_t *front = m + 2 + w * (m[1] & 0x7fff);
        for (int n = 1; n <= 2; n++)
            for (int p = 0; p < n; p++) {
                int x = player_start_x(g_levels[i].kind, p, n);
                if (tile_attr_at(front, w, g_tileset.attrs, x, PLAYER_FLOOR_Y) & TILE_SOLID)
                    t_fail(__FILE__, __LINE__, "level %d (%s): player %d of %d starts inside a solid tile", i + 1, name, p + 1, n);
                if (!tile_attr_at(front, w, g_tileset.attrs, x, PLAYER_FLOOR_Y + 1))
                    t_fail(__FILE__, __LINE__, "level %d (%s): player %d of %d starts in the air", i + 1, name, p + 1, n);
            }
        for (const LevelBall *b = g_levels[i].balls; b->x; b++)
            if (tile_attr_at(front, w, g_tileset.attrs, b->x, b->y) & TILE_SOLID)
                t_fail(__FILE__, __LINE__, "level %d (%s): the ball at (%d, %d) starts inside a solid tile", i + 1, name, b->x, b->y);
        map_free((uint8_t *)m);
    }
}

/* The tile set: tile 0 empty and of no attribute, a picture big enough,
 * and each level with its own animation state. */
void shipped_tile_set(void) {
    use_real_data();
    CHECK(data_init());
    CHECK(g_tileset.count > 1 && g_tileset.count <= 1024);
    CHECK_INT(g_tileset.attrs[0], 0);
    CHECK_INT(g_tileset.attrs[0x3fff], 0);   /* zero past the tiles */
    CHECK(g_tileset.anims && g_tileset.anims[0].tile);
    CHECK(g_levels[0].anims && g_levels[1].anims && g_levels[0].anims != g_levels[1].anims);
    CHECK(g_levels[0].anims != g_tileset.anims);
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", REAL_GAME_DIR, g_tileset.image);
    FILE *f = fopen(p, "rb");
    uint8_t *buf = malloc(1 << 20);
    size_t size = f ? fread(buf, 1, 1 << 20, f) : 0;
    if (f) fclose(f);
    int w = 0, h = 0;
    uint32_t *px = png_decode(buf, size, &w, &h);
    CHECK(px != NULL);
    CHECK_INT(w, 640);
    CHECK(h >= (g_tileset.count + 39) / 40 * 16);
    if (px) CHECK_INT(px[0] & 0xffffff, 0xff00ff);   /* tile 0: see-through */
    free(px);
    free(buf);
}

/* --------------------------------------------------------------- maps */
static void map_setup(const char *name, const char *json) {
    const char *root = scratch_dir(name);
    char game[1024], p[1200], save[1100];
    snprintf(game, sizeof game, "%s/game", root);
    snprintf(save, sizeof save, "%s/save", root);
    snprintf(p, sizeof p, "%s/t.json", game);
    write_file(p, json);
    stub_use_game_dir(game, save);
}

/* JSON for a map layer: `rows` rows of `cols` cells, cell (r, c) being
 * base + r * cols + c, or `last` for the very last cell if last >= -1 (and
 * just the numbers, without the rows, if flat). Up to 4 at a time. */
static const char *grid(int rows, int cols, int base, int last, bool flat) {
    static char bufs[4][16384];
    static int next;
    char *buf = bufs[next++ % 4], *p = buf, *end = buf + sizeof bufs[0];
    p += snprintf(p, (size_t)(end - p), "[");
    for (int r = 0; r < rows; r++) {
        if (!flat) p += snprintf(p, (size_t)(end - p), "%s[", r ? ", " : "");
        for (int c = 0; c < cols; c++) {
            int v = (r == rows - 1 && c == cols - 1 && last >= -1) ? last : base + r * cols + c;
            p += snprintf(p, (size_t)(end - p), "%s%d", c || (flat && r) ? ", " : "", flat ? 1 : v);
        }
        if (!flat) p += snprintf(p, (size_t)(end - p), "]");
    }
    snprintf(p, (size_t)(end - p), "]");
    return buf;
}
#define ROWS(n) grid(n, DIRTY_W, 0, -2, false)   /* n full-width rows of tiles 0 .. */
#define SCREEN ROWS(DIRTY_H)                     /* a screen's worth */

/* printf into one of 4 buffers. */
static const char *fmt(const char *format, ...) {
    static char bufs[4][40000];
    static int next;
    char *buf = bufs[next++ % 4];
    va_list ap;
    va_start(ap, format);
    vsnprintf(buf, sizeof bufs[0], format, ap);
    va_end(ap);
    return buf;
}

enum { CELLS = DIRTY_W * DIRTY_H };

void map_layout_in_memory(void) {
    map_setup("map_layout", fmt("{\"width\": %d, \"height\": %d, \"background\": %s, \"foreground\": %s}",
                                DIRTY_W, DIRTY_H, SCREEN, grid(DIRTY_H, DIRTY_W, CELLS, -2, false)));
    const uint16_t *m = load_map("t.json", 2 * CELLS, NULL);
    CHECK(m != NULL);
    if (!m) return;
    CHECK_INT(m[0], DIRTY_W);
    CHECK_INT(m[1], DIRTY_H | 0x8000);
    for (int i = 0; i < 2 * CELLS; i++)   /* background, then foreground, row by row */
        if (m[2 + i] != i) {
            t_fail(__FILE__, __LINE__, "word %d: got %u, want %d", 2 + i, m[2 + i], i);
            break;
        }
    CHECK_INT(m[2 + 2 * CELLS], 0);   /* zeros after the data */
    CHECK_INT(m[2 + 3 * CELLS + 0x3fff], 0);
    CHECK(map_free((uint8_t *)m) == NULL);   /* returns NULL for the caller's pointer */
    CHECK(map_free(NULL) == NULL);
}

void map_without_foreground(void) {
    map_setup("map_nofg", fmt("{\"width\": %d, \"height\": %d, \"background\": %s}", DIRTY_W, DIRTY_H + 1, ROWS(DIRTY_H + 1)));
    const uint16_t *m = load_map("t.json", CELLS + DIRTY_W, NULL);
    CHECK(m && m[0] == DIRTY_W && m[1] == DIRTY_H + 1 && m[2] == 0 && m[3] == 1 && m[1 + CELLS + DIRTY_W] == CELLS + DIRTY_W - 1 &&
          m[2 + CELLS + DIRTY_W] == 0);
    map_free((uint8_t *)m);
}

static void check_bad_map(const char *json, const char *msg, const char *file, int line) {
    map_setup("map_bad", json);
    stub_messages = 0;
    int code;
    const uint16_t *m = load_map("t.json", CELLS, &code);
    if (m) {
        t_fail(file, line, "map %.60s... should not load", json);
        map_free((uint8_t *)m);
        return;
    }
    if (code != 1) t_fail(file, line, "exit code %d, want 1", code);
    if (!strstr(stub_last_message, msg))
        t_fail(file, line, "message \"%s\" should contain \"%s\"", stub_last_message, msg);
    if (!strstr(stub_last_message, "t.json")) t_fail(file, line, "message \"%s\" should name the file", stub_last_message);
}
#define CHECK_BAD_MAP(json, msg) check_bad_map(json, msg, __FILE__, __LINE__)
#define MAP(extra) fmt("{\"width\": 40, \"height\": 30, \"background\": %s" extra "}", SCREEN)

void bad_maps_stop_the_game_with_a_message(void) {
    CHECK_BAD_MAP(fmt("{\"width\": 40, \"height\": 30, \"background\": %s", SCREEN), "line 1: expected ',' or '}'");
    /* the size: 40 wide, at least 30 high */
    CHECK_BAD_MAP("{\"width\": 0, \"height\": 30, \"background\": [[]]}", "'width' must be 40 and 'height' a whole number from 30 to 1024");
    CHECK_BAD_MAP(fmt("{\"width\": 39, \"height\": 30, \"background\": %s}", grid(30, 39, 0, -2, false)), "'width' must be 40");
    CHECK_BAD_MAP(fmt("{\"width\": 41, \"height\": 30, \"background\": %s}", grid(30, 41, 0, -2, false)), "'width' must be 40");
    CHECK_BAD_MAP(fmt("{\"width\": 40, \"height\": 29, \"background\": %s}", ROWS(29)), "'width' must be 40");
    CHECK_BAD_MAP("{\"width\": 40, \"height\": 1025, \"background\": [[1, 2]]}", "'width' must be 40");
    CHECK_BAD_MAP("{\"width\": 40.5, \"height\": 30, \"background\": [[1, 2]]}", "'width' must be 40");
    CHECK_BAD_MAP("{\"width\": 40, \"height\": 30}", "'background' is missing");
    /* the layers */
    CHECK_BAD_MAP(fmt("{\"width\": 40, \"height\": 31, \"background\": %s}", SCREEN), "'background' must be 31 rows of 40 tile numbers");
    CHECK_BAD_MAP(fmt("{\"width\": 40, \"height\": 30, \"background\": %s}", grid(30, 41, 0, -2, false)), "'background' must be 30 rows of 40");
    CHECK_BAD_MAP(fmt("{\"width\": 40, \"height\": 30, \"background\": %s}", grid(30, 40, 0, CELLS, false)),
                  "tile numbers from 0 to 1199 (tiles.json has 1200)");
    CHECK_BAD_MAP(fmt("{\"width\": 40, \"height\": 30, \"background\": %s}", grid(30, 40, 0, -1, false)), "tile numbers from 0 to 1199");
    CHECK_BAD_MAP(fmt("{\"width\": 40, \"height\": 30, \"background\": %s}", grid(30, 40, 0, -2, true)), "'background' must be");
    CHECK_BAD_MAP(MAP(", \"foreground\": [[1]]"), "'foreground' must be");
    CHECK_BAD_MAP(MAP(", \"attributes\": [0, 1]"), "'attributes' belong in tiles.json");
}

void missing_map_stops_the_game(void) {
    map_setup("map_missing", "{}");
    int code;
    CHECK(load_map("nope.json", 10, &code) == NULL);
    CHECK_INT(code, 1);
    CHECK_HAS(stub_last_message, "nope.json is missing from the game directory");
}

/* ----------------------------------------------------- broken data files */
static char *read_real(const char *name) {
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", REAL_GAME_DIR, name);
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *s = malloc((size_t)n + 1);
    s[fread(s, 1, (size_t)n, f)] = 0;
    fclose(f);
    return s;
}

/* A game directory with the real data files, except that `name` has
 * `from` replaced by `to` (or is left out if `to` is NULL). */
static void broken_data(const char *name, const char *from, const char *to) {
    const char *root = scratch_dir("broken_data");
    char game[1024], save[1100], p[1200];
    snprintf(game, sizeof game, "%s/game", root);
    snprintf(save, sizeof save, "%s/save", root);
    const char *files[] = {"sprites.json", "tiles.json", "levels.json"};
    for (int i = 0; i < 3; i++) {
        char *text = read_real(files[i]);
        CHECK(text != NULL);
        if (!text) return;
        if (!strcmp(files[i], name)) {
            if (!to) {
                free(text);
                continue;
            }
            char *at = strstr(text, from);
            CHECK(at != NULL);   /* (the test's assumption about the real file) */
            if (at) {
                size_t fl = strlen(from), tl = strlen(to);
                char *edited = malloc(strlen(text) - fl + tl + 1);
                memcpy(edited, text, (size_t)(at - text));
                strcpy(edited + (at - text), to);
                strcat(edited, at + fl);
                free(text);
                text = edited;
            }
        }
        snprintf(p, sizeof p, "%s/%s", game, files[i]);
        write_file(p, text);
        free(text);
    }
    stub_use_game_dir(game, save);
}

/* data_init fails, with a message containing `msg`. */
static void check_data_error(const char *msg, const char *file, int line) {
    if (data_init()) t_fail(file, line, "data_init should fail");
    if (stub_messages != 1) t_fail(file, line, "%d messages, want 1", stub_messages);
    if (!strstr(stub_last_message, msg)) t_fail(file, line, "message \"%s\" should contain \"%s\"", stub_last_message, msg);
}
#define CHECK_DATA_ERROR(msg) check_data_error(msg, __FILE__, __LINE__)

void missing_levels_file(void) {
    broken_data("levels.json", NULL, NULL);
    CHECK_DATA_ERROR("levels.json is missing");
}

void missing_sprites_file(void) {
    broken_data("sprites.json", NULL, NULL);
    CHECK_DATA_ERROR("sprites.json is missing");
}

void missing_tiles_file(void) {
    broken_data("tiles.json", NULL, NULL);
    CHECK_DATA_ERROR("tiles.json is missing");
}

void tile_animation_out_of_range(void) {
    broken_data("tiles.json", "\"tiles\": [12, 14, 16]", "\"tiles\": [12, 14, 1000]");
    CHECK_DATA_ERROR("'tiles' must be a whole number from 0 to");
    CHECK_HAS(stub_last_message, "tiles.json, line");
}

void level_with_old_tile_animations(void) {
    broken_data("levels.json", "\"kind\": 1,", "\"kind\": 1, \"tile_animations\": [],");
    CHECK_DATA_ERROR("tile animations belong in tiles.json");
}

void levels_syntax_error(void) {
    broken_data("levels.json", "\"levels\": [", "\"levels\" [");
    CHECK_DATA_ERROR("levels.json: line 3: expected ':'");
}

void level_ball_size_out_of_range(void) {
    broken_data("levels.json", "\"size\": 2}", "\"size\": 7}");
    CHECK_DATA_ERROR("'size' must be a whole number from 0 to 4");
    CHECK_HAS(stub_last_message, "levels.json, line 7:");
}

void level_ball_at_x_zero(void) {
    broken_data("levels.json", "\"x\": 296", "\"x\": 0");
    CHECK_DATA_ERROR("a ball's x can't be 0");
}

void level_missing_map(void) {
    broken_data("levels.json", "\"map\": \"l01\",", "");
    CHECK_DATA_ERROR("'map' is missing");
}

void bad_password(void) {
    broken_data("levels.json", "\"BATON\"", "\"baton\"");
    CHECK_DATA_ERROR("a password must be 1 to 16 letters A-Z or spaces");
}

void password_too_long(void) {
    broken_data("levels.json", "\"BATON\"", "\"ABCDEFGHIJKLMNOPQ\"");   /* 17 letters */
    CHECK_DATA_ERROR("a password must be 1 to 16 letters A-Z or spaces");
}

void password_of_16_letters_with_spaces(void) {
    broken_data("levels.json", "\"BATON\"", "\"ABCDEFG IJKLMNOP\"");   /* the longest the menu takes */
    CHECK(data_init());
    CHECK_INT(stub_messages, 0);
    CHECK_STR(g_passwords[0], "ABCDEFG IJKLMNOP");
}

void non_latin1_text(void) {
    broken_data("levels.json", "\"BATON\"", "\"\xe2\x82\xac\"");   /* the euro sign */
    CHECK_DATA_ERROR("only Latin-1");
}

void sprites_wrong_grid_size(void) {
    broken_data("sprites.json", "\"ball_frames\": [", "\"ball_frames\": [[6, 7, 8, 9, 10], ");
    CHECK_DATA_ERROR("'ball_frames' must have 4 items");
}

void sprites_frame_out_of_range(void) {
    broken_data("sprites.json", "\"ball_frames\": [[6,", "\"ball_frames\": [[99999,");
    CHECK_DATA_ERROR("'ball_frames' must be a whole number from 0 to");
    char *text = read_real("sprites.json"), where[64];   /* the error's line: ball_frames' in the real file */
    int line = 1;
    for (const char *c = text, *end = text ? strstr(text, "\"ball_frames\": [[6,") : NULL; end && c < end; c++) line += *c == '\n';
    free(text);
    snprintf(where, sizeof where, "sprites.json, line %d:", line);
    CHECK_HAS(stub_last_message, where);
}

void sprites_frame_with_a_size(void) {
    broken_data("sprites.json", "{\"rect\": [0, 0, 56, 66], \"offset\": [-25, -66]}",
                "{\"rect\": [0, 0, 56, 66], \"offset\": [-25, -66], \"size\": [30, 40]}");
    CHECK(data_init());
    CHECK_INT(stub_messages, 0);
    CHECK_INT(g_players_sheet->sizes[0][0], 30);
    CHECK_INT(g_players_sheet->sizes[0][1], 40);
    CHECK_INT(g_players_sheet->sizes[1][0], 56);   /* the next one: its rect's */
}

void sprites_missing_sheet(void) {
    broken_data("sprites.json", "\"players\":", "\"layers\":");
    CHECK_DATA_ERROR("sheet 'players' is missing");
}

void data_file_not_an_object(void) {
    const char *root = scratch_dir("not_object");
    char game[1024], save[1100], p[1200];
    snprintf(game, sizeof game, "%s/game", root);
    snprintf(save, sizeof save, "%s/save", root);
    snprintf(p, sizeof p, "%s/sprites.json", game);
    write_file(p, "[1, 2, 3]");
    stub_use_game_dir(game, save);
    CHECK_DATA_ERROR("sprites.json, line 1: expected an object");
}

/* The levels that have no UFO: the ones the game always left it out of
 * (by their map's number, before levels.json said so). */
void shipped_levels_without_a_ufo(void) {
    use_real_data();
    CHECK(data_init());
    int count = 0;
    for (int i = 0; g_levels[i].name; i++) {
        int k = g_levels[i].kind;
        bool want = k == 19 || k == 24 || k == 29 || k == 41 || k == 47;
        if (g_levels[i].no_ufo != want)
            t_fail(__FILE__, __LINE__, "level %d (%s): no_ufo is %d, want %d", i + 1, g_levels[i].name,
                   g_levels[i].no_ufo, want);
        count += g_levels[i].no_ufo;
    }
    CHECK_INT(count, 5);
    CHECK(!g_levels[0].no_ufo);   /* left out: false */
}

void level_no_ufo_must_be_true_or_false(void) {
    broken_data("levels.json", "\"kind\": 1,", "\"kind\": 1, \"no_ufo\": 1,");
    CHECK_DATA_ERROR("'no_ufo' must be true or false");
    CHECK_HAS(stub_last_message, "levels.json, line");
}

