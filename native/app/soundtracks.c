/*
 * xbased front end — custom soundtracks (#366), see soundtracks.h.
 *
 * What the titles read is their own XAPI's code (xapilib, in every XBE that
 * offers custom soundtracks), so the files are made as the dashboard makes
 * them; the layout below is read from that code (Burnout 3's):
 *
 *   MUSIC\ST.DB                512-byte blocks, little endian
 *     block 0                  +0 version (1), +4 soundtracks (at most 100),
 *                              +8 the next soundtrack id, +0xC their ids[100],
 *                              +0x19C the next song id
 *     block 1 + k              soundtrack k (FindFirst / FindNext walk them in
 *                              order): +0 magic 0x00021371, +4 its id, +8 its
 *                              songs, +0xC its song groups' numbers[84] (the
 *                              group of song i is [i / 6]), +0x15C its length
 *                              in ms, +0x160 its name (32 UTF-16 characters)
 *     block 101 + g            song group g: +0 magic 0x00031073, +4 its
 *                              soundtrack's id, +8 its place in the soundtrack
 *                              (songs place * 6 on), +0x10 its songs' ids[6],
 *                              +0x28 their lengths in ms[6], +0x40 their
 *                              names[6] (32 UTF-16 characters each)
 *   MUSIC\<id %04x>\<song %08x>.WMA   a soundtrack's songs (a song's id holds
 *                              its soundtrack's in its top 16 bits)
 *
 * A manifest (MUSIC\xbased.txt) keeps which song came from which file, as it
 * was then (its size, its time), so a sync makes only the new and changed
 * ones. A MUSIC folder without one is a console's (copied over with its
 * hard disk): it's kept aside as MUSIC.console, not overwritten.
 */
#include "native/app/soundtracks.h"
#include "native/core/nc.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif

#define ST_MAX 100              /* soundtracks: block 0 holds 100 ids */
#define ST_GROUPS 84            /* a soundtrack's song groups */
#define ST_SONGS (ST_GROUPS * 6)
#define ST_NAME 32              /* UTF-16 characters, the terminator among them */
#define BLK 512

typedef struct {
    char rel[512];              /* in the songs' folder */
    char name[96];
    int64_t size, mtime;
    uint32_t id, ms;
    bool ok;
} Song;

typedef struct {
    char name[96];              /* its folder's (dir's own for the loose songs) */
    uint32_t id;
    Song *songs;
    int n, cap;
} Track;

typedef struct {
    char rel[512];
    int64_t size, mtime;
    uint32_t id, ms;
    bool used;
} Known;

static SDL_Mutex *g_mu;
static StStatus g_st;
static char g_want_hdd[1024], g_want_dir[1024];
static bool g_want, g_thread;

/* ------------------------------------------------------------ helpers */

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* UTF-8 into at most n - 1 UTF-16 code units (the rest zero) */
static void put_name(uint8_t *p, const char *s, int n)
{
    int k = 0;
    const unsigned char *u = (const unsigned char *)s;
    while (*u && k < n - 1) {
        uint32_t c = *u++;
        if (c >= 0xF0 && u[0] && u[1] && u[2]) {
            c = (c & 7) << 18 | (u[0] & 0x3F) << 12 | (u[1] & 0x3F) << 6 | (u[2] & 0x3F);
            u += 3;
        } else if (c >= 0xE0 && u[0] && u[1]) {
            c = (c & 0xF) << 12 | (u[0] & 0x3F) << 6 | (u[1] & 0x3F);
            u += 2;
        } else if (c >= 0xC0 && u[0]) {
            c = (c & 0x1F) << 6 | (u[0] & 0x3F);
            u += 1;
        } else if (c >= 0x80) {
            c = '?';
        }
        if (c > 0xFFFF) {
            if (k + 2 > n - 1) {
                break;
            }
            c -= 0x10000;
            p[2 * k] = (uint8_t)(0xD800 | c >> 10);
            p[2 * k + 1] = (uint8_t)((0xD800 | c >> 10) >> 8);
            k++;
            c = 0xDC00 | (c & 0x3FF);
        }
        p[2 * k] = (uint8_t)c;
        p[2 * k + 1] = (uint8_t)(c >> 8);
        k++;
    }
}

static const char *ext_of(const char *name)
{
    const char *d = strrchr(name, '.');
    return d ? d + 1 : "";
}

