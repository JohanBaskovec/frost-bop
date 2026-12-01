/* What the game modules under test need from the rest of the program
 * (game.c's and menu.c's globals, the platform layer), without SDL: files go
 * through the real file layer (host/src/vfs.c), pictures through the real
 * video.c; sound and message boxes are recorded instead. Also portable file
 * helpers for the tests. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define mkdir(path, mode) _mkdir(path)
#else
#include <dirent.h>
#include <unistd.h>
#endif

#include "fb/frame.h"
#include "fb/host.h"
#include "fb/platform.h"
#include "fb/vfs.h"
#include "game.h"
#include "test.h"

/* ---------------------------------------------- game.c and menu.c globals */
LevelMap g_map;
Session g_session;

/* --------------------------------------------------------- host hooks */
int fb_trace;
jmp_buf *stub_exit_jump;

void fb_exit(int code) {
    if (stub_exit_jump) longjmp(*stub_exit_jump, code + 1000);
    fprintf(stderr, "test: fb_exit(%d) with no handler\n", code);
    abort();
}

/* ------------------------------------------------------------- sound */
int stub_sound_plays[16];

void sound_play(int sound, bool loop) {
    (void)loop;
    if (sound >= 0 && sound < 16) stub_sound_plays[sound]++;
}

/* ------------------------------------------------- online (net.c's needs) */
uint32_t stub_state_hash;              /* what game_state_hash returns */
uint32_t game_state_hash(void) { return stub_state_hash; }

bool stub_net_available = true;
char stub_net_path[128];               /* the last net_platform_connect */
int stub_net_connects, stub_net_closes;
uint8_t stub_net_sent[64][16];         /* net_platform_send's messages, oldest first */
int stub_net_sent_len[64], stub_net_sent_n;

bool net_platform_available(void) { return stub_net_available; }
void net_platform_connect(const char *path) {
    stub_net_connects++;
    snprintf(stub_net_path, sizeof stub_net_path, "%s", path);
}
void net_platform_send(const uint8_t *data, int n) {
    if (stub_net_sent_n >= 64 || n > 16) {
        fprintf(stderr, "test: too many or too long online messages\n");
        abort();
    }
    memcpy(stub_net_sent[stub_net_sent_n], data, (size_t)n);
    stub_net_sent_len[stub_net_sent_n++] = n;
}
char stub_net_text[8][96];             /* net_platform_send_text's messages, oldest first */
int stub_net_texts;
void net_platform_send_text(const char *text) {
    if (stub_net_texts < 8) snprintf(stub_net_text[stub_net_texts], sizeof *stub_net_text, "%s", text);
    stub_net_texts++;
}
void net_platform_close(void) { stub_net_closes++; }
bool net_platform_take_link(char *code, int size) { (void)code, (void)size; return false; }
void net_platform_copy_link(const char *code) { (void)code; }
bool net_platform_link_shares(void) { return false; }
int stub_vibrations, stub_vibration_ms;
void device_vibrate(int ms) { stub_vibrations++, stub_vibration_ms = ms; }
void device_text_entry(bool on) { (void)on; }
int stub_fire_button = -1;
void device_fire_button(int fire) { stub_fire_button = fire; }
void device_saved(void) {}
bool stub_net_waiting;
void net_platform_waiting(bool waiting) { stub_net_waiting = waiting; }

void stub_net_reset(void) {
    stub_state_hash = 0;
    stub_net_available = true;
    stub_net_path[0] = 0;
    stub_net_connects = stub_net_closes = stub_net_sent_n = stub_net_texts = 0;
    stub_net_waiting = false;
    stub_vibrations = stub_vibration_ms = 0;
}

/* ----------------------------------------------------- message boxes */
char stub_last_message[1024];
int stub_messages;

void message_box(const char *text, const char *caption) {
    (void)caption;
    stub_messages++;
    snprintf(stub_last_message, sizeof stub_last_message, "%s", text);
}

void stubs_reset(void) {
    memset(stub_sound_plays, 0, sizeof stub_sound_plays);
    stub_last_message[0] = 0;
    stub_messages = 0;
    stub_exit_jump = NULL;
}

/* -------------------------------------------------------------- files */
void stub_use_game_dir(const char *game_dir, const char *save_dir) { vfs_init(game_dir, save_dir); }

/* The names in a directory (not "." and ".."), malloc'd; the count, or -1. */
int dir_list(const char *dir, char ***names) {
    int n = 0, cap = 16;
    char **out = malloc(sizeof *out * (size_t)cap);
#ifdef _WIN32
    char pattern[1100];
    snprintf(pattern, sizeof pattern, "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        free(out);
        *names = NULL;
        return -1;
    }
    do {
        const char *name = fd.cFileName;
#else
    DIR *d = opendir(dir);
    if (!d) {
        free(out);
        *names = NULL;
        return -1;
    }
    for (struct dirent *e; (e = readdir(d));) {
        const char *name = e->d_name;
#endif
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        if (n == cap) out = realloc(out, sizeof *out * (size_t)(cap *= 2));
        out[n] = malloc(strlen(name) + 1);
        strcpy(out[n++], name);
#ifdef _WIN32
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    }
    closedir(d);
#endif
    *names = out;
    return n;
}

void dir_list_free(char **names, int n) {
    for (int i = 0; i < n; i++) free(names[i]);
    free(names);
}

/* Delete a file or a whole directory tree. */
static void remove_tree(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return;
    if (st.st_mode & S_IFDIR) {
        char **names;
        int n = dir_list(path, &names);
        for (int i = 0; i < n; i++) {
            char sub[1100];
            snprintf(sub, sizeof sub, "%s/%s", path, names[i]);
            remove_tree(sub);
        }
        dir_list_free(names, n);
#ifdef _WIN32
        _rmdir(path);
#else
        rmdir(path);
#endif
    } else {
        remove(path);
    }
}

static void make_dirs(const char *path) {
    char tmp[2048];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0755);
            *p = '/';
        }
}

int write_file(const char *path, const char *text) {
    make_dirs(path);
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    size_t n = strlen(text);
    int ok = fwrite(text, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

/* Scratch directories live in $FB_TEST_TMP (main.c defaults it to
 * test-scratch next to the executable). Each is emptied first. */
const char *scratch_dir(const char *name) {
    static char path[8][1024];
    static int next;
    char *out = path[next++ % 8];
    const char *root = getenv("FB_TEST_TMP");
    if (!root || !*root) root = "test-scratch";
    snprintf(out, 1024, "%s/%s", root, name);
    remove_tree(out);
    char marker[1100];
    snprintf(marker, sizeof marker, "%s/.", out);
    make_dirs(marker);
    return out;
}

/* ------------------------------------------------------------- video */
/* game/platform/video.c is the real one; the screen is never shown. */
bool frame_should_present(void) { return false; }
void plat_present(const uint32_t *pixels, int pitch, int w, int h) { (void)pixels, (void)pitch, (void)w, (void)h; }

/* gfx.c isn't here: these only satisfy the linker and fail loudly if reached. */
#define UNUSED_STUB(decl)                                              \
    decl {                                                             \
        fprintf(stderr, "test: unexpected call: %s\n", __func__);      \
        abort();                                                       \
    }
UNUSED_STUB(void gfx_clear(void))
UNUSED_STUB(void gfx_flip(void))
