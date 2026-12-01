
/* The game's state, tables and functions.
 *
 * Types: what is stored (struct fields, globals and statics, data tables)
 * keeps the fixed width it has always had, so it wraps and truncates the same
 * way; what is computed (locals, parameters, return values) is plain int.
 * Storing an int in a narrower field converts it implicitly, no cast needed. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "platform.h"

/* A bouncing ball. */
typedef struct {
    int16_t type;        /* size 0 (smallest) .. 4 (largest); -1 = free slot */
    int16_t kind;        /* colour 0..3, copied to the two halves when it splits */
    int32_t frozen;      /* frames left frozen in place (FREEZE_FRAMES from the freeze bonus) */
    int32_t freeze_anim; /* 0..6, the ice growing / melting */
    float x, y;          /* centre, in screen pixels */
    float accel;         /* vertical acceleration (gravity, wobbles randomly) */
    float vx, vy;
    float time_scale;    /* per-ball speed factor */
} Ball;

/* A harpoon shot. */
typedef struct {
    int16_t kind;        /* SHOT_HARPOON, SHOT_GRAPPLE (sticks longer); -1 = free slot */
    int16_t player;      /* who fired it */
    int16_t mode;        /* SHOT_* */
    int16_t timer;       /* SHOT_STUCK: frames until it goes */
    int16_t hit;         /* 1 once it has hit a ball (or should go) */
    int16_t speed;       /* pixels per frame upwards */
    int16_t x;           /* hit-test x */
    int16_t y_bottom;
    int16_t left;        /* drawing x */
    int16_t y_top;
} Shot;
enum { SHOT_RISING = 0, SHOT_LASER = 1, SHOT_STUCK = 2 };   /* Shot.mode */
enum { SHOT_HARPOON = 0, SHOT_GRAPPLE = 1 };                /* Shot.kind */
enum { HARPOON_STUCK_FRAMES = 15, GRAPPLE_STUCK_FRAMES = 300 };   /* in the ceiling */

/* A player. */
enum { MAX_PLAYERS = 4 };
enum {
    LASER_BULLETS = 3,      /* per shot (twice that with the double shot) */
    LASER_SHOTS = 2,        /* shots of the laser in flight at a time */
    MAX_PLAYER_SHOTS = 2 * LASER_BULLETS * LASER_SHOTS + 2,   /* (and two grapples) */
};
typedef struct {
    int32_t state;          /* PLAYER_* (one bit set) */
    int32_t anim;           /* frames spent in the state */
    int32_t score;
    int16_t x, y;           /* feet, centre */
    int16_t dir;            /* -1 left, 1 right */
    /* the weapon bonuses: frames until each runs out (0: none). They add up:
     * the double shot doubles the harpoons (or grapples) and the laser's
     * bullets; with the laser and the grapple, each shot fires both. */
    int16_t grapple;        /* the harpoons are grapples (they stay in the ceiling) */
    int16_t double_shot;    /* two harpoons at a time, or the laser's bullets doubled */
    int16_t laser;          /* bullets instead of harpoons, LASER_BULLETS per shot */
    int16_t active_shots;
    int16_t shot_ids[MAX_PLAYER_SHOTS];   /* the shots in flight, in the order they were fired */
    int16_t lives;
    int16_t dead;           /* out of lives */
    int16_t shield;         /* frames of invulnerability left */
    int16_t sparkle_period; /* frames between shield sparkles, SPARKLE_PERIOD_MIN..MAX */
    int16_t dying;          /* falling off the screen */
    float fall_y, fall_vy;
    uint8_t fire_latch;     /* fire held since the last shot */
    int32_t hit;            /* touched by a ball */
    /* only shown (game_state_hash leaves them out) */
    int16_t label;          /* the bonus last picked up (BONUS_SHIELD..BONUS_SPLIT): over the head... */
    int16_t label_timer;    /* ...for this many more frames (LABEL_FRAMES) */
    int16_t shield_frames;  /* the shield's frames when it was picked up (the HUD's clock); 0: the shield after a start or a life lost */
    int16_t freeze_timer;   /* frames until the balls this player froze thaw (0: someone else froze them since) */
} Player;
enum { LABEL_FRAMES = 90 };
enum {
    PLAYER_STAND = 0x01, PLAYER_WALK = 0x02, PLAYER_STOP = 0x04, PLAYER_FALL = 0x08, PLAYER_CLIMB = 0x10,
    PLAYER_LAND = 0x20, PLAYER_TURN = 0x40, PLAYER_SHOOT = 0x80, PLAYER_SHOOT_LASER = 0x100, PLAYER_DYING = 0x200,
};
enum { SPARKLE_PERIOD_MIN = 5, SPARKLE_PERIOD_MAX = 11 };   /* shield sparkles come faster while moving */

