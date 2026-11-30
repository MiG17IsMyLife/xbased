/*
 * Chihiro IC card reader, Tamura HW210 (hw210.h).
 */
#include "native/dev/chihiro/hw210.h"
#include "native/core/nc.h"

#include "trace.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define BLOCK 8
#define PUSH_MS 1000                /* a pushed card the game doesn't lock springs back */

enum { EMPTY, PUSHED, LOCKED };

typedef struct Hw210Stock {
    uint8_t header[24];
    bool numbered;
} Hw210Stock;

#define STOCK_HEADER_AT 32

/*
 * A new Gundam B.O.S. card: blocks 4 to 6 hold the factory
 * header the game checks and never writes (gs.xbe 0x00065730 and
 * 0x000657c0: type 45 2X, X the BCD serial's digit sum modulo 10, serial
 * 2001 or more), block 0 the card's number. The game keys the repair copy
 * it keeps in the cabinet's backup on that number (gs.xbe 0x000658b0), so
 * no two cards may share it. As in Tovarichtch's xemu (no Banpresto card
 * has been dumped): the smallest accepted serial, and the time the card
 * was made as its number.
 */
static const Hw210Stock k_gbos_stock = {
    .header = {0, 0, 0x45, 0x23, 0, 0, 0x20, 0x01},
    .numbered = true,
};
static const Hw210Stock k_ghost_squad_stock = {
    .header = {
        0x95, 0x71, 0x36, 0x40, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0x03, 0xf2,
    },
    .numbered = false,
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static const Hw210Stock *g_stock;
static uint8_t g_solenoids[CHIHIRO_HW210_UARTS];
static bool (*g_save)(char *path, size_t cap, const uint8_t *data);

typedef struct Hw210 {
    int slot;                       /* EMPTY, PUSHED or LOCKED */
    unsigned pushed_ms;             /* how long ago it was pushed */
    bool solenoid;
    uint8_t card[NC_HW210_CARD_BYTES];
    char path[1024];                /* its file, "" for a new card not yet written */
    uint8_t in[NC_HW210_CARD_BYTES + 32];
    unsigned in_len, in_want;
    uint8_t out[NC_HW210_CARD_BYTES + 16];
    unsigned out_len, out_pos;
} Hw210;

static Hw210 g_reader[CHIHIRO_HW210_UARTS];

void chihiro_hw210_init(NcChihiroCabinet cabinet, bool (*save_card)(char *path, size_t cap, const uint8_t *data))
{
    pthread_mutex_lock(&g_lock);
    memset(g_reader, 0, sizeof(g_reader));
    memset(g_solenoids, 0, sizeof(g_solenoids));
    g_stock = &k_gbos_stock;
    if (cabinet == NC_CHIHIRO_GHOST_SQUAD) {
        g_stock = &k_ghost_squad_stock;
        g_solenoids[CHIHIRO_HW210_P1] = 0x20;
        g_solenoids[CHIHIRO_HW210_P2] = 0x01;
    } else if (cabinet == NC_CHIHIRO_GBOS) {
        g_solenoids[CHIHIRO_HW210_P1] = 0x40;
    }
    g_save = save_card;
    pthread_mutex_unlock(&g_lock);
}

bool chihiro_hw210_on(unsigned channel)
{
    return g_solenoids[channel] != 0;
}

static uint8_t xor_of(const uint8_t *p, unsigned n)
{
    uint8_t x = 0;
    while (n--) {
        x ^= *p++;
    }
    return x;
}

static void save(Hw210 *reader)
{
    if (g_save && !g_save(reader->path, sizeof(reader->path), reader->card)) {
        nc_log("xbased-chihiro", "card: could not save %s", reader->path[0] ? reader->path : "a new card");
    }
}

/* Blocks first..first+count within the card, false past its end. */
static bool blocks(const uint8_t *data, unsigned *offset, unsigned *bytes)
{
    const unsigned first = (unsigned)data[2] << 8 | data[3], count = (unsigned)data[4] << 8 | data[5];
    *offset = first * BLOCK;
    *bytes = count * BLOCK;
    return *offset + *bytes <= NC_HW210_CARD_BYTES;
}

/* The answer to the received frame. */
static void answer(Hw210 *reader)
{
    const uint8_t cmd = reader->in[1];
    const uint8_t *data = reader->in + 4;
    const unsigned data_len = reader->in_len - 5;
    const bool card = reader->slot != EMPTY;
    uint8_t *o = reader->out;
    unsigned len = 2;               /* the two status bytes */
    memset(o, 0, 16);
    o[0] = 0x10;
    o[1] = cmd;
    switch (cmd) {
    case 0x10:                      /* initialise */
    case 0x11:                      /* mode */
        o[5] = 0x20;
        break;
    case 0x20:                      /* is there a card */
        o[4] = card ? 0x00 : 0x80;
        break;
    case 0x21:                      /* card ID */
        len = 10;
        o[6] = 0x81;
        o[8] = 0x59;
        o[9] = 0xDA;
        break;
    case 0x22:                      /* card type */
        len = 10;
        o[7] = 0x08;
        break;
    case 0x33:                      /* capacity */
        len = 10;
        o[6] = o[7] = 0xFF;
        break;
    case 0x34: {                    /* read */
        unsigned at, bytes;
        if (card && data_len >= 6 && blocks(data, &at, &bytes)) {
            memcpy(o + 6, reader->card + at, bytes);
            len += bytes;
        } else {
            o[4] = 0x80;
        }
        break;
    }
    case 0x35: {                    /* write */
        unsigned at, bytes;
        if (card && data_len >= 6 && blocks(data, &at, &bytes) && 6 + bytes <= data_len) {
            memcpy(reader->card + at, data + 6, bytes);
            save(reader);
        } else {
            o[4] = 0x80;
        }
        break;
    }
    default:
        break;
    }
    o[2] = (uint8_t)(len >> 8);
    o[3] = (uint8_t)len;
    reader->out_len = len + 5;
    reader->out_pos = 0;
    o[reader->out_len - 1] = xor_of(o, reader->out_len - 1);
    static unsigned budget = 400;
    if (chihiro_trace(&budget)) {
        char h[CHIHIRO_HEX_CAP];
        nc_log("xbased-chihiro", "hw210: %02x (%u bytes) ->%s", cmd, data_len, chihiro_hex(o, reader->out_len < 24 ? reader->out_len : 24, h));
    }
}

void chihiro_hw210_rx(unsigned channel, uint8_t byte)
{
    Hw210 *reader = &g_reader[channel];
    pthread_mutex_lock(&g_lock);
    if (reader->in_len == 0 && byte != 0x00) {
        pthread_mutex_unlock(&g_lock);
        return;                     /* a frame starts with 00 */
    }
    reader->in[reader->in_len++] = byte;
    if (reader->in_len == 4) {
        reader->in_want = ((unsigned)reader->in[2] << 8 | reader->in[3]) + 5;
        if (reader->in_want > sizeof(reader->in)) {
            reader->in_len = 0;           /* longer than any frame: drop it */
        }
    }
    if (reader->in_len >= 5 && reader->in_len == reader->in_want) {
        if (xor_of(reader->in, reader->in_len - 1) == reader->in[reader->in_len - 1]) {
            answer(reader);
        } else {
            nc_log("xbased-chihiro", "card: frame %02x with a bad checksum", reader->in[1]);
        }
        reader->in_len = 0;
    }
    pthread_mutex_unlock(&g_lock);
}

bool chihiro_hw210_tx(unsigned channel, uint8_t *byte)
{
    Hw210 *reader = &g_reader[channel];
    pthread_mutex_lock(&g_lock);
    const bool any = reader->out_pos < reader->out_len;
    if (any) {
        *byte = reader->out[reader->out_pos++];
    }
    pthread_mutex_unlock(&g_lock);
    return any;
}

bool chihiro_hw210_card_in(unsigned channel)
{
    pthread_mutex_lock(&g_lock);
    const bool in = g_reader[channel].slot != EMPTY;
    pthread_mutex_unlock(&g_lock);
    return in;
}

static void lock_drawer(Hw210 *reader, bool on)
{
    if (on != reader->solenoid) {
        reader->solenoid = on;
        if (on && reader->slot == PUSHED) {
            reader->slot = LOCKED;
            nc_log("xbased-chihiro", "card: locked in");
        } else if (!on && reader->slot == LOCKED) {
            reader->slot = EMPTY;         /* the drawer's spring pushes it out */
            nc_log("xbased-chihiro", "card: ejected");
        }
    }
}

void chihiro_hw210_outputs(uint8_t bank)
{
    pthread_mutex_lock(&g_lock);
    for (unsigned channel = 0; channel < CHIHIRO_HW210_UARTS; channel++) {
        lock_drawer(&g_reader[channel], (bank & g_solenoids[channel]) != 0);
    }
    pthread_mutex_unlock(&g_lock);
}

void chihiro_hw210_tick(void)
{
    pthread_mutex_lock(&g_lock);
    for (unsigned channel = 0; channel < CHIHIRO_HW210_UARTS; channel++) {
        Hw210 *reader = &g_reader[channel];
        if (reader->slot != PUSHED) {
            continue;
        }
        if (reader->solenoid) {
            reader->slot = LOCKED;
            nc_log("xbased-chihiro", "card: locked in");
        } else if (++reader->pushed_ms >= PUSH_MS) {
            reader->slot = EMPTY;
            nc_log("xbased-chihiro", "card: not taken, sprang back out");
        }
    }
    pthread_mutex_unlock(&g_lock);
}

/* Loads a card from a 2 KB file or prepares a new one from the stock. */
static bool load(Hw210 *reader, const char *path)
{
    memset(reader->card, 0, sizeof(reader->card));
    reader->path[0] = 0;
    if (path[0]) {
        struct stat st;
        if (stat(path, &st) == 0 && st.st_size == NC_HW210_CARD_BYTES) {
            FILE *f = fopen(path, "rb");
            const bool ok = f && fread(reader->card, 1, sizeof(reader->card), f) == sizeof(reader->card);
            if (f) {
                fclose(f);
            }
            if (!ok) {
                return false;
            }
            snprintf(reader->path, sizeof(reader->path), "%s", path);
            return true;
        }
        if (stat(path, &st) == 0 && st.st_size != 0) {
            return false;           /* not a card */
        }
        snprintf(reader->path, sizeof(reader->path), "%s", path);
    }
    memcpy(reader->card + STOCK_HEADER_AT, g_stock->header, sizeof(g_stock->header));
    if (g_stock->numbered) {
        struct timespec ts;
        timespec_get(&ts, TIME_UTC);
        const uint64_t number = (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
        memcpy(reader->card, &number, sizeof(number));
    }
    save(reader);                   /* the new card gets its file now */
    return true;
}

const char *chihiro_hw210_button(unsigned channel, const char *path)
{
    Hw210 *reader = &g_reader[channel];
    const char *what;
    pthread_mutex_lock(&g_lock);
    if (reader->slot == LOCKED) {
        what = "the game holds the card";
    } else if (reader->slot == PUSHED) {
        reader->slot = EMPTY;
        what = "taken back";
    } else if (!load(reader, path)) {
        what = "not a card";
    } else {
        reader->slot = PUSHED;
        reader->pushed_ms = 0;
        what = "pushed in";
    }
    pthread_mutex_unlock(&g_lock);
    return what;
}
