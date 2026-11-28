/*
 * Chihiro games from their GD-ROM: a GD-ROM image as MAME keeps it (a .chd)
 * with the cabinet's security PIC beside it (a .pic, or a .zip holding one).
 *
 * The disc holds the game's DIMM image, encrypted; the PIC names it and
 * holds its key. The first time a GD-ROM is opened its files are written
 * to a cache folder, and the game runs from there like an extracted game.
 */
#ifndef NATIVE_CORE_CHIHIRO_GDROM_H
#define NATIVE_CORE_CHIHIRO_GDROM_H

#include <stdbool.h>
#include <stddef.h>

/* Where the games' folders go: <dir>/<the .chd's name>. Set once at start. */
void nc_chihiro_gdrom_set_cache(const char *dir);

/* True if path is a GD-ROM image (a .chd with GD-ROM tracks). */
bool nc_chihiro_gdrom_is(const char *path);

/* The game folder for the GD-ROM image at path, written to the cache first
 * if it isn't there. Returns NULL with the folder in out, or why it can't
 * be had. Any thread; one GD-ROM is written at a time. */
const char *nc_chihiro_gdrom_folder(const char *path, char *out, size_t cap);

#endif
