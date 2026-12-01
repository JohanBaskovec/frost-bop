/* Players: where they start, moving, firing, against balls, bonuses, dying. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"

enum {
    SPAWN_SHIELD_FRAMES = 240,   /* 4 s of shield at the start and after dying */
    SHIELD_BONUS_FRAMES = 480,   /* 8 s */
    /* weapon bonuses last this many seconds, less one per difficulty level */
    GRAPPLE_SECONDS = 48, DOUBLE_SHOT_SECONDS = 33, LASER_SECONDS = 18,
};

int weapon_frames(int bonus) {
    int seconds = bonus == BONUS_GRAPPLE ? GRAPPLE_SECONDS : bonus == BONUS_DOUBLE_SHOT ? DOUBLE_SHOT_SECONDS : LASER_SECONDS;
    return (seconds - g_session.difficulty) * 60;
}

void player_weapons_tick(Player *pl) {
    if (pl->grapple) pl->grapple--;
    if (pl->double_shot) pl->double_shot--;
    if (pl->laser) pl->laser--;
}

/* Floor at x for a player to start on: no wall under them or right beside them. */
static bool start_clear(int x) {
    if (x < PLAYER_MIN_X || x > PLAYER_MAX_X) return false;
    for (int dx = -16; dx <= 16; dx += 16)
        if (map_attr_at(x + dx, PLAYER_FLOOR_Y) & TILE_SOLID) return false;
    return true;
}

int player_start_x(int kind, int p, int num_players) {
    if (num_players <= 2) {   /* (as the game always had it) */
        switch (kind) {
        case LEVEL_SPLIT_START: return p == 0 ? 128 : 232;
        case LEVEL_RIGHT_START: return p != 0 ? 528 : num_players < 2 ? 464 : 400;
        default: return num_players < 2 ? 319 : 279 + 80 * p;   /* the middle */
        }
    }
    /* 3 or 4 players: spread out, then each moved off any wall to the nearest
     * clear floor, not on top of the players before */
    int x[MAX_PLAYERS];
    for (int i = 0; i <= p && i < MAX_PLAYERS; i++) {
        int want = kind == LEVEL_SPLIT_START ? (const int[]){128, 232, 424, 528}[i]   /* either side of the pillar */
                 : kind == LEVEL_RIGHT_START ? 400 + 64 * i                          /* right of the block */
                 : 319 - 40 * (num_players - 1) + 80 * i;                           /* around the middle */
        x[i] = want;
        for (int d = 0; d < SCREEN_W; d += 4) {
            int try[2] = {want - d, want + d}, found = 0;
            for (int k = 0; k < 2 && !found; k++) {
                bool ok = start_clear(try[k]);
                for (int q = 0; q < i && ok; q++) ok = abs(try[k] - x[q]) >= 48;
                if (ok) x[i] = try[k], found = 1;
            }
            if (found) break;
        }
    }
    return x[p];
}

bool point_in_rect(int x, int y, int left, int top, int right, int bottom) {
    return !(x < left || y < top || right < x || bottom < y);
}

/* Set p->hit if a corner of the player's box is inside a ball's box (a
 * square of half-size radius * sqrt(2) / 2 around its centre). */
void player_vs_balls(Player *p) {
    float px = (float)p->x, py = (float)p->y;
    for (int i = 0; i < MAX_BALLS; i++) {
        Ball *b = &g_world.balls[i];
        if (b->type == -1) continue;
        int r = BALL_RADIUS(b->type);
        double half_w = PLAYER_HALF_W;
        float player_left = (float)(px - half_w), player_top = (float)(py - (double)PLAYER_HEIGHT);
        float player_right = (float)(half_w + px), player_bottom = py;
        double half = sqrt((double)(r * r * 2)) * 0.5;
        float ball_half = (float)half;
        float ball_left = (float)((double)b->x - half);        /* unrounded half here... */
        float ball_top = (float)((double)b->y - ball_half);     /* ...the stored float from here on */
        int bottom = ftol((double)b->y + ball_half);
        int right = ftol((double)b->x + ball_half);
        int top = ftol(ball_top), left = ftol(ball_left);
        if (point_in_rect(ftol(player_left), ftol(player_top), left, top, right, bottom) ||
            point_in_rect(ftol(player_right), ftol(player_top), left, top, right, bottom) ||
            point_in_rect(ftol(player_right), ftol(player_bottom), left, top, right, bottom) ||
            point_in_rect(ftol(player_left), ftol(player_bottom), left, top, right, bottom))
            p->hit = 1;
    }
}

