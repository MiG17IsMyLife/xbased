/*
 * Chihiro game launch: reads boot.id, the file at the root of a Chihiro
 * game that names its executables and its game ID.
 *
 * Chihiro games are run from an extracted game folder (the files of the
 * media board's image), not from a disc image. The folder holds boot.id
 * and the game's XBE files.
 */
#ifndef NATIVE_CORE_CHIHIRO_BOOT_H
#define NATIVE_CORE_CHIHIRO_BOOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NC_CHIHIRO_BOOT_MAGIC "BTID"     /* boot.id's first 4 bytes */
#define NC_CHIHIRO_RAM (128u << 20)        /* a Chihiro has 128 MB of RAM */
/* The kernel device path the game's files are mounted at. */
#define NC_CHIHIRO_MBFS "\\Device\\MediaBoard\\Partition0"

typedef struct NcChihiroBoot {
    const char *title;        /* the game's name */
    char revision;            /* a known disc revision letter, or 0 */
    char executable[32];      /* the XBE to start, relative to the game folder */
    char game_executable[32]; /* boot.id names two XBEs: the game ... */
    char test_executable[32]; /* ... and its test menu ("" if none) */
    char game_id[5];          /* 4-letter game code, as "SBKD" */
    char boot_path[128];      /* an XBE to boot first instead (SEGABOOT), "" for none */
} NcChihiroBoot;

/* Finds the boot.id for path, which may be the game folder, the boot.id
 * itself, or one of the XBEs it names. Writes its path to out. test (may be
 * NULL) is set when path was the test menu's XBE. False if none is found. */
bool nc_chihiro_boot_path(const char *path, char *out, size_t cap, bool *test);

typedef enum {
    NC_CHIHIRO_XBE_NONE,
    NC_CHIHIRO_XBE_FOUND,
    NC_CHIHIRO_XBE_UNSUPPORTED,
} NcChihiroXbePath;

/* Resolve a supported game's main XBE, root folder and boot metadata.
 * Opening the test XBE also resolves to the main XBE for game settings. */
NcChihiroXbePath nc_chihiro_xbe_path(const char *path, char *out, size_t cap, char *root, size_t root_cap,
                                   NcChihiroBoot *game);

/* The name xbased shows for a game ID from boot.id ("SGBZ": "OutRun 2"),
 * NULL for a game it doesn't run. */
const char *nc_chihiro_game_title(const char *game_id);

/* The cabinet a game runs in, which decides its controls, its drive board
 * and its media board. */
typedef enum {
    NC_CHIHIRO_MAXIMUM_TUNE,    /* H-pattern gears, card reader, Namco V257 */
    NC_CHIHIRO_OUTRUN,          /* up/down shift lever, Sega servo drive board */
    NC_CHIHIRO_CRAZY_TAXI,      /* D/R lever and JUMP, a sprung wheel (no motor) */
    NC_CHIHIRO_HOTD3,          /* two JVS aiming devices */
    NC_CHIHIRO_VCOP3,          /* two JVS aiming devices with foot pedals */
    NC_CHIHIRO_GHOST_SQUAD,    /* two guns with action and shot selector switches */
    NC_CHIHIRO_OLLIE_KING,      /* a tilting skateboard deck */
    NC_CHIHIRO_GBOS,            /* two sticks, a pedal and a card reader */
} NcChihiroCabinet;

/* The cabinet for a game ID ("SBFY"), Maximum Tune's for one xbased
 * doesn't know. */
NcChihiroCabinet nc_chihiro_cabinet(const char *game_id);
bool nc_chihiro_cabinet_has_guns(NcChihiroCabinet cabinet);

/* True if the game shipped on a Type-1 media board (the FPGA one) and
 * won't talk to the Type-3 (ASIC) the others use. */
bool nc_chihiro_type1_media(const char *game_id);

/* The network board firmware version the built-in model reports (0x1305
 * for 13.05, ver1305.bin's), for a game that wants another. */
uint16_t nc_chihiro_net_firmware(const char *game_id);

/* How boot.id names the game (32 bytes at 0x80, as "MAXIMUM TUNE 2 Ver.B";
 * builds with the same game ID and region differ here) and the build's
 * region (nc_chihiro_boot_region: "JPN", "EXP" or ""). False if path has
 * no boot.id. */
bool nc_chihiro_boot_label(const char *path, char name[33], char region[4]);

/* The game's prices, as boot.id names them for SEGABOOT's test menu
 * (8 names of 32 bytes at 0xE0): 0 is the price to start, 1 to continue,
 * the others the game's own (Maximum Tune's cards and full course). A name
 * whose first byte is 0 is a price the game doesn't have: names[i][0] is
 * 0 for those. False if path has no boot.id. */
#define NC_CHIHIRO_COSTS 8
bool nc_chihiro_boot_costs(const char *path, char names[NC_CHIHIRO_COSTS][32]);

/* A number that tells builds of a game apart (a hash of the game XBE's
 * first 4 KB). Two versions with the same game ID then keep separate board
 * memory. 0 if the XBE can't be read. */
unsigned nc_chihiro_boot_tag(int boot_fd, const NcChihiroBoot *game);

/* The build's region: from the game's 2D art folder, "JPN" with
 * Data/2D_Japan, "EXP" with Data/2D_Usa (Maximum Tune: its two builds'
 * boot.id and XBE certificate are the same); else from the regions boot.id
 * allows at 0x38, "JPN" for Japan only, "EXP" for none with Japan (OutRun 2
 * Special Tours' GD-ROM, GDX-0014A). "" for a build that runs everywhere. */
const char *nc_chihiro_boot_region(int boot_fd);

/* Reads boot.id from fd into game; test picks the test menu's XBE.
 * Returns an error message for a damaged or unsupported boot.id.
 * Returns NULL with game->title NULL when fd isn't a boot.id at all
 * (an Xbox disc, or no disc). */
const char *nc_chihiro_boot_probe(int fd, bool test, NcChihiroBoot *game);

#endif
