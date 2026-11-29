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

/*
 * A new card from the cabinet's stock: blocks 4 to 6 hold the factory
 * header the game checks and never writes (gs.xbe 0x00065730 and
 * 0x000657c0: type 45 2X, X the BCD serial's digit sum modulo 10, serial
 * 2001 or more), block 0 the card's number. The game keys the repair copy
 * it keeps in the cabinet's backup on that number (gs.xbe 0x000658b0), so
 * no two cards may share it. As in Tovarichtch's xemu (no Banpresto card
 * has been dumped): the smallest accepted serial, and the time the card
 * was made as its number.
 */
static const uint8_t k_stock_header[24] = {0, 0, 0x45, 0x23, 0x00, 0x00, 0x20, 0x01};
#define STOCK_HEADER_AT 32

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_on;
static bool (*g_save)(char *path, size_t cap, const uint8_t *data);

static struct {
    int slot;                       /* EMPTY, PUSHED or LOCKED */
    unsigned pushed_ms;             /* how long ago it was pushed */
    bool solenoid;
    uint8_t card[NC_HW210_CARD_BYTES];
    char path[1024];                /* its file, "" for a new card not yet written */
    uint8_t in[NC_HW210_CARD_BYTES + 32];
    unsigned in_len, in_want;
    uint8_t out[NC_HW210_CARD_BYTES + 16];
    unsigned out_len, out_pos;
} g;

void chihiro_hw210_init(bool on, bool (*save_card)(char *path, size_t cap, const uint8_t *data))
{
    pthread_mutex_lock(&g_lock);
    memset(&g, 0, sizeof(g));
    g_on = on;
    g_save = save_card;
    pthread_mutex_unlock(&g_lock);
}

bool chihiro_hw210_on(void)
{
    return g_on;
}

static uint8_t xor_of(const uint8_t *p, unsigned n)
{
    uint8_t x = 0;
    while (n--) {
        x ^= *p++;
    }
    return x;
}

static void save(void)
{
    if (g_save && !g_save(g.path, sizeof(g.path), g.card)) {
        nc_log("xbased-chihiro", "card: could not save %s", g.path[0] ? g.path : "a new card");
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

/* The answer to the frame in g.in. */
static void answer(void)
{
    const uint8_t cmd = g.in[1];
    const uint8_t *data = g.in + 4;
    const unsigned data_len = g.in_len - 5;
    const bool card = g.slot != EMPTY;
    uint8_t *o = g.out;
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
            memcpy(o + 6, g.card + at, bytes);
            len += bytes;
        } else {
            o[4] = 0x80;
        }
        break;
    }
    case 0x35: {                    /* write */
        unsigned at, bytes;
        if (card && data_len >= 6 && blocks(data, &at, &bytes) && 6 + bytes <= data_len) {
            memcpy(g.card + at, data + 6, bytes);
            save();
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
    g.out_len = len + 5;
    g.out_pos = 0;
    o[g.out_len - 1] = xor_of(o, g.out_len - 1);
    static unsigned budget = 400;
    if (chihiro_trace(&budget)) {
        char h[CHIHIRO_HEX_CAP];
        nc_log("xbased-chihiro", "hw210: %02x (%u bytes) ->%s", cmd, data_len, chihiro_hex(o, g.out_len < 24 ? g.out_len : 24, h));
    }
}

void chihiro_hw210_rx(uint8_t byte)
{
    pthread_mutex_lock(&g_lock);
    if (g.in_len == 0 && byte != 0x00) {
        pthread_mutex_unlock(&g_lock);
        return;                     /* a frame starts with 00 */
    }
    g.in[g.in_len++] = byte;
    if (g.in_len == 4) {
        g.in_want = ((unsigned)g.in[2] << 8 | g.in[3]) + 5;
        if (g.in_want > sizeof(g.in)) {
            g.in_len = 0;           /* longer than any frame: drop it */
        }
    }
    if (g.in_len >= 5 && g.in_len == g.in_want) {
        if (xor_of(g.in, g.in_len - 1) == g.in[g.in_len - 1]) {
            answer();
        } else {
            nc_log("xbased-chihiro", "card: frame %02x with a bad checksum", g.in[1]);
        }
        g.in_len = 0;
    }
    pthread_mutex_unlock(&g_lock);
}

bool chihiro_hw210_tx(uint8_t *byte)
{
    pthread_mutex_lock(&g_lock);
    const bool any = g.out_pos < g.out_len;
    if (any) {
        *byte = g.out[g.out_pos++];
    }
    pthread_mutex_unlock(&g_lock);
    return any;
}

bool chihiro_hw210_card_in(void)
{
    return __atomic_load_n(&g.slot, __ATOMIC_ACQUIRE) != EMPTY;
}

void chihiro_hw210_lock(bool on)
{
    pthread_mutex_lock(&g_lock);
    if (on != g.solenoid) {
        g.solenoid = on;
        if (on && g.slot == PUSHED) {
            g.slot = LOCKED;
            nc_log("xbased-chihiro", "card: locked in");
        } else if (!on && g.slot == LOCKED) {
            g.slot = EMPTY;         /* the drawer's spring pushes it out */
            nc_log("xbased-chihiro", "card: ejected");
        }
    }
    pthread_mutex_unlock(&g_lock);
}

void chihiro_hw210_tick(void)
{
    pthread_mutex_lock(&g_lock);
    if (g.slot == PUSHED && g.solenoid) {
        g.slot = LOCKED;            /* the game was already holding the drawer shut */
        nc_log("xbased-chihiro", "card: locked in");
    } else if (g.slot == PUSHED && ++g.pushed_ms >= PUSH_MS) {
        g.slot = EMPTY;
        nc_log("xbased-chihiro", "card: not taken, sprang back out");
    }
    pthread_mutex_unlock(&g_lock);
}

/* The card in path into g.card: a 2 KB file, or a new card for an empty
 * or missing one. */
static bool load(const char *path)
{
    memset(g.card, 0, sizeof(g.card));
    g.path[0] = 0;
    if (path[0]) {
        struct stat st;
        if (stat(path, &st) == 0 && st.st_size == NC_HW210_CARD_BYTES) {
            FILE *f = fopen(path, "rb");
            const bool ok = f && fread(g.card, 1, sizeof(g.card), f) == sizeof(g.card);
            if (f) {
                fclose(f);
            }
            if (!ok) {
                return false;
            }
            snprintf(g.path, sizeof(g.path), "%s", path);
            return true;
        }
        if (stat(path, &st) == 0 && st.st_size != 0) {
            return false;           /* not a card */
        }
        snprintf(g.path, sizeof(g.path), "%s", path);
    }
    memcpy(g.card + STOCK_HEADER_AT, k_stock_header, sizeof(k_stock_header));
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    const uint64_t number = (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
    memcpy(g.card, &number, sizeof(number));
    save();                         /* the new card gets its file now */
    return true;
}

const char *chihiro_hw210_button(const char *path)
{
    const char *what;
    pthread_mutex_lock(&g_lock);
    if (g.slot == LOCKED) {
        what = "the game holds the card";
    } else if (g.slot == PUSHED) {
        g.slot = EMPTY;
        what = "taken back";
    } else if (!load(path)) {
        what = "not a card";
    } else {
        g.slot = PUSHED;
        g.pushed_ms = 0;
        what = "pushed in";
    }
    pthread_mutex_unlock(&g_lock);
    return what;
}
