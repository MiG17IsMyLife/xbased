/*
 * Chihiro game launch from an extracted game folder (chihiro_boot.h).
 *
 * boot.id layout (from Tovarichtch/xemu, chihiro_bootid_executable and
 * chihiro_game_name_of in hw/xbox/chihiro/chihiro.c, 98fbd75):
 *   0x00  "BTID"
 *   0x20  media type, "XBAM"
 *   0x28  build date, little-endian year followed by month and day
 *   0x30  game ID, 4 characters
 *   0xA0  game XBE path, 32 bytes, zero-terminated
 *   0xC0  test menu XBE path, 32 bytes, zero-terminated
 */
#include "native/core/chihiro_boot.h"
#include "native/core/chihiro_gdrom.h"
#include "native/core/fold_image.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef O_BINARY
#define O_BINARY 0
#endif

/* Looks for boot.id (any letter case) directly in folder path. */
static bool boot_in_dir(const char *path, char *out, size_t cap)
{
    DIR *dir = opendir(path);
    if (!dir) {
        return false;
    }
    bool found = false;
    for (struct dirent *entry; (entry = readdir(dir));) {
        if (strcasecmp(entry->d_name, "boot.id")) {
            continue;
        }
        char file[1024];
        const int len = snprintf(file, sizeof(file), "%s/%s", path, entry->d_name);
        struct stat st;
        if (len > 0 && (size_t)len < sizeof(file) && (size_t)len < cap &&
            !stat(file, &st) && S_ISREG(st.st_mode)) {
            const int fd = open(file, O_RDONLY | O_CLOEXEC | O_BINARY);
            if (fd >= 0) {
                char magic[4];
                found = pread(fd, magic, sizeof(magic), 0) == sizeof(magic) &&
                        !memcmp(magic, NC_CHIHIRO_BOOT_MAGIC, sizeof(magic));
                close(fd);
            }
            if (found) {
                memcpy(out, file, (size_t)len + 1);
                break;
            }
        }
    }
    closedir(dir);
    return found;
}

static const char *read_boot_id(int fd, NcChihiroBoot *game);

/* For an XBE inside a game folder: looks up to 3 folders above it for a
 * boot.id that names it as the game's or the test menu's XBE. */
static bool boot_of_xbe(const char *xbe, char *out, size_t cap, bool *test)
{
    char path[1024], root[1024];
    const bool relative = xbe[0] != '/' && xbe[0] != '\\' && xbe[1] != ':';
    const int len = snprintf(path, sizeof(path), "%s%s", relative ? "./" : "", xbe);
    if (len < 0 || (size_t)len >= sizeof(path)) {
        return false;
    }
    memcpy(root, path, (size_t)len + 1);
    for (int up = 0; up < 3; up++) {
        char *cut = strrchr(root, '/'), *backslash = strrchr(root, '\\');
        if (backslash && (!cut || backslash > cut)) {
            cut = backslash;
        }
        if (!cut) {
            return false;
        }
        *cut = 0;
        if (!boot_in_dir(root, out, cap)) {
            continue;
        }
        const int fd = open(out, O_RDONLY | O_CLOEXEC | O_BINARY);
        NcChihiroBoot game;
        const bool ok = !read_boot_id(fd, &game) && game.game_executable[0];
        if (fd >= 0) {
            close(fd);
        }
        if (!ok) {
            return false;
        }
        char rel[1024];
        snprintf(rel, sizeof(rel), "%s", path + (cut - root) + 1);
        for (char *c = rel; *c; c++) {
            if (*c == '/') {
                *c = '\\';
            }
        }
        if (!strcasecmp(rel, game.game_executable)) {
            *test = false;
            return true;
        }
        if (game.test_executable[0] && !strcasecmp(rel, game.test_executable)) {
            *test = true;
            return true;
        }
        return false;
    }
    return false;
}

/* The games xbased runs, by the game ID in their boot.id. A build whose
 * boot.id has another ID runs as the game named by game_id. */