/* Once a frame: the shot this device's player has (player 1, or online this
 * side's) goes to the page's fire button when it changes; out of a game, the
 * usual one. */
void player_show_weapon(bool playing) {
    static int shown = FIRE_HARPOON;
    const Player *pl = &g_world.players[net_playing() ? net_role() : 0];
    int fire = playing && pl->laser ? FIRE_LASER : FIRE_HARPOON;
    if (fire != shown) device_fire_button(fire);
    shown = fire;
}

void player_spawn(Player *pl, int p, int kind, int num_players) {
    pl->state = PLAYER_STAND;
    pl->anim = 0;
    pl->x = player_start_x(kind, p, num_players);
    pl->y = PLAYER_FLOOR_Y;
    pl->grapple = pl->double_shot = pl->laser = 0;
    pl->active_shots = 0;
    pl->shield = SPAWN_SHIELD_FRAMES;
    pl->shield_frames = 0;
    pl->label_timer = 0;
}

/* A new shot, if there's room for it. */
static void shot_fire(Player *pl, int p, int kind, int mode, int speed, int x, int y_bottom) {
    int n = shot_alloc();
    if (n == -1 || pl->active_shots >= MAX_PLAYER_SHOTS) return;
    Shot *s = &g_world.shots[n];
    pl->fire_latch = 1;
    pl->shot_ids[pl->active_shots++] = n;
    pl->anim = 0;
    s->kind = kind;
    s->player = p;
    s->hit = 0;
    s->mode = mode;
    s->speed = speed;
    s->x = s->left = x;
    s->y_bottom = y_bottom;
    s->y_top = y_bottom - 24;
}

enum { HARPOON_SPEED = 5, LASER_SPEED = 12 };
/* Where the laser's bullets come from: the hat and both hands, then (with the double shot) further out. */
static const int8_t laser_from[2 * LASER_BULLETS][2] = {{4, 0}, {-4, 8}, {12, 8}, {-12, 16}, {20, 16}, {4, 24}};

/* Fire: harpoons (grapples with the grapple bonus), one at a time, two with
 * the double shot; firing with a grapple out lets go of the oldest. With the
 * laser, bullets (twice as many with the double shot), and a grapple with
 * them while there's room for one, as fast as the bullets. */
static void player_fire(Player *pl, int p) {
    int ropes = pl->double_shot ? 2 : 1, ropes_out = 0, bullets_out = 0, oldest_rope = -1;
    for (int k = 0; k < pl->active_shots; k++) {
        int id = pl->shot_ids[k];
        if (g_world.shots[id].mode == SHOT_LASER) {
            bullets_out++;
        } else {
            if (oldest_rope == -1) oldest_rope = id;
            ropes_out++;
        }
    }
    int kind = pl->grapple ? SHOT_GRAPPLE : SHOT_HARPOON;
    if (pl->laser) {
        int bullets = LASER_BULLETS * ropes;
        if (bullets_out + bullets > bullets * LASER_SHOTS) return;
        sound_play(SND_LASER, false);
        pl->state = PLAYER_SHOOT_LASER;
        for (int j = 0; j < bullets; j++)
            shot_fire(pl, p, SHOT_HARPOON, SHOT_LASER, LASER_SPEED, pl->x + laser_from[j][0], pl->y + laser_from[j][1]);
        if (pl->grapple && ropes_out < ropes) shot_fire(pl, p, SHOT_GRAPPLE, SHOT_RISING, LASER_SPEED, pl->x + 4, pl->y);
        return;
    }
    if (ropes_out >= ropes) {
        if (pl->grapple && oldest_rope != -1) g_world.shots[oldest_rope].hit = 1;   /* let go of it */
        return;
    }
    sound_play(SND_SHOT, false);
    pl->state = PLAYER_SHOOT;
    shot_fire(pl, p, kind, SHOT_RISING, HARPOON_SPEED, pl->x + 4, pl->y);
}

