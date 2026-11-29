/*
 * xbased front end — the picture's shader presets: the CRT filter's and the
 * video signal's choices (settings "crt" and "signal"). The built-in CRT
 * filters (crt 1-3, vk/swapchain.c's own) and RetroArch slang presets from
 * the shaders folder beside the program (those it ships, libretro's
 * slang-shaders) or the data folder's (the user's own .slangp files, at its
 * top).
 */
#ifndef NATIVE_APP_PRESETS_H
#define NATIVE_APP_PRESETS_H

#include <stdbool.h>
#include <stddef.h>

/* the CRT filter's shipped presets, by setting value */
#define NC_CRT_GUEST "guest"
#define NC_CRT_LOTTES "lottes"
#define NC_CRT_GEOM "geom"
#define NC_CRT_BEAM "beam"          /* Blur Busters' CRT beam simulator: a refresh a part of each frame */
#define NC_CRT_FILE "file:"         /* + a .slangp's name at the top of a shaders folder */

/* The built-in CRT filter a "crt" value names (1 soft scanlines, 2 a TV, 3
 * an arcade monitor; 0 none, or a preset). */
int nc_presets_crt_builtin(const char *v);
/* The preset file a "crt" value names (true), or none (a built-in filter,
 * off, or a file that isn't there). */
bool nc_presets_crt_path(const char *v, char *out, size_t n);
/* The preset file a "signal" value names ("off", NULL: none). */
bool nc_presets_signal_path(const char *v, char *out, size_t n);
/* v is the beam simulator. */
bool nc_presets_is_beam(const char *v);
/* The user's presets: the .slangp files at the top of the shaders folders
 * (the data folder's, then the program's), names[i] each (sorted), max at
 * most; how many. */
int nc_presets_user(char (*names)[128], int max);
/* The display's refresh (hz) fits the beam simulator for a console
 * refresh of 60 or 50 Hz: a whole number of it from 2 to 4 times; that
 * number, 0 none. */
int nc_presets_beam_fit(float hz, float console_hz);

#endif
