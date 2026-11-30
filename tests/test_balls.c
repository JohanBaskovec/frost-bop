/* Ball movement and collisions (balls.c) and players against balls
 * (player.c), on a small hand-made map. */
#include "game.h"
#include "test.h"
#include "tests.h"

enum { MAP_W = 40, MAP_H = 30 };
enum { CELL_EMPTY = 0, CELL_SOLID = 1, CELL_LADDER = 2, CELL_SPRING = 3 };
static uint16_t map[MAP_W * MAP_H];
static uint16_t attrs[0x4000];

static void use_empty_map(void) {
    memset(map, 0, sizeof map);
    memset(attrs, 0, sizeof attrs);
    attrs[CELL_SOLID] = TILE_SOLID;
    attrs[CELL_LADDER] = TILE_LADDER;
    attrs[CELL_SPRING] = TILE_SPRING;
    g_map.front = map;
    g_map.width = MAP_W;
    g_map.attrs = attrs;
    g_world.game_speed = 0.5f;
}

static void set_cell(int col, int row, uint16_t v) { map[row * MAP_W + col] = v; }

static void setup(void) {
    reset_objects();
    use_empty_map();
    rng_seed(7);
}

/* --------------------------------------------------------- tile lookup */
void tile_attr_at_reads_the_cell_under_a_pixel(void) {
    setup();
    set_cell(3, 2, CELL_SOLID);
    set_cell(4, 2, CELL_LADDER | 0x4000);   /* the top bits don't pick the attribute */
    CHECK_INT(tile_attr_at(map, MAP_W, attrs, 48, 32), TILE_SOLID);
    CHECK_INT(tile_attr_at(map, MAP_W, attrs, 63, 47), TILE_SOLID);
    CHECK_INT(tile_attr_at(map, MAP_W, attrs, 64, 32), TILE_LADDER);
    CHECK_INT(tile_attr_at(map, MAP_W, attrs, 47, 32), 0);
    CHECK_INT(tile_attr_at(map, MAP_W, attrs, 48, 48), 0);
}

/* ---------------------------------------------------------- movement */
void ball_falls_under_gravity(void) {
    setup();
    g_world.balls[0] = (Ball){.type = 2, .x = 320, .y = 100, .vx = 1, .vy = 0, .accel = 0.3f, .time_scale = 1};
    float y0 = g_world.balls[0].y;
    for (int i = 0; i < 10; i++) balls_update();
    CHECK(g_world.balls[0].y > y0);
    CHECK(g_world.balls[0].vy > 0);
    CHECK(g_world.balls[0].x > 320);
}

void frozen_ball_stays_put(void) {
    setup();
    g_world.balls[0] = (Ball){.type = 2, .x = 320, .y = 100, .vx = 3, .vy = 2, .accel = 0.3f, .time_scale = 1, .frozen = 100};
    Ball before = g_world.balls[0];
    for (int i = 0; i < 10; i++) balls_update();
    CHECK(memcmp(&before, &g_world.balls[0], sizeof before) == 0);
}

void game_speed_scales_movement(void) {
    setup();
    g_world.balls[0] = (Ball){.type = 2, .x = 200, .y = 200, .vx = 2, .vy = 0, .accel = 0.3f, .time_scale = 1};
    g_world.balls[1] = g_world.balls[0];
    g_world.balls[1].time_scale = 2;   /* twice as fast */
    balls_update();
    CHECK_NEAR(g_world.balls[0].x - 200, 2 * 0.5, 1e-4);
    CHECK_NEAR(g_world.balls[1].x - 200, 2 * 0.5 * 2, 1e-4);
}

void ball_bounces_off_the_floor(void) {
    setup();
    g_world.balls[0] = (Ball){.type = 2, .x = 320, .y = 470, .vx = 0.5f, .vy = 5, .accel = 0.3f, .time_scale = 1};
    balls_update();
    Ball *b = &g_world.balls[0];
    CHECK(b->vy < 0);
    CHECK(b->accel < 0);                         /* (gravity flips while going up) */
    CHECK(b->y + BALL_RADIUS(2) * 0.7 <= 479.001);
}

void ball_bounces_off_the_walls(void) {
    /* (the probe a radius ahead holds a ball against the wall for a few
     * frames before it turns) */
    setup();
    g_world.balls[0] = (Ball){.type = 3, .x = 25, .y = 200, .vx = -3, .vy = 0, .accel = 0.3f, .time_scale = 1};
    g_world.balls[1] = (Ball){.type = 3, .x = 615, .y = 200, .vx = 3, .vy = 0, .accel = 0.3f, .time_scale = 1};
    double half = BALL_RADIUS(3) * 0.7;
    int outside = 0;
    for (int i = 0; i < 60; i++) {
        balls_update();
        outside += g_world.balls[0].x < half - 0.001 || g_world.balls[1].x > 639 - half + 0.001;
    }
    CHECK(g_world.balls[0].vx > 0);
    CHECK(g_world.balls[1].vx < 0);
    CHECK_INT(outside, 0);
}

