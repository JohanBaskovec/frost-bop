/* Drawing the game's frame (game.c says when): the background where the
 * dirty map says, then everything in play, then the HUD. */
#include <math.h>
#include <stdio.h>

#include "game.h"

/* Frames in the sprite sheets (sprites.json). */
enum {
    /* g_bobbles */
    FRAME_ROPE = 0,
    FRAME_LASER = 1,
    FRAME_HARPOON_HEAD = 2,   /* 4 frames */
    FRAME_POPUP = 76,         /* + ScorePopup.type */
    FRAME_UFO = 81,           /* 2 frames (the lights blink), then the hatch opening... */
    FRAME_UFO_HATCH = 83,
    UFO_FRAMES = 13,          /* ...13 frames per UFO colour */
    /* g_players_sheet (and g_hat_sheet over it, for players 2 to 4); facing: 0 left, 1 right */
    FRAME_STAND = 1,
    FRAME_WALK = 8,           /* 6 frames facing left; facing right, the 6 before */
    FRAME_STOP = 15,          /* - facing */
    FRAME_LAND = 19,          /* 3 frames; facing right, the 3 before */
    FRAME_TURN = 21,          /* 3 frames backwards; turning right, the 3 before */
    FRAME_SHOOT = 22,         /* 5 frames */
    FRAME_SHOOT_LASER = 27,   /* 2 frames */
    FRAME_FALL = 40,          /* - facing */
    FRAME_CLIMB = 41,         /* 4 frames */
    FRAME_DYING = 45,
    FRAME_SPARKLE = 46,       /* 4 frames */
    /* g_hat_sheet */
    FRAME_HUD_HEAD = 46,      /* + player */
    /* g_freeze_sheet: per ball size 16 frames, from the biggest: 3 of ice
     * growing per colour, then 4 the same for all */
    FREEZE_FRAMES_PER_SIZE = 16,
};

/* The HUD (top of the screen): per player a head with the lives beside it,
 * and the score; the level or high score in the middle. Players 1 and 2 at
 * the left and right edges, 3 and 4 inside them. */
enum {
    HUD_HEAD_Y = 24, HUD_TEXT_Y = 40,
    HUD_TITLE_Y = 8,
    HUD_PASSWORD_Y = 192,
};
static const struct {
    int16_t head_x;    /* where FRAME_HUD_HEAD (+1 on the right: it's drawn right of here) goes */
    int16_t lives_x;   /* the middle of the lives */
    int16_t score_x;   /* the middle of the score */
    bool right;
    int16_t dirty_x0, dirty_x1;   /* the cells redrawn under them (columns) */
} hud[MAX_PLAYERS] = {
    {48, 20, 80, false, 3, 7},        /* (players 1 and 2: as the game always had them) */
    {528, 620, 560, true, 33, 37},
    {176, 148, 208, false, 8, 17},
    {399, 491, 431, true, 24, 32},
};

/* The bonuses (bonus_hud.png). The one a player picks up shows over their
 * head, its badge and name, rising and fading; the bottom of the screen has
 * a quarter per player (in the HUD's order: 1, 3, 4, 2), with a badge for
 * each bonus they have, darker clockwise as its time runs out. */
enum {
    FRAME_BADGE = 0,          /* + BONUS_SHIELD..BONUS_SPLIT */
    FRAME_NAME = 6,           /* + the same */
    LABEL_RISE = 22,          /* pixels it rises */
    LABEL_FADE = 45,          /* its last frames, fading */
    LABEL_TOP = 72,           /* the badge's middle goes no higher (the HUD) */
    HEAD_H = 66,              /* the player's sprite, above their feet */
    BADGES_Y = 464,           /* the badges' middle at the bottom */
    BADGE_STEP = 24,
    MAX_BADGES = 4,           /* at once: shield, grapple, double shot, freeze (the laser goes instead of the two) */
};
static const int8_t quarter[MAX_PLAYERS] = {0, 3, 1, 2};

