/* Frame scheduler, virtual clock and input record/replay.
 *
 * Replay file (little-endian):
 *   header: "FBREPLAY" u32 version (2), u32 rate_mhz
 *   per frame: u16 count, count x { u8 type, u8 a, u16 b, u32 c } (fb/input.h)
 * Frame k's record holds the input delivered at the end of frame k. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fb/frame.h"
#include "fb/framelog.h"
#include "fb/host.h"
#include "fb/input.h"
#include "fb/platform.h"

#define REPLAY_VERSION 2u
#define MAX_EVENTS 1024

uint32_t fb_frame;

static uint32_t rate_mhz = 60000;
static int fast;                     /* FB_FAST: no pacing, present every 16th frame */
static uint32_t stop_after;          /* FB_FRAMES: stop after this many frames */
static uint64_t next_due;            /* host time the next frame is due */
static int stats;                    /* FB_FRAME_STATS: print the time the game takes per frame */
static uint64_t work_ns, work_max_ns, work_frames, frame_start_ns;

static FILE *rec, *rep;
static int replay_exit;              /* FB_REPLAY_EXIT: stop when the replay ends */
static uint32_t replayed;
static const char *shots;            /* FB_SCREENSHOT: "frame:path[,frame:path...]" */
static FILE *framelog;               /* FB_FRAMELOG=path: video + audio hash per frame (fb/framelog.h) */
static FILE *check;                  /* FB_FRAMELOG_CHECK=path: the frame log this run must match */
static bool check_failed;
static uint32_t frame_audio;

void framelog_audio(uint32_t op, uint32_t a, uint32_t b) {
    static int trace = -1;   /* FB_FRAMELOG_TRACE=1: print the events */
    if (trace < 0) trace = getenv("FB_FRAMELOG_TRACE") != NULL;
    if (trace && (framelog || check)) fprintf(stderr, "fl %lu: op %u %08x %u\n", (unsigned long)fb_frame, op, a, b);
    if (framelog || check) frame_audio = framelog_mix(framelog_mix(framelog_mix(frame_audio ? frame_audio : 0x811C9DC5u, op), a), b);
}

/* ------------------------------------------------------------ file I/O */
static void put32(FILE *f, uint32_t v) {
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    fwrite(b, 1, 4, f);
}
static void put16(FILE *f, uint32_t v) {
    uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
    fwrite(b, 1, 2, f);
}
static int get32(FILE *f, uint32_t *v) {
    uint8_t b[4];
    if (fread(b, 1, 4, f) != 4) return 0;
    *v = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    return 1;
}
static int get16(FILE *f, uint32_t *v) {
    uint8_t b[2];
    if (fread(b, 1, 2, f) != 2) return 0;
    *v = (uint32_t)b[0] | (uint32_t)b[1] << 8;
    return 1;
}

static void open_replay(const char *path) {
    rep = fopen(path, "rb");
    if (!rep) {
        fprintf(stderr, "fb: cannot open replay %s\n", path);
        exit(1);
    }
    char magic[8];
    uint32_t version;
    if (fread(magic, 1, 8, rep) != 8 || memcmp(magic, "FBREPLAY", 8) || !get32(rep, &version) ||
        version != REPLAY_VERSION || !get32(rep, &rate_mhz) || !rate_mhz) {
        fprintf(stderr, "fb: %s is not a version %u replay\n", path, REPLAY_VERSION);
        exit(1);
    }
    fprintf(stderr, "fb: replaying %s (%.3f Hz)\n", path, rate_mhz / 1000.0);
}

static void open_record(const char *path) {
    rec = fopen(path, "wb");
    if (!rec) {
        fprintf(stderr, "fb: cannot create %s\n", path);
        exit(1);
    }
    fwrite("FBREPLAY", 1, 8, rec);
    put32(rec, REPLAY_VERSION);
    put32(rec, rate_mhz);
    fprintf(stderr, "fb: recording input to %s\n", path);
}