void ball_bounces_off_the_ceiling(void) {
    setup();
    g_world.balls[0] = (Ball){.type = 1, .x = 320, .y = 2, .vx = 1, .vy = -9, .accel = -0.3f, .time_scale = 1};
    balls_update();
    CHECK(g_world.balls[0].vy > 0);
    CHECK(g_world.balls[0].y >= 0);
}

void speed_limits_hold(void) {
    setup();
    g_world.balls[0] = (Ball){.type = 2, .x = 320, .y = 200, .vx = 30, .vy = 0, .accel = 0.3f, .time_scale = 1};
    g_world.balls[1] = (Ball){.type = 2, .x = 320, .y = 200, .vx = 1, .vy = 40, .accel = 0.3f, .time_scale = 1};
    g_world.balls[2] = (Ball){.type = 2, .x = 320, .y = 200, .vx = 1, .vy = -40, .accel = -0.3f, .time_scale = 1};
    balls_update();
    CHECK(fabsf(g_world.balls[0].vx) < 30 * 0.8);   /* over 20: slowed by a quarter */
    CHECK_NEAR(fabsf(g_world.balls[1].vy), BALL_BOUNCE(2), 0);
    CHECK_NEAR(fabsf(g_world.balls[2].vy), BALL_BOUNCE(2), 0);
    CHECK(g_world.balls[2].accel > 0);              /* pushed back down */
}

void balls_stay_on_screen(void) {
    /* many balls of every size, a few thousand frames: none escapes, and
     * vertical speed and gravity stay in bounds */
    setup();
    rng_seed(2024);
    for (int i = 0; i < 20; i++)
        g_world.balls[i] = (Ball){.type = (int16_t)(i % 5), .x = 60 + i * 27, .y = 40 + i * 9,
                            .vx = (float)((i % 7) - 3) * 1.3f + 0.1f, .vy = 0, .accel = 0.314f,
                            .time_scale = 1 + (i % 4) * 0.1f};
    int escaped = 0, too_fast = 0, wild_gravity = 0;
    for (int f = 0; f < 5000; f++) {
        balls_update();
        for (int i = 0; i < 20; i++) {
            Ball *b = &g_world.balls[i];
            double half = BALL_RADIUS(b->type) * 0.7;
            if (b->x < half - 0.01 || b->x > 639 - half + 0.01 || b->y < 0 || b->y > 479 - half + 0.01) escaped++;
            if (fabsf(b->vy) > BALL_BOUNCE(b->type)) too_fast++;
            if (fabsf(b->accel) > 0.5f) wild_gravity++;
        }
    }
    CHECK_INT(escaped, 0);
    CHECK_INT(too_fast, 0);
    CHECK_INT(wild_gravity, 0);
    CHECK_INT(count_balls(), 20);
}

void ball_movement_is_deterministic(void) {
    Ball a[MAX_BALLS];
    for (int run = 0; run < 2; run++) {
        setup();
        rng_seed(555);
        g_world.balls[0] = (Ball){.type = 4, .x = 300, .y = 100, .vx = 3.3f, .accel = 0.314f, .time_scale = 1};
        g_world.balls[1] = (Ball){.type = 1, .x = 100, .y = 300, .vx = -2.1f, .accel = 0.314f, .time_scale = 1.2f};
        for (int f = 0; f < 1000; f++) balls_update();
        if (run == 0) memcpy(a, g_world.balls, sizeof a);
    }
    CHECK(memcmp(a, g_world.balls, sizeof a) == 0);
}

/* -------------------------------------------------------------- tiles */
/* A solid platform along row `row`, columns [c0, c1). */
static void platform(int row, int c0, int c1) {
    for (int c = c0; c < c1; c++) set_cell(c, row, CELL_SOLID);
}

