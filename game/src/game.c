/* The game: game_step plays one level after another until the game is over
 * or the player quits.
 *
 * Each frame: read input and move the players (player.c), move everything
 * else, then redraw (draw.c). Drawing is incremental: only screen cells
 * marked in the dirty map (by whatever moved away from them) get their
 * background redrawn, then all sprites are drawn on top. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "game.h"

LevelMap g_map;

/* the background picture behind the level's tiles */
static Surface *bg_picture;

enum { END_GAME_OVER = 1, END_LEVEL_DONE = 2 };
enum {
    START_LIVES = 3,
    CLEARED_FRAMES = 300,    /* the level ends 5 s after the last ball */
    PASSWORD_FRAMES = 600,   /* a new password shows for 10 s */
    CURTAIN_FRAMES = 32,     /* the black curtain opening at the start... */
    CURTAIN_STEP = 15,       /* ...shrinks by this many lines a frame */
};

/* The UFO: comes down from above the screen to its flying height, wanders
 * between two x limits, drops one ball and climbs away. */
enum {
    UFO_ARRIVAL_ODDS = 1023,   /* each frame (once the level's delay is over), 1 in this many: a UFO comes */
    UFO_DROP_ODDS = 255,       /* each frame it flies, 1 in this many: it drops its ball */
    UFO_DROP_FRAMES = 43,      /* the hatch opens for this long before the ball falls */
    UFO_START_X = 320,
    UFO_HIDDEN_Y = -64,        /* above the screen: where it comes from and goes */
    UFO_FLY_Y = 64,
    UFO_CLIMB_SPEED = 3,       /* pixels a frame, coming and going */
    UFO_MIN_X = 104, UFO_MAX_X = 487,
    UFO_BALL_SIZE = 2,
};

/* Per difficulty (0 beginner .. 3 expert): the starting game speed, and the
 * frames before a UFO may come. The game speeds up as it's played. */
static const struct { float speed; int16_t ufo_delay; } difficulties[4] = {
    {0.1f, 3000}, {0.3f, 2000}, {0.5f, 1000}, {0.7f, 500},
};
#define GAME_SPEED_UP 0.00005f   /* added each frame... */
#define GAME_SPEED_MAX 1.5       /* ...up to this */

/* The background picture, a new one every 12 levels. */
static const char *const backgrounds[] = {"game_3", "game_4", "game_2", "game_1"};
enum { LEVELS_PER_BACKGROUND = 12 };

typedef struct {   /* a game in progress */
    int16_t num_players;
    int16_t level, next_level;
    bool no_ufo;
    int16_t ufo_delay;     /* frames before a UFO may appear */
    int16_t cleared;       /* nonzero: frames since the last ball went */
    int16_t curtain;       /* frames of the opening curtain left */
    int16_t curtain_h;     /* its height */
    uint8_t end;           /* END_* */
} Round;

/* Where game_step is, from one frame to the next. */
static struct {
    enum { START, LEVEL, LOADING, PLAYING, ENDING } phase;
    Round round;
    PictureLoad load;        /* the level's background picture */
    Transition transition;   /* the end of a level */
} game;

/* A loaded level map: width, height, then the layers. Its width and its
 * foreground (taken to be there: without one, it reads the zeros after the
 * background). */
static const uint16_t *map_front(const uint8_t *file, int16_t *width) {
    const uint16_t *cells = (const uint16_t *)(file + 4);
    int height = cells[-1] & 0x7fff;
    *width = cells[-2];
    return cells + *width * height;
}

/* ----------------------------------------------------------- the world */
/* Animated tiles: step each animation and redraw the cells that show it. */
static void tiles_animate(void) {
    if (!g_map.anims) return;
    for (TileAnim *a = g_map.anims; a->tile != 0; a++) {
        if (++a->timer <= a->period) continue;
        a->timer = 0;
        if (++a->frame >= a->frames) a->frame = 0;
        g_map.tile_table[a->tile] = a->tiles[a->frame];
        for (int row = 0; row < DIRTY_H; row++)
            for (int col = 0; col < DIRTY_W; col++)
                if (g_map.front[g_map.width * row + col] == a->tile)
                    dirty_mark(col, row, 2);
    }
}

