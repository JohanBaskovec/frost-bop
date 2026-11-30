/* SDL3 audio output + software mixer for sound voices and one looping music
 * tune (a .wav or .ogg file). */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fb/audio.h"
#include "fb/framelog.h"
#include "fb/host.h"
#include "fb/vfs.h"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

Voice audio_voices[AUDIO_MAX_VOICES];

static SDL_AudioStream *stream;
static float mixbuf[4096 * 2];

/* The music: the file, decoded a little at a time as it plays (an Ogg
 * Vorbis file stays compressed; a WAV file is PCM already), converted to
 * the mixer's format by an SDL stream. */
typedef struct {
    uint8_t *file;            /* the .ogg file, or a WAV file's PCM */
    uint32_t size, pos;       /* (WAV: bytes, and where the next read starts) */
    stb_vorbis *ogg;          /* NULL for WAV */
    int channels;
    SDL_AudioStream *conv;    /* source format -> F32 stereo AUDIO_RATE */
} Tune;
static Tune *music;           /* NULL: none */

void audio_lock(void) { if (stream) SDL_LockAudioStream(stream); }
void audio_unlock(void) { if (stream) SDL_UnlockAudioStream(stream); }

int audio_voice_alloc(void) {
    for (int i = 0; i < AUDIO_MAX_VOICES; i++)
        if (!audio_voices[i].used) {
            memset(&audio_voices[i], 0, sizeof audio_voices[i]);
            audio_voices[i].used = 1;
            return i;
        }
    fprintf(stderr, "fb: out of sound voices\n");
    return -1;
}

/* ---------------------------------------------------------------- music */
static void tune_free(Tune *t) {
    if (!t) return;
    if (t->ogg) stb_vorbis_close(t->ogg);
    if (t->conv) SDL_DestroyAudioStream(t->conv);
    if (t->ogg) free(t->file);
    else SDL_free(t->file);
    free(t);
}

/* Open a tune for playing from the start: a WAV file (SDL), else Ogg Vorbis. */
static Tune *tune_open(const char *name) {
    size_t size;
    uint8_t *file = vfs_read(name, &size);
    if (!file || size > UINT32_MAX) {
        free(file);
        return NULL;
    }
    Tune *t = calloc(1, sizeof *t);
    SDL_AudioSpec spec;
    Uint8 *pcm;
    Uint32 len;
    if (SDL_LoadWAV_IO(SDL_IOFromConstMem(file, size), true, &spec, &pcm, &len)) {
        free(file);
        t->file = pcm;
        t->size = len;
    } else {
        int err = 0;
        t->ogg = stb_vorbis_open_memory(file, (int)size, &err, NULL);
        t->file = file;
        if (!t->ogg) {
            free(file);
            free(t);
            return NULL;
        }
        stb_vorbis_info info = stb_vorbis_get_info(t->ogg);
        t->channels = info.channels;
        spec = (SDL_AudioSpec){SDL_AUDIO_S16, info.channels, (int)info.sample_rate};
    }
    SDL_AudioSpec out = {SDL_AUDIO_F32, 2, AUDIO_RATE};
    t->conv = SDL_CreateAudioStream(&spec, &out);
    if (!t->conv || (!t->ogg && !t->size)) {
        tune_free(t);
        return NULL;
    }
    return t;
}

/* Feed the converter some more of the tune, from the start again at its end.
 * False if there's nothing to feed (a broken or empty file). */
static bool tune_feed(Tune *t) {
    if (!t->ogg) {
        uint32_t n = t->size - t->pos < 16384 ? t->size - t->pos : 16384;
        SDL_PutAudioStreamData(t->conv, t->file + t->pos, (int)n);
        t->pos = t->pos + n == t->size ? 0 : t->pos + n;
        return true;
    }
    short buf[4096];
    int frames = stb_vorbis_get_samples_short_interleaved(t->ogg, t->channels, buf, 4096);
    if (frames <= 0) {   /* the end: loop */
        stb_vorbis_seek_start(t->ogg);
        frames = stb_vorbis_get_samples_short_interleaved(t->ogg, t->channels, buf, 4096);
        if (frames <= 0) return false;
    }
    SDL_PutAudioStreamData(t->conv, buf, frames * t->channels * 2);
    return true;
}