/* the songs a soundtrack takes: what Media Foundation (or ffmpeg) reads */
static bool song_file(const char *name)
{
    static const char *const k[] = {"wma", "mp3", "wav", "flac", "m4a", "aac", "ogg", "opus"};
    const char *e = ext_of(name);
    for (unsigned i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        if (!SDL_strcasecmp(e, k[i])) {
            return true;
        }
    }
    return false;
}

/* the song's name: its file's, without the extension */
static void song_name(const char *file, char *out, size_t n)
{
    const char *b = strrchr(file, '/');
    const char *b2 = strrchr(file, '\\');
    b = b2 > b ? b2 : b;
    snprintf(out, n, "%s", b ? b + 1 : file);
    char *d = strrchr(out, '.');
    if (d) {
        *d = 0;
    }
}

static int64_t mtime_of(const SDL_PathInfo *pi)
{
    return (int64_t)(pi->modify_time / 1000000000);
}

/* An ASF file's length in ms: its File Properties object's play duration
 * (100 ns units) less its preroll (ms). 0 when it isn't one. */
static uint32_t asf_ms(const char *path)
{
    static const uint8_t k_header[16] = {0x30, 0x26, 0xB2, 0x75, 0x8E, 0x66, 0xCF, 0x11,
                                         0xA6, 0xD9, 0x00, 0xAA, 0x00, 0x62, 0xCE, 0x6C};
    static const uint8_t k_props[16] = {0xA1, 0xDC, 0xAB, 0x8C, 0x47, 0xA9, 0xCF, 0x11,
                                        0x8E, 0xE4, 0x00, 0xC0, 0x0C, 0x20, 0x53, 0x65};
    SDL_IOStream *io = SDL_IOFromFile(path, "rb");
    if (!io) {
        return 0;
    }
    uint8_t h[30];
    uint32_t ms = 0;
    if (SDL_ReadIO(io, h, sizeof(h)) == sizeof(h) && !memcmp(h, k_header, 16)) {
        const uint32_t nobj = (uint32_t)h[24] | (uint32_t)h[25] << 8 | (uint32_t)h[26] << 16 | (uint32_t)h[27] << 24;
        for (uint32_t i = 0; i < nobj && i < 64; i++) {
            uint8_t o[24];
            const Sint64 at = SDL_TellIO(io);
            if (SDL_ReadIO(io, o, sizeof(o)) != sizeof(o)) {
                break;
            }
            uint64_t sz = 0;
            for (int b = 7; b >= 0; b--) {
                sz = sz << 8 | o[16 + b];
            }
            if (!memcmp(o, k_props, 16)) {
                uint8_t p[80];
                if (SDL_ReadIO(io, p, sizeof(p)) == sizeof(p)) {
                    uint64_t play = 0, pre = 0;
                    for (int b = 7; b >= 0; b--) {
                        play = play << 8 | p[40 + b];
                        pre = pre << 8 | p[56 + b];
                    }
                    const uint64_t t = play / 10000;
                    ms = (uint32_t)(t > pre ? t - pre : t);
                }
                break;
            }
            if (sz < 24 || SDL_SeekIO(io, at + (Sint64)sz, SDL_IO_SEEK_SET) < 0) {
                break;
            }
        }
    }
    SDL_CloseIO(io);
    return ms;
}

#ifndef _WIN32
/* ffmpeg, when it's installed: its wmav2 is the dashboard's WMA */
bool st_encode_wma(const char *src, const char *dst, uint32_t *ms)
{
    char *const argv[] = {"ffmpeg", "-nostdin", "-v", "error", "-y", "-i", (char *)src, "-vn", "-ar", "44100",
                          "-ac", "2", "-c:a", "wmav2", "-b:a", "128k", "-f", "asf", (char *)dst, NULL};
    pid_t pid;
    if (posix_spawnp(&pid, "ffmpeg", NULL, NULL, argv, environ) != 0) {
        return false;
    }
    int status = 0;
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return false;
    }
    *ms = asf_ms(dst);
    return *ms != 0;
}
#endif

/* ------------------------------------------------------------ the songs found */

typedef struct {
    Track *t;
    int n, cap;
    const char *root;
} Scan;

static Track *track_add(Scan *s, const char *name)
{
    if (s->n == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 16;
        s->t = realloc(s->t, (size_t)s->cap * sizeof(*s->t));
    }
    Track *t = &s->t[s->n++];
    memset(t, 0, sizeof(*t));
    snprintf(t->name, sizeof(t->name), "%s", name);
    return t;
}