/* A sprite sheet: a bitmap plus, per frame, the source rectangle, an
 * offset from the drawing position, and the size. */
typedef struct {
    const char *name;           /* bitmap file */
    Surface *surface;           /* once loaded */
    int16_t frames;
    const int16_t (*rects)[4];  /* left, right, top, bottom */
    const int16_t (*offsets)[2];
    const int16_t (*sizes)[2];
} SpriteSheet;

/* A bonus that fell out of a ball. */
typedef struct {
    int16_t type;        /* BONUS_*; -1 = free */
    int16_t x, y;
    int16_t timer;       /* frames until it disappears */
} Bonus;
enum {
    BONUS_SHIELD, BONUS_GRAPPLE, BONUS_DOUBLE_SHOT, BONUS_FREEZE, BONUS_LASER, BONUS_SPLIT,
    BONUS_POINTS,        /* 6..13: points (all the same) */
    BONUS_TYPES = 14,
};
enum { BONUS_FRAMES = 600, BONUS_BLINK_FRAMES = 100 };   /* a bonus stays 10 s, blinking for the last 100 frames */

/* "+10000" rising from a points bonus. */
typedef struct {
    int16_t type;        /* index into POPUP_POINTS (always 0); -1 = free */
    int16_t x, y;
    int16_t timer;       /* frames left */
} ScorePopup;
enum { POPUP_FRAMES = 48 };

/* The UFO that drops new balls. */
typedef struct {
    int16_t type;        /* 0..3: colour, also the kind of the balls it drops; -1 = none */
    int16_t state;       /* UFO_* */
    int16_t counter;     /* frames in UFO_DROPPING */
    int16_t x, y;
    int16_t dx;          /* +-1 */
} Ufo;
enum { UFO_ARRIVING = 0, UFO_LEAVING = 1, UFO_FLYING = 2, UFO_DROPPING = 3 };

/* The burst where a ball split or popped (explode.png): a starburst, then a ring. */
typedef struct {
    int16_t type;        /* 4 - the ball's type (0 the biggest); -1 = free */
    int16_t x, y;        /* the ball's centre */
    int16_t frame;       /* frames shown so far */
} Pop;
enum { POP_BURST_FRAMES = 4, POP_RING_FRAMES = 4 };
#define POP_FRAME(pop) ((pop)->type * 2 + ((pop)->frame >= POP_BURST_FRAMES))   /* in g_explode */

/* A sparkle around a shielded player. */
typedef struct { int16_t active, x, y, frame; } Sparkle;

/* A level: map, starting balls, animated tiles. */
typedef struct { int16_t x, y, type; } LevelBall;   /* lists end with x == 0 */
typedef struct {
    int16_t tile;        /* the tile that's animated where a map has it; 0 ends a list */
    int16_t frame, frames;
    int16_t timer, period;
    const int16_t *tiles;   /* the tile for each frame */
} TileAnim;
typedef struct {
    const char *name;    /* the map's file name without extension; NULL ends the table */
    const LevelBall *balls;
    TileAnim *anims;     /* its copy of the tile set's (their state carries over between plays); NULL for none */
    int16_t kind;        /* the level file's number: picks where players start */
    bool no_ufo;         /* no UFO comes in this level */
} Level;
enum { LEVEL_SPLIT_START = 9, LEVEL_RIGHT_START = 21 };   /* kinds with their own start positions */

