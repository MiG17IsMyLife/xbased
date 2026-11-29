/*
 * xbased front end — custom soundtracks (#366): a folder of the user's music
 * made into the console's soundtracks on the virtual hard disk, the way the
 * Xbox dashboard rips them (TDATA\FFFE0000\MUSIC: ST.DB and one WMA file a
 * song), so a game's own XAPI (XFindFirstSoundtrack, XOpenSoundtrackSong)
 * finds them as on the console.
 */
#ifndef NC_APP_SOUNDTRACKS_H
#define NC_APP_SOUNDTRACKS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The state of the last sync (st_sync_start), for the dashboard's notice. */
typedef struct {
    bool running;
    int done, total;        /* songs ready of the ones found */
    int converted;          /* made this time */
    int failed;             /* that couldn't be made */
    int soundtracks;
    unsigned gen;           /* bumped at each sync's end */
} StStatus;

/* Sync <hdd>/Partition1/TDATA/FFFE0000/MUSIC with the songs in dir: each
 * folder of dir a soundtrack (its songs in it), the songs right in dir one
 * named after dir. dir NULL or "": the soundtracks xbased made go. On a
 * thread of its own; a sync asked while one runs starts when it ends. */
void st_sync_start(const char *hdd, const char *dir);
void st_status(StStatus *out);

/* The song at src as 44.1 kHz stereo WMA at 128 kbit/s (the dashboard's
 * format) into dst, its length in ms: Media Foundation on Windows, ffmpeg
 * (when installed) elsewhere. */
bool st_encode_wma(const char *src, const char *dst, uint32_t *ms);

#ifdef __cplusplus
}
#endif

#endif
