/* Object pools: find a free slot, and remove an object (which marks the
 * screen cells it covered as dirty, so the background is redrawn there). */
#include "game.h"

World g_world = {.game_speed = 0.5f};

void dirty_mark(int x, int y, int frames) {
    if (x < 0 || x >= DIRTY_W || y < 0 || y >= DIRTY_H) return;
    int16_t *cell = &g_world.dirty[y * DIRTY_W + x];
    if (*cell < frames) *cell = frames;
}

/* Mark the cells (cx + dx, cy + dy) for dx in [x0, x1), dy in [y0, y1). */
void dirty_mark_area(int cx, int cy, int x0, int x1, int y0, int y1, int frames) {
    for (int dy = y0; dy < y1; dy++)
        for (int dx = x0; dx < x1; dx++)
            dirty_mark(cx + dx, cy + dy, frames);
}

/* ------------------------------------------------------------------ balls */
int ball_alloc(void) {
    for (int i = 0; i < MAX_BALLS; i++)
        if (g_world.balls[i].type == -1) return i;
    return -1;
}

void ball_remove(int ball) {
    Ball *b = &g_world.balls[ball];
    double r = BALL_RADIUS(b->type);
    int tx = ftol((double)b->x - r) >> 4;
    int ty = ftol((double)b->y - r) >> 4;
    int n = BALL_TILES(b->type);
    dirty_mark_area(tx, ty, -1, n, -2, n, 2);
    b->type = -1;
}


void ball_split(int ball) {
    Ball *b = &g_world.balls[ball];
    int p = pop_alloc();
    if (p != -1) g_world.pops[p] = (Pop){.type = 4 - b->type, .x = ftol(b->x), .y = ftol(b->y), .frame = 0};
    for (int half = 0; half < 2; half++) {
        int n = ball_alloc();
        if (n == -1) continue;
        Ball *h = &g_world.balls[n];
        h->time_scale = 1.0f;
        h->type = b->type - 1;
        h->kind = b->kind;
        h->x = b->x;
        h->y = b->y;
        h->frozen = 0;
        if (half == 0) {
            h->vy = -14.0f;
            h->accel = -0.4f;
            h->vx = b->vx;
        } else {
            h->vy = -10.0f;
            h->accel = -0.3f;
            h->vx = -b->vx;
        }
    }
}

/* ------------------------------------------------------------------ shots */
int shot_alloc(void) {
    for (int i = 0; i < MAX_SHOTS; i++)
        if (g_world.shots[i].kind == -1) return i;
    return -1;
}

void shot_remove(int shot) {
    Shot *s = &g_world.shots[shot];
    int rows = (s->y_bottom - s->y_top) / 16 + 2;
    dirty_mark_area(s->left >> 4, s->y_top >> 4, -1, 2, -1, rows, 2);
    s->kind = -1;
}

/* ---------------------------------------------------------------- bonuses */
/* A popped ball drops a bonus 28 times in 32. */
void bonus_maybe_drop(int ball) {
    if (rng_below(32) >= 28) return;
    int x = ftol(g_world.balls[ball].x);
    int y = ftol(g_world.balls[ball].y);
    for (int i = 0; i < MAX_BONUSES; i++) {
        if (g_world.bonuses[i].type != -1) continue;
        g_world.bonuses[i].type = rng_below(BONUS_TYPES);
        g_world.bonuses[i].x = x;
        g_world.bonuses[i].y = y;
        g_world.bonuses[i].timer = BONUS_FRAMES;
        return;
    }
}

void bonus_remove(int bonus) {
    Bonus *o = &g_world.bonuses[bonus];
    dirty_mark_area(o->x >> 4, o->y >> 4, -1, 2, -3, 1, 2);
    o->type = -1;
}

/* ---------------------------------------------- score popups, UFO, sparkles */
int popup_alloc(void) {
    for (int i = 0; i < MAX_POPUPS; i++)
        if (g_world.popups[i].type == -1) return i;
    return -1;
}

void popup_remove(int i) {
    ScorePopup *o = &g_world.popups[i];
    dirty_mark_area(o->x >> 4, o->y >> 4, -3, 4, -1, 1, 2);
    o->type = -1;
}

void ufo_remove(void) {
    Ufo *o = &g_world.ufo;
    dirty_mark_area(o->x >> 4, o->y >> 4, -1, 5, -2, 5, 2);
    o->type = -1;
}

int sparkle_alloc(void) {
    for (int i = 0; i < MAX_SPARKLES; i++)
        if (g_world.sparkles[i].active == -1) return i;
    return -1;
}

void sparkle_remove(int i) {
    Sparkle *o = &g_world.sparkles[i];
    dirty_mark_area(o->x >> 4, o->y >> 4, -2, 3, -5, 1, 3);
    o->active = -1;
}

/* ------------------------------------------------------------------- pops */
int pop_alloc(void) {
    for (int i = 0; i < MAX_POPS; i++)
        if (g_world.pops[i].type == -1) return i;
    return -1;
}

/* (the cells it was drawn on are already marked: see pops_mark, game.c) */
void pop_remove(int i) { g_world.pops[i].type = -1; }