/* The list keeps the order the shots were fired in (a grapple let go of is
 * the oldest). A shot that isn't on it changes nothing: a player who died and
 * came back has a new list, while their old shots fly on. */
void player_forget_shot(Player *pl, int shot) {
    for (int k = 0; k < pl->active_shots; k++) {
        if (pl->shot_ids[k] != shot) continue;
        memmove(&pl->shot_ids[k], &pl->shot_ids[k + 1], (size_t)(pl->active_shots - k - 1) * sizeof *pl->shot_ids);
        pl->active_shots--;
        return;
    }
}

/* Walking sideways; against a wall, step off the top of a ladder. */
static bool player_walk(Player *pl, int dir) {
    int x = pl->x + 3 * dir;
    if (!(map_attr_at(x, pl->y) & TILE_SOLID)) {
        pl->x = x;
        if (dir < 0 && pl->x < PLAYER_MIN_X) pl->x = PLAYER_MIN_X;
        if (dir > 0 && pl->x > PLAYER_MAX_X) pl->x = PLAYER_MAX_X;
        if (pl->state & PLAYER_WALK) {
            pl->dir = dir;
            return true;
        }
        if (pl->state != PLAYER_TURN) {
            pl->state = PLAYER_TURN;
            pl->anim = 0;
            pl->dir = dir;
        }
    } else if ((map_attr_at(pl->x, pl->y) & TILE_LADDER) && !(map_attr_at(pl->x, pl->y - 16) & TILE_LADDER)) {
        pl->y = (pl->y & 0xfff0) - 1;
    }
    return false;
}

void player_update(Player *pl, int p, uint8_t keys) {
    if (pl->dying || pl->dead) return;
    player_vs_balls(pl);
    if (pl->hit) {
        pl->hit = 0;
        if (!pl->shield) {
            sound_play(SND_PLAYER_HIT, false);
            if (!net_playing() || p == net_role()) device_vibrate(HIT_VIBRATION_MS);   /* this device's player */
            pl->dying = 1;
            pl->fall_y = (float)pl->y;
            pl->fall_vy = -8.0f;
        }
    }
    if (pl->y < PLAYER_FLOOR_Y && map_attr_at(pl->x, pl->y + 1) == 0) {
        pl->state = PLAYER_FALL;
        pl->anim = 0;
        pl->y += 4;
        if (pl->y > PLAYER_FLOOR_Y) pl->y = PLAYER_FLOOR_Y;
        return;
    }
    if (pl->state & PLAYER_FALL) {
        pl->state = PLAYER_LAND;
        pl->anim = 0;
    }

    bool walking = false;
    if ((keys & INPUT_LEFT) && pl->x > PLAYER_MIN_X) walking = player_walk(pl, -1);
    if ((keys & INPUT_RIGHT) && pl->x < PLAYER_MAX_X) walking = player_walk(pl, 1) || walking;
    if (!walking && (pl->state & PLAYER_WALK)) {
        pl->state = PLAYER_STOP;
        pl->anim = 0;
    }

    bool climbing = false;
    if ((keys & INPUT_UP) && (map_attr_at(pl->x, pl->y) & TILE_LADDER)) {
        climbing = true;
        pl->state = PLAYER_CLIMB;
        pl->anim = 0;
        pl->y -= 2;
    }
    if ((keys & INPUT_DOWN) && pl->y < PLAYER_FLOOR_Y && (map_attr_at(pl->x, pl->y + 1) & TILE_LADDER)) {
        climbing = true;
        pl->state = PLAYER_CLIMB;
        pl->anim = 0;
        pl->y += 2;
        if (pl->y > PLAYER_FLOOR_Y) pl->y = PLAYER_FLOOR_Y;
    }
    if (!climbing && (pl->state & PLAYER_CLIMB)) {
        pl->state = PLAYER_STAND;
        pl->anim = 0;
    }

    /* stopping slides one more pixel per frame */
    if ((pl->state & PLAYER_STOP) && !(map_attr_at(pl->x + pl->dir, pl->y) & TILE_SOLID)) {
        pl->x += pl->dir;
        if (pl->x < PLAYER_MIN_X) pl->x = PLAYER_MIN_X;
        if (pl->x > PLAYER_MAX_X) pl->x = PLAYER_MAX_X;
    }

    if (!(keys & INPUT_FIRE))
        pl->fire_latch = 0;
    else if (!pl->fire_latch)
        player_fire(pl, p);
}