/* ------------------------------------------------------------- objects */
#define MAX_BALLS 64
#define MAX_SHOTS (MAX_PLAYERS * MAX_PLAYER_SHOTS)
#define MAX_BONUSES 16
#define MAX_POPUPS 8
#define MAX_SPARKLES 16
#define MAX_POPS 32
#define DIRTY_W 40
#define DIRTY_H 30

/* Everything in play (objects.c). Pools mark free slots with -1 in their
 * first field. */
typedef struct {
    Ball balls[MAX_BALLS];
    Shot shots[MAX_SHOTS];
    Bonus bonuses[MAX_BONUSES];
    ScorePopup popups[MAX_POPUPS];
    Ufo ufo;                  /* type -1: none (one at a time) */
    Sparkle sparkles[MAX_SPARKLES];
    Pop pops[MAX_POPS];
    Player players[MAX_PLAYERS];
    /* Dirty map: one counter per 16x16 cell of the screen, set when something
     * moves away from that cell (the background is redrawn there for that
     * many frames). */
    int16_t dirty[DIRTY_H * DIRTY_W];
    int32_t bounce_speed;     /* BALL_BOUNCE of the ball being moved */
    float game_speed;         /* global time step: set per level, speeds up */
    int16_t password_timer;   /* frames to show the new password */
    int32_t shield_sound;     /* the shield hum is playing */
    int32_t frame_count;      /* flips so far */
} World;
extern World g_world;

/* Per ball type (size), offset by one: index 0 is type -1 (a free slot), which reads as 0. */
extern const int32_t ball_radius[6], ball_bounce[6];
extern const int16_t ball_tiles[6];
#define BALL_RADIUS(type) ball_radius[(type) + 1]   /* 8 8 16 32 64 */
#define BALL_TILES(type) ball_tiles[(type) + 1]     /* size in tiles, for the dirty map */
#define BALL_BOUNCE(type) ball_bounce[(type) + 1]   /* 9 10 11 13 15: speed after hitting the floor */

enum { BALL_FLOOR_Y = 479, BALL_RIGHT_X = 639 };   /* where balls bounce off the floor and the right wall */
enum { PLAYER_HALF_W = 12, PLAYER_HEIGHT = 48 };     /* the hit box around a player's feet */
enum { PLAYER_MIN_X = 40, PLAYER_MAX_X = 599, PLAYER_FLOOR_Y = 447, PLAYER_GONE_Y = 560 };

/* ---------------------------------------------------------------- maps
 * A map in memory (made from its JSON file): int16 width, int16 height (| 0x8000 if there is a
 * foreground layer), then width x height row-major cells for the
 * background, then as many for the foreground, then zeros. A cell is a tile
 * of the tile set; for collisions, the foreground cell indexes the tile
 * set's attributes. */
/* The tiles the levels are made of (tiles.json): tile n is the 16x16
 * square n of the picture, 40 a row. */
typedef struct {
    const char *image;
    int16_t count;
    const uint16_t *attrs;    /* per tile (TILE_*); zero up to 0x4000 (maps index it by cell & 0x3fff) */
    const TileAnim *anims;    /* ends with tile == 0; NULL for none */
} TileSet;
extern TileSet g_tileset;
typedef struct {
    uint8_t *file;            /* the loaded map (map_load) */
    const uint16_t *front;    /* foreground cells */
    int16_t width;            /* in tiles */
    const uint16_t *attrs;    /* g_tileset.attrs */
    Surface *tiles;           /* the tile set's picture */
    int16_t tile_table[1024]; /* map cell -> tile (animated tiles change it) */
    TileAnim *anims;
} LevelMap;
extern LevelMap g_map;
enum { TILE_SOLID = 1, TILE_LADDER = 2, TILE_SPRING = 4 };   /* attribute bits */

/* --------------------------------------------------------------- tables
 * The data tables (data.c): levels, sprite frames, fonts. */
