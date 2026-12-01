/* Players and bonuses (game/src/player.c): what each bonus does when a
 * player walks over it. */
#include "game.h"
#include "test.h"
#include "tests.h"

static Player *setup(int bonus_type) {
    reset_objects();
    stubs_reset();
    g_session.difficulty = 1;
    Player *pl = &g_world.players[0];
    *pl = (Player){.x = 320, .y = 440};
    g_world.bonuses[3] = (Bonus){.type = bonus_type, .x = 320, .y = 440, .timer = BONUS_FRAMES};
    return pl;
}

void bonus_is_collected_under_the_feet_only(void) {
    Player *pl = setup(BONUS_SHIELD);
    g_world.bonuses[3].x = 329;   /* more than 8 pixels to the side */
    player_collect(pl);
    CHECK_INT(g_world.bonuses[3].type, BONUS_SHIELD);
    CHECK_INT(pl->shield, 0);
    g_world.bonuses[3].x = 328;
    g_world.bonuses[3].y = 456;   /* up to 16 pixels below */
    player_collect(pl);
    CHECK_INT(g_world.bonuses[3].type, -1);
    CHECK_INT(pl->shield, 480);   /* 8 s */
    CHECK_INT(stub_sound_plays[SND_BONUS], 1);
}

void weapon_bonuses_last_less_on_harder_levels(void) {
    Player *pl = setup(BONUS_GRAPPLE);
    player_collect(pl);
    CHECK_INT(pl->grapple, (48 - 1) * 60);
    pl = setup(BONUS_DOUBLE_SHOT);
    g_session.difficulty = 3;
    player_collect(pl);
    CHECK_INT(pl->double_shot, (33 - 3) * 60);
    pl = setup(BONUS_LASER);
    player_collect(pl);
    CHECK_INT(pl->laser, (18 - 1) * 60);
}

/* Each weapon has its own time: another one doesn't change it, the same one
 * starts it again, and each runs out on its own. */
void weapon_bonuses_add_up_and_run_out_one_by_one(void) {
    Player *pl = setup(BONUS_GRAPPLE);
    player_collect(pl);
    for (int i = 0; i < 600; i++) player_weapons_tick(pl);
    g_world.bonuses[3] = (Bonus){.type = BONUS_LASER, .x = 320, .y = 440, .timer = BONUS_FRAMES};
    player_collect(pl);
    g_world.bonuses[3] = (Bonus){.type = BONUS_DOUBLE_SHOT, .x = 320, .y = 440, .timer = BONUS_FRAMES};
    player_collect(pl);
    CHECK_INT(pl->grapple, 47 * 60 - 600);
    CHECK_INT(pl->laser, 17 * 60);
    CHECK_INT(pl->double_shot, 32 * 60);
    g_world.bonuses[3] = (Bonus){.type = BONUS_GRAPPLE, .x = 320, .y = 440, .timer = BONUS_FRAMES};
    player_collect(pl);
    CHECK_INT(pl->grapple, 47 * 60);   /* full again */
    for (int i = 0; i < 17 * 60; i++) player_weapons_tick(pl);
    CHECK_INT(pl->laser, 0);           /* the laser is over, the others go on */
    CHECK_INT(pl->double_shot, 15 * 60);
    CHECK_INT(pl->grapple, 30 * 60);
    for (int i = 0; i < 15 * 60; i++) player_weapons_tick(pl);
    CHECK_INT(pl->double_shot, 0);
    CHECK_INT(pl->grapple, 15 * 60);
}

void freeze_bonus_freezes_every_ball(void) {
    Player *pl = setup(BONUS_FREEZE);
    g_world.balls[0] = (Ball){.type = 2, .x = 100, .y = 100, .freeze_anim = 4};
    g_world.balls[9] = (Ball){.type = 0, .x = 500, .y = 100};
    player_collect(pl);
    CHECK_INT(g_world.balls[0].frozen, FREEZE_FRAMES);
    CHECK_INT(g_world.balls[0].freeze_anim, 0);
    CHECK_INT(g_world.balls[9].frozen, FREEZE_FRAMES);
    CHECK_INT(g_world.balls[1].frozen, 0);   /* a free slot */
    CHECK_INT(stub_sound_plays[SND_FREEZE], 1);
}

void split_bonus_splits_every_ball_once(void) {
    Player *pl = setup(BONUS_SPLIT);
    g_world.balls[0] = (Ball){.type = 2, .x = 100, .y = 100};
    g_world.balls[1] = (Ball){.type = 0, .x = 300, .y = 100};   /* the smallest: can't split */
    player_collect(pl);
    CHECK_INT(count_balls(), 3);   /* two halves of the first (not split again), and the small one */
    int sizes[5] = {0};
    for (int i = 0; i < MAX_BALLS; i++)
        if (g_world.balls[i].type >= 0) sizes[g_world.balls[i].type]++;
    CHECK_INT(sizes[1], 2);
    CHECK_INT(sizes[0], 1);
}