/* The middle of the badge over the player's head, false if there's none. */
static bool label_at(const Player *pl, int *x, int *y) {
    if (!pl->label_timer || pl->dying || pl->dead) return false;
    int t = LABEL_FRAMES - pl->label_timer, left = LABEL_FRAMES - t;   /* frames shown, frames to go */
    int rise = LABEL_RISE - LABEL_RISE * left * left / (LABEL_FRAMES * LABEL_FRAMES);   /* fast, then slower */
    *x = pl->x < 32 ? 32 : pl->x > SCREEN_W - 32 ? SCREEN_W - 32 : pl->x;
    *y = pl->y - HEAD_H - 22 - rise;
    if (*y < LABEL_TOP) *y = LABEL_TOP;
    return true;
}

/* A player's badges at the bottom: bonuses and how much of their time is gone (0..1). */
static int badges_of(const Player *pl, int16_t *bonus, double *gone) {
    int n = 0;
    double weapon = pl->bonus_frames > 0 ? 1.0 - (double)pl->bonus_timer / pl->bonus_frames : 0.0;
    if (pl->shield && pl->shield_frames) bonus[n] = BONUS_SHIELD, gone[n++] = 1.0 - (double)pl->shield / pl->shield_frames;
    if (pl->laser) {
        bonus[n] = BONUS_LASER, gone[n++] = weapon;
    } else {
        if (pl->shot_kind == SHOT_GRAPPLE) bonus[n] = BONUS_GRAPPLE, gone[n++] = weapon;
        if (pl->max_shots == 2) bonus[n] = BONUS_DOUBLE_SHOT, gone[n++] = weapon;
    }
    if (pl->freeze_timer) bonus[n] = BONUS_FREEZE, gone[n++] = 1.0 - (double)pl->freeze_timer / FREEZE_FRAMES;
    return n;
}

void bonus_hud_mark(int num_players) {
    for (int p = 0; p < num_players; p++) {
        const Player *pl = &g_world.players[p];
        int x, y;
        if (label_at(pl, &x, &y)) dirty_mark_area(0, 0, (x - 32) >> 4, ((x + 31) >> 4) + 1, (y - 10) >> 4, ((y + 21) >> 4) + 1, 2);
        int16_t bonus[MAX_BADGES];
        double gone[MAX_BADGES];
        if (badges_of(pl, bonus, gone)) {
            int col = quarter[p] * DIRTY_W / MAX_PLAYERS;
            dirty_mark_area(0, 0, col, col + DIRTY_W / MAX_PLAYERS, (BADGES_Y - 10) >> 4, ((BADGES_Y + 9) >> 4) + 1, 2);
        }
    }
}

void draw_bonus_hud(int num_players) {
    for (int p = 0; p < num_players; p++) {
        const Player *pl = &g_world.players[p];
        int16_t bonus[MAX_BADGES];
        double gone[MAX_BADGES];
        int n = badges_of(pl, bonus, gone);
        int x = quarter[p] * SCREEN_W / MAX_PLAYERS + SCREEN_W / MAX_PLAYERS / 2 - (n - 1) * BADGE_STEP / 2;
        for (int i = 0; i < n; i++) sprite_draw_shaded(g_bonus_hud, FRAME_BADGE + bonus[i], x + i * BADGE_STEP, BADGES_Y, 255, gone[i]);
    }
    for (int p = 0; p < num_players; p++) {   /* over the badges, if a player stands there */
        const Player *pl = &g_world.players[p];
        int x, y;
        if (!label_at(pl, &x, &y)) continue;
        int t = LABEL_FRAMES - pl->label_timer;
        int opacity = t < 6 ? 255 * (t + 1) / 6 : pl->label_timer < LABEL_FADE ? 255 * pl->label_timer / LABEL_FADE : 255;
        sprite_draw_shaded(g_bonus_hud, FRAME_BADGE + pl->label, x, y, opacity, 0);
        sprite_draw_shaded(g_bonus_hud, FRAME_NAME + pl->label, x, y + 11, opacity, 0);
    }
}