extern Level *g_levels;
extern const char *g_passwords[10];   /* password i starts at level LEVELS_PER_PASSWORD * (i + 1) (0-based: 5i + 4); "" ends the list */
enum { LEVELS_PER_PASSWORD = 5 };
extern const int16_t g_level_sounds[];
extern const int16_t *g_ball_frames, *g_bonus_frames;
#define BALL_FRAME(kind, type) g_ball_frames[(kind) * 5 + (type)]   /* in g_bobbles */
#define BONUS_FRAME(type, n) g_bonus_frames[(type) * 7 + (n)]       /* 7 animation frames */
extern const int32_t popup_points[4];
#define POPUP_POINTS(type) popup_points[type]   /* 10000 20000 30000 60000 */
extern SpriteSheet *g_players_sheet;   /* players.png; also the sparkles */
extern SpriteSheet *g_bobbles;         /* bobbles.png: balls, shots, bonuses, UFO */
extern SpriteSheet *g_freeze_sheet;    /* freeze.png: frozen balls */
extern SpriteSheet *g_hat_sheet;       /* hat.png: player 2's hat, HUD heads */
extern SpriteSheet *g_font;            /* gamefont.png */
extern SpriteSheet *g_big_font;        /* menufont.png */
extern SpriteSheet *g_explode;         /* explode.png: where balls split, per size a burst and a ring */
extern SpriteSheet *g_logo_parts;      /* logo_parts.png: the splash screen's logo in parts (menu.c, tools/logo_parts.py): */
enum { LOGO_PUFFS = 14, LOGO_BALLS = 11,   /* the puffs' outlines, the puffs, the balls, the title */
       LOGO_FRAMES = 2 * LOGO_PUFFS + LOGO_BALLS + 1 };
extern SpriteSheet *g_bonus_hud;       /* bonus_hud.png: the bonuses' badges (BONUS_SHIELD..BONUS_SPLIT) and names (6 + that) */
extern const int16_t *g_font_frames, *g_big_glyphs;
#define FONT_FRAME(ch) g_font_frames[ch]   /* -1: no glyph */

bool data_init(void);   /* load the tables; false (after a message) if the data is missing */
/* A sound effect, sound_<id>.ogg, decoded to 16-bit PCM (kept loaded). */
typedef struct {
    int channels, rate;
    const int16_t *samples;   /* frames * channels */
    uint32_t frames;
} SoundData;
bool data_sound(int id, SoundData *out);   /* false if it's missing or broken: that sound is silent */

/* ------------------------------------------------------------ the game */
/* Sounds (sound_<n>.ogg) */
enum {
    SND_BONUS = 0, SND_FREEZE = 1, SND_SHIELD = 2, SND_PLAYER_HIT = 3, SND_LASER = 4, SND_UFO = 5, SND_SHOT = 6,
    SND_BALL_HIT = 7,
};

/* Mouse and keyboard (set by pump_messages, main.c) */
typedef struct {
    int16_t mouse_x, mouse_y;
    uint8_t mouse_left;
    uint8_t typed_char;       /* first character typed since it was cleared */
} Ui;
extern Ui g_ui;

/* The menu's choices and what lasts from one game to the next (menu.c) */
typedef struct {
    int16_t num_players;      /* 1 .. MAX_PLAYERS */
    int16_t local_players;    /* the menu's choice for local multiplayer: 2 .. MAX_PLAYERS */
    int16_t difficulty;       /* 0 beginner .. 3 expert */
    int16_t start_level;      /* 0-based level the next game starts at: the menu's choice, or the last password level reached */
    int16_t password;         /* the last password reached in play (0 for level 5's), shown on screen */
    int16_t cheat;            /* "BONBON ROSE" */
    uint8_t sound_on, music_on;
    bool music_available;     /* there are music files */
    int32_t high_score;
    int8_t quit;              /* after the menu: 0 play, 1 quit; in a game: leave it */
} Session;
extern Session g_session;

/* Frames. The game runs one frame at a time: game_frame() runs until the
 * screen is flipped, or, while the game waits for keys to be released, for
 * one frame without flipping. Each part of the game (menu, play, a screen
 * transition...) is a step function that picks up where it left off:
 * STEP_WAIT when the frame is over (call again next frame), STEP_DONE when
 * it has finished, without using up the frame (the caller carries on). */
