/* Files: the game directory (data/: pictures, maps, sounds, music) and the
 * save directory (controls.json). Names are relative paths with '/'
 * ("menu.png", "music/menu.ogg"). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void vfs_init(const char *game_dir, const char *save_dir);
const char *vfs_game_dir(void);
const char *vfs_save_dir(void);   /* "" if there's none */

/* A whole file of the game directory: malloc'd, with a NUL byte after the
 * end (*size doesn't count it); NULL if it's missing or can't be read. */
uint8_t *vfs_read(const char *name, size_t *size);
/* The same in the save directory. */
uint8_t *vfs_read_save(const char *name, size_t *size);
bool vfs_exists(const char *name);   /* in the game directory */
/* Write a whole file of the save directory (making the directory if it
 * isn't there), replacing what was there only once it's all written;
 * false if there's no save directory or it can't be written. */
bool vfs_write_save(const char *name, const void *data, size_t size);