static FILE *open_framelog_check(const char *path) {
    FILE *f = fopen(path, "rb");
    char magic[8];
    uint32_t version;
    if (!f || fread(magic, 1, 8, f) != 8 || memcmp(magic, "FBFRAMES", 8) || !get32(f, &version) ||
        version != FRAMELOG_VERSION) {
        fprintf(stderr, "fb: %s is not a version %u frame log\n", path, FRAMELOG_VERSION);
        exit(1);
    }
    return f;
}

/* This frame's hashes against the expected ones; false (after saying so) if they differ. */
static bool check_frame(uint32_t video, uint32_t audio) {
    uint32_t want_video, want_audio;
    if (!get32(check, &want_video) || !get32(check, &want_audio)) {
        fprintf(stderr, "fb: frame %lu: the expected frame log ends at frame %lu\n", (unsigned long)fb_frame,
                (unsigned long)fb_frame - 1);
        return false;
    }
    if (video == want_video && audio == want_audio) return true;
    fprintf(stderr, "fb: frame %lu differs from the expected frame log:%s%s\n", (unsigned long)fb_frame,
            video != want_video ? " the picture" : "", audio != want_audio ? " the sound" : "");
    fprintf(stderr, "fb: (FB_SCREENSHOT=%lu:shot.bmp shows this frame)\n", (unsigned long)fb_frame);
    return false;
}

bool frame_check_ok(void) {
    if (!check) return true;
    if (check_failed) return false;
    uint32_t v;
    if (get32(check, &v)) {
        fprintf(stderr, "fb: the run stopped after frame %lu, before the expected frame log did\n",
                (unsigned long)fb_frame);
        return false;
    }
    fprintf(stderr, "fb: all %lu frames match the expected frame log\n", (unsigned long)fb_frame);
    return true;
}

void frame_shutdown(void) {
    static int done;
    if (done++) return;
    if (stats)
        fprintf(stderr, "fb: %lu frames; game time per frame avg %.2f ms, max %.2f ms\n", (unsigned long)fb_frame,
                work_frames ? work_ns / 1e6 / (double)work_frames : 0.0, work_max_ns / 1e6);
    if (rec) fclose(rec);
    rec = NULL;
    if (framelog) fclose(framelog);
    framelog = NULL;
    if (check) fclose(check);
    check = NULL;
}

/* The replay ran out: false if that's the end of the run. */
static bool replay_finished(void) {
    fclose(rep);
    rep = NULL;
    fprintf(stderr, "fb: replay ended after %lu frames\n", (unsigned long)replayed);
    if (replay_exit) return false;
    fprintf(stderr, "fb: continuing with live input\n");
    return true;
}

/* Read the next frame's input; 0 at the end of the replay. */
static int replay_read(InputEvent *ev, int *n) {
    uint32_t count;
    if (!get16(rep, &count) || count > MAX_EVENTS) return 0;
    for (uint32_t i = 0; i < count; i++) {
        uint8_t b[8];
        if (fread(b, 1, 8, rep) != 8) return 0;
        ev[i] = (InputEvent){b[0], b[1], (uint16_t)(b[2] | b[3] << 8),
                             (uint32_t)b[4] | (uint32_t)b[5] << 8 | (uint32_t)b[6] << 16 | (uint32_t)b[7] << 24};
    }
    replayed++;
    *n = (int)count;
    return 1;
}

static void record_write(const InputEvent *ev, int n) {
    put16(rec, (uint32_t)n);
    for (int i = 0; i < n; i++) {
        uint8_t b[8] = {ev[i].type, ev[i].a, (uint8_t)ev[i].b, (uint8_t)(ev[i].b >> 8),
                        (uint8_t)ev[i].c, (uint8_t)(ev[i].c >> 8), (uint8_t)(ev[i].c >> 16), (uint8_t)(ev[i].c >> 24)};
        fwrite(b, 1, 8, rec);
    }
}