typedef enum { STEP_DONE, STEP_WAIT } Step;

/* main.c */
bool game_frame(void);   /* false when the player has quit */
void pump_messages(void);

/* menu.c, game.c */
Step menu_step(void);    /* done: g_session.quit is 0 to play, 1 to quit */
Step game_step(void);    /* a game of g_session.num_players from start_level, until it's over or the player quits */

/* files.c */
uint8_t *map_load(const char *name, int tiles);   /* cells are tiles 0 .. tiles - 1; stops the game if it's broken */
uint8_t *map_free(uint8_t *data);
const uint16_t *map_front(const uint8_t *file, int16_t *width);   /* a loaded map's foreground cells, and its width */
Surface *picture_load(const char *name);
Surface *tileset_load(void);
typedef struct {
    int8_t frames;   /* black frames shown so far */
    Surface *picture;
} PictureLoad;
Step screen_picture_load(PictureLoad *load, const char *name, Surface **out);
Surface *surface_release(Surface *s);

/* music.c */
void music_init(void);
void music_play(const char *name);   /* "menu", "game": music/<name>.ogg, looping */
void music_stop(void);

/* sound.c */
void sound_init(void);
void sound_shutdown(void);
void sound_play(int sound, bool loop);
void sound_stop(int sound);
void sound_stop_all(void);
int sound_load(const int16_t *ids);
void sound_free_all(void);

/* input.c: actions, and their bits in input_read() */
enum { ACTION_LEFT, ACTION_RIGHT, ACTION_UP, ACTION_DOWN, ACTION_FIRE, ACTION_ENTER, ACTION_ESCAPE, INPUT_ACTIONS };
enum {
    INPUT_LEFT = 1 << ACTION_LEFT, INPUT_RIGHT = 1 << ACTION_RIGHT, INPUT_UP = 1 << ACTION_UP,
    INPUT_DOWN = 1 << ACTION_DOWN, INPUT_FIRE = 1 << ACTION_FIRE, INPUT_ENTER = 1 << ACTION_ENTER,
    INPUT_ESCAPE = 1 << ACTION_ESCAPE,
    INPUT_ALL = (1 << INPUT_ACTIONS) - 1,
};
/* What player 0, 1, or 2 (the cheat's keys) is pressing. In an online game,
 * players 0 and 1 are the two sides' input (net.c), and 2 presses nothing. */
uint8_t input_read(int player);
uint8_t input_read_local(int player);   /* this computer's keys and gamepads, online or not */
uint8_t input_cheat(void);              /* the cheat's keys: INPUT_FIRE more lives, INPUT_ENTER skip the level */
/* Players 0..3's keys: the first bound to an action (KEY_NONE if none); a
 * new one for an action up to ACTION_FIRE (the only key for it, taken from
 * whatever had it; not Escape). */
enum { INPUT_ACTION_KEYS = ACTION_ENTER };   /* the actions whose keys can be changed */
int input_key(int player, int action);
void input_set_key(int player, int action, int key);
void controls_load(void);   /* the save directory's controls.json, if there is one */
bool controls_save(void);   /* the keys, to controls.json (players 1 to 4, their actions up to fire) */
void controls_reset(void);  /* back to the usual keys */

/* gfx.c */
enum { TEXT_CENTRE = 1 };
void gfx_clear(void);
void gfx_flip(void);
void gfx_fill_rect(int x, int y, int w, int h, uint32_t rgb);
void gfx_blit(Surface *s, int sx, int sy, int w, int h, int dx, int dy, bool transparent);
void sprite_draw(const SpriteSheet *sheet, int frame, int x, int y, int clip_left, int clip_right, bool transparent);
void sprite_draw_clipped(const SpriteSheet *sheet, int frame, int x, int y, int clip_left, int clip_right, int clip_top,
                         int clip_bottom, bool transparent);