/* Shots: rise until they hit the ceiling, where a harpoon sticks for a
 * moment and a grapple for 5 seconds; then they go. */
static void shots_update(void) {
    for (int i = 0; i < MAX_SHOTS; i++) {   /* the cells they leave */
        Shot *s = &g_world.shots[i];
        if (s->kind == -1) continue;
        int rows = (s->y_bottom - s->y_top) / 16 + 2;
        dirty_mark_area(s->left >> 4, s->y_top >> 4, -1, 2, -1, rows, 3);
    }
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &g_world.shots[i];
        if (s->kind == -1) continue;
        uint16_t attr;
        switch (s->mode) {
        case SHOT_RISING:
        case SHOT_LASER:
            if (s->mode == SHOT_LASER) s->y_bottom -= s->speed;   /* the whole beam moves */
            s->y_top -= s->speed;
            if (s->y_top < 0) {
                s->y_top = 0;
                attr = TILE_SOLID;
            } else {
                attr = map_attr_at(s->left, s->y_top);
            }
            if (!(attr & TILE_SOLID)) break;
            s->y_top = (s->y_top + 15) & 0xfff0;
            if (s->mode == SHOT_LASER) {
                s->hit = 1;
            } else if (s->kind == SHOT_HARPOON) {
                s->mode = SHOT_STUCK;
                s->timer = HARPOON_STUCK_FRAMES;
            } else if (s->kind == SHOT_GRAPPLE) {
                s->mode = SHOT_STUCK;
                s->timer = GRAPPLE_STUCK_FRAMES;
            }
            break;
        case SHOT_STUCK:
            if (--s->timer <= 0) s->hit = 1;
            break;
        }
        if (s->hit == 0) continue;

        player_forget_shot(&g_world.players[s->player], i);
        int rows = ((s->y_bottom - s->y_top) >> 4) + 1;
        dirty_mark_area((s->left - 8) >> 4, s->y_top >> 4, 0, 2, 0, rows, 2);
        shot_remove(i);
    }
}

/* Bonuses fall until they land, and blink out after 10 s. */
static void bonuses_update(void) {
    for (int i = 0; i < MAX_BONUSES; i++)   /* the cells they leave */
        if (g_world.bonuses[i].type != -1)
            dirty_mark_area(g_world.bonuses[i].x >> 4, g_world.bonuses[i].y >> 4, -1, 2, -4, 1, 3);
    for (int i = 0; i < MAX_BONUSES; i++) {
        Bonus *o = &g_world.bonuses[i];
        if (o->type == -1) continue;
        if (map_attr_at(o->x, o->y + 4) != 0) {
            if (o->y & 0xf) o->y = (o->y + 15) & 0xfff0;
        } else {
            o->y += 4;
        }
        if (--o->timer == 0) bonus_remove(i);
    }
}

/* Score popups rise for a moment. */
static void popups_update(void) {
    for (int i = 0; i < MAX_POPUPS; i++)   /* the cells they leave */
        if (g_world.popups[i].type != -1)
            dirty_mark_area(g_world.popups[i].x >> 4, g_world.popups[i].y >> 4, -3, 4, -1, 1, 3);
    for (int i = 0; i < MAX_POPUPS; i++) {
        ScorePopup *pp = &g_world.popups[i];
        if (pp->type == -1) continue;
        pp->y -= 2;
        if (--pp->timer == 0) popup_remove(i);
    }
}

/* Sparkles stay put (drawing animates them), but they're gone after a few frames. */
static void sparkles_mark(void) {
    for (int i = 0; i < MAX_SPARKLES; i++)
        if (g_world.sparkles[i].active != -1)
            dirty_mark_area(g_world.sparkles[i].x >> 4, g_world.sparkles[i].y >> 4, -2, 3, -5, 1, 3);
}