void ball_lands_on_a_solid_tile_at_its_bounce_speed(void) {
    /* (checked on the frame it lands: afterwards gravity points up for a
     * while, and the speed limit would bring vy to the same value anyway) */
    setup();
    platform(20, 0, MAP_W);   /* pixel rows 320..335 */
    g_world.balls[0] = (Ball){.type = 2, .x = 320, .y = 250, .vx = 0.5f, .vy = 6, .accel = 0.3f, .time_scale = 1};
    int landings = 0, wrong_speed = 0, inside = 0;
    for (int f = 0; f < 600; f++) {
        float vy_before = g_world.balls[0].vy;
        balls_update();
        if (vy_before > 0 && g_world.balls[0].vy < 0) {   /* turned upwards: landed */
            landings++;
            if (g_world.balls[0].vy != -BALL_BOUNCE(2)) wrong_speed++;
        }
        if (g_world.balls[0].y >= 320) inside++;
    }
    CHECK(landings > 0);
    CHECK_INT(wrong_speed, 0);
    CHECK_INT(inside, 0);   /* never falls through */
}

void ball_hits_the_underside_of_a_tile(void) {
    setup();
    platform(5, 0, MAP_W);   /* pixel rows 80..95 */
    g_world.balls[0] = (Ball){.type = 2, .x = 320, .y = 140, .vx = 0.5f, .vy = -10, .accel = -0.3f, .time_scale = 1};
    int above = 0;
    for (int f = 0; f < 200; f++) {
        balls_update();
        if (g_world.balls[0].y < 96) above++;
    }
    CHECK_INT(above, 0);
}

void ball_bounces_off_a_tile_wall(void) {
    setup();
    for (int r = 0; r < MAP_H; r++) set_cell(30, r, CELL_SOLID);   /* a wall at x 480..495 */
    g_world.balls[0] = (Ball){.type = 2, .x = 400, .y = 300, .vx = 3, .vy = 0, .accel = 0.3f, .time_scale = 1};
    int past = 0, turned = 0;
    for (int f = 0; f < 600; f++) {
        balls_update();
        if (g_world.balls[0].x >= 480) past++;
        if (g_world.balls[0].vx < 0) turned = 1;
    }
    CHECK(turned);
    CHECK_INT(past, 0);
}

void spring_tile_throws_the_ball_back_faster(void) {
    setup();
    for (int r = 0; r < MAP_H; r++) set_cell(30, r, CELL_SPRING);
    g_world.balls[0] = (Ball){.type = 2, .x = 440, .y = 300, .vx = 3, .vy = 0, .accel = 0.3f, .time_scale = 1};
    float fastest_back = 0;
    for (int f = 0; f < 200; f++) {
        balls_update();
        if (-g_world.balls[0].vx > fastest_back) fastest_back = -g_world.balls[0].vx;
    }
    CHECK(fastest_back > 3 * 2);   /* x 4.44 */
}

void ladders_dont_stop_balls(void) {
    setup();
    for (int r = 0; r < MAP_H; r++) set_cell(30, r, CELL_LADDER);
    g_world.balls[0] = (Ball){.type = 2, .x = 400, .y = 300, .vx = 3, .vy = 0, .accel = 0.3f, .time_scale = 1};
    int crossed = 0;
    for (int f = 0; f < 200 && !crossed; f++) {
        balls_update();
        crossed = g_world.balls[0].x > 500;
    }
    CHECK(crossed);
}

/* ------------------------------------------------------ shots vs balls */
void shot_pops_the_ball_it_crosses(void) {
    setup();
    g_world.balls[0] = (Ball){.type = 3, .kind = 1, .x = 300, .y = 200, .vx = 2, .accel = 0.3f, .time_scale = 1};
    g_world.shots[0] = (Shot){.kind = 0, .player = 1, .x = 310, .y_bottom = 440, .y_top = 150};
    balls_update();
    CHECK_INT(g_world.balls[0].type, -1);
    CHECK_INT(count_balls(), 2);            /* two halves */
    CHECK_INT(g_world.balls[1].type, 2);
    CHECK_INT(g_world.shots[0].hit, 1);
    CHECK_INT(g_world.players[1].score, 2000);    /* to whoever fired */
    CHECK_INT(g_world.players[0].score, 0);
    CHECK_INT(stub_sound_plays[SND_BALL_HIT], 1);
}

void shot_must_cover_the_centre(void) {
    setup();
    g_world.balls[0] = (Ball){.type = 3, .x = 300, .y = 200, .vx = 2, .accel = 0.3f, .time_scale = 1};
    g_world.shots[0] = (Shot){.kind = 0, .x = 310, .y_bottom = 440, .y_top = 210};   /* tip below the centre */
    g_world.shots[1] = (Shot){.kind = 0, .x = 340, .y_bottom = 440, .y_top = 100};   /* beside the ball */
    balls_update();
    CHECK_INT(count_balls(), 1);
    CHECK_INT(g_world.shots[0].hit, 0);
    CHECK_INT(g_world.shots[1].hit, 0);
    CHECK_INT(stub_sound_plays[SND_BALL_HIT], 0);
}

