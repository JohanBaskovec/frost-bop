/* Ball movement and collisions. */
#include <math.h>

#include "game.h"

#define TILE_SIZE_INV 0.0625f   /* 1/16: pixels to tiles */
#define SPRING_BOOST  4.4444    /* horizontal speed multiplier on spring tiles */


/* ------------------------------------------------------------ tile lookup */
/* The attribute of the tile under pixel (x, y). */
uint16_t tile_attr_at(const uint16_t *map, int width, const uint16_t *attrs, int x, int y) {
    int cell = (y >> 4) * width + (x >> 4);
    return attrs[map[cell] & 0x3FFF];
}

uint16_t map_attr_at(int x, int y) { return tile_attr_at(g_map.front, g_map.width, g_map.attrs, x, y); }

static uint16_t tile_at(int x, int y) { return map_attr_at(x, y); }

/* Snap a coordinate to the tile grid: to the far edge of its tile when moving
 * forward, the near edge otherwise. */
static float snap_to_tile(float v, int forward) {
    int t = ftol((double)v * TILE_SIZE_INV);
    return (float)((forward ? t + 1 : t) * 16);
}

/* ------------------------------------------------------------- tile sweep */
/* The ball's probe point moved from (old_x, old_y) to
 * (*x, *y). If it entered a solid tile, push it back out along the axis it
 * crossed, and reflect the velocity. Spring tiles also boost vx. */
static void tile_sweep(float old_x, float old_y, float *x, float *y, float *vx, float *vy, float *accel) {
    int ox = ftol(old_x), nx = ftol(*x);
    int tiles_dx = ox / 16 - nx / 16;            /* tiles crossed (positive: moved left) */
    int oy = ftol(old_y), ny = ftol(*y);
    int tiles_dy = oy / 16 - ny / 16;

    uint16_t here = tile_at(nx, ny);
    (void)tile_at(ox, oy);
    uint16_t across_x = tile_at(ftol(*x), oy);    /* moved horizontally only */
    uint16_t across_y = tile_at(ox, ftol(*y));    /* moved vertically only */

    if (here) {
        /* Entered a corner: if only one axis alone hits something, that axis
         * is the one to bounce on. */
        if (!((across_x & TILE_SOLID) && (across_y & TILE_SOLID))) {
            if (across_x & TILE_SOLID) tiles_dy = 0;
            if (across_y & TILE_SOLID) tiles_dx = 0;
        }
        if ((here & TILE_SOLID) && tiles_dx != 0) {
            *vx = -*vx;
            *x = snap_to_tile(*x, tiles_dx > 0);
        }
        if ((here & TILE_SOLID) && tiles_dy != 0) {
            if (*y > old_y) {                     /* moving down: landed on top of the tile */
                *y = snap_to_tile(*y, 0);
                *vy = (float)-g_world.bounce_speed;
                if ((int32_t)f2u(*accel) > 0) *accel = -*accel;
            } else {                              /* moving up: hit the underside */
                *y = snap_to_tile(*y, 1);
                if (f2u(*vy) > 0x80000000u) *vy = -*vy;          /* negative, not -0 */
                if (f2u(*accel) > 0x80000000u) *accel = -*accel;
            }
        }
    }
    if (here & TILE_SPRING) {
        *vx = (float)(-(double)*vx * SPRING_BOOST);
        *x = snap_to_tile(*x, tiles_dx > 0);
    }
}

/* ---------------------------------------------------------- shots vs balls */
/* A shot whose x is inside a ball and whose span covers the
 * ball's centre pops it: sound, maybe a bonus, split, 2000 points. */
static void shots_vs_balls(void) {
    for (Shot *s = g_world.shots; s < g_world.shots + MAX_SHOTS; s++) {
        if (s->kind == -1 || s->hit == 1) continue;
        int sx = s->x, bottom = s->y_bottom, top = s->y_top;
        for (int i = 0; i < MAX_BALLS; i++) {
            Ball *b = &g_world.balls[i];
            if (b->type == -1) continue;
            double r = BALL_RADIUS(b->type);
            int right = ftol((double)b->x + r);
            int cy = ftol(b->y);
            int left = ftol((double)b->x - r);
            if (left < sx && sx < right && cy < bottom && cy > top) {
                sound_play(SND_BALL_HIT, false);
                bonus_maybe_drop(i);
                ball_split(i);
                s->hit = 1;
                g_world.players[s->player].score += 2000;
                ball_remove(i);
                break;                            /* one ball per shot */
            }
        }
    }
}