/* Pops stay put, but each frame may be bigger than the last: mark the cells
 * this frame's covers (so they're redrawn while it shows, and for two frames
 * after it's gone). */
static void pops_mark(void) {
    for (int i = 0; i < MAX_POPS; i++) {
        const Pop *pop = &g_world.pops[i];
        if (pop->type != -1) sprite_mark_dirty(g_explode, POP_FRAME(pop), pop->x, pop->y, 3);
    }
}

/* The UFO comes down, wanders left and right, now and then drops a ball,
 * and leaves when the level is clear. */
static void ufo_update(Round *r) {
    if (g_world.ufo.type != -1)   /* the cells it leaves */
        dirty_mark_area(g_world.ufo.x >> 4, g_world.ufo.y >> 4, -1, 5, -2, 5, 3);
    if (!r->no_ufo) {
        if (r->ufo_delay != 0) {
            r->ufo_delay--;
        } else if (rng_below(UFO_ARRIVAL_ODDS) == 0 && g_world.ufo.type == -1) {
            sound_play(SND_UFO, false);
            Ufo *u = &g_world.ufo;
            u->type = rng_below(4);
            u->state = UFO_ARRIVING;
            u->counter = 0;
            u->x = UFO_START_X;
            u->y = UFO_HIDDEN_Y;
        }
    }
    Ufo *u = &g_world.ufo;
    if (u->type != -1) {
        switch (u->state) {
        case UFO_ARRIVING:
            u->y += UFO_CLIMB_SPEED;
            if (u->y >= UFO_FLY_Y) {
                u->state = UFO_FLYING;
                u->counter = 0;
                u->dx = 1;
            }
            break;
        case UFO_LEAVING:
            u->y -= UFO_CLIMB_SPEED;
            if (u->y <= UFO_HIDDEN_Y) ufo_remove();
            break;
        case UFO_FLYING:
            u->x += u->dx;
            if (u->x < UFO_MIN_X || u->x > UFO_MAX_X) u->dx = -u->dx;
            if (rng_below(UFO_DROP_ODDS) == 0) {
                u->state = UFO_DROPPING;
                u->counter = 0;
            }
            if (r->cleared != 0) {
                u->state = UFO_LEAVING;
                u->counter = 0;
            }
            break;
        case UFO_DROPPING:
            if (++u->counter <= UFO_DROP_FRAMES) break;
            u->state = UFO_LEAVING;
            u->counter = 0;
            int n = ball_alloc();
            if (n == -1) break;
            Ball *b = &g_world.balls[n];
            b->type = UFO_BALL_SIZE;
            b->x = (float)u->x;
            b->y = (float)u->y;
            b->kind = u->type;
            b->time_scale = (float)(b->kind * 0.1 + 1.0);
            b->frozen = 0;
            b->vy = (float)(rng_below(400) * (double)0.01f);
            b->accel = (float)(rng_below(10) / 100.0 + (double)0.314f);
            b->vx = (float)-(rng_below(100) * (double)0.01f + 3.2);
            break;
        }
    }
}

/* Balls move (frozen ones thaw a frame). */
static void balls_move(void) {
    for (int i = 0; i < MAX_BALLS; i++) {   /* the cells they leave */
        Ball *b = &g_world.balls[i];
        if (b->type == -1) continue;
        if (b->frozen) b->frozen--;
        double radius = BALL_RADIUS(b->type);
        int cx = ftol((double)b->x - radius) >> 4;
        int cy = ftol((double)b->y - radius) >> 4;
        int n = BALL_TILES(b->type);
        dirty_mark_area(cx, cy, -1, n, -2, n, 2);
    }
    balls_update();
}

/* ---------------------------------------------------------------- frames */
/* The shield hum plays while anyone has a shield. */
static void shield_hum(Round *r) {
    bool shielded = false;
    for (int p = 0; p < r->num_players; p++) {
        if (!g_world.players[p].shield) continue;
        shielded = true;
        if (!g_world.shield_sound) {
            g_world.shield_sound = 1;
            sound_play(SND_SHIELD, true);
        }
    }
    if (!shielded && g_world.shield_sound) {
        g_world.shield_sound = 0;
        sound_stop(SND_SHIELD);
    }
}