/* Players 3 and 4's hats: player 2's (green), another colour. */
static Surface *hat_tints[MAX_PLAYERS - 2];
static const float hat_hues[MAX_PLAYERS - 2] = {0.0f, 215.0f};   /* red, blue */

/* A copy of the hats with their green turned to `hue` (degrees); the gold bands stay. */
static Surface *hat_tint(const Surface *hats, float hue) {
    Surface *t = surface_create(hats->w, hats->h);
    if (!t) return NULL;
    for (int y = 0; y < hats->h; y++)
        for (int x = 0; x < hats->w; x++) {
            uint32_t p = hats->pixels[y * hats->pitch + x];
            float r = (float)(p >> 16 & 255) / 255.0f, g = (float)(p >> 8 & 255) / 255.0f, b = (float)(p & 255) / 255.0f;
            float max = fmaxf(r, fmaxf(g, b)), min = fminf(r, fminf(g, b)), d = max - min;
            float h = d <= 0 ? 0 : max == r ? fmodf((g - b) / d + 6.0f, 6.0f) : max == g ? (b - r) / d + 2.0f : (r - g) / d + 4.0f;
            float s = max > 0 ? d / max : 0;
            if (p >> 24 != 255 && h >= 1.0f && h <= 3.0f && s > 0.25f) {   /* green (60 to 180 degrees), not the band */
                float hh = hue / 60.0f, f = hh - floorf(hh), v = max;
                float pv = v * (1 - s), q = v * (1 - s * f), u = v * (1 - s * (1 - f));
                float rgb[6][3] = {{v, u, pv}, {q, v, pv}, {pv, v, u}, {pv, q, v}, {u, pv, v}, {v, pv, q}};
                const float *c = rgb[(int)hh % 6];
                p = (p & 0xff000000u) | (uint32_t)lroundf(c[0] * 255) << 16 | (uint32_t)lroundf(c[1] * 255) << 8 |
                    (uint32_t)lroundf(c[2] * 255);
            }
            t->pixels[y * t->pitch + x] = p;
        }
    return t;
}

void hats_load(void) {
    for (int i = 0; i < MAX_PLAYERS - 2; i++) {
        surface_free(hat_tints[i]);
        hat_tints[i] = g_hat_sheet->surface ? hat_tint(g_hat_sheet->surface, hat_hues[i]) : NULL;
    }
}

void hats_free(void) {
    for (int i = 0; i < MAX_PLAYERS - 2; i++) hat_tints[i] = surface_release(hat_tints[i]);
}

void draw_background(Surface *picture) {
    for (int row = 0, y = 0; row < DIRTY_H; row++, y += 16)
        for (int col = 0, x = 0; col < DIRTY_W; col++, x += 16)
            if (g_world.dirty[row * DIRTY_W + col] != 0) gfx_blit(picture, x, y, 16, 16, x, y, false);
    for (int row = 0, y = 0; row < DIRTY_H; row++, y += 16)
        for (int col = 0, x = 0; col < DIRTY_W; col++, x += 16) {
            int16_t *cell = &g_world.dirty[row * DIRTY_W + col];
            if (*cell == 0) continue;
            (*cell)--;
            tile_draw_mapped(g_map.front, g_map.tile_table, g_map.width, col, row, 0, SCREEN_W, g_map.tiles, x, y, true);
        }
}

void draw_bonuses(void) {
    for (int i = 0; i < MAX_BONUSES; i++) {
        Bonus *o = &g_world.bonuses[i];
        if (o->type == -1) continue;
        if (o->timer <= BONUS_BLINK_FRAMES && (g_world.frame_count & 1)) continue;   /* blink before going */
        sprite_draw(g_bobbles, BONUS_FRAME(o->type, (g_world.frame_count / 4) % 7), o->x, o->y, 0, SCREEN_W, true);
    }
}

