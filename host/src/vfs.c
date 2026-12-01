/* Files of the game directory and the save directory. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define make_dir(path) _mkdir(path)
#else
#include <sys/stat.h>
#define make_dir(path) mkdir(path, 0755)
#endif

#include "fb/host.h"
#include "fb/vfs.h"

static char game_dir[1024], save_dir[1024];

void vfs_init(const char *game, const char *save) {
    snprintf(game_dir, sizeof game_dir, "%s", game ? game : ".");
    snprintf(save_dir, sizeof save_dir, "%s", save ? save : "");
}

const char *vfs_game_dir(void) { return game_dir; }
const char *vfs_save_dir(void) { return save_dir; }

static uint8_t *read_whole(const char *dir, const char *name, size_t *size) {
    char path[2048];
    if (!*dir || snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path) return NULL;
    FILE *f = fopen(path, "rb");
    if (fb_trace) fprintf(stderr, "  open %s%s\n", path, f ? "" : " (missing)");
    if (!f) return NULL;
    uint8_t *data = NULL;
    long n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (n >= 0 && fseek(f, 0, SEEK_SET) == 0 && (data = malloc((size_t)n + 1))) {
        if (fread(data, 1, (size_t)n, f) == (size_t)n) {
            data[n] = 0;
            if (size) *size = (size_t)n;
        } else {
            free(data);
            data = NULL;
        }
    }
    fclose(f);
    return data;
}

uint8_t *vfs_read(const char *name, size_t *size) { return read_whole(game_dir, name, size); }
uint8_t *vfs_read_save(const char *name, size_t *size) { return read_whole(save_dir, name, size); }

bool vfs_exists(const char *name) {
    char path[2048];
    if (snprintf(path, sizeof path, "%s/%s", game_dir, name) >= (int)sizeof path) return false;
    FILE *f = fopen(path, "rb");
    if (f) fclose(f);
    return f != NULL;
}

/* Make directory `path` and those above it that are missing. */
static bool make_dirs(const char *path) {
    char p[1024];
    if (snprintf(p, sizeof p, "%s", path) >= (int)sizeof p) return false;
    for (char *c = p + 1; *c; c++) {
        if (*c != '/' && *c != '\\') continue;
        char was = *c;
        *c = 0;
        if (make_dir(p) != 0 && errno != EEXIST) return false;
        *c = was;
    }
    return make_dir(p) == 0 || errno == EEXIST;
}

bool vfs_write_save(const char *name, const void *data, size_t size) {
    char path[2048], tmp[2100];
    if (!*save_dir || snprintf(path, sizeof path, "%s/%s", save_dir, name) >= (int)sizeof path) return false;
    snprintf(tmp, sizeof tmp, "%s.new", path);
    if (!make_dirs(save_dir)) return false;
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, size, f) == size;
    ok = fclose(f) == 0 && ok;
#ifdef _WIN32
    if (ok) remove(path);   /* (rename doesn't replace there) */
#endif
    if (ok) ok = rename(tmp, path) == 0;
    if (!ok) remove(tmp);
    if (fb_trace) fprintf(stderr, "  write %s%s\n", path, ok ? "" : " (failed)");
    return ok;
}