static void song_add(Track *t, const char *rel, const char *file, const SDL_PathInfo *pi)
{
    if (t->n >= ST_SONGS) {
        return;
    }
    if (t->n == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 32;
        t->songs = realloc(t->songs, (size_t)t->cap * sizeof(*t->songs));
    }
    Song *g = &t->songs[t->n++];
    memset(g, 0, sizeof(*g));
    snprintf(g->rel, sizeof(g->rel), "%s", rel);
    song_name(file, g->name, sizeof(g->name));
    g->size = (int64_t)pi->size;
    g->mtime = mtime_of(pi);
}

typedef struct {
    char **names;
    int n, cap;
} Names;

static SDL_EnumerationResult SDLCALL collect(void *ud, const char *dir, const char *name)
{
    Names *l = ud;
    (void)dir;
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->names = realloc(l->names, (size_t)l->cap * sizeof(char *));
    }
    l->names[l->n++] = SDL_strdup(name);
    return SDL_ENUM_CONTINUE;
}

static int cmp_name(const void *a, const void *b)
{
    return SDL_strcasecmp(*(char *const *)a, *(char *const *)b);
}

static Names list_dir(const char *dir)
{
    Names l = {0};
    SDL_EnumerateDirectory(dir, collect, &l);
    if (l.n) {
        qsort(l.names, (size_t)l.n, sizeof(char *), cmp_name);
    }
    return l;
}

static void names_free(Names *l)
{
    for (int i = 0; i < l->n; i++) {
        SDL_free(l->names[i]);
    }
    free(l->names);
}

static void scan(Scan *s, const char *root)
{
    Names top = list_dir(root);
    Track *loose = NULL;
    for (int i = 0; i < top.n; i++) {
        char p[1200];
        SDL_PathInfo pi;
        snprintf(p, sizeof(p), "%s/%s", root, top.names[i]);
        if (!SDL_GetPathInfo(p, &pi)) {
            continue;
        }
        if (pi.type == SDL_PATHTYPE_DIRECTORY && s->n < ST_MAX) {
            Names in = list_dir(p);
            Track *t = NULL;
            for (int j = 0; j < in.n; j++) {
                char f[1700], rel[1200];
                SDL_PathInfo fi;
                snprintf(f, sizeof(f), "%s/%s", p, in.names[j]);
                if (!song_file(in.names[j]) || !SDL_GetPathInfo(f, &fi) || fi.type != SDL_PATHTYPE_FILE) {
                    continue;
                }
                if (!t) {
                    t = track_add(s, top.names[i]);
                }
                snprintf(rel, sizeof(rel), "%s/%s", top.names[i], in.names[j]);
                song_add(t, rel, in.names[j], &fi);
            }
            names_free(&in);
        } else if (pi.type == SDL_PATHTYPE_FILE && song_file(top.names[i])) {
            if (!loose && s->n < ST_MAX) {
                const char *b = strrchr(root, '/'), *b2 = strrchr(root, '\\');
                b = b2 > b ? b2 : b;
                loose = track_add(s, b && b[1] ? b + 1 : root);
            }
            if (loose) {
                song_add(loose, top.names[i], top.names[i], &pi);
            }
        }
    }
    names_free(&top);
}

/* ------------------------------------------------------------ the manifest */

typedef struct {
    Known *k;
    int n, cap;
    struct {
        char name[96];
        uint32_t id;
    } tr[ST_MAX * 2];
    int ntr;
} Manifest;

static void manifest_read(Manifest *m, const char *path)
{
    memset(m, 0, sizeof(*m));
    size_t len = 0;
    char *text = SDL_LoadFile(path, &len);
    if (!text) {
        return;
    }
    for (char *line = text, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) {
            *next++ = 0;
        }
        char *cr = strchr(line, '\r');
        if (cr) {
            *cr = 0;
        }
        if (line[0] == 'S' && line[1] == '\t' && m->ntr < (int)(sizeof(m->tr) / sizeof(m->tr[0]))) {
            char *e;
            const uint32_t id = (uint32_t)strtoul(line + 2, &e, 16);
            if (*e == '\t') {
                m->tr[m->ntr].id = id;
                snprintf(m->tr[m->ntr].name, sizeof(m->tr[m->ntr].name), "%s", e + 1);
                m->ntr++;
            }
        } else if (line[0] == 'F' && line[1] == '\t') {
            Known k = {0};
            char *e = line + 2;
            k.id = (uint32_t)strtoul(e, &e, 16);
            k.size = *e == '\t' ? strtoll(e + 1, &e, 10) : -1;
            k.mtime = *e == '\t' ? strtoll(e + 1, &e, 10) : -1;
            k.ms = *e == '\t' ? (uint32_t)strtoul(e + 1, &e, 10) : 0;
            if (*e != '\t') {
                continue;
            }
            snprintf(k.rel, sizeof(k.rel), "%s", e + 1);
            if (m->n == m->cap) {
                m->cap = m->cap ? m->cap * 2 : 64;
                m->k = realloc(m->k, (size_t)m->cap * sizeof(*m->k));
            }
            m->k[m->n++] = k;
        }
    }
    SDL_free(text);
}