/* Weapon bonuses run out; the players move, then mark the cells they're in. */
static void players_update(Round *r) {
    for (int p = 0; p < r->num_players; p++) {
        Player *pl = &g_world.players[p];
        if (pl->bonus_timer && --pl->bonus_timer == 0) {
            pl->shot_kind = SHOT_HARPOON;
            pl->laser = 0;
            pl->max_shots = 1;
        }
        uint8_t keys = input_read(p);
        if (keys & INPUT_ESCAPE) g_session.quit = 1;
        player_update(pl, p, keys);
        player_collect(pl);
    }
    for (int p = 0; p < r->num_players; p++)
        dirty_mark_area(g_world.players[p].x >> 4, g_world.players[p].y >> 4, -2, 3, -5, 1, 3);
}

/* Draw the frame; the level ends when it's clear (a while after) or everyone is out. */
static void frame_draw(Round *r) {
    draw_background(bg_picture);
    draw_bonuses();
    draw_shots();
    draw_ufo();
    if (draw_balls() != 0)
        r->cleared = 0;
    else if (r->cleared == 0)
        r->cleared = 1;
    draw_pops();

    int out = 0;
    for (int p = 0; p < r->num_players; p++) {
        Player *pl = &g_world.players[p];
        if (player_live(pl, p, g_levels[r->level].kind, r->num_players))
            draw_player(pl, p);
        else
            out++;
        if (pl->shield) pl->shield--;
    }
    if (out == r->num_players) r->end = END_GAME_OVER;
    draw_sparkles_and_popups();
    if (r->cleared && ++r->cleared > CLEARED_FRAMES) r->end = END_LEVEL_DONE;
    draw_hud(r->num_players, r->level);
    if (r->curtain) {   /* the black curtain opening from the middle */
        gfx_fill_rect(0, (SCREEN_H - r->curtain_h) / 2, SCREEN_W, r->curtain_h, 0);
        r->curtain_h -= CURTAIN_STEP;
        r->curtain--;
    }
    gfx_flip();
}

/* One frame of play. Everything that moves marks the cells it leaves in the
 * dirty map first, so the background is redrawn there. */
static void frame_run(Round *r) {
    pump_messages();
    if (g_session.cheat) {   /* player 3's fire: lives; enter: skip the level */
        uint8_t keys = input_read(2);
        if (keys & INPUT_FIRE) g_world.players[0].lives = g_world.players[1].lives = START_LIVES;
        if (keys & INPUT_ENTER) r->end = END_LEVEL_DONE;
    }
    double speed = (double)g_world.game_speed + (double)GAME_SPEED_UP;   /* the game speeds up */
    g_world.game_speed = (float)speed;
    if (speed > GAME_SPEED_MAX) g_world.game_speed = (float)GAME_SPEED_MAX;
    if (r->curtain) dirty_mark_area(0, 0, 0, DIRTY_W, 0, DIRTY_H, 3);
    tiles_animate();
    shield_hum(r);
    players_update(r);
    balls_move();
    shots_update();
    bonuses_update();
    popups_update();
    sparkles_mark();
    ufo_update(r);
    pops_mark();   /* (after everything that can split a ball) */
    frame_draw(r);
}

/* ---------------------------------------------------------------- levels */
/* Load the level's pictures and maps (its background picture starts the
 * screen, which takes two black frames). */
