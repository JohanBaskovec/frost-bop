/* Program entry and loop (SDL's main callbacks), the frame scheduler's hooks,
 * time and message boxes. */
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fb/audio.h"
#include "fb/frame.h"
#include "fb/host.h"
#include "fb/input.h"
#include "fb/platform.h"
#include "fb/vfs.h"
#include "game.h"
#include "platform.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

int fb_trace;

uint32_t video_hash(void);
void video_screenshot(const char *path);

void fb_exit(int code) {
    fprintf(stderr, "fb: game exited with code %d\n", code);
    frame_shutdown();
#ifdef __EMSCRIPTEN__
    EM_ASM({ if (Module.onGameExit) Module.onGameExit($0); }, code);
#endif
    exit(code);
}

/* ------------------------------------------------------- frame.c hooks */
uint32_t host_video_hash(void) { return video_hash(); }
void host_screenshot(const char *path) { video_screenshot(path); }

/* ------------------------------------------------------------- system */
int32_t clock_ms(void) { return (int32_t)frame_time_ms(); }

void message_box(const char *text, const char *caption) {
    fprintf(stderr, "fb: MessageBox [%s] %s\n", caption, text);
    if (!getenv("FB_NO_MSGBOX")) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, caption, text, NULL);
}

/* ----------------------------------------------------- the program's loop */
static bool is_game_dir(const char *dir) {
    char path[1100];
    snprintf(path, sizeof path, "%s/sprites.json", dir);
    return SDL_GetPathInfo(path, NULL);
}

/* The game directory: the argument (a directory, or a file in it), else
 * $FB_DATA, else data/ in the current directory, next to the program or one
 * level up from it, else ../share/frostbop from the program. */
static bool find_game_dir(const char *arg, char *out, size_t size) {
    if (arg) {
        snprintf(out, size, "%s", arg);
        SDL_PathInfo info;
        if (SDL_GetPathInfo(arg, &info) && info.type != SDL_PATHTYPE_DIRECTORY) {
            char *slash = strrchr(out, '/');
#ifdef _WIN32
            char *back = strrchr(out, '\\');
            if (!slash || (back && back > slash)) slash = back;
#endif
            if (slash) *slash = 0;
            else snprintf(out, size, ".");
        }
        return true;
    }
    const char *env = getenv("FB_DATA");
    if (env) {
        snprintf(out, size, "%s", env);
        return true;
    }
    if (is_game_dir("data")) {
        snprintf(out, size, "data");
        return true;
    }
    const char *base = SDL_GetBasePath();   /* ends with a separator */
    if (base) {
        snprintf(out, size, "%sdata", base);
        if (is_game_dir(out)) return true;
        snprintf(out, size, "%s../data", base);   /* a build directory in the source tree */
        if (is_game_dir(out)) return true;
        snprintf(out, size, "%s../share/frostbop", base);
        if (is_game_dir(out)) return true;
    }
    return false;
}

#ifdef __EMSCRIPTEN__
/* The page's on-screen buttons (web/shell.html): a key (KEY_*: SDL
 * scancodes) pressed or let go, as if on the keyboard. */
EMSCRIPTEN_KEEPALIVE void fb_key(int key, int down) { plat_queue_key(key, down != 0); }
/* Whether the game sees `key` held now (for the web tests). */
EMSCRIPTEN_KEEPALIVE int fb_key_held(int key) { return key_down(key); }
/* A character typed in the page's text field (device_text_entry). */
EMSCRIPTEN_KEEPALIVE void fb_char(int ch) { plat_queue_char(ch); }

EM_JS(void, js_vibrate, (int ms), { if (navigator.vibrate) navigator.vibrate(ms); });
EM_JS(void, js_text_entry, (int on), { if (Module.fbTextEntry) Module.fbTextEntry(!!on); });
EM_JS(void, js_fire_button, (int fire), { if (Module.fbFireButton) Module.fbFireButton(fire); });
void device_vibrate(int ms) { js_vibrate(ms); }
void device_text_entry(bool on) { js_text_entry(on); }
void device_fire_button(int fire) { js_fire_button(fire); }
EM_JS(void, js_saved, (void), { if (Module.fbSaved) Module.fbSaved(); });
void device_saved(void) { js_saved(); }
#else
void device_vibrate(int ms) { (void)ms; }
void device_text_entry(bool on) { (void)on; }
void device_fire_button(int fire) { (void)fire; }
void device_saved(void) {}
#endif

SDL_AppResult SDL_AppInit(void **state, int argc, char **argv) {
    char game_dir[1024];
    if (!find_game_dir(argc > 1 ? argv[1] : NULL, game_dir, sizeof game_dir)) {
        fprintf(stderr, "usage: %s <game directory>   (or set FB_DATA)\n", argv[0]);
        return SDL_APP_FAILURE;
    }
    /* the save directory (controls.json): $FB_SAVE, else the user's
     * application data directory */
    const char *save_env = getenv("FB_SAVE");
    char *pref = save_env ? NULL : SDL_GetPrefPath(NULL, "frostbop");
    char save_dir[1024] = "";
    if (save_env) snprintf(save_dir, sizeof save_dir, "%s", save_env);
    else if (pref) snprintf(save_dir, sizeof save_dir, "%s", pref);
    SDL_free(pref);
    const char *trace = getenv("FB_TRACE");
    fb_trace = trace && atoi(trace);
    vfs_init(game_dir, save_dir);
    controls_load();
    if (!data_init()) return SDL_APP_FAILURE;
    if (!plat_init()) return SDL_APP_FAILURE;
    audio_init();
    frame_init();
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void *state, SDL_Event *event) {
    return plat_event(event) ? SDL_APP_CONTINUE : SDL_APP_SUCCESS;
}

SDL_AppResult SDL_AppIterate(void *state) {
    for (int n = frame_due(); n > 0; n--) {
        video_frame_begin();
        /* the player quit; FB_FRAMES, the end of an FB_REPLAY_EXIT replay, or an FB_FRAMELOG_CHECK difference */
        if (!game_frame() || !frame_end()) return frame_check_ok() ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    }
    video_present_if_dirty();
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *state, SDL_AppResult result) {
    frame_shutdown();
    audio_shutdown();
    plat_shutdown();
#ifdef __EMSCRIPTEN__
    EM_ASM({ if (Module.onGameExit) Module.onGameExit($0); }, result == SDL_APP_FAILURE ? 1 : 0);
#endif
}
