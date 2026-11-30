/* What the shared host modules (host/src: frame scheduler, SDL window,
 * mixer, input, file lookup) need from the program around them. */
#pragma once

#ifndef FB_NORETURN
#if defined(__GNUC__)
#define FB_NORETURN __attribute__((noreturn))
#elif defined(_MSC_VER)
#define FB_NORETURN __declspec(noreturn)
#else
#define FB_NORETURN
#endif
#endif

#include <stdint.h>

extern int fb_trace;                  /* FB_TRACE=1: log file lookups and loading */
FB_NORETURN void fb_exit(int code);   /* stop at once (a fatal error) */

/* frame.c hooks, called at the end of each frame */
uint32_t host_video_hash(void);           /* the screen, for the frame log (fb/framelog.h) */
void host_screenshot(const char *path);   /* the screen as a 24-bit BMP */