void player_collect(Player *pl) {
    for (int i = 0; i < MAX_BONUSES; i++) {
        Bonus *o = &g_world.bonuses[i];
        if (o->type == -1) continue;
        int bx = o->x, by = o->y;
        if (bx - 8 > pl->x || bx + 8 < pl->x || by - 16 > pl->y || by < pl->y) continue;
        if (o->type <= BONUS_SPLIT) {   /* its name over the head */
            pl->label = o->type;
            pl->label_timer = LABEL_FRAMES;
        }
        switch (o->type) {
        case BONUS_SHIELD:
            sound_play(SND_BONUS, false);
            pl->shield = pl->shield_frames = SHIELD_BONUS_FRAMES;
            break;
        case BONUS_GRAPPLE:
            sound_play(SND_BONUS, false);
            pl->grapple = (int16_t)weapon_frames(BONUS_GRAPPLE);
            break;
        case BONUS_DOUBLE_SHOT:
            sound_play(SND_BONUS, false);
            pl->double_shot = (int16_t)weapon_frames(BONUS_DOUBLE_SHOT);
            break;
        case BONUS_FREEZE:   /* every ball */
            sound_play(SND_FREEZE, false);
            for (int p = 0; p < MAX_PLAYERS; p++) g_world.players[p].freeze_timer = 0;
            pl->freeze_timer = FREEZE_FRAMES;
            for (int b = 0; b < MAX_BALLS; b++) {
                if (g_world.balls[b].type == -1) continue;
                g_world.balls[b].frozen = FREEZE_FRAMES;
                g_world.balls[b].freeze_anim = 0;
            }
            break;
        case BONUS_LASER:
            sound_play(SND_BONUS, false);
            pl->laser = (int16_t)weapon_frames(BONUS_LASER);
            break;
        case BONUS_SPLIT:   /* every ball that can be split */
            sound_play(SND_BONUS, false);
            bool split[MAX_BALLS];
            for (int b = 0; b < MAX_BALLS; b++) split[b] = g_world.balls[b].type > 0;
            for (int b = 0; b < MAX_BALLS; b++) {
                if (!split[b]) continue;
                ball_split(b);
                ball_remove(b);
            }
            break;
        default: {   /* BONUS_POINTS.. */
            sound_play(SND_BONUS, false);
            int n = popup_alloc();
            if (n == -1) break;
            ScorePopup *pp = &g_world.popups[n];
            pp->type = 0;
            pp->x = bx;
            pp->y = by - 16;
            pp->timer = POPUP_FRAMES;
            pl->score += POPUP_POINTS(pp->type);
            break;
        }
        }
        bonus_remove(i);
    }
}

bool player_live(Player *pl, int p, int kind, int num_players) {
    if (pl->dying) {   /* jump up, then fall off the bottom of the screen */
        pl->state = PLAYER_DYING;
        pl->anim = 0;
        pl->y = ftol(pl->fall_y);
        pl->fall_y = (float)((double)pl->fall_y + pl->fall_vy);
        pl->fall_vy = (float)((double)pl->fall_vy + 0.25);
        if (pl->y >= PLAYER_GONE_Y) {
            pl->dying = 0;
            if (--pl->lives > 0)
                player_spawn(pl, p, kind, num_players);
            else
                pl->dead = 1;
        }
    }
    if (pl->dead) return false;

    if (pl->shield && g_world.frame_count % pl->sparkle_period == 0) {
        /* sparkles come faster while moving */
        if (pl->state != PLAYER_STAND) {
            if (--pl->sparkle_period < SPARKLE_PERIOD_MIN) pl->sparkle_period = SPARKLE_PERIOD_MIN;
        } else if (++pl->sparkle_period > SPARKLE_PERIOD_MAX) {
            pl->sparkle_period = SPARKLE_PERIOD_MAX;
        }
        int n = sparkle_alloc();
        if (n != -1) {
            g_world.sparkles[n].active = 0;
            g_world.sparkles[n].frame = 0;
            g_world.sparkles[n].x = pl->x;
            g_world.sparkles[n].y = pl->y;
        }
    }
    return true;
}