void points_bonus_scores_and_shows_a_popup(void) {
    for (int type = BONUS_POINTS; type < BONUS_TYPES; type++) {
        Player *pl = setup(type);
        player_collect(pl);
        CHECK_INT(pl->score, 10000);
        CHECK_INT(g_world.popups[0].type, 0);
        CHECK_INT(g_world.popups[0].y, 440 - 16);
        CHECK_INT(g_world.popups[0].timer, POPUP_FRAMES);
    }
}

/* ------------------------------------------------------- shots in flight */
static Player *shooter(void) {
    reset_objects();
    stubs_reset();
    Player *pl = &g_world.players[0];
    player_spawn(pl, 0, 1, 1);   /* on the floor: firing doesn't look at the map */
    pl->shield = 0;
    return pl;
}

/* Press fire (after letting go of it). */
static void fire(Player *pl) {
    player_update(pl, 0, 0);
    player_update(pl, 0, INPUT_FIRE);
}

void forgetting_a_shot_keeps_the_others_in_order(void) {
    Player *pl = shooter();
    pl->active_shots = 3;
    pl->shot_ids[0] = 4;
    pl->shot_ids[1] = 7;
    pl->shot_ids[2] = 9;
    player_forget_shot(pl, 7);
    CHECK_INT(pl->active_shots, 2);
    CHECK_INT(pl->shot_ids[0], 4);
    CHECK_INT(pl->shot_ids[1], 9);
    player_forget_shot(pl, 4);
    CHECK_INT(pl->active_shots, 1);
    CHECK_INT(pl->shot_ids[0], 9);
}

void forgetting_a_shot_not_on_the_list_changes_nothing(void) {
    Player *pl = shooter();
    pl->active_shots = 1;
    pl->shot_ids[0] = 5;
    pl->shot_ids[1] = 3;   /* past the end of the list */
    player_forget_shot(pl, 3);
    CHECK_INT(pl->active_shots, 1);
    CHECK_INT(pl->shot_ids[0], 5);
}

/* Firing with both grapples out lets go of the older one, even after an
 * earlier one went and its slot was reused. */
void grapple_lets_go_of_the_oldest_shot(void) {
    Player *pl = shooter();
    pl->grapple = pl->double_shot = 1000;
    fire(pl);   /* slot 0 */
    fire(pl);   /* slot 1 */
    CHECK_INT(pl->active_shots, 2);
    shot_remove(0);   /* the first one goes (as shots_update does it) */
    player_forget_shot(pl, 0);
    fire(pl);   /* slot 0 again */
    CHECK_INT(pl->active_shots, 2);
    CHECK_INT(pl->shot_ids[0], 1);
    CHECK_INT(pl->shot_ids[1], 0);
    fire(pl);   /* both out: let go of the oldest */
    CHECK_INT(g_world.shots[1].hit, 1);
    CHECK_INT(g_world.shots[0].hit, 0);
    CHECK_INT(pl->active_shots, 2);   /* (it's forgotten when it goes) */
}

/* A player who dies with a shot in flight comes back with a new list; the
 * old shot going later doesn't give them a second shot. */
void shots_from_before_dying_dont_free_new_ones(void) {
    Player *pl = shooter();
    fire(pl);   /* slot 0 */
    CHECK_INT(pl->active_shots, 1);
    player_spawn(pl, 0, 1, 1);   /* died and came back; the shot flies on */
    pl->shield = 0;
    CHECK_INT(pl->active_shots, 0);
    fire(pl);   /* slot 1 */
    CHECK_INT(pl->active_shots, 1);
    CHECK_INT(pl->shot_ids[0], 1);
    shot_remove(0);   /* the old shot goes */
    player_forget_shot(pl, 0);
    CHECK_INT(pl->active_shots, 1);
    fire(pl);   /* one shot at a time: nothing */
    CHECK_INT(g_world.shots[2].kind, -1);
}

static int shots_of(int mode, int kind) {
    int n = 0;
    for (int i = 0; i < MAX_SHOTS; i++) n += g_world.shots[i].kind == kind && g_world.shots[i].mode == mode;
    return n;
}

/* The laser fires 3 bullets at a time, two shots of them in flight; with the double shot, 6. */
void the_double_shot_doubles_the_lasers_bullets(void) {
    Player *pl = shooter();
    pl->laser = 1000;
    fire(pl);
    fire(pl);
    fire(pl);   /* two shots out: nothing */
    CHECK_INT(shots_of(SHOT_LASER, SHOT_HARPOON), 6);
    pl = shooter();
    pl->laser = pl->double_shot = 1000;
    fire(pl);
    CHECK_INT(shots_of(SHOT_LASER, SHOT_HARPOON), 6);
    fire(pl);
    fire(pl);
    CHECK_INT(shots_of(SHOT_LASER, SHOT_HARPOON), 12);
    CHECK_INT(pl->active_shots, 12);
    CHECK_INT(shots_of(SHOT_RISING, SHOT_GRAPPLE) + shots_of(SHOT_RISING, SHOT_HARPOON), 0);
}