void draw_shots(void) {
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &g_world.shots[i];
        if (s->kind == -1) continue;
        if (s->mode == SHOT_LASER) {
            sprite_draw(g_bobbles, FRAME_LASER, s->left, s->y_top, 0, SCREEN_W, true);
            continue;
        }
        if (s->mode != SHOT_RISING && s->mode != SHOT_STUCK) continue;
        if (s->mode == SHOT_RISING)   /* the harpoon head */
            sprite_draw(g_bobbles, FRAME_HARPOON_HEAD + (g_world.frame_count / 3) % 4, s->left, s->y_top, 0, SCREEN_W, true);
        for (int y = s->y_top; s->y_bottom > y; y += 32)   /* the rope */
            sprite_draw_clipped(g_bobbles, FRAME_ROPE, s->x, y, 0, SCREEN_W, 0, s->y_bottom, true);
    }
}

void draw_ufo(void) {
    const Ufo *u = &g_world.ufo;
    if (u->type != -1) {
        int colour = u->type * UFO_FRAMES;
        int blink = (g_world.frame_count & 0xf) < 8 ? 0 : 1;
        sprite_draw(g_bobbles, colour + FRAME_UFO + blink, u->x, u->y, 0, SCREEN_W, true);
        if (u->state == UFO_DROPPING)   /* the hatch opening */
            sprite_draw(g_bobbles, u->counter / 4 + colour + FRAME_UFO_HATCH, u->x, u->y, 0, SCREEN_W, true);
    }
}

/* Returns the number of balls. Frozen ones also step their ice. */
int draw_balls(void) {
    int count = 0;
    for (int i = 0; i < MAX_BALLS; i++) {
        Ball *b = &g_world.balls[i];
        if (b->type == -1) continue;
        count++;
        int x = ftol(b->x), y = ftol(b->y);
        if (!b->frozen) {
            sprite_draw(g_bobbles, BALL_FRAME(b->kind, b->type), x, y, 0, SCREEN_W, true);
            continue;
        }
        /* frozen: the ice grows over 7 frames, and melts when it's nearly over */
        int32_t anim = b->freeze_anim;
        int frame = (4 - b->type) * FREEZE_FRAMES_PER_SIZE + (anim < 3 ? b->kind * 3 : 9) + anim;
        if ((g_world.frame_count & 3) == 0) {
            if (b->frozen > 24) {
                if (anim < 6) b->freeze_anim = anim + 1;
            } else if (anim > 0) {
                b->freeze_anim = anim - 1;
            }
        }
        sprite_draw(g_freeze_sheet, frame, x, y, 0, SCREEN_W, true);
    }
    return count;
}

void draw_pops(void) {
    for (int i = 0; i < MAX_POPS; i++) {
        Pop *pop = &g_world.pops[i];
        if (pop->type == -1) continue;
        sprite_draw(g_explode, POP_FRAME(pop), pop->x, pop->y, 0, SCREEN_W, true);
        if (++pop->frame >= POP_BURST_FRAMES + POP_RING_FRAMES) pop_remove(i);
    }
}

/* Sprite frame for the player's state (in g_players_sheet). The short states
 * (stopping, landing, turning, shooting) end here, after their frames. */
