/*
 * Chihiro IC card files (ic_cards.h): picks the card file to push into the
 * HW210's drawer (hw210.c) and saves what the game writes on it.
 */
#include "native/dev/chihiro/ic_cards.h"
#include "native/dev/chihiro/storage.h"
#include "native/core/nc.h"

#include "board_int.h"
#include "file_util.h"
#include "hw210.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef _WIN32
#include <windows.h>
#endif

enum { CARD_SLOT_MAX = 999 };       /* new cards: card001.bin .. card999.bin */
#define CARD_PATH_CAP 1024

static char g_folder[NC_CHIHIRO_PATH_CAP];      /* this game's card folder */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_name[NC_CHIHIRO_CARD_NAME_CAP];   /* the chosen card, "" the newest */

/* A plain file name: no path separators, not "." or "..", and not
 * chihiro_file_replace's temporary file. */
static bool valid_name(const char *name)
{
    const size_t n = strlen(name);
    return n && n < NC_CHIHIRO_CARD_NAME_CAP && strcmp(name, ".") && strcmp(name, "..") &&
           !strpbrk(name, "/\\:\r\n") && !(n > 4 && !strcasecmp(name + n - 4, ".tmp"));
}

/* True if name is a card in the folder: an empty file (a new card) or one
 * of exactly a card's size. Fills in its path and stat. */
static bool card_file(const char *name, char path[CARD_PATH_CAP], struct stat *st)
{
    if (!g_folder[0] || !valid_name(name)) {
        return false;
    }
    const int n = snprintf(path, CARD_PATH_CAP, "%s/%s", g_folder, name);
    return n > 0 && n < CARD_PATH_CAP && stat(path, st) == 0 && S_ISREG(st->st_mode) &&
           (st->st_size == 0 || st->st_size == NC_HW210_CARD_BYTES);
}

void nc_chihiro_ic_card_select(const char *name)
{
    pthread_mutex_lock(&g_lock);
    snprintf(g_name, sizeof(g_name), "%s", name && valid_name(name) ? name : "");
    pthread_mutex_unlock(&g_lock);
}

void nc_chihiro_ic_card_selected(char name[NC_CHIHIRO_CARD_NAME_CAP])
{
    pthread_mutex_lock(&g_lock);
    memcpy(name, g_name, sizeof(g_name));
    pthread_mutex_unlock(&g_lock);
}

void nc_chihiro_ic_card_load_setting(const char *value)
{
    char name[24] = "";
    if (value && !strncmp(value, "file:", 5)) {
        nc_chihiro_ic_card_select(value + 5);
        return;
    }
    if (value && *value) {
        char *end;
        const long slot = strtol(value, &end, 10);
        if (!*end && slot >= 1 && slot <= CARD_SLOT_MAX) {
            snprintf(name, sizeof(name), "card%03ld.bin", slot);
        }
    }
    nc_chihiro_ic_card_select(name);
}

/* ---------------------------------------------------------- searching */

/* The folder's card files, each given to visit. */
static void each_card(void (*visit)(void *arg, const char *name, const struct stat *st), void *arg)
{
    char name[NC_CHIHIRO_CARD_NAME_CAP], path[CARD_PATH_CAP];
    struct stat st;
#ifdef _WIN32
    /* read with the wide-character API so that UTF-8 names work */
    wchar_t directory[NC_CHIHIRO_PATH_CAP];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, g_folder, -1, directory,
                             sizeof(directory) / sizeof(*directory))) {
        return;
    }
    _WDIR *dir = _wopendir(directory);
    if (!dir) {
        return;
    }
    for (struct _wdirent *e; (e = _wreaddir(dir));) {
        if (WideCharToMultiByte(CP_UTF8, 0, e->d_name, -1, name, sizeof(name), NULL, NULL) &&
            card_file(name, path, &st)) {
            visit(arg, name, &st);
        }
    }
    _wclosedir(dir);
#else
    DIR *dir = opendir(g_folder);
    if (!dir) {
        return;
    }
    for (struct dirent *e; (e = readdir(dir));) {
        if (snprintf(name, sizeof(name), "%s", e->d_name) < (int)sizeof(name) && card_file(name, path, &st)) {
            visit(arg, name, &st);
        }
    }
    closedir(dir);
