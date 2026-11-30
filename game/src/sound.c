/* Sound effects: up to 16 loaded at a time. Each sound has one voice; playing it again
 * restarts it. */
#include <stdio.h>

#include "game.h"

#define MAX_SOUNDS 16
static bool sound_ok;               /* the sound device opened */
static int sounds[MAX_SOUNDS];      /* voice per slot, -1 if none */

void sound_init(void) {
    if (sound_ok) return;
    for (int i = 0; i < MAX_SOUNDS; i++) sounds[i] = -1;
    sound_ok = true;
}

void sound_shutdown(void) {
    if (!sound_ok) return;
    sound_free_all();
    sound_ok = false;
}

void sound_play(int sound, bool loop) {
    if (!sound_ok || !g_session.sound_on || sound >= MAX_SOUNDS || sounds[sound] < 0) return;
    voice_stop(sounds[sound]);
    voice_rewind(sounds[sound]);
    voice_play(sounds[sound], loop);
}

void sound_stop(int sound) {
    if (!sound_ok || !g_session.sound_on || sound >= MAX_SOUNDS || sounds[sound] < 0) return;
    voice_stop(sounds[sound]);
    voice_rewind(sounds[sound]);
}

void sound_stop_all(void) {
    if (!sound_ok || !g_session.sound_on) return;
    for (int i = 0; i < MAX_SOUNDS; i++) sound_stop(i);
}

/* Load the sounds sound_<id>.ogg of a 0-terminated list into slots 0, 1, ...;
 * returns how many loaded. */
int sound_load(const int16_t *ids) {
    if (!sound_ok) return 0;
    int loaded = 0;
    sound_free_all();
    for (int i = 0; ids[i] != 0; i++) {
        SoundData s;
        sounds[i] = data_sound(ids[i], &s) ? voice_create(s.channels, 16, s.rate, (const uint8_t *)s.samples,
                                                          s.frames * (uint32_t)s.channels * 2)
                                           : -1;
        if (sounds[i] >= 0) loaded++;
    }
    return loaded;
}

void sound_free_all(void) {
    if (!sound_ok) return;
    sound_stop_all();
    for (int i = 0; i < MAX_SOUNDS; i++) {
        if (sounds[i] < 0) continue;
        voice_free(sounds[i]);
        sounds[i] = -1;
    }
}
