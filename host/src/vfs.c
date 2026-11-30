/* Files of the game directory and the save directory. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
