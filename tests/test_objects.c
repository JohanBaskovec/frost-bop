/* The random numbers (crt.c), float truncation (game.h) and object pools
 * (objects.c). */
#include "game.h"
#include "test.h"
#include "tests.h"

void reset_objects(void) {
    for (int i = 0; i < MAX_BALLS; i++) g_world.balls[i] = (Ball){.type = -1};
    for (int i = 0; i < MAX_SHOTS; i++) g_world.shots[i] = (Shot){.kind = -1};
    for (int i = 0; i < MAX_BONUSES; i++) g_world.bonuses[i] = (Bonus){.type = -1};
    for (int i = 0; i < MAX_POPUPS; i++) g_world.popups[i] = (ScorePopup){.type = -1};
    for (int i = 0; i < MAX_SPARKLES; i++) g_world.sparkles[i] = (Sparkle){.active = -1};
    for (int i = 0; i < MAX_POPS; i++) g_world.pops[i] = (Pop){.type = -1};
    g_world.ufo = (Ufo){.type = -1};
    memset(g_world.players, 0, sizeof g_world.players);
    memset(g_world.dirty, 0, sizeof g_world.dirty);
}

int count_balls(void) {
    int n = 0;
    for (int i = 0; i < MAX_BALLS; i++) n += g_world.balls[i].type != -1;
    return n;
}

static int dirty(int col, int row) { return g_world.dirty[row * DIRTY_W + col]; }

/* ------------------------------------------------------------- rng.c */
void rand_matches_pcg32(void) {
    /* PCG's reference output (pcg32-demo: seed 42, stream 54) */
    rng_seed(42);
    CHECK_INT(rng_next(), 0xa15c02b7u);
    CHECK_INT(rng_next(), 0x7b47f409u);
    CHECK_INT(rng_next(), 0xba1d3330u);
    CHECK_INT(rng_next(), 0x83d2f293u);
    CHECK_INT(rng_next(), 0xbfa4784bu);
    CHECK_INT(rng_next(), 0xcbed606eu);
}

void rand_below_is_in_range_and_even(void) {
    rng_seed(7);
    for (int i = 0; i < 100; i++) CHECK_INT(rng_below(1), 0);
    int counts[14] = {0}, out = 0;
    for (int i = 0; i < 140000; i++) {
        int r = rng_below(14);
        if (r < 0 || r >= 14) out++;
        else counts[r]++;
    }
    CHECK_INT(out, 0);
    for (int i = 0; i < 14; i++) CHECK_NEAR(counts[i], 10000, 400);   /* 4 standard deviations */
    rng_seed(7);
    for (int i = 0; i < 1000; i++) {
        int r = rng_below(1023);
        if (r < 0 || r >= 1023) out++;
    }
    CHECK_INT(out, 0);
}

void rand_is_reproducible(void) {
    rng_seed(12345);
    uint32_t a[50];
    for (int i = 0; i < 50; i++) a[i] = rng_next();
    rng_seed(12345);
    int same = 1;
    for (int i = 0; i < 50; i++) same &= rng_next() == a[i];
    CHECK(same);
    rng_seed(12346);   /* a seed one apart: a different sequence */
    int differ = 0;
    for (int i = 0; i < 50; i++) differ += rng_next() != a[i];
    CHECK(differ > 45);
}

/* ------------------------------------------------------------- ftol */
void ftol_truncates_like_x87(void) {
    CHECK_INT(ftol(3.9), 3);
    CHECK_INT(ftol(-3.9), -3);
    CHECK_INT(ftol(0.0), 0);
    CHECK_INT(ftol(-0.5), 0);
    CHECK_INT(ftol(2147483647.0), 2147483647);
    CHECK_INT(ftol(4294967296.0 + 5), 5);   /* past int32: the low half */
    CHECK_INT(ftol(NAN), 0);                /* "integer indefinite" */
    CHECK_INT(ftol(INFINITY), 0);
    CHECK_INT(ftol(1e30), 0);
}

/* -------------------------------------------------------------- dirty */
void dirty_mark_keeps_the_larger_count(void) {
    reset_objects();
    dirty_mark(3, 4, 5);
    dirty_mark(3, 4, 2);
    CHECK_INT(dirty(3, 4), 5);
    dirty_mark(3, 4, 7);
    CHECK_INT(dirty(3, 4), 7);
}

void dirty_mark_ignores_cells_off_screen(void) {
    reset_objects();
    dirty_mark(-1, 0, 2);
    dirty_mark(0, -1, 2);
    dirty_mark(DIRTY_W, 0, 2);
    dirty_mark(0, DIRTY_H, 2);
    int16_t zero[DIRTY_H * DIRTY_W] = {0};
    CHECK(memcmp(g_world.dirty, zero, sizeof zero) == 0);
    /* an area hanging over the corner marks only what's on screen */
    dirty_mark_area(0, 0, -2, 2, -2, 2, 3);
    CHECK_INT(dirty(0, 0), 3);
    CHECK_INT(dirty(1, 1), 3);
    CHECK_INT(dirty(2, 0), 0);
}

