/* A minimal test harness: CHECK macros that report and count failures, and
 * a table of tests (main.c). A test is a void function; a failed check
 * doesn't stop it. */
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>

extern int t_failures;   /* failed checks in the current test */
void t_fail(const char *file, int line, const char *fmt, ...);

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) t_fail(__FILE__, __LINE__, "CHECK(%s)", #cond);   \
    } while (0)

#define CHECK_INT(a, b)                                                                              \
    do {                                                                                             \
        long long t_a = (long long)(a), t_b = (long long)(b);                                        \
        if (t_a != t_b) t_fail(__FILE__, __LINE__, "%s == %s: got %lld, want %lld", #a, #b, t_a, t_b); \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                                            \
    do {                                                                                                 \
        double t_a = (double)(a), t_b = (double)(b);                                                     \
        if (!(fabs(t_a - t_b) <= (eps)))                                                                 \
            t_fail(__FILE__, __LINE__, "%s ~= %s: got %.9g, want %.9g (+-%g)", #a, #b, t_a, t_b, (double)(eps)); \
    } while (0)

#define CHECK_STR(a, b)                                                                                   \
    do {                                                                                                  \
        const char *t_a = (a), *t_b = (b);                                                                \
        if (!t_a || !t_b || strcmp(t_a, t_b))                                                             \
            t_fail(__FILE__, __LINE__, "%s == %s: got \"%s\", want \"%s\"", #a, #b, t_a ? t_a : "(null)", \
                   t_b ? t_b : "(null)");                                                                 \
    } while (0)

/* Contains: haystack has needle in it. */
#define CHECK_HAS(hay, needle)                                                                      \
    do {                                                                                            \
        const char *t_h = (hay), *t_n = (needle);                                                   \
        if (!t_h || !strstr(t_h, t_n))                                                              \
            t_fail(__FILE__, __LINE__, "\"%s\" should contain \"%s\"", t_h ? t_h : "(null)", t_n); \
    } while (0)

/* Stubs and test hooks (stubs.c). */
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
extern int stub_sound_plays[16];         /* sound_play() calls per sound id */
extern char stub_last_message[1024];     /* the last message_box() text */
extern int stub_messages;                /* message_box() calls */
extern jmp_buf *stub_exit_jump;          /* fb_exit() longjmps here (with code + 1000) if set */
void stubs_reset(void);
/* online: the connection's stand-in (stubs.c) */
extern uint32_t stub_state_hash;
extern bool stub_net_available;
extern char stub_net_path[128];
extern int stub_net_connects, stub_net_closes;
extern uint8_t stub_net_sent[64][16];
extern int stub_net_sent_len[64], stub_net_sent_n;
extern bool stub_net_waiting;
extern char stub_net_text[8][96];                /* net_platform_send_text's (the first 8) */
extern int stub_net_texts;
extern int stub_vibrations, stub_vibration_ms;   /* device_vibrate */
extern int stub_fire_button;                     /* device_fire_button's last, -1 if none */
void stub_net_reset(void);
/* Point the file layer at a game directory, with saves going to save_dir. */
void stub_use_game_dir(const char *game_dir, const char *save_dir);
/* Write a file (creating its directories); returns 0 on failure. */
int write_file(const char *path, const char *text);
/* A fresh empty directory under the test's scratch area. */
const char *scratch_dir(const char *name);
/* The names in a directory (not "." and ".."); the count, or -1. Free them
 * with dir_list_free. */
int dir_list(const char *dir, char ***names);
void dir_list_free(char **names, int n);