/* ------------------------------------------------------------ ball update */
/* Move every ball one frame. */
void balls_update(void) {
    shots_vs_balls();
    for (int i = 0; i < MAX_BALLS; i++) {
        Ball *b = &g_world.balls[i];
        int type = b->type;
        g_world.bounce_speed = BALL_BOUNCE(type);      /* (read even for free slots) */
        int radius = BALL_RADIUS(type);
        if (type == -1 || b->frozen) continue;

        /* integrate */
        float old_x = b->x, old_y = b->y;
        double step = g_world.game_speed;
        b->x = (float)((double)b->vx * b->time_scale * step + b->x);
        b->vy = (float)((double)b->accel * b->time_scale * step + b->vy);
        b->y = (float)((double)b->vy * b->time_scale * step + b->y);

        /* gravity wobbles by up to 0.09 per frame, pulled back inside +-0.314 */
        double wobble;
        if ((int32_t)f2u(b->accel) > 0)
            wobble = b->accel > 0.314 ? rng_below(10) * (double)-0.01f : rng_below(10) * (double)0.01f;
        else
            wobble = !(b->accel >= -0.314) ? rng_below(10) * (double)0.01f : rng_below(10) * (double)-0.01f;
        b->accel = (float)(wobble + b->accel);

        /* horizontal speed limits */
        if (b->vx > 3.7) b->vx = (float)((double)b->vx * 0.9809);
        if (!(b->vx >= -3.7)) b->vx = (float)((double)b->vx * 0.9809);
        if ((int32_t)f2u(b->vx) > 0x41a00000) b->vx = (float)((double)b->vx * 0.7687);   /* > 20 */
        if (f2u(b->vx) > 0xc1a00000u) b->vx = (float)((double)b->vx * 0.7687);          /* < -20 */

        /* vertical speed limits: never faster than the bounce speed */
        if (!((double)g_world.bounce_speed >= b->vy)) b->vy = (float)g_world.bounce_speed;
        if ((double)-g_world.bounce_speed > b->vy) {
            b->vy = (float)-g_world.bounce_speed;
            if (f2u(b->accel) > 0x80000000u) b->accel = -b->accel;
        }

        /* screen edges (the collision box is 0.7 x radius) */
        double r = radius, half = r * 0.7, floor_y = BALL_FLOOR_Y;
        if ((double)b->y + half > floor_y) {
            b->y = (float)(floor_y + r * -0.7);
            if ((int32_t)f2u(b->vy) > 0) b->vy = -b->vy;
            if ((int32_t)f2u(b->accel) > 0) b->accel = -b->accel;
        }
        if (f2u(b->y) > 0x80000000u) {           /* above the top */
            b->y = 0.0f;
            if (f2u(b->vy) > 0x80000000u) b->vy = -b->vy;
            if (f2u(b->accel) > 0x80000000u) b->accel = -b->accel;
        }
        if (!((double)b->x - half >= 0.0)) {
            b->x = (float)half;
            b->vx = -b->vx;
        }
        double right_x = BALL_RIGHT_X;
        if ((double)b->x + half > right_x) {
            b->x = (float)(r * -0.7 + right_x);
            b->vx = -b->vx;
        }

        /* Tiles: sweep a probe point one radius ahead along the motion. */
        double mx = (double)b->x - old_x, my = (double)b->y - old_y;
        double k = r / sqrt(my * my + mx * mx);
        float ahead_x = (float)(mx * k), ahead_y = (float)(k * my);
        float probe_x = (float)((double)b->x + ahead_x);
        double py = (double)b->y + ahead_y;
        float probe_y = !(py >= 0.0f) ? 0.0f : (float)py;
        if (!(floor_y >= probe_y)) probe_y = (float)floor_y;
        if (f2u(probe_x) > 0x80000000u) probe_x = 0.0f;
        if (!(right_x >= probe_x)) probe_x = (float)right_x;

        float vx = b->vx, vy = b->vy, accel = b->accel;
        tile_sweep(old_x, old_y, &probe_x, &probe_y, &vx, &vy, &accel);
        b->x = (float)((double)probe_x - ahead_x);
        b->y = (float)((double)probe_y - ahead_y);
        b->vx = vx;
        b->vy = vy;
        b->accel = accel;
    }
}

/* Throw every ball upwards again with a random speed. */
void balls_relaunch(void) {
    for (Ball *b = g_world.balls; b < g_world.balls + MAX_BALLS; b++) {
        if (b->type == -1) continue;
        b->frozen = 0;
        b->vy = (float)((double)rng_below(400) * (double)0.01f);
        b->accel = (float)(rng_below(10) / 100.0 + (double)0.314f);
        b->vx = (float)((double)rng_below(100) * (double)0.01f + 3.2);
    }
}