/* -------------------------------------------------------------- pools */
void pools_allocate_the_first_free_slot(void) {
    reset_objects();
    CHECK_INT(ball_alloc(), 0);
    g_world.balls[0].type = 1;
    g_world.balls[1].type = 1;
    CHECK_INT(ball_alloc(), 2);
    g_world.balls[0].type = -1;
    CHECK_INT(ball_alloc(), 0);

    CHECK_INT(shot_alloc(), 0);
    CHECK_INT(popup_alloc(), 0);
    CHECK_INT(sparkle_alloc(), 0);
}

void pools_report_full(void) {
    reset_objects();
    for (int i = 0; i < MAX_BALLS; i++) g_world.balls[i].type = 0;
    for (int i = 0; i < MAX_SHOTS; i++) g_world.shots[i].kind = 0;
    for (int i = 0; i < MAX_POPUPS; i++) g_world.popups[i].type = 0;
    for (int i = 0; i < MAX_SPARKLES; i++) g_world.sparkles[i].active = 0;
    CHECK_INT(ball_alloc(), -1);
    CHECK_INT(shot_alloc(), -1);
    CHECK_INT(popup_alloc(), -1);
    CHECK_INT(sparkle_alloc(), -1);
}

void ball_remove_frees_and_marks_dirty(void) {
    reset_objects();
    Ball *b = &g_world.balls[5];
    *b = (Ball){.type = 2, .x = 100, .y = 200};   /* radius 16, 3 tiles */
    ball_remove(5);
    CHECK_INT(b->type, -1);
    /* the ball's box starts at tile (84 >> 4, 184 >> 4) = (5, 11); the area is
     * one tile more to the left, two more above */
    CHECK_INT(dirty(5, 11), 2);
    CHECK_INT(dirty(4, 9), 2);
    CHECK_INT(dirty(7, 13), 2);
    CHECK_INT(dirty(3, 11), 0);
    CHECK_INT(dirty(8, 11), 0);
    CHECK_INT(dirty(5, 8), 0);
    CHECK_INT(dirty(5, 14), 0);
}

void ball_split_makes_two_smaller_balls(void) {
    reset_objects();
    g_world.balls[0] = (Ball){.type = 3, .kind = 2, .x = 100, .y = 200, .vx = 2.5f, .vy = 4, .frozen = 30, .time_scale = 1.3f};
    ball_split(0);

    CHECK_INT(g_world.balls[0].type, 3);
    Ball *a = &g_world.balls[1], *b = &g_world.balls[2];
    CHECK_INT(a->type, 2);
    CHECK_INT(b->type, 2);
    CHECK_INT(a->kind, 2);
    CHECK_INT(b->kind, 2);
    CHECK_NEAR(a->x, 100, 0);
    CHECK_NEAR(b->y, 200, 0);
    CHECK_NEAR(a->vx, 2.5, 0);    /* flying apart */
    CHECK_NEAR(b->vx, -2.5, 0);
    CHECK_NEAR(a->vy, -14, 0);    /* one jumps higher than the other */
    CHECK_NEAR(b->vy, -10, 0);
    CHECK_NEAR(a->accel, -0.4f, 0);
    CHECK_NEAR(b->accel, -0.3f, 0);
    CHECK_INT(a->frozen, 0);
    CHECK_NEAR(a->time_scale, 1, 0);
    CHECK_INT(count_balls(), 3);
}

void smallest_ball_disappears_when_split(void) {
    reset_objects();
    g_world.balls[0] = (Ball){.type = 0, .x = 50, .y = 50};
    ball_split(0);
    ball_remove(0);
    CHECK_INT(count_balls(), 0);
}

void ball_split_with_a_full_pool(void) {
    reset_objects();
    for (int i = 0; i < MAX_BALLS; i++) g_world.balls[i] = (Ball){.type = 1, .x = 10, .y = 10};
    ball_split(7);
    CHECK_INT(count_balls(), MAX_BALLS);
    CHECK_INT(g_world.balls[7].type, 1);   /* untouched */
    /* only one free slot: one half */
    g_world.balls[20].type = -1;
    ball_split(7);
    CHECK_INT(g_world.balls[20].type, 0);
}

void shot_remove_frees_and_marks_dirty(void) {
    reset_objects();
    g_world.shots[3] = (Shot){.kind = 0, .left = 160, .y_top = 100, .y_bottom = 200};
    shot_remove(3);
    CHECK_INT(g_world.shots[3].kind, -1);
    CHECK_INT(dirty(10, 6), 2);    /* the top of the shot */
    CHECK_INT(dirty(10, 12), 2);   /* the bottom */
    CHECK_INT(dirty(9, 5), 2);
    CHECK_INT(dirty(12, 6), 0);
}