static uint32_t manifest_track(const Manifest *m, const char *name)
{
    for (int i = 0; i < m->ntr; i++) {
        if (!strcmp(m->tr[i].name, name)) {
            return m->tr[i].id;
        }
    }
    return 0;
}

static Known *manifest_song(Manifest *m, const char *rel)
{
    for (int i = 0; i < m->n; i++) {
        if (!strcmp(m->k[i].rel, rel)) {
            return &m->k[i];
        }
    }
    return NULL;
}

/* ------------------------------------------------------------ ST.DB */

static bool write_db(const char *path, const Track *t, int nt, uint32_t next_st, uint32_t next_song)
{
    int ngroups = 0;
    for (int i = 0; i < nt; i++) {
        ngroups += (t[i].n + 5) / 6;
    }
    const size_t size = (size_t)(1 + ST_MAX + ngroups) * BLK;
    uint8_t *db = calloc(1, size);
    if (!db) {
        return false;
    }
    put32(db, 1);
    put32(db + 4, (uint32_t)nt);
    put32(db + 8, next_st);
    put32(db + 0x19C, next_song);
    int g = 0;
    for (int i = 0; i < nt; i++) {
        const Track *tr = &t[i];
        uint8_t *b = db + (size_t)(1 + i) * BLK;
        put32(db + 0xC + 4 * i, tr->id);
        put32(b, 0x00021371u);
        put32(b + 4, tr->id);
        put32(b + 8, (uint32_t)tr->n);
        uint32_t total = 0;
        for (int s = 0; s < tr->n; s += 6, g++) {
            uint8_t *gb = db + (size_t)(1 + ST_MAX + g) * BLK;
            put32(b + 0xC + 4 * (s / 6), (uint32_t)g);
            put32(gb, 0x00031073u);
            put32(gb + 4, tr->id);
            put32(gb + 8, (uint32_t)(s / 6));
            for (int j = 0; j < 6 && s + j < tr->n; j++) {
                const Song *sg = &tr->songs[s + j];
                put32(gb + 0x10 + 4 * j, sg->id);
                put32(gb + 0x28 + 4 * j, sg->ms);
                put_name(gb + 0x40 + 0x40 * j, sg->name, ST_NAME);
                total += sg->ms;
            }
        }
        put32(b + 0x15C, total);
        put_name(b + 0x160, tr->name, ST_NAME);
    }
    char tmp[1200];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    SDL_IOStream *io = SDL_IOFromFile(tmp, "wb");
    bool ok = io && SDL_WriteIO(io, db, size) == size;
    if (io) {
        ok = SDL_CloseIO(io) && ok;
    }
    free(db);
    if (ok) {
        SDL_RemovePath(path);
        ok = SDL_RenamePath(tmp, path);
    }
    return ok;
}

/* ------------------------------------------------------------ the sync */

static void set_status(int done, int total, int converted, int failed, int ntr)
{
    SDL_LockMutex(g_mu);
    g_st.done = done;
    g_st.total = total;
    g_st.converted = converted;
    g_st.failed = failed;
    g_st.soundtracks = ntr;
    SDL_UnlockMutex(g_mu);
}

static void song_path(char *out, size_t n, const char *music, uint32_t id)
{
    snprintf(out, n, "%s/%04x/%08x.WMA", music, id >> 16, id);
}

/* The option off: the soundtracks xbased made go (their files, the manifest's
 * own), and a console's kept aside come back. */
