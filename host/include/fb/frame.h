/* Frame scheduler: the only place where host time and host input enter the game.
 *
 * The game runs one frame at a time (game_frame()). After each frame the
 * scheduler records it (frame log, screenshots), advances the virtual clock
 * and applies the input for the next frame: live, or read from a replay.
 * Everything the game can observe is a function of the frame number and the
 * input log, so runs are reproducible. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

extern uint32_t fb_frame;                 /* number of completed frames */

void frame_init(void);                    /* reads the FB_* settings; opens replay, recording, frame log */
void frame_shutdown(void);                /* flush the recording, print stats */
/* How many frames to run now (0 to a few), by the host clock: sleeps until
 * the next one is due on the desktop; in the browser, runs what's due by the
 * time of this animation frame. */
int frame_due(void);
/* A frame is over: record it, then deliver the input for the next one.
 * False when it's time to stop (FB_FRAMES). */
bool frame_end(void);
/* FB_FRAMELOG_CHECK=path: each frame is compared with that frame log as it's
 * played; the first difference stops the run. False if the run differed, or
 * stopped before the log did. True when nothing is being checked. */
bool frame_check_ok(void);
uint64_t frame_time_ms(void);             /* virtual milliseconds since start */
bool frame_should_present(void);          /* false when fast-forwarding and this frame isn't shown */
