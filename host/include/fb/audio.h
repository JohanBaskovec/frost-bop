/* Software mixer: sound voices and one looping music tune. */
#pragma once
#include <stdint.h>

#define AUDIO_RATE 44100
#define AUDIO_MAX_VOICES 64

void audio_init(void);
void audio_shutdown(void);
void audio_lock(void);
void audio_unlock(void);

/* Sound voices: PCM played at its own rate, once or looping. */
typedef struct {
    int used, playing, looping;
    const uint8_t *samples;            /* PCM, owned by whoever set up the voice */
    uint32_t bytes;
    int channels, bits, freq;
    uint64_t pos;                      /* 32.32 fixed-point sample frame position */
} Voice;
extern Voice audio_voices[AUDIO_MAX_VOICES];
int audio_voice_alloc(void);

/* Music: play a .wav or .ogg file of the game directory ("music/menu.ogg")
 * from the start, looping, in place of the tune playing. It's decoded as it
 * plays. 0 if it can't be read. */
int audio_music_play(const char *name);
void audio_music_stop(void);