static void remove_ours(const char *music, const char *manifest, const char *db)
{
    char aside[1300];
    snprintf(aside, sizeof(aside), "%s.console", music);
    if (SDL_GetPathInfo(manifest, NULL)) {
        Manifest m;
        manifest_read(&m, manifest);
        char p[1400];
        for (int j = 0; j < m.n; j++) {
            song_path(p, sizeof(p), music, m.k[j].id);
            SDL_RemovePath(p);
        }
        for (int i = 0; i < m.ntr; i++) {
            snprintf(p, sizeof(p), "%s/%04x", music, m.tr[i].id);
            SDL_RemovePath(p);      /* (only when empty) */
        }
        free(m.k);
        SDL_RemovePath(db);
        SDL_RemovePath(manifest);
        SDL_RemovePath(music);
        nc_log("xbased-app", "soundtracks: off, xbased's removed");
    }
    if (!SDL_GetPathInfo(music, NULL) && SDL_GetPathInfo(aside, NULL) && SDL_RenamePath(aside, music)) {
        nc_log("xbased-app", "soundtracks: the console's back from MUSIC.console");
    }
    set_status(0, 0, 0, 0, 0);
}

static void sync_once(const char *hdd, const char *dir)
{
    char music[1200], manifest[1300], db[1300];
    snprintf(music, sizeof(music), "%s/Partition1/TDATA/FFFE0000/MUSIC", hdd);
    snprintf(manifest, sizeof(manifest), "%s/xbased.txt", music);
    snprintf(db, sizeof(db), "%s/ST.DB", music);
    if (!dir || !dir[0]) {
        remove_ours(music, manifest, db);
        return;
    }
    SDL_PathInfo pi;
    if (SDL_GetPathInfo(db, &pi) && !SDL_GetPathInfo(manifest, NULL)) {
        /* a console's soundtracks (its hard disk copied over): kept, out of the way */
        char aside[1300];
        snprintf(aside, sizeof(aside), "%s.console", music);
        if (!SDL_GetPathInfo(aside, NULL) && SDL_RenamePath(music, aside)) {
            nc_log("xbased-app", "soundtracks: the hard disk's own (a console's) moved to MUSIC.console");
        } else {
            nc_log("xbased-app", "soundtracks: the hard disk has a console's soundtracks: left as they are");
            return;
        }
    }
    Manifest m;
    manifest_read(&m, manifest);
    Scan s = {0};
    scan(&s, dir);
    int total = 0;
    for (int i = 0; i < s.n; i++) {
        total += s.t[i].n;
    }
    char p[1400];
    snprintf(p, sizeof(p), "%s/Partition1/TDATA/FFFE0000", hdd);
    SDL_CreateDirectory(p);
    SDL_CreateDirectory(music);
    /* the soundtracks' ids: the ones they had, else the first free */
    uint32_t next_st = 1;
    for (int i = 0; i < m.ntr; i++) {
        next_st = m.tr[i].id >= next_st ? m.tr[i].id + 1 : next_st;
    }
    for (int i = 0; i < s.n; i++) {
        s.t[i].id = manifest_track(&m, s.t[i].name);
    }
    for (int i = 0; i < s.n; i++) {
        for (int j = 0; !s.t[i].id && j < i; j++) {
            if (s.t[j].id == s.t[i].id) {
                s.t[i].id = 0;
            }
        }
        if (!s.t[i].id) {
            s.t[i].id = next_st > 0xFFFF ? 0 : next_st++;
        }
    }
    int done = 0, converted = 0, failed = 0;
    uint32_t next_song = 1;
    for (int i = 0; i < s.n; i++) {
        Track *t = &s.t[i];
        if (!t->id) {
            continue;
        }
        snprintf(p, sizeof(p), "%s/%04x", music, t->id);
        SDL_CreateDirectory(p);
        uint32_t low = 1;
        for (int j = 0; j < m.n; j++) {
            if (m.k[j].id >> 16 == t->id && (m.k[j].id & 0xFFFF) >= low) {
                low = (m.k[j].id & 0xFFFF) + 1;
            }
        }
        for (int j = 0; j < t->n; j++) {
            Song *g = &t->songs[j];
            Known *k = manifest_song(&m, g->rel);
            char out[1400];
            if (k && k->id >> 16 == t->id && k->size == g->size && k->mtime == g->mtime && k->ms) {
                song_path(out, sizeof(out), music, k->id);
                if (SDL_GetPathInfo(out, NULL)) {
                    g->id = k->id;
                    g->ms = k->ms;
                    g->ok = true;
                    k->used = true;
                    set_status(++done, total, converted, failed, s.n);
                    continue;
                }
            }
            const bool same = k && k->id >> 16 == t->id;
            g->id = same ? k->id : (t->id << 16) | (low++ & 0xFFFF);
            if (same) {
                k->used = true;     /* (moved to another soundtrack: its old file goes) */
            }
            song_path(out, sizeof(out), music, g->id);
            char src[1400];
            snprintf(src, sizeof(src), "%s/%s", dir, g->rel);
            uint32_t ms = 0;
            if (st_encode_wma(src, out, &ms) && ms) {
                g->ms = ms;
                g->ok = true;
                converted++;
            } else if (!SDL_strcasecmp(ext_of(g->rel), "wma") && SDL_CopyFile(src, out) && (ms = asf_ms(out))) {
                g->ms = ms;     /* no converter: the WMA as it is */
                g->ok = true;
                converted++;
            } else {
                SDL_RemovePath(out);
                failed++;
                nc_log("xbased-app", "soundtracks: %s couldn't be made into a song", g->rel);
            }
            set_status(++done, total, converted, failed, s.n);
        }
        /* the ones that couldn't be made leave the soundtrack */
        int w = 0;
        for (int j = 0; j < t->n; j++) {
            if (t->songs[j].ok) {
                t->songs[w++] = t->songs[j];
            }
        }
        t->n = w;
        next_song = low > next_song ? low : next_song;
    }
    /* the songs whose files went, gone too */
    for (int j = 0; j < m.n; j++) {
        if (!m.k[j].used) {
            char out[1400];
            song_path(out, sizeof(out), music, m.k[j].id);
            SDL_RemovePath(out);
        }
    }
    int nt = 0;
    for (int i = 0; i < s.n; i++) {
        if (s.t[i].id && s.t[i].n) {
            s.t[nt++] = s.t[i];
        }
    }
    const bool ok = write_db(db, s.t, nt, next_st, next_song);
    SDL_IOStream *io = SDL_IOFromFile(manifest, "wb");
    if (io) {
        SDL_IOprintf(io, "# xbased's custom soundtracks (Settings > Audio): from %s\n", dir && dir[0] ? dir : "(none)");
        for (int i = 0; i < nt; i++) {
            SDL_IOprintf(io, "S\t%x\t%s\n", s.t[i].id, s.t[i].name);
        }
        for (int i = 0; i < nt; i++) {
            for (int j = 0; j < s.t[i].n; j++) {
                const Song *g = &s.t[i].songs[j];
                SDL_IOprintf(io, "F\t%x\t%lld\t%lld\t%u\t%s\n", g->id, (long long)g->size, (long long)g->mtime, g->ms,
                             g->rel);
            }
        }
        SDL_CloseIO(io);
    }
    nc_log("xbased-app", "soundtracks: %d of %d songs in %d soundtracks (%d made now, %d couldn't be)%s", done - failed,
           total, nt, converted, failed, ok ? "" : ", ST.DB not written");
    set_status(done, total, converted, failed, nt);
    for (int i = 0; i < s.n; i++) {
        free(s.t[i].songs);
    }
    free(s.t);
    free(m.k);
}