/* ---------------------------------------------------------------- API */
void frame_init(void) {
    const char *s;
    if ((s = getenv("FB_REFRESH_HZ")) && atof(s) > 0) rate_mhz = (uint32_t)(atof(s) * 1000.0 + 0.5);
    fast = (s = getenv("FB_FAST")) && atoi(s);
    stop_after = (s = getenv("FB_FRAMES")) ? (uint32_t)atoi(s) : 0;
    replay_exit = (s = getenv("FB_REPLAY_EXIT")) && atoi(s);
    shots = getenv("FB_SCREENSHOT");
    stats = (s = getenv("FB_FRAME_STATS")) && atoi(s);
    if ((s = getenv("FB_REPLAY")) && *s) open_replay(s);
    if ((s = getenv("FB_RECORD")) && *s) open_record(s);
    if ((s = getenv("FB_FRAMELOG")) && *s) {
        if (!(framelog = fopen(s, "wb"))) {
            fprintf(stderr, "fb: cannot create %s\n", s);
            exit(1);
        }
        fwrite("FBFRAMES", 1, 8, framelog);
        put32(framelog, FRAMELOG_VERSION);
    }
    if ((s = getenv("FB_FRAMELOG_CHECK")) && *s) check = open_framelog_check(s);
    atexit(frame_shutdown);
}

uint64_t frame_time_ms(void) { return (uint64_t)fb_frame * 1000000u / rate_mhz; }
bool frame_should_present(void) { return !fast || (fb_frame & 15) == 0; }

int frame_due(void) {
    if (fast) return 16;   /* as fast as possible, but come back to the host's event loop now and then */
    uint64_t period = 1000000000000ull / rate_mhz, now = plat_ticks_ns();
    if (!next_due || now > next_due + 4 * period) next_due = now;   /* the start, or far behind: resync */
#ifdef __EMSCRIPTEN__
    /* The browser calls once per animation frame (whatever the display's rate):
     * run the frames due by about now, at most 4. */
    uint64_t until = now + period / 2;
#else
    if (next_due > now) plat_sleep_ns(next_due - now);
    uint64_t until = next_due;
#endif
    int n = 0;
    while (next_due <= until && n < 4) {
        next_due += period;
        n++;
    }
    return n;
}

static void screenshots(void) {
    for (const char *p = shots; p && *p;) {
        char *colon;
        unsigned long f = strtoul(p, &colon, 10);
        const char *end = strchr(p, ',');
        if (*colon == ':' && f == fb_frame) {
            char path[1024];
            size_t len = (size_t)((end ? end : p + strlen(p)) - (colon + 1));
            if (len >= sizeof path) len = sizeof path - 1;
            memcpy(path, colon + 1, len);
            path[len] = 0;
            host_screenshot(path);
        }
        p = end ? end + 1 : NULL;
    }
}

bool frame_end(void) {
    if (stats && frame_start_ns) {   /* time the game spent on this frame */
        uint64_t w = plat_ticks_ns() - frame_start_ns;
        work_ns += w;
        work_frames++;
        if (w > work_max_ns && fb_frame > 600) work_max_ns = w;   /* skip loading at startup */
    }
    fb_frame++;
    if (framelog || check) {
        uint32_t video = host_video_hash();
        if (framelog) {
            put32(framelog, video);
            put32(framelog, frame_audio);
        }
        if (check && !check_frame(video, frame_audio)) {
            check_failed = true;
            return false;
        }
        frame_audio = 0;
    }
    if (shots) screenshots();

    static InputEvent ev[MAX_EVENTS];
    int n = plat_take_input(ev, MAX_EVENTS);   /* always drain, so live input doesn't pile up */
    bool go_on = true;
    if (rep && !replay_read(ev, &n)) {
        go_on = replay_finished();
        n = 0;
    }
    if (rec) record_write(ev, n);
    for (int i = 0; i < n; i++) input_apply(&ev[i]);
    frame_start_ns = stats ? plat_ticks_ns() : 0;
    if (stop_after && fb_frame >= stop_after) {
        if (rep) replay_finished();
        return false;
    }
    return go_on;
}