static const struct {
    char boot_id[4];        /* as in boot.id, not zero-terminated */
    char game_id[5];
    const char *title;
    NcChihiroCabinet cabinet;
    bool type1;             /* a Type-1 media board (nc_chihiro_type1_media) */
    uint16_t net_firmware;  /* nc_chihiro_net_firmware, 0 for 13.05 */
} k_games[] = {
    {"SBHQ", "SBHQ", "Wangan Midnight Maximum Tune", NC_CHIHIRO_MAXIMUM_TUNE},
    {"SBKD", "SBKD", "Wangan Midnight Maximum Tune 2", NC_CHIHIRO_MAXIMUM_TUNE},
    {"SGBZ", "SGBZ", "OutRun 2", NC_CHIHIRO_OUTRUN},
    {"SBJE", "SBJE", "OutRun 2 Special Tours", NC_CHIHIRO_OUTRUN},
    {"SBFY", "SBFY", "Crazy Taxi High Roller", NC_CHIHIRO_CRAZY_TAXI, true},
    {"SBFN", "SBFN", "The House of the Dead III", NC_CHIHIRO_HOTD3, true},
    {"SBFZ", "SBFZ", "Virtua Cop 3", NC_CHIHIRO_VCOP3},
    {"SBHU", "SBHU", "Ghost Squad", NC_CHIHIRO_GHOST_SQUAD},
    {"SBHF", "SBHF", "Ollie King", NC_CHIHIRO_OLLIE_KING},
    /* SBJK Needs network board firmware 12.09, its check (gs.xbe 0x64999) wants a minor version of 9 or more, so 13.05 fails with Error 14. */
    {"SBJK", "SBJK", "Gundam Battle Operating Simulator", NC_CHIHIRO_GBOS, false, 0x1209},
    /* OutRun 2's internal beta (XBE of 2003-09-10, boot.id dated 2003-09-09). */
    {{'G', 'B', 'Z', 0}, "SGBZ", "OutRun 2 (Beta)", NC_CHIHIRO_OUTRUN},
};

/* k_games' first entry for a game ID, -1 for a game xbased doesn't run. */
static int game_of_id(const char *game_id)
{
    for (unsigned i = 0; game_id && i < sizeof(k_games) / sizeof(*k_games); i++) {
        if (!strncmp(game_id, k_games[i].game_id, 4)) {
            return (int)i;
        }
    }
    return -1;
}

const char *nc_chihiro_game_title(const char *game_id)
{
    const int i = game_of_id(game_id);
    return i < 0 ? NULL : k_games[i].title;
}

NcChihiroCabinet nc_chihiro_cabinet(const char *game_id)
{
    const int i = game_of_id(game_id);
    return i < 0 ? NC_CHIHIRO_MAXIMUM_TUNE : k_games[i].cabinet;
}

bool nc_chihiro_cabinet_has_guns(NcChihiroCabinet cabinet)
{
    return cabinet == NC_CHIHIRO_HOTD3 || cabinet == NC_CHIHIRO_VCOP3 || cabinet == NC_CHIHIRO_GHOST_SQUAD;
}

bool nc_chihiro_type1_media(const char *game_id)
{
    const int i = game_of_id(game_id);
    return i >= 0 && k_games[i].type1;
}

uint16_t nc_chihiro_net_firmware(const char *game_id)
{
    const int i = game_of_id(game_id);
    return i >= 0 && k_games[i].net_firmware ? k_games[i].net_firmware : 0x1305;
}

/* Resolve the raw boot ID to the supported title and its canonical ID. */
static bool identify_game(NcChihiroBoot *game)
{
    for (unsigned i = 0; i < sizeof(k_games) / sizeof(*k_games); i++) {
        if (!memcmp(game->game_id, k_games[i].boot_id, 4)) {
            memcpy(game->game_id, k_games[i].game_id, sizeof(game->game_id));
            game->title = k_games[i].title;
            return true;
        }
    }
    return false;
}

/* path's boot.id opened for reading, -1 if it has none. */
static int open_boot(const char *path)
{
    char boot[1024];
    return nc_chihiro_boot_path(path, boot, sizeof(boot), NULL) ? open(boot, O_RDONLY | O_CLOEXEC | O_BINARY) : -1;
}

bool nc_chihiro_boot_label(const char *path, char name[33], char region[4])
{
    name[0] = region[0] = 0;
    const int fd = open_boot(path);
    if (fd < 0) {
        return false;
    }
    char raw[32];
    if (pread(fd, raw, sizeof(raw), 0x80) == (ssize_t)sizeof(raw)) {
        snprintf(name, 33, "%.32s", raw);
    }
    snprintf(region, 4, "%s", nc_chihiro_boot_region(fd));
    close(fd);
    return true;
}

bool nc_chihiro_boot_costs(const char *path, char names[NC_CHIHIRO_COSTS][32])
{
    const int fd = open_boot(path);
    char raw[NC_CHIHIRO_COSTS][32];
    const bool ok = fd >= 0 && pread(fd, raw, sizeof(raw), 0xE0) == (ssize_t)sizeof(raw);
    if (fd >= 0) {
        close(fd);
    }
    for (int i = 0; i < NC_CHIHIRO_COSTS; i++) {
        snprintf(names[i], 32, "%.31s", ok ? raw[i] : "");
    }
    return ok;
}