#endif
}

typedef struct Search {
    const char *current;
    int direction;
    char *result;
    time_t latest;
} Search;

/* direction > 0: the first name after current; < 0: the last before it
 * (the last of all for ""); 0: the most recently changed card. */
static void consider(void *arg, const char *name, const struct stat *st)
{
    Search *s = arg;
    const int relative = strcmp(name, s->current), order = strcmp(name, s->result);
    if (s->direction > 0 ? relative > 0 && (!*s->result || order < 0)
        : s->direction < 0 ? (!*s->current || relative < 0) && (!*s->result || order > 0)
                           : !*s->result || st->st_mtime > s->latest || (st->st_mtime == s->latest && order > 0)) {
        strcpy(s->result, name);
        s->latest = st->st_mtime;
    }
}

void nc_chihiro_ic_card_step(char name[NC_CHIHIRO_CARD_NAME_CAP], int direction)
{
    char next[NC_CHIHIRO_CARD_NAME_CAP] = "";
    Search s = {name, direction, next, 0};
    each_card(consider, &s);
    strcpy(name, next);
}

/* ---------------------------------------------------------- saving */

/* The reader's save callback: path is the card's file, or "" for a new
 * card, which takes the first free name card001.bin .. card999.bin
 * (claimed with O_EXCL, so two running cabinets can't take the same). */
static bool save_card(char *path, size_t cap, const uint8_t *data)
{
    const ChihiroFilePart part = {data, NC_HW210_CARD_BYTES};
    if (!g_folder[0]) {
        return false;
    }
    chihiro_mkdir(g_folder);
    if (path[0]) {
        return chihiro_file_replace(path, &part, 1);
    }
    for (int slot = 1; slot <= CARD_SLOT_MAX; slot++) {
        char candidate[CARD_PATH_CAP];
        const int len = snprintf(candidate, sizeof(candidate), "%s/card%03d.bin", g_folder, slot);
        if (len < 0 || (size_t)len >= sizeof(candidate) || (size_t)len >= cap) {
            return false;
        }
        const int fd = open(candidate, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd < 0) {
            if (errno == EEXIST) {
                continue;
            }
            nc_log("xbased-chihiro", "card: can't create %s: %s", candidate, strerror(errno));
            return false;
        }
        if (close(fd) != 0 || !chihiro_file_replace(candidate, &part, 1)) {
            remove(candidate);
            return false;
        }
        memcpy(path, candidate, (size_t)len + 1);
        nc_log("xbased-chihiro", "card: a new card, %s", path);
        return true;
    }
    return false;
}

/* ---------------------------------------------------------- the reader */

void chihiro_ic_cards_init(const NcChihiroStorage *storage, NcChihiroCabinet cabinet)
{
    chihiro_hw210_init(cabinet, save_card);
    const bool on = chihiro_hw210_on(CHIHIRO_HW210_P1);
    snprintf(g_folder, sizeof(g_folder), "%s", on ? storage->cards : "");
}

void chihiro_ic_cards_button(void)
{
    /* A card in the drawer is taken back (or, held by the game, stays). */
    if (chihiro_hw210_card_in(CHIHIRO_HW210_P1)) {
        nc_log("xbased-chihiro", "card: %s", chihiro_hw210_button(CHIHIRO_HW210_P1, ""));
        return;
    }
    /* Otherwise the chosen card, or the newest one, or a new card. */
    char name[NC_CHIHIRO_CARD_NAME_CAP], path[CARD_PATH_CAP] = "";
    struct stat st;
    nc_chihiro_ic_card_selected(name);
    if (!name[0]) {
        nc_chihiro_ic_card_step(name, 0);
    }
    if (name[0] && !card_file(name, path, &st)) {
        nc_log("xbased-chihiro", "card: unavailable %s", name);
        return;
    }
    nc_log("xbased-chihiro", "card: %s %s", path[0] ? path : "a new card", chihiro_hw210_button(CHIHIRO_HW210_P1, path));
}