static Step level_load(Round *r) {
    Level *lv = &g_levels[r->level];
    int bg = (r->level + 1) / LEVELS_PER_BACKGROUND;
    int last_bg = (int)(sizeof backgrounds / sizeof *backgrounds) - 1;
    char name[64];
    snprintf(name, sizeof name, "%s.png", backgrounds[bg < last_bg ? bg : last_bg]);
    if (screen_picture_load(&game.load, name, &bg_picture) == STEP_WAIT) return STEP_WAIT;

    g_map.tiles = tileset_load();
    snprintf(name, sizeof name, "%s.json", lv->name);
    g_map.file = map_load(name, g_tileset.count);
    g_map.front = map_front(g_map.file, &g_map.width);
    g_map.attrs = g_tileset.attrs;
    for (int i = 0; i < (int)(sizeof g_map.tile_table / sizeof *g_map.tile_table); i++) g_map.tile_table[i] = i;

    SpriteSheet *sheets[] = { g_players_sheet, g_bobbles, g_freeze_sheet, g_hat_sheet, g_font, g_explode };
    for (size_t i = 0; i < sizeof sheets / sizeof *sheets; i++) sheets[i]->surface = picture_load(sheets[i]->name);
    return STEP_DONE;
}

static void level_unload(void) {
    SpriteSheet *sheets[] = { g_explode, g_font, g_hat_sheet, g_freeze_sheet, g_bobbles, g_players_sheet };
    for (size_t i = 0; i < sizeof sheets / sizeof *sheets; i++) sheets[i]->surface = surface_release(sheets[i]->surface);
    g_map.file = map_free(g_map.file);
    g_map.tiles = surface_release(g_map.tiles);
    bg_picture = surface_release(bg_picture);
}

static void level_start(Round *r) {
    Level *lv = &g_levels[r->level];
    for (int p = 0; p < r->num_players; p++) {
        Player *pl = &g_world.players[p];
        player_spawn(pl, p, lv->kind, r->num_players);
        pl->dir = 1;
        pl->sparkle_period = SPARKLE_PERIOD_MAX;
        pl->dying = 0;
    }
    r->no_ufo = lv->no_ufo;
    for (int i = 0; i < MAX_BALLS; i++) g_world.balls[i].type = -1;
    for (int i = 0; i < MAX_SHOTS; i++) g_world.shots[i].kind = -1;
    for (int i = 0; i < MAX_BONUSES; i++) g_world.bonuses[i].type = -1;
    for (int i = 0; i < MAX_POPUPS; i++) g_world.popups[i].type = -1;
    for (int i = 0; i < MAX_SPARKLES; i++) g_world.sparkles[i].active = -1;
    for (int i = 0; i < MAX_POPS; i++) g_world.pops[i].type = -1;
    g_world.ufo.type = -1;

    const LevelBall *lb = lv->balls;
    for (int i = 0; lb[i].x != 0; i++) {
        int n = ball_alloc();
        if (n == -1) continue;
        Ball *b = &g_world.balls[n];
        b->type = lb[i].type;
        b->x = (float)lb[i].x;
        b->y = (float)lb[i].y;
        b->kind = rng_below(4);
        b->time_scale = (float)(b->kind * 0.1 + 1.0);
    }
    g_map.anims = lv->anims;
    balls_relaunch();

    r->cleared = 0;
    r->curtain = CURTAIN_FRAMES;
    r->next_level = r->level + 1;
    /* a password every 5 levels, while there are passwords */
    int password = r->next_level / LEVELS_PER_PASSWORD - 1;
    if (r->next_level % LEVELS_PER_PASSWORD == 0 && password < (int)(sizeof g_passwords / sizeof *g_passwords) &&
        *g_passwords[password]) {
        g_world.password_timer = PASSWORD_FRAMES;
        g_session.password = password;
        g_session.start_level = r->level;   /* the password's level */
    } else {
        g_world.password_timer = 0;
    }
    music_play("game");
    r->end = 0;
    g_world.shield_sound = 0;
}

/* A game from g_session.start_level, one frame at a time, until it's over or the
 * player quits (g_session.quit 1). */