unsigned nc_chihiro_boot_tag(int boot_fd, const NcChihiroBoot *game)
{
    char dir[1024], xbe[1100];
    if (!nc_fold_fd_dir(boot_fd, dir, sizeof(dir))) {
        return 0;
    }
    snprintf(xbe, sizeof(xbe), "%s/%s", dir, game->game_executable);
    for (char *c = xbe + strlen(dir); *c; c++) {
        *c = *c == '\\' ? '/' : *c;
    }
    const int fd = open(xbe, O_RDONLY | O_CLOEXEC | O_BINARY);
    if (fd < 0) {
        return 0;
    }
    uint8_t head[4096];
    const ssize_t n = pread(fd, head, sizeof(head), 0);
    close(fd);
    unsigned h = 2166136261u;
    for (ssize_t i = 0; i < n; i++) {
        h = (h ^ head[i]) * 16777619u;
    }
    return n > 0 ? h : 0;
}

/* Finds subfolder name (any letter case) in dir and writes its path to
 * out. False if there is none. */
static bool find_folder(const char *dir, const char *name, char *out, size_t cap)
{
    DIR *d = opendir(dir);
    if (!d) {
        return false;
    }
    bool found = false;
    for (struct dirent *entry; !found && (entry = readdir(d));) {
        if (!strcasecmp(entry->d_name, name)) {
            struct stat st;
            const int n = snprintf(out, cap, "%s/%s", dir, entry->d_name);
            found = n > 0 && (size_t)n < cap && !stat(out, &st) && S_ISDIR(st.st_mode);
        }
    }
    closedir(d);
    return found;
}

const char *nc_chihiro_boot_region(int boot_fd)
{
    char dir[1024], data[1100], art[1200];
    if (nc_fold_fd_dir(boot_fd, dir, sizeof(dir)) && find_folder(dir, "Data", data, sizeof(data))) {
        if (find_folder(data, "2D_Japan", art, sizeof(art))) {
            return "JPN";
        }
        if (find_folder(data, "2D_Usa", art, sizeof(art))) {
            return "EXP";
        }
    }
    /* The regions boot.id lets the build run in (0x02 Japan, 0x04 USA,
     * 0x08 Export): a Japan-only build is JPN, one without Japan is EXP. */
    uint8_t regions = 0;
    if (pread(boot_fd, &regions, 1, 0x38) != 1) {
        return "";
    }
    if ((regions & 0x0E) == 0x02) {
        return "JPN";
    }
    if ((regions & 0x0E) && !(regions & 0x02)) {
        return "EXP";
    }
    return "";
}

bool nc_chihiro_boot_path(const char *path, char *out, size_t cap, bool *test)
{
    if (test) {
        *test = false;
    }
    struct stat st;
    if (!path || stat(path, &st)) {
        return false;
    }
    if (S_ISDIR(st.st_mode)) {
        return boot_in_dir(path, out, cap);
    }
    char gd[1024];
    if (nc_chihiro_gdrom_is(path) && !nc_chihiro_gdrom_folder(path, gd, sizeof(gd))) {
        return boot_in_dir(gd, out, cap);     /* a GD-ROM: its files in the cache */
    }
    const char *name = path + strlen(path);
    while (name > path && name[-1] != '/' && name[-1] != '\\') {
        name--;
    }
    const size_t n = strlen(path);
    if (n > 4 && !strcasecmp(path + n - 4, ".xbe")) {
        bool t = false;
        const bool found = boot_of_xbe(path, out, cap, &t);
        if (test) {
            *test = found && t;
        }
        return found;
    }
    if (!S_ISREG(st.st_mode) || strcasecmp(name, "boot.id") || n >= cap) {
        return false;
    }
    const int fd = open(path, O_RDONLY | O_CLOEXEC | O_BINARY);
    if (fd < 0) {
        return false;
    }
    char magic[4];
    const bool found = pread(fd, magic, sizeof(magic), 0) == sizeof(magic) &&
                       !memcmp(magic, NC_CHIHIRO_BOOT_MAGIC, sizeof(magic));
    close(fd);
    if (found) {
        memcpy(out, path, n + 1);
    }
    return found;
}

NcChihiroXbePath nc_chihiro_xbe_path(const char *path, char *out, size_t cap, char *root, size_t root_cap,
                                   NcChihiroBoot *game)
{
    char boot[1024];
    if (!nc_chihiro_boot_path(path, boot, sizeof(boot), NULL)) {
        return NC_CHIHIRO_XBE_NONE;
    }
    const int fd = open(boot, O_RDONLY | O_CLOEXEC | O_BINARY);
    const char *error = read_boot_id(fd, game);
    if (fd >= 0) {
        close(fd);
    }
    if (error || !game->game_executable[0]) {
        return NC_CHIHIRO_XBE_NONE;
    }
    if (!identify_game(game)) {
        return NC_CHIHIRO_XBE_UNSUPPORTED;
    }
    const char *name = boot + strlen(boot);
    while (name > boot && name[-1] != '/' && name[-1] != '\\') {
        name--;
    }
    const size_t prefix = (size_t)(name - boot);
    const size_t root_len = prefix ? prefix - 1 : 1;
    if (root_len >= root_cap || prefix + strlen(game->game_executable) >= cap) {
        return NC_CHIHIRO_XBE_NONE;
    }
    snprintf(root, root_cap, "%.*s", (int)root_len, prefix ? boot : ".");
    snprintf(out, cap, "%.*s%s", (int)prefix, boot, game->game_executable);
    for (char *c = out + prefix; *c; c++) {
        *c = *c == '\\' ? '/' : *c;
    }
    return NC_CHIHIRO_XBE_FOUND;
}

