/* Music: one tune at a time, looping until it's stopped or another one
 * starts. Tune <name> is music/<name>.ogg (or .wav) in the game directory.
 * The game plays "menu" in the menu and "game" during play.
 */
#include <stdio.h>

#include "game.h"


void music_init(void) {
    g_session.music_available = music_exists("menu") || music_exists("game");
    if (!g_session.music_available) fprintf(stderr, "fb: no music (music/menu.ogg, game.ogg): playing without\n");
}

/* Start tune `name` from the beginning (if the music is on). */
void music_play(const char *name) {
    if (!g_session.music_available || !g_session.music_on) return;
    music_audio_play(name);
}

void music_stop(void) { music_audio_stop(); }
