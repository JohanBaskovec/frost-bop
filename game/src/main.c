/* Program structure: game_frame sets everything up, then alternates between
 * the menu and the game until the player quits. */
#include "game.h"

Ui g_ui;

/* Take in the typed characters and mouse events that arrived (the game's
 * window messages): the mouse state and the first character typed since
 * g_ui.typed_char was cleared. The game calls this at least once a frame; the
 * mouse it sees changes only here. */
void pump_messages(void) {
    InputEvent e;
    while (input_next(&e)) {
        switch (e.type) {
        case EV_CHAR:
            if (!g_ui.typed_char) g_ui.typed_char = e.a;
            break;
        case EV_MOUSE_MOVE:
            g_ui.mouse_x = e.c & 0xffff;
            g_ui.mouse_y = e.c >> 16;
            break;
        case EV_MOUSE_BUTTON:
            if (e.a == 1) g_ui.mouse_left = e.b & 1;   /* the left button: the only one used */
            break;
        }
    }
}

/* Where game_frame is, from one frame to the next. */
static struct {
    enum { START, BLACK, MENU, PLAY, QUIT } phase;
    int16_t black_frames;   /* BLACK: shown so far */
} program;

bool game_frame(void) {
    for (;;) {
        switch (program.phase) {
        case START:
            pump_messages();
            music_init();
            sound_init();
            video_init();
            program.phase = BLACK;
            break;
        case BLACK:
            if (program.black_frames < 2) {
                program.black_frames++;
                gfx_clear();
                gfx_flip();
                return true;
            }
            g_session.quit = 0;
            program.phase = MENU;
            break;
        case MENU:
            if (menu_step() == STEP_WAIT) return true;
            program.phase = g_session.quit == 0 ? PLAY : QUIT;
            if (program.phase == PLAY && net_state() == NET_READY) net_game_begin();   /* an online game */
            break;
        case PLAY: {
            /* online, a frame runs once both players' input for it is here */
            if (!net_frame_begin()) {
                pump_messages();
                return true;
            }
            Step step = game_step();
            net_frame_end();
            player_show_weapon(step == STEP_WAIT);
            if (step == STEP_WAIT) return true;
            net_game_end();
            g_session.quit = 0;
            program.phase = MENU;
            break;
        }
        case QUIT:
            video_shutdown();
            sound_shutdown();
            music_stop();
            return false;
        }
    }
}