void spent_shot_pops_nothing(void) {
    setup();
    g_world.balls[0] = (Ball){.type = 3, .x = 300, .y = 200, .vx = 2, .accel = 0.3f, .time_scale = 1};
    g_world.shots[0] = (Shot){.kind = 0, .hit = 1, .x = 300, .y_bottom = 440, .y_top = 100};
    balls_update();
    CHECK_INT(count_balls(), 1);
}

void shot_pops_one_ball_at_a_time(void) {
    setup();
    g_world.balls[0] = (Ball){.type = 2, .x = 300, .y = 200, .vx = 2, .accel = 0.3f, .time_scale = 1};
    g_world.balls[1] = (Ball){.type = 2, .x = 300, .y = 300, .vx = 2, .accel = 0.3f, .time_scale = 1};
    g_world.shots[0] = (Shot){.kind = 0, .x = 300, .y_bottom = 440, .y_top = 100};
    balls_update();
    CHECK_INT(g_world.players[0].score, 2000);
    CHECK_INT(stub_sound_plays[SND_BALL_HIT], 1);
    CHECK_INT(g_world.balls[0].type, -1);
    CHECK_INT(g_world.balls[1].type, 2);
}

void relaunch_throws_every_ball_up_and_right(void) {
    setup();
    for (int i = 0; i < 10; i++) g_world.balls[i] = (Ball){.type = 2, .x = 100, .y = 100, .frozen = 50, .vx = -9};
    balls_relaunch();
    int ok = 1, gravities = 0;
    for (int i = 0; i < 10; i++) {
        Ball *b = &g_world.balls[i];
        ok &= b->frozen == 0;
        ok &= b->vx >= 3.2f && b->vx < 4.2f;
        ok &= b->vy >= 0 && b->vy < 4;
        ok &= b->accel >= 0.314f && b->accel < 0.405f;
        gravities += b->accel != g_world.balls[0].accel;
    }
    CHECK(ok);
    CHECK(gravities > 0);
    CHECK_INT(g_world.balls[10].type, -1);   /* free slots stay free */
}

/* ------------------------------------------------------------ player.c */
void point_in_rect_includes_its_edges(void) {
    CHECK(point_in_rect(10, 20, 10, 20, 30, 40));
    CHECK(point_in_rect(30, 40, 10, 20, 30, 40));
    CHECK(point_in_rect(15, 25, 10, 20, 30, 40));
    CHECK(!point_in_rect(9, 25, 10, 20, 30, 40));
    CHECK(!point_in_rect(31, 25, 10, 20, 30, 40));
    CHECK(!point_in_rect(15, 19, 10, 20, 30, 40));
    CHECK(!point_in_rect(15, 41, 10, 20, 30, 40));
}

void player_is_hit_by_a_ball_on_their_head(void) {
    setup();
    Player p = {.x = 320, .y = 440};   /* box: x 308..332, y 392..440 */
    g_world.balls[0] = (Ball){.type = 2, .x = 320, .y = 385};   /* box half-size 11.3 */
    player_vs_balls(&p);
    CHECK_INT(p.hit, 1);
}

void player_is_missed_by_a_ball_far_away(void) {
    setup();
    Player p = {.x = 320, .y = 440};
    g_world.balls[0] = (Ball){.type = 4, .x = 100, .y = 100};
    g_world.balls[1] = (Ball){.type = 2, .x = 320, .y = 370};   /* just above the head */
    player_vs_balls(&p);
    CHECK_INT(p.hit, 0);
}

void player_hit_test_uses_the_corners(void) {
    /* Only the corners of the player's box are tested: a small ball in the
     * middle of the player, touching no corner, doesn't count. */
    setup();
    Player p = {.x = 320, .y = 440};
    g_world.balls[0] = (Ball){.type = 0, .x = 320, .y = 416};
    player_vs_balls(&p);
    CHECK_INT(p.hit, 0);
    g_world.balls[0].x = 330;   /* over the right-hand corners' column... */
    g_world.balls[0].y = 436;   /* ...and the bottom one */
    player_vs_balls(&p);
    CHECK_INT(p.hit, 1);
}

void player_ignores_free_ball_slots(void) {
    setup();
    Player p = {.x = 320, .y = 440};
    g_world.balls[0] = (Ball){.type = -1, .x = 320, .y = 420};
    player_vs_balls(&p);
    CHECK_INT(p.hit, 0);
}