/* A frame `opacity` (0..255), darker clockwise from 12 o'clock `wipe` (0..1) of the way round (surface_blit_shaded). */
void sprite_draw_shaded(const SpriteSheet *sheet, int frame, int x, int y, int opacity, double wipe);
/* A frame `scale` times the size round its middle, which is moved by (dx, dy) from where it is at (x, y); `opacity` 0..255. */
void sprite_draw_scaled(const SpriteSheet *sheet, int frame, int x, int y, double dx, double dy, double scale, int opacity);
void text_draw(const char *s, int x, int y, int flags);
/* Mark the cells a frame drawn at (x, y) covers dirty for `frames` frames. */
void sprite_mark_dirty(const SpriteSheet *sheet, int frame, int x, int y, int frames);
/* The end of a level: the picture slides down off the screen, then two black frames. */
typedef struct { int16_t phase, step; } Transition;
Step screen_transition(Transition *t);
void tile_draw_mapped(const uint16_t *map, const int16_t *table, int width, int col, int row,
                      int clip_left, int clip_right, Surface *tileset, int x, int y, bool transparent);

/* rng.c: random numbers (PCG32), seeded from the game's clock at the start of each level */
void rng_seed(uint64_t seed);
uint32_t rng_next(void);
int rng_below(int n);   /* 0 .. n - 1, each as likely (n >= 1) */
uint64_t rng_state(void);   /* (for game_state_hash) */
static inline int32_t ftol(double x) {
    if (!(x > -9223372036854775808.0 && x < 9223372036854775808.0)) return 0;
    return (int32_t)(int64_t)x;
}
static inline uint32_t f2u(float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

/* objects.c */
void dirty_mark(int x, int y, int frames);
void dirty_mark_area(int cx, int cy, int x0, int x1, int y0, int y1, int frames);
int ball_alloc(void);
void ball_remove(int ball);
void ball_split(int ball);
int shot_alloc(void);
void shot_remove(int shot);
void bonus_maybe_drop(int ball);
void bonus_remove(int bonus);
int popup_alloc(void);
void popup_remove(int i);
void ufo_remove(void);
int sparkle_alloc(void);
void sparkle_remove(int i);
int pop_alloc(void);
void pop_remove(int i);

/* balls.c */
uint16_t tile_attr_at(const uint16_t *map, int width, const uint16_t *attrs, int x, int y);
uint16_t map_attr_at(int x, int y);   /* tile_attr_at in the level's map (g_map) */
void balls_update(void);
void balls_relaunch(void);

/* player.c */
bool point_in_rect(int x, int y, int left, int top, int right, int bottom);
void player_vs_balls(Player *p);
/* Where player p (0 .. num_players - 1) starts a level of this kind (on the floor, PLAYER_FLOOR_Y). */
int player_start_x(int kind, int p, int num_players);
/* Start of a level (of this kind), and back from the dead. */
void player_spawn(Player *pl, int p, int kind, int num_players);
/* Input, collisions, movement and firing (dying and dead players skip it). */
void player_update(Player *pl, int p, uint8_t keys);
void player_show_weapon(bool playing);
/* Bonuses under the player's feet (dead players still collect them). */
void player_collect(Player *pl);
/* A frame of the weapon bonuses: each runs out on its own. */
void player_weapons_tick(Player *pl);
/* How long a weapon bonus (BONUS_GRAPPLE, BONUS_DOUBLE_SHOT, BONUS_LASER) lasts, in frames, at this difficulty. */
int weapon_frames(int bonus);
/* One of the player's shots went: take it off their list of shots in flight. */
void player_forget_shot(Player *pl, int shot);
/* Dying, respawning and shield sparkles. Returns false for a player who is out of the game. */
bool player_live(Player *pl, int p, int kind, int num_players);
enum { FREEZE_FRAMES = 500 };   /* the freeze bonus */
enum { HIT_VIBRATION_MS = 200 };  /* a phone vibrates this long when its player is hit */

/* draw.c: the game's frame, drawn over what's on the back buffer */
void draw_background(Surface *picture);   /* the dirty cells: picture and tiles; counts them down */
void draw_bonuses(void);
void draw_shots(void);
void draw_ufo(void);
int draw_balls(void);                     /* returns the number of balls */
void draw_player(Player *pl, int p);
void draw_pops(void);                     /* and moves them on */
void draw_sparkles_and_popups(void);
void draw_hud(int num_players, int level);
void bonus_hud_mark(int num_players);   /* the cells under the bonuses' names and badges (before drawing) */
void draw_bonus_hud(int num_players);   /* the names over the heads, and the badges at the bottom */
void hats_load(void);   /* players 3 and 4's hats, from g_hat_sheet's (once it's loaded) */
void hats_free(void);

/* net.c: online play, the players' games (2 to 4) in lockstep */
enum {
    NET_OFF,          /* not online */
    NET_CONNECTING,   /* to the room */
    NET_WAITING,      /* in the room (net_code()): waiting for the other players, or the start */
    NET_READY,        /* started: the online game can begin (net_game_begin) */
    NET_PLAYING,      /* in the online game */
    NET_ENDED,        /* over before its time: net_end_reason() says why */
};
enum {
    NET_END_NONE, NET_END_UNAVAILABLE /* no online play here */, NET_END_NOT_FOUND /* no such room */,
    NET_END_FULL /* the room has all its players, or has started */, NET_END_LEFT /* a player left */,
    NET_END_LOST /* the connection was lost */, NET_END_DESYNC /* the games differ */,
    NET_END_PROTOCOL /* a message that makes no sense */,
    NET_END_VERSION /* the host has another version of the game */,
};
enum { NET_BATCH = 2, NET_HASH_PERIOD = 60 };
int net_state(void);
int net_end_reason(void);
const char *net_code(void);   /* the room's code (NET_WAITING on) */
int net_role(void);           /* this player's number: 0 created the room (player 1); 1 .. 3 joined it */
int net_level(void), net_difficulty(void), net_delay(void);
int net_size(void);           /* the players the room's game needs, 2 .. NET_PLAYERS (the host sets it) */
enum { NET_PLAYERS = MAX_PLAYERS };   /* the most in a room */
/* In the room, before the game (NET_WAITING): the players there, whether
 * each is ready (player 0, the host, always is), and whether the host can
 * start (the room's full, and everyone's ready). */
int net_players(void);
bool net_ready(int player);
bool net_can_start(void);
void net_set_settings(int level, int difficulty, int size);   /* the host: the room's new settings (size: not below net_players) */
void net_set_ready(bool ready);                     /* a guest: ready to play with the room's settings */
void net_start(void);                               /* the host: start (if net_can_start) */
bool net_playing(void);
bool net_waiting(void);       /* playing, but waiting for another player's input */
void net_create(int level, int difficulty);   /* a new room */
void net_join(const char *code);
void net_leave(void);                          /* back to NET_OFF */
/* The online game (main.c, game.c): it begins with the players and settings
 * of the room; before each of its frames, net_frame_begin (false: wait, don't
 * run the frame); after, net_frame_end. */
void net_game_begin(void);
void net_game_end(void);
bool net_frame_begin(void);
void net_frame_end(void);
uint8_t net_input(int player);   /* that player's input for this frame */
uint64_t net_level_seed(void);   /* the random seed for the next level, the same for all */
/* From the platform layer, between frames (server/room.js's messages): */
void net_on_room(int role, const char *code, int level, int difficulty, int size, int settings_n);   /* role: 0 host, 1 guest */
void net_on_settings(int level, int difficulty, int size, int settings_n);
void net_on_players(int players, unsigned ready, int you);   /* ready: bit i for player i; you: this one */
void net_on_start(uint32_t seed, int delay, int players, int you);
void net_on_data(const uint8_t *data, int n);  /* the sender's number, then their message */
void net_on_closed(int why);                   /* NET_END_* */
void net_on_left(int player);                  /* a player left the game */
void net_on_away(int player, bool away);       /* a player switched away from the game, or came back */

/* game.c: a hash of everything that decides how the game goes on (not
 * what's only drawn), to check that two online games are the same */
uint32_t game_state_hash(void);
