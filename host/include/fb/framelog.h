/* Frame log (FB_FRAMELOG=path): per frame, a hash of what's on screen and a
 * hash of the sound commands issued during the frame. They don't depend on
 * how the game's memory is laid out, so they compare builds with different
 * internals. FB_FRAMELOG_CHECK=path compares a run with a frame log as it
 * plays (fb/frame.h); the replay tests in tests/golden/ do that.
 *
 * File: "FBFRAMES" u32 version, then per frame { u32 video; u32 audio }.
 * Record k is taken at the end of frame k (after the flip, before input).
 * Audio is 0 for a frame without sound commands. */
#pragma once
#include <stdint.h>

#define FRAMELOG_VERSION 2u

static inline uint32_t framelog_mix(uint32_t h, uint32_t v) {
    h ^= v;
    h *= 0x01000193u;   /* FNV-1a on 32-bit words */
    return h ^ (h >> 15);
}

/* The screen as it's shown: w x h colours, 0x00RRGGBB (the top byte doesn't
 * count), rows `pitch` pixels apart. Only the colours count, not how they
 * were made (version 1 hashed 8-bit pixels plus the palette). */
static inline uint32_t framelog_video_hash(const uint32_t *pixels, int pitch, int w, int h) {
    uint32_t x = 0x811C9DC5u;
    for (int y = 0; y < h; y++) {
        const uint32_t *row = pixels + (long)y * pitch;
        for (int i = 0; i < w; i++) x = framelog_mix(x, row[i] & 0xFFFFFFu);
    }
    return x ? x : 1;
}

/* A sound's identity: a hash of its sample data, so builds that number
 * their buffers differently still agree. */
static inline uint32_t framelog_data_hash(const uint8_t *p, uint32_t n) {
    uint32_t x = 0x811C9DC5u ^ n;
    for (uint32_t i = 0; i < n; i++) x = (x ^ p[i]) * 0x01000193u;
    return x;
}

enum { FL_SOUND_PLAY = 1, FL_SOUND_STOP, FL_SOUND_SEEK, FL_CD_PLAY, FL_CD_STOP };
/* Add a sound command to this frame's audio hash. */
void framelog_audio(uint32_t op, uint32_t a, uint32_t b);