/* The laser and the grapple: each shot fires the bullets and a grapple, as
 * fast as the bullets, while the player has room for another grapple. */
void with_the_laser_and_the_grapple_both_fire(void) {
    Player *pl = shooter();
    pl->laser = pl->grapple = 1000;
    fire(pl);
    CHECK_INT(shots_of(SHOT_LASER, SHOT_HARPOON), 3);
    CHECK_INT(shots_of(SHOT_RISING, SHOT_GRAPPLE), 1);
    int grapple = -1;
    for (int i = 0; i < MAX_SHOTS; i++)
        if (g_world.shots[i].kind == SHOT_GRAPPLE) grapple = i;
    CHECK_INT(g_world.shots[grapple].speed, 12);   /* the bullets' */
    fire(pl);   /* more bullets; the grapple stays (one at a time) */
    CHECK_INT(shots_of(SHOT_LASER, SHOT_HARPOON), 6);
    CHECK_INT(shots_of(SHOT_RISING, SHOT_GRAPPLE), 1);
    CHECK_INT(g_world.shots[grapple].hit, 0);
    pl = shooter();
    pl->laser = pl->grapple = pl->double_shot = 1000;   /* all three: 6 bullets and up to 2 grapples */
    fire(pl);
    fire(pl);
    CHECK_INT(shots_of(SHOT_LASER, SHOT_HARPOON), 12);
    CHECK_INT(shots_of(SHOT_RISING, SHOT_GRAPPLE), 2);
    CHECK_INT(pl->active_shots, 14);
}

/* ------------------------------------------------------------ vibration */
static Player *hit_player(int p) {
    Player *pl = &g_world.players[p];
    player_spawn(pl, p, 1, 2);   /* on the floor */
    pl->shield = 0;
    pl->hit = 1;                 /* (as if a ball touched them) */
    return pl;
}

void getting_hit_vibrates_the_phone(void) {
    reset_objects();
    stubs_reset();
    stub_net_reset();
    net_leave();
    Player *pl = hit_player(0);
    player_update(pl, 0, 0);
    CHECK_INT(pl->dying, 1);
    CHECK_INT(stub_vibrations, 1);
    CHECK_INT(stub_vibration_ms, HIT_VIBRATION_MS);
    pl = hit_player(1);          /* two players on one device: either */
    player_update(pl, 1, 0);
    CHECK_INT(stub_vibrations, 2);
    pl = hit_player(0);
    pl->shield = 100;            /* a shielded player isn't hit */
    player_update(pl, 0, 0);
    CHECK_INT(stub_vibrations, 2);
}

void online_only_this_devices_player_vibrates(void) {
    reset_objects();
    stubs_reset();
    stub_net_reset();
    net_leave();
    net_join("ABCDE");           /* the guest: player 2 */
    net_on_room(1, "ABCDE", 0, 1, 2, 0);
    net_on_start(1, 3, 2, 1);
    net_game_begin();
    player_update(hit_player(0), 0, 0);   /* the host's player, on the other phone */
    CHECK_INT(stub_vibrations, 0);
    player_update(hit_player(1), 1, 0);
    CHECK_INT(stub_vibrations, 1);
    net_game_end();
}

/* ------------------------------------------------------------ fire button */
void the_fire_button_shows_the_laser_while_the_player_has_it(void) {
    reset_objects();
    stubs_reset();
    stub_net_reset();
    net_leave();
    player_spawn(&g_world.players[0], 0, 1, 2);
    player_spawn(&g_world.players[1], 1, 1, 2);
    player_show_weapon(true);
    stub_fire_button = -1;
    player_show_weapon(true);
    CHECK_INT(stub_fire_button, -1);              /* told only of changes */
    g_world.players[1].laser = 1;                 /* player 2's laser: not this button's */
    player_show_weapon(true);
    CHECK_INT(stub_fire_button, -1);
    g_world.players[0].laser = 1;
    player_show_weapon(true);
    CHECK_INT(stub_fire_button, FIRE_LASER);
    player_show_weapon(false);                    /* the game over: the usual shot */
    CHECK_INT(stub_fire_button, FIRE_HARPOON);

    net_join("ABCDE");                            /* online, as the guest: player 2's */
    net_on_room(1, "ABCDE", 0, 1, 2, 0);
    net_on_start(1, 3, 2, 1);
    net_game_begin();
    g_world.players[0].laser = 1;
    g_world.players[1].laser = 0;
    stub_fire_button = -1;
    player_show_weapon(true);
    CHECK_INT(stub_fire_button, -1);
    g_world.players[1].laser = 1;
    player_show_weapon(true);
    CHECK_INT(stub_fire_button, FIRE_LASER);
    player_show_weapon(false);
    net_game_end();
}
