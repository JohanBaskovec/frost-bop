/* Sound buffers and music on the shared mixer (host/src/audio.c). Nothing
 * the game can observe depends on the mixer: music just loops there. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fb/audio.h"
#include "fb/frame.h"
#include "fb/framelog.h"
#include "fb/input.h"
#include "fb/vfs.h"
#include "platform.h"

/* ------------------------------------------------------------------ voices */
static uint32_t content[AUDIO_MAX_VOICES];   /* frame log identity: a hash of the samples */

int voice_create(int channels, int bits, int freq, const uint8_t *samples, uint32_t bytes) {
    uint8_t *copy = malloc(bytes ? bytes : 1);
    memcpy(copy, samples, bytes);
    audio_lock();
    int v = audio_voice_alloc();
    if (v >= 0) {
        Voice *voice = &audio_voices[v];
        voice->channels = channels;
        voice->bits = bits;
        voice->freq = freq;
        voice->samples = copy;
        voice->bytes = bytes;
    }
    audio_unlock();
    if (v < 0) {
        free(copy);
        return -1;
    }
    content[v] = framelog_data_hash(copy, bytes) | 1u;
    return v;
}

void voice_free(int v) {
    audio_lock();
    const uint8_t *samples = audio_voices[v].samples;
    audio_voices[v].playing = 0;
    audio_voices[v].used = 0;
    audio_voices[v].samples = NULL;
    audio_unlock();
    free((void *)samples);
}

void voice_play(int v, bool loop) {
    audio_lock();
    audio_voices[v].playing = 1;
    audio_voices[v].looping = loop;
    audio_unlock();
    framelog_audio(FL_SOUND_PLAY, content[v], loop);
}

void voice_stop(int v) {
    audio_lock();
    audio_voices[v].playing = 0;
    audio_unlock();
    framelog_audio(FL_SOUND_STOP, content[v], 0);
}

void voice_rewind(int v) {
    audio_lock();
    audio_voices[v].pos = 0;
    audio_unlock();
    framelog_audio(FL_SOUND_SEEK, content[v], 0);
}

/* ------------------------------------------------------------------ music */
/* music/<name>.ogg or .wav in the game directory. */
static bool music_file(const char *name, char *out, size_t size) {
    static const char *const ext[] = {"ogg", "wav"};
    for (int i = 0; i < 2; i++) {
        snprintf(out, size, "music/%s.%s", name, ext[i]);
        if (vfs_exists(out)) return true;
    }
    return false;
}

bool music_exists(const char *name) {
    char file[128];
    return music_file(name, file, sizeof file);
}

void music_audio_play(const char *name) {
    uint32_t h = 0x811C9DC5u;   /* frame log identity: the name */
    for (const char *c = name; *c; c++) h = framelog_mix(h, (uint8_t)*c);
    framelog_audio(FL_CD_PLAY, h, 0);
    char file[128];
    if (music_file(name, file, sizeof file) && audio_music_play(file)) return;
    audio_music_stop();
    fprintf(stderr, "fb: can't play music music/%s.ogg\n", name);
}

void music_audio_stop(void) {
    framelog_audio(FL_CD_STOP, 0, 0);
    audio_music_stop();
}