static int SDLCALL sync_thread(void *ud)
{
    (void)ud;
    SDL_LockMutex(g_mu);
    for (;;) {
        if (!g_want) {
            g_thread = false;
            g_st.running = false;
            g_st.gen++;
            SDL_UnlockMutex(g_mu);
            return 0;
        }
        char hdd[1024], dir[1024];
        snprintf(hdd, sizeof(hdd), "%s", g_want_hdd);
        snprintf(dir, sizeof(dir), "%s", g_want_dir);
        g_want = false;
        g_st.running = true;
        SDL_UnlockMutex(g_mu);
        sync_once(hdd, dir);
        SDL_LockMutex(g_mu);
    }
}

void st_sync_start(const char *hdd, const char *dir)
{
    if (!g_mu) {
        g_mu = SDL_CreateMutex();
    }
    SDL_LockMutex(g_mu);
    snprintf(g_want_hdd, sizeof(g_want_hdd), "%s", hdd);
    snprintf(g_want_dir, sizeof(g_want_dir), "%s", dir ? dir : "");
    g_want = true;
    if (!g_thread) {
        g_thread = true;
        g_st.running = true;
        SDL_Thread *t = SDL_CreateThread(sync_thread, "soundtracks", NULL);
        if (t) {
            SDL_DetachThread(t);
        } else {
            g_thread = false;
            g_st.running = false;
        }
    }
    SDL_UnlockMutex(g_mu);
}

void st_status(StStatus *out)
{
    if (!g_mu) {
        memset(out, 0, sizeof(*out));
        return;
    }
    SDL_LockMutex(g_mu);
    *out = g_st;
    SDL_UnlockMutex(g_mu);
}