/* Checks and copies an XBE path from boot.id: must end in .xbe, no ".."
 * or empty parts, no characters Windows forbids. Slashes become
 * backslashes. False if the path isn't safe to use. */
static bool boot_executable(const char field[32], char out[32])
{
    const char *end = memchr(field, 0, 32);
    if (!end) {
        return false;
    }
    const char *name = field + strspn(field, "\\/");
    const size_t len = (size_t)(end - name);
    if (len <= 4 || strcasecmp(end - 4, ".xbe")) {
        return false;
    }
    for (size_t i = 0, start = 0; i <= len; i++) {
        const char c = name[i];
        if (c == '\\' || c == '/' || !c) {
            const size_t size = i - start;
            if (!size || (size == 1 && name[start] == '.') ||
                (size == 2 && name[start] == '.' && name[start + 1] == '.')) {
                return false;
            }
            out[i] = c ? '\\' : 0;
            start = i + 1;
        } else if ((unsigned char)c < 0x20 || strchr(":*?\"<>|", c)) {
            return false;
        } else {
            out[i] = c;
        }
    }
    return true;
}

static const char *read_boot_id(int fd, NcChihiroBoot *game)
{
    enum { MEDIA_TYPE = 0x20, BUILD_DATE = 0x28, GAME_ID = 0x30, EXECUTABLE = 0xA0, TEST_EXECUTABLE = 0xC0 };
    char data[TEST_EXECUTABLE + sizeof(game->executable)];
    memset(game, 0, sizeof(*game));
    if (fd < 0) {
        return NULL;
    }
    const ssize_t len = pread(fd, data, sizeof(data), 0);
    if (len < 4) {
        return NULL;
    }
    if (!memcmp(data, "FATX", 4)) {
        return "For Chihiro, open the extracted game folder or its boot.id instead of a FATX image.";
    }
    if (memcmp(data, NC_CHIHIRO_BOOT_MAGIC, 4)) {
        return NULL;
    }
    if (len < EXECUTABLE + (ssize_t)sizeof(game->executable) || memcmp(data + MEDIA_TYPE, "XBAM", 4)) {
        return "The Chihiro boot.id is damaged or has an invalid executable path.";
    }
    if (!boot_executable(data + EXECUTABLE, game->game_executable)) {
        return "The Chihiro boot.id has no valid game executable.";
    }
    if (len < TEST_EXECUTABLE + (ssize_t)sizeof(game->executable) ||
        !boot_executable(data + TEST_EXECUTABLE, game->test_executable)) {
        game->test_executable[0] = 0;
    }
    memcpy(game->game_id, data + GAME_ID, 4);
    const uint8_t *date = (const uint8_t *)data + BUILD_DATE;
    const unsigned year = date[0] | (unsigned)date[1] << 8;
    if (!memcmp(game->game_id, "SBFZ", 4)) {
        /* Both discs use the same name and game ID. The build dates identify the revisions. */
        if (year == 2003 && date[2] == 2 && date[3] == 26) {
            game->revision = 'A';        /* GDX-0003A */
        } else if (year == 2003 && date[2] == 5 && date[3] == 21) {
            game->revision = 'B';        /* GDX-0003B */
        }
    } else if (!memcmp(game->game_id, "SBHU", 4) && year == 2004 && date[2] == 12 && date[3] == 6) {
        game->revision = 'A';           /* GDX-0012A */
    }
    return NULL;
}

const char *nc_chihiro_boot_probe(int fd, bool test, NcChihiroBoot *game)
{
    const char *error = read_boot_id(fd, game);
    if (error || !game->game_executable[0]) {
        return error;
    }
    if (!memcmp(game->game_id, "SBME", 4)) {
        return "Chihiro satellite terminal games are outside xbased's support scope.";
    }
    if (test && !game->test_executable[0]) {
        return "The Chihiro boot.id has no valid test executable.";
    }
    if (!identify_game(game)) {
        return "This game is not supported yet.";
    }
    memcpy(game->executable, test ? game->test_executable : game->game_executable, sizeof(game->executable));
    return NULL;
}