/* ------------------------------------------------------------ bonuses */
void bonus_drop_follows_the_random_numbers(void) {
    /* find seeds where the first roll drops a bonus and where it doesn't */
    uint32_t drop_seed = 0, no_drop_seed = 0;
    for (uint32_t s = 1; !drop_seed || !no_drop_seed; s++) {
        rng_seed(s);
        if (rng_below(32) < 28) { if (!drop_seed) drop_seed = s; }
        else if (!no_drop_seed) no_drop_seed = s;
    }

    reset_objects();
    g_world.balls[0] = (Ball){.type = 2, .x = 123.7f, .y = 45.2f};
    g_world.bonuses[0].type = 5;   /* taken: the bonus goes in the next slot */
    rng_seed(drop_seed);
    rng_below(32);
    int want_type = rng_below(BONUS_TYPES);
    rng_seed(drop_seed);
    bonus_maybe_drop(0);
    CHECK_INT(g_world.bonuses[1].type, want_type);
    CHECK_INT(g_world.bonuses[1].x, 123);
    CHECK_INT(g_world.bonuses[1].y, 45);
    CHECK_INT(g_world.bonuses[1].timer, 600);

    reset_objects();
    g_world.balls[0] = (Ball){.type = 2, .x = 10, .y = 10};
    rng_seed(no_drop_seed);
    bonus_maybe_drop(0);
    int none = 1;
    for (int i = 0; i < MAX_BONUSES; i++) none &= g_world.bonuses[i].type == -1;
    CHECK(none);
}

void bonus_drop_rate_is_28_in_32(void) {
    int drops = 0;
    rng_seed(99);
    for (int n = 0; n < 3200; n++) {
        reset_objects();
        g_world.balls[0] = (Ball){.type = 1, .x = 10, .y = 10};
        bonus_maybe_drop(0);
        drops += g_world.bonuses[0].type != -1;
        CHECK(g_world.bonuses[0].type >= -1 && g_world.bonuses[0].type < 14);
    }
    CHECK_NEAR(drops / 3200.0, 28 / 32.0, 0.03);
}

void bonus_drop_with_no_free_slot(void) {
    reset_objects();
    for (int i = 0; i < MAX_BONUSES; i++) g_world.bonuses[i] = (Bonus){.type = 3, .timer = 7};
    g_world.balls[0] = (Ball){.type = 1};
    rng_seed(1);
    bonus_maybe_drop(0);
    int same = 1;
    for (int i = 0; i < MAX_BONUSES; i++) same &= g_world.bonuses[i].type == 3 && g_world.bonuses[i].timer == 7;
    CHECK(same);
}

void other_removals_free_their_slot(void) {
    reset_objects();
    g_world.bonuses[2] = (Bonus){.type = 4, .x = 300, .y = 300};
    bonus_remove(2);
    CHECK_INT(g_world.bonuses[2].type, -1);
    CHECK_INT(dirty(300 >> 4, (300 >> 4) - 1), 2);

    g_world.popups[1] = (ScorePopup){.type = 0, .x = 320, .y = 240};
    popup_remove(1);
    CHECK_INT(g_world.popups[1].type, -1);
    CHECK_INT(dirty(20, 15), 2);

    g_world.ufo = (Ufo){.type = 1, .x = 64, .y = 64};
    ufo_remove();
    CHECK_INT(g_world.ufo.type, -1);
    CHECK_INT(dirty(4, 4), 2);

    g_world.sparkles[4] = (Sparkle){.active = 1, .x = 480, .y = 400};
    sparkle_remove(4);
    CHECK_INT(g_world.sparkles[4].active, -1);
    CHECK_INT(dirty(30, 25), 3);
}

void ball_split_leaves_a_pop(void) {
    reset_objects();
    g_world.balls[0] = (Ball){.type = 3, .x = 100.7f, .y = 200.2f};
    ball_split(0);
    Pop *p = &g_world.pops[0];
    CHECK_INT(p->type, 1);   /* 4 - type: 0 is the biggest */
    CHECK_INT(p->x, 100);
    CHECK_INT(p->y, 200);
    CHECK_INT(p->frame, 0);
    CHECK_INT(POP_FRAME(p), 2);   /* its burst, then its ring */
    p->frame = POP_BURST_FRAMES;
    CHECK_INT(POP_FRAME(p), 3);
    g_world.balls[1] = (Ball){.type = 0, .x = 50, .y = 50};   /* the smallest pops too */
    ball_split(1);
    CHECK_INT(g_world.pops[1].type, 4);
    pop_remove(0);
    CHECK_INT(g_world.pops[0].type, -1);
    CHECK_INT(pop_alloc(), 0);
}

void ball_split_with_no_free_pop(void) {
    reset_objects();
    for (int i = 0; i < MAX_POPS; i++) g_world.pops[i].type = 0;
    g_world.balls[0] = (Ball){.type = 2, .x = 100, .y = 100};
    ball_split(0);
    CHECK_INT(count_balls(), 3);   /* it splits all the same */
    CHECK_INT(pop_alloc(), -1);
}