static int player_frame(Player *pl) {
    int facing = (pl->dir + 1) >> 1;   /* 0 left, 1 right */
    int frame = 0;
    switch (pl->state) {
    case PLAYER_STAND: return FRAME_STAND;
    case PLAYER_WALK: return FRAME_WALK + (g_world.frame_count / 6) % 6 - ((pl->dir + 1) & ~1) * 3;
    case PLAYER_FALL: return FRAME_FALL - facing;
    case PLAYER_CLIMB: return FRAME_CLIMB + (g_world.frame_count / 8) % 4;
    case PLAYER_DYING: return FRAME_DYING;
    case PLAYER_STOP:
        frame = FRAME_STOP - facing;
        if (++pl->anim > 8) {
            pl->state = PLAYER_LAND;
            pl->anim = 0;
        }
        return frame;
    case PLAYER_LAND:
        frame = FRAME_LAND + pl->anim / 3 - facing * 3;
        if (++pl->anim > 8) {
            pl->state = PLAYER_STAND;
            pl->anim = 0;
        }
        return frame;
    case PLAYER_TURN:
        frame = FRAME_TURN - facing * 3 - pl->anim / 3;
        if (++pl->anim > 8) {
            pl->state = PLAYER_WALK;
            pl->anim = 0;
        }
        return frame;
    case PLAYER_SHOOT:
        frame = FRAME_SHOOT + pl->anim / 4;
        if (++pl->anim > 19) {
            pl->state = PLAYER_STAND;
            pl->anim = 0;
        }
        return frame;
    case PLAYER_SHOOT_LASER:
        frame = FRAME_SHOOT_LASER + pl->anim / 4;
        if (++pl->anim > 7) {
            pl->state = PLAYER_STAND;
            pl->anim = 0;
        }
        return frame;
    }
    return frame;   /* not reached: the state always has one of the values above */
}

void draw_player(Player *pl, int p) {
    int frame = player_frame(pl);
    sprite_draw(g_players_sheet, frame, pl->x, pl->y, 0, SCREEN_W, true);
    if (p == 1) sprite_draw(g_hat_sheet, frame, pl->x, pl->y, 0, SCREEN_W, true);   /* player 2 wears a hat */
    if (p >= 2) {   /* players 3 and 4: in another colour */
        SpriteSheet tinted = *g_hat_sheet;
        tinted.surface = hat_tints[p - 2];
        sprite_draw(&tinted, frame, pl->x, pl->y, 0, SCREEN_W, true);
    }
}

void draw_sparkles_and_popups(void) {
    for (int i = 0; i < MAX_SPARKLES; i++) {
        Sparkle *s = &g_world.sparkles[i];
        if (s->active == -1) continue;
        sprite_draw(g_players_sheet, FRAME_SPARKLE + (s->frame / 3) % 4, s->x, s->y, 0, SCREEN_W, true);
        if (++s->frame > 11) sparkle_remove(i);
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        ScorePopup *pp = &g_world.popups[i];
        if (pp->type == -1) continue;
        sprite_draw(g_bobbles, FRAME_POPUP + pp->type, pp->x, pp->y, 0, SCREEN_W, true);
    }
}

/* Lives and scores at the top, the level number alternating with the high
 * score (every 128 frames), and the password when a new one is reached. */
void draw_hud(int num_players, int level) {
    char buf[64];
    for (int p = 0; p < num_players; p++) {
        dirty_mark_area(0, 0, hud[p].dirty_x0, hud[p].dirty_x1, 1, 3, 2);
        snprintf(buf, sizeof buf, "%d", g_world.players[p].lives);
        sprite_draw(g_hat_sheet, FRAME_HUD_HEAD + hud[p].right, hud[p].head_x, HUD_HEAD_Y, 0, SCREEN_W, true);
        text_draw(buf, hud[p].lives_x, HUD_TEXT_Y, TEXT_CENTRE);   /* left of a head on the left, right of one on the right */
    }
    if ((uint8_t)g_world.frame_count < 128)
        snprintf(buf, sizeof buf, "NIVEAU %i", level + 1);
    else
        snprintf(buf, sizeof buf, "TOP %i", g_session.high_score);
    text_draw(buf, SCREEN_W / 2, HUD_TITLE_Y, TEXT_CENTRE);
    for (int p = 0; p < num_players; p++) {
        int32_t score = g_world.players[p].score;
        if (g_session.high_score < score) g_session.high_score = score;
        snprintf(buf, sizeof buf, "%i", score);
        text_draw(buf, hud[p].score_x, HUD_TEXT_Y, TEXT_CENTRE);
    }
    if (g_world.password_timer) {
        g_world.password_timer--;
        snprintf(buf, sizeof buf, "MOT DE PASSE ! %s", g_passwords[g_session.password]);
        text_draw(buf, SCREEN_W / 2, HUD_PASSWORD_Y, TEXT_CENTRE);
    }
}