/* Add `frames` frames of the music to out (stereo). */
static void tune_mix(Tune *t, float *out, int frames) {
    static float buf[4096 * 2];
    int want = frames * 8;
    while (SDL_GetAudioStreamAvailable(t->conv) < want)
        if (!tune_feed(t)) return;
    int got = SDL_GetAudioStreamData(t->conv, buf, want) / 4;
    for (int i = 0; i < got; i++) out[i] += buf[i];
}

int audio_music_play(const char *name) {
    Tune *t = tune_open(name);   /* outside the audio lock */
    audio_lock();
    Tune *old = music;
    music = t;
    audio_unlock();
    tune_free(old);
    return t != NULL;
}

void audio_music_stop(void) {
    audio_lock();
    Tune *old = music;
    music = NULL;
    audio_unlock();
    tune_free(old);
}

/* ---------------------------------------------------------------- mixing */
static float sample(const Voice *v, uint32_t frame, int ch) {
    uint32_t bpf = (uint32_t)(v->channels * v->bits / 8);
    uint32_t off = frame * bpf + (v->channels == 2 ? (uint32_t)ch * (uint32_t)(v->bits / 8) : 0);
    if (off + (uint32_t)(v->bits / 8) > v->bytes) return 0.0f;
    const uint8_t *p = v->samples + off;
    if (v->bits == 8) return ((float)p[0] - 128.0f) / 128.0f;
    return (float)(int16_t)(p[0] | p[1] << 8) / 32768.0f;
}

static void mix(float *out, int frames) {
    memset(out, 0, sizeof(float) * 2 * (size_t)frames);
    for (int i = 0; i < AUDIO_MAX_VOICES; i++) {
        Voice *v = &audio_voices[i];
        if (!v->used || !v->playing || !v->bytes || v->channels < 1 || v->bits < 8) continue;
        uint32_t total = v->bytes / (uint32_t)(v->channels * v->bits / 8);
        if (!total) continue;
        uint64_t step = ((uint64_t)(v->freq > 0 ? v->freq : AUDIO_RATE) << 32) / AUDIO_RATE;
        for (int f = 0; f < frames; f++) {
            uint32_t fr = (uint32_t)(v->pos >> 32);
            if (fr >= total) {
                if (v->looping) { v->pos -= (uint64_t)total << 32; fr = (uint32_t)(v->pos >> 32); }
                else { v->playing = 0; v->pos = 0; break; }
            }
            float l = sample(v, fr, 0), r = v->channels == 2 ? sample(v, fr, 1) : l;
            out[2 * f] += l;
            out[2 * f + 1] += r;
            v->pos += step;
        }
    }
    if (music) tune_mix(music, out, frames);
    for (int i = 0; i < 2 * frames; i++) out[i] = out[i] > 1.0f ? 1.0f : out[i] < -1.0f ? -1.0f : out[i];
}

static void SDLCALL callback(void *ud, SDL_AudioStream *s, int additional, int total) {
    (void)ud; (void)total;
    while (additional > 0) {
        int frames = additional / 8;
        if (frames > 4096) frames = 4096;
        if (frames <= 0) break;
        mix(mixbuf, frames);
        SDL_PutAudioStreamData(s, mixbuf, frames * 8);
        additional -= frames * 8;
    }
}

void audio_init(void) {
    SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, AUDIO_RATE};
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, callback, NULL);
    if (!stream) {
        fprintf(stderr, "fb: no audio device (%s); continuing silently\n", SDL_GetError());
        return;
    }
    SDL_ResumeAudioStreamDevice(stream);
}

void audio_shutdown(void) {
    SDL_DestroyAudioStream(stream);   /* (NULL is fine) */
    stream = NULL;
    tune_free(music);
    music = NULL;
}