Step game_step(void) {
    Round *r = &game.round;
    for (;;) {
        switch (game.phase) {
        case START:
            game.round = (Round){ .num_players = g_session.num_players };
            if (net_playing()) {   /* both sides the same: nothing left from earlier games, animations in step */
                memset(g_world.players, 0, sizeof g_world.players);
                g_world.frame_count = 0;
            }
            sound_load(g_level_sounds);
            for (int p = 0; p < 2; p++) {
                g_world.players[p].lives = START_LIVES;
                g_world.players[p].dead = 0;
                g_world.players[p].score = 0;
            }
            r->level = g_session.start_level;
            g_session.quit = 0;
            game.phase = LEVEL;
            break;
        case LEVEL:
            if (g_levels[r->level].name == 0) {   /* after the last level: again, harder */
                r->level = 0;
                if (++g_session.difficulty > 2) g_session.difficulty = 2;
            }
            rng_seed(net_playing() ? net_level_seed() : (uint64_t)clock_ms());
            if (g_session.difficulty >= 0 && g_session.difficulty < 4) {
                g_world.game_speed = difficulties[g_session.difficulty].speed;
                r->ufo_delay = difficulties[g_session.difficulty].ufo_delay;
            }
            game.phase = LOADING;
            break;
        case LOADING:
            if (level_load(r) == STEP_WAIT) return STEP_WAIT;
            level_start(r);
            if (!g_session.quit) r->curtain_h = SCREEN_H;
            game.phase = PLAYING;
            break;
        case PLAYING:
            if (!r->end && !g_session.quit) {
                frame_run(r);
                return STEP_WAIT;
            }
            game.phase = ENDING;
            break;
        case ENDING:
            if (screen_transition(&game.transition) == STEP_WAIT) return STEP_WAIT;
            music_stop();
            sound_stop_all();
            if (r->end & END_GAME_OVER) g_session.quit = 1;
            if (r->end & END_LEVEL_DONE) r->level = r->next_level;
            level_unload();
            if (!g_session.quit) {
                game.phase = LEVEL;
                break;
            }
            sound_free_all();
            game.phase = START;
            return STEP_DONE;
        }
    }
}

/* ------------------------------------------------------------- the hash */
/* FNV-1a over the bytes of each thing that decides how play goes on. Structs
 * with padding go field by field. */
static uint32_t hash_bytes(uint32_t h, const void *p, size_t n) {
    for (const uint8_t *b = p; n--; b++) h = (h ^ *b) * 16777619u;
    return h;
}
#define HASH(h, v) ((h) = hash_bytes((h), &(v), sizeof (v)))

uint32_t game_state_hash(void) {
    uint32_t h = 2166136261u;
    const Round *r = &game.round;
    HASH(h, r->num_players), HASH(h, r->level), HASH(h, r->next_level), HASH(h, r->no_ufo), HASH(h, r->ufo_delay);
    HASH(h, r->cleared), HASH(h, r->end), HASH(h, game.phase);
    uint64_t rng = rng_state();
    HASH(h, rng);
    HASH(h, g_world.balls), HASH(h, g_world.shots), HASH(h, g_world.bonuses), HASH(h, g_world.ufo);   /* (no padding) */
    HASH(h, g_world.game_speed), HASH(h, g_world.bounce_speed), HASH(h, g_world.password_timer);
    HASH(h, g_session.difficulty), HASH(h, g_session.quit);
    for (int p = 0; p < 2; p++) {
        const Player *pl = &g_world.players[p];
        HASH(h, pl->state), HASH(h, pl->anim), HASH(h, pl->score), HASH(h, pl->x), HASH(h, pl->y), HASH(h, pl->dir);
        HASH(h, pl->bonus_timer), HASH(h, pl->shot_kind), HASH(h, pl->active_shots), HASH(h, pl->max_shots);
        HASH(h, pl->laser), HASH(h, pl->shot_ids), HASH(h, pl->lives), HASH(h, pl->dead), HASH(h, pl->shield);
        HASH(h, pl->dying), HASH(h, pl->fall_y), HASH(h, pl->fall_vy), HASH(h, pl->fire_latch), HASH(h, pl->hit);
    }
    return h;
}
