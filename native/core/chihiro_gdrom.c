/*
 * Chihiro games from their GD-ROM (chihiro_gdrom.h).
 *
 * The disc's high-density area (from LBA 45000) is ISO 9660. The security
 * PIC (its dump, or MAME's .data summary of it) names a file there and
 * holds the DES key, as MAME's naomigd.cpp reads them: the name every
 * other byte from 0x7C0 and 0x7E0, the key's first seven bytes every other
 * byte from 0x780 and its last at 0x7A0. A 256-byte file of that name
 * names the image itself at 0xC0. The image is decrypted in 8-byte blocks,
 * each on its own, so any sector can be read alone; it is a FATX volume
 * holding the game's files (boot.id, the XBEs, the data), which are
 * written to the cache folder.
 */
#include "native/core/chihiro_gdrom.h"
#include "native/core/nc.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

static char g_cache[1024];

void nc_chihiro_gdrom_set_cache(const char *dir)
{
    snprintf(g_cache, sizeof(g_cache), "%s", dir ? dir : "");
}

static bool is_chd_name(const char *path)
{
    const size_t n = path ? strlen(path) : 0;
    return n > 4 && !strcasecmp(path + n - 4, ".chd");
}

#ifndef NC_HAVE_CHD
/* built without libchdr: no GD-ROM can be read */
bool nc_chihiro_gdrom_is(const char *path)
{
    return false;
}

const char *nc_chihiro_gdrom_folder(const char *path, char *out, size_t cap)
{
    return "This build of xbased can't read CHD images.";
}
#else
#include "native/dev/chihiro/asic/chihiro-des.h"

#include <libchdr/cdrom.h>
#include <libchdr/chd.h>
#include <zlib.h>

#include <dirent.h>
#include <errno.h>
#include <ftw.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/stat.h>

#define HD_LBA      45000u      /* the high-density area's first sector */
#define SECTOR      2048u
#define PIC_SIZE    0x4000u
#define PIC_DUMP_WITH_CONFIG_SIZE (PIC_SIZE + 16u)
#define NAME_MAX_GD 32

typedef struct Gd {
    chd_file *chd;
    uint8_t *hunk;
    uint32_t hunk_bytes, frames_per_hunk;
    int64_t cached;             /* the hunk in hunk, -1 none */
    uint32_t hd_frame;          /* the CHD frame of LBA 45000 */
    uint32_t data_off;          /* where a frame's 2048 bytes start */
    uint64_t key;               /* the image's, as chihiro_des_decrypt_buffer takes it */
    uint32_t image_lba, image_size;
    uint8_t plain[SECTOR];      /* the image's last decrypted sector */
    int64_t plain_at;
} Gd;

/* ---------------------------------------------------------- the disc */

/* Finds the high-density area's track (the GD-ROM's third) among the
 * CHD's tracks, each padded to 4 frames as chdman stores them. */
static bool gd_tracks(Gd *g)
{
    uint32_t frame = 0;
    for (uint32_t i = 0;; i++) {
        char meta[256], type[32] = "";
        uint32_t len = 0;
        if (chd_get_metadata(g->chd, GDROM_TRACK_METADATA_TAG, i, meta, sizeof(meta) - 1, &len, NULL, NULL) !=
            CHDERR_NONE) {
            return false;
        }
        meta[len < sizeof(meta) ? len : sizeof(meta) - 1] = 0;
        int track = 0, frames = 0;
        const char *t = strstr(meta, "TRACK:"), *y = strstr(meta, "TYPE:"), *f = strstr(meta, "FRAMES:");
        if (t) {
            track = atoi(t + 6);
        }
        if (y) {
            sscanf(y + 5, "%31s", type);
        }
        if (f) {
            frames = atoi(f + 7);
        }
        if (track == 3) {
            g->hd_frame = frame;
            g->data_off = !strcmp(type, "MODE1_RAW") ? 16 : !strcmp(type, "MODE2_RAW") ? 24 : 0;
            return true;
        }
        frame += (uint32_t)(frames + 3) / 4 * 4;
    }
}

static void gd_close(Gd *g)
{
    if (g->chd) {
        chd_close(g->chd);
    }
    free(g->hunk);
    memset(g, 0, sizeof(*g));
}

static bool gd_open(Gd *g, const char *path)
{
    memset(g, 0, sizeof(*g));
    g->cached = g->plain_at = -1;
    if (!is_chd_name(path) || chd_open(path, CHD_OPEN_READ, NULL, &g->chd) != CHDERR_NONE) {
        g->chd = NULL;
        return false;
    }
    const chd_header *h = chd_get_header(g->chd);
    if (!h || h->unitbytes != CD_FRAME_SIZE || !h->hunkbytes || h->hunkbytes % CD_FRAME_SIZE || !gd_tracks(g)) {
        gd_close(g);
        return false;
    }
    g->hunk_bytes = h->hunkbytes;
    g->frames_per_hunk = h->hunkbytes / CD_FRAME_SIZE;
    g->hunk = malloc(g->hunk_bytes);
    if (!g->hunk) {
        gd_close(g);
        return false;
    }
    return true;
}

/* One 2048-byte sector of the high-density area. */
static bool gd_sector(Gd *g, uint32_t lba, uint8_t *out)
{
    if (lba < HD_LBA) {
        return false;
    }
    const uint64_t frame = (uint64_t)g->hd_frame + (lba - HD_LBA);
    const int64_t hunk = (int64_t)(frame / g->frames_per_hunk);
    if (hunk != g->cached) {
        if (chd_read(g->chd, (uint32_t)hunk, g->hunk) != CHDERR_NONE) {
            g->cached = -1;
            return false;
        }
        g->cached = hunk;
    }
    memcpy(out, g->hunk + (frame % g->frames_per_hunk) * CD_FRAME_SIZE + g->data_off, SECTOR);
    return true;
}

static uint32_t le32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

/* A file in the ISO 9660 root (its name before ";1", any letter case). */
static bool iso_find(Gd *g, const char *name, uint32_t *lba, uint32_t *size)
{
    uint8_t s[SECTOR];
    if (!gd_sector(g, HD_LBA + 16, s) || memcmp(s + 1, "CD001", 5)) {
        return false;
    }
    const uint32_t root = le32(s + 156 + 2), root_size = le32(s + 156 + 10);
    const size_t n = strlen(name);
    for (uint32_t done = 0; done < root_size && done < 64 * SECTOR; done += SECTOR) {
        if (!gd_sector(g, root + done / SECTOR, s)) {
            return false;
        }
        for (uint32_t p = 0; p + 33 < SECTOR && s[p];) {
            const uint32_t len = s[p], name_len = s[p + 32];
            if (len < 34 || p + len > SECTOR) {
                break;
            }
            const char *rec = (const char *)s + p + 33;
            if (name_len >= n && !strncasecmp(rec, name, n) && (name_len == n || rec[n] == ';')) {
                *lba = le32(s + p + 2);
                *size = le32(s + p + 10);
                return true;
            }
            p += len;
        }
    }
    return false;
}

/* ---------------------------------------------------------- the PIC */

typedef struct Pic {
    char name[NAME_MAX_GD];
    uint64_t key;
} Pic;

/* A PIC as a file holds it: the chip's 16 KB dump (.pic), or MAME's 80-byte
 * summary (.data: ten 8-byte records, each a tag character and 7 bytes;
 * '3' the key's first seven bytes, '4' its last, '5' and '6' the name). */
#define PIC_DATA_SIZE 80u

static bool pic_read(const uint8_t *pic, size_t n, Pic *p)
{
    memset(p, 0, sizeof(*p));
    if (n == PIC_SIZE || n == PIC_DUMP_WITH_CONFIG_SIZE) {
        for (int i = 0; i < 7; i++) {
            p->name[i] = (char)pic[0x7C0 + i * 2];
            p->name[7 + i] = (char)pic[0x7E0 + i * 2];
            p->key |= (uint64_t)pic[0x780 + i * 2] << (56 - i * 8);
        }
        p->key |= pic[0x7A0];
        return true;
    }
    if (n != PIC_DATA_SIZE) {
        return false;
    }
    for (const uint8_t *r = pic; r < pic + n; r += 8) {
        switch (r[0]) {
        case '3':
            for (int i = 0; i < 7; i++) {
                p->key |= (uint64_t)r[1 + i] << (56 - i * 8);
            }
            break;
        case '4':
            p->key |= r[1];
            break;
        case '5':
            memcpy(p->name, r + 1, 7);
            break;
        case '6':
            memcpy(p->name + 7, r + 1, 7);
            break;
        default:
            break;
        }
    }
    return true;
}

/* The program memory or summary size expected for this file extension. */
static size_t pic_file_size(const char *name)
{
    const size_t n = strlen(name);
    if (n > 4 && !strcasecmp(name + n - 4, ".pic")) {
        return PIC_SIZE;
    }
    return n > 5 && !strcasecmp(name + n - 5, ".data") ? PIC_DATA_SIZE : 0;
}

/* The PICs in a .zip (stored or deflated), each tried with try_pic. */
static bool zip_pics(const char *path, bool (*try_pic)(const uint8_t *, size_t, void *), void *arg)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    uint8_t tail[0x10000 + 22];
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    const long back = size < (long)sizeof(tail) ? size : (long)sizeof(tail);
    fseek(f, size - back, SEEK_SET);
    const size_t got = fread(tail, 1, (size_t)back, f);
    long eocd = -1;
    for (long i = (long)got - 22; i >= 0 && eocd < 0; i--) {
        if (le32(tail + i) == 0x06054b50) {
            eocd = i;
        }
    }
    bool found = false;
    if (eocd >= 0) {
        const unsigned count = tail[eocd + 10] | tail[eocd + 11] << 8;
        long at = (long)le32(tail + eocd + 16);
        for (unsigned e = 0; e < count && !found; e++) {
            uint8_t c[46];
            char name[260];
            if (fseek(f, at, SEEK_SET) || fread(c, 1, 46, f) != 46 || le32(c) != 0x02014b50) {
                break;
            }
            const unsigned method = c[10] | c[11] << 8, name_len = c[28] | c[29] << 8;
            const unsigned extra = c[30] | c[31] << 8, comment = c[32] | c[33] << 8;
            const uint32_t packed = le32(c + 20), plain = le32(c + 24), local = le32(c + 42);
            const size_t nl = name_len < sizeof(name) - 1 ? name_len : sizeof(name) - 1;
            if (fread(name, 1, nl, f) != nl) {
                break;
            }
            name[nl] = 0;
            at += 46 + (long)name_len + extra + comment;
            const size_t want = pic_file_size(name);
            const bool with_config = want == PIC_SIZE && plain == PIC_DUMP_WITH_CONFIG_SIZE;
            if (!want || (plain != want && !with_config) || (method != 0 && method != 8) || packed > 4 * PIC_SIZE ||
                (method == 0 && packed != plain)) {
                continue;
            }
            uint8_t h[30], in[4 * PIC_SIZE], pic[PIC_DUMP_WITH_CONFIG_SIZE];
            if (fseek(f, (long)local, SEEK_SET) || fread(h, 1, 30, f) != 30 || le32(h) != 0x04034b50 ||
                fseek(f, (long)local + 30 + (h[26] | h[27] << 8) + (h[28] | h[29] << 8), SEEK_SET) ||
                fread(in, 1, packed, f) != packed) {
                continue;
            }
            if (method == 0) {
                memcpy(pic, in, plain);
            } else {
                z_stream z = {0};
                if (inflateInit2(&z, -MAX_WBITS) != Z_OK) {
                    continue;
                }
                z.next_in = in;
                z.avail_in = packed;
                z.next_out = pic;
                z.avail_out = (uInt)plain;
                const int r = inflate(&z, Z_FINISH);
                inflateEnd(&z);
                if (r != Z_STREAM_END || z.total_out != plain) {
                    continue;
                }
            }
            found = try_pic(pic, plain, arg);
        }
    }
    fclose(f);
    return found;
}

typedef struct Match {
    Gd *g;
    Pic pic;
} Match;

/* A PIC whose file is on this disc. */
static bool pic_matches(const uint8_t *data, size_t n, void *arg)
{
    Match *m = arg;
    Pic p;
    uint32_t lba, size;
    if (!pic_read(data, n, &p) || !p.name[0] || !iso_find(m->g, p.name, &lba, &size)) {
        return false;
    }
    m->pic = p;
    return true;
}

/* The PIC for this disc among the .pic, .data and .zip files in its folder. */
static bool find_pic(Gd *g, const char *chd, Pic *out)
{
    char dir[1024];
    snprintf(dir, sizeof(dir), "%s", chd);
    char *a = strrchr(dir, '/'), *b = strrchr(dir, '\\');
    char *cut = a > b ? a : b;
    if (cut) {
        *cut = 0;
    } else {
        snprintf(dir, sizeof(dir), ".");
    }
    DIR *d = opendir(dir);
    if (!d) {
        return false;
    }
    Match m = {.g = g};
    bool found = false;
    for (struct dirent *e; !found && (e = readdir(d));) {
        const size_t n = strlen(e->d_name), want = pic_file_size(e->d_name);
        char path[1400];
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        if (n > 4 && !strcasecmp(e->d_name + n - 4, ".zip")) {
            found = zip_pics(path, pic_matches, &m);
        } else if (want) {
            uint8_t pic[PIC_SIZE];
            FILE *f = fopen(path, "rb");
            if (f) {
                found = fread(pic, 1, want, f) == want && pic_matches(pic, want, &m);
                fclose(f);
            }
        }
    }
    closedir(d);
    *out = m.pic;
    return found;
}

/* ---------------------------------------------------------- the image */

/* len bytes of the decrypted image at off. */
static bool image_read(Gd *g, uint64_t off, void *buf, size_t len)
{
    uint8_t *o = buf;
    while (len) {
        const int64_t sector = (int64_t)(off / SECTOR);
        if (off >= g->image_size) {
            return false;
        }
        if (sector != g->plain_at) {
            if (!gd_sector(g, g->image_lba + (uint32_t)sector, g->plain)) {
                return false;
            }
            chihiro_des_decrypt_buffer(g->plain, SECTOR, g->key);
            g->plain_at = sector;
        }
        const size_t in = off % SECTOR, n = SECTOR - in < len ? SECTOR - in : len;
        memcpy(o, g->plain + in, n);
        o += n;
        off += n;
        len -= n;
    }
    return true;
}

/* The image the PIC names (or the file its 256-byte pointer names), and
 * its key: the PIC's, its bytes the other way round. */
static const char *open_image(Gd *g, const Pic *pic)
{
    uint32_t lba, size;
    if (!iso_find(g, pic->name, &lba, &size)) {
        return "The GD-ROM doesn't hold the file its PIC names.";
    }
    if (size == 0x100) {
        uint8_t s[SECTOR];
        char name[NAME_MAX_GD + 1] = "";
        if (!gd_sector(g, lba, s)) {
            return "The GD-ROM can't be read.";
        }
        memcpy(name, s + 0xC0, NAME_MAX_GD);
        if (!iso_find(g, name, &lba, &size)) {
            return "The GD-ROM doesn't hold its game image.";
        }
    }
    g->image_lba = lba;
    g->image_size = size;
    g->key = __builtin_bswap64(pic->key);
    uint8_t magic[4];
    if (!image_read(g, 0, magic, 4) || memcmp(magic, "FATX", 4)) {
        return "The game image doesn't decrypt with this PIC's key.";
    }
    return NULL;
}

/* ---------------------------------------------------------- FATX */

typedef struct Fatx {
    Gd *g;
    uint32_t cluster, clusters;
    bool wide;                  /* 32-bit FAT entries */
    uint8_t *fat;
    uint64_t data;              /* cluster 1's offset */
    uint8_t *buf;               /* a cluster */
} Fatx;

static uint32_t fat_next(const Fatx *x, uint32_t c)
{
    return x->wide ? le32(x->fat + (size_t)c * 4) : (uint32_t)(x->fat[c * 2] | x->fat[c * 2 + 1] << 8);
}

static bool fat_end(const Fatx *x, uint32_t c)
{
    return !c || c > x->clusters || c >= (x->wide ? 0xFFFFFFF0u : 0xFFF0u);
}

static bool read_cluster(Fatx *x, uint32_t c)
{
    return image_read(x->g, x->data + (uint64_t)(c - 1) * x->cluster, x->buf, x->cluster);
}

/* A plausible directory entry's name: what a file name on Windows may be. */
static bool safe_name(const uint8_t *e, char *out)
{
    const unsigned n = e[0];
    if (!n || n > 42) {
        return false;
    }
    for (unsigned i = 0; i < n; i++) {
        const char c = (char)e[2 + i];
        if ((unsigned char)c < 0x20 || strchr("/\\:*?\"<>|", c)) {
            return false;
        }
        out[i] = c;
    }
    out[n] = 0;
    return strcmp(out, ".") && strcmp(out, "..");
}

static bool write_file(Fatx *x, uint32_t c, uint32_t size, const char *path)
{
    FILE *f = fopen(path, "wb");
    bool ok = f != NULL;
    for (uint32_t left = size; ok && left; c = fat_next(x, c)) {
        const uint32_t n = left < x->cluster ? left : x->cluster;
        ok = !fat_end(x, c) && read_cluster(x, c) && fwrite(x->buf, 1, n, f) == n;
        left -= n;
    }
    if (f && fclose(f)) {
        ok = false;
    }
    return ok;
}

static bool write_dir(Fatx *x, uint32_t c, const char *dir, int depth)
{
    if (depth > 16 || (mkdir(dir, 0775) && errno != EEXIST)) {
        return false;
    }
    const uint32_t per = x->cluster / 64;
    uint8_t *entries = malloc(x->cluster);
    bool ok = entries != NULL;
    for (unsigned guard = 0; ok && !fat_end(x, c) && guard < x->clusters; c = fat_next(x, c), guard++) {
        ok = read_cluster(x, c);
        memcpy(entries, x->buf, x->cluster);
        for (uint32_t i = 0; ok && i < per; i++) {
            const uint8_t *e = entries + i * 64;
            if (e[0] == 0x00 || e[0] == 0xFF) {
                free(entries);
                return true;        /* the directory's end */
            }
            char name[43], path[1400];
            if (e[0] == 0xE5 || !safe_name(e, name)) {
                continue;           /* deleted */
            }
            snprintf(path, sizeof(path), "%s/%s", dir, name);
            const uint32_t first = le32(e + 44), size = le32(e + 48);
            ok = (e[1] & 0x10) ? write_dir(x, first, path, depth + 1) : write_file(x, first, size, path);
        }
    }
    free(entries);
    return ok;
}

/* The FAT's size: the DIMM images round it up to a cluster (Xbox disks to
 * 4 KB); the one whose root holds a valid first entry. Some images (Gundam
 * 0079 Card Builder) have a FAT made for a bigger volume than the image;
 * failing both, the FAT's end is searched for in 4 KB steps. */
static bool fatx_open(Fatx *x, Gd *g, uint32_t *root)
{
    uint8_t sb[16];
    if (!image_read(g, 0, sb, sizeof(sb))) {
        return false;
    }
    memset(x, 0, sizeof(*x));
    x->g = g;
    x->cluster = le32(sb + 8) * 512;
    *root = le32(sb + 12);
    if (x->cluster < 512 || x->cluster > (1u << 20) || !*root) {
        return false;
    }
    x->clusters = g->image_size / x->cluster;
    x->wide = x->clusters >= 0xFFF0;
    const uint32_t bytes = (x->clusters + 1) * (x->wide ? 4u : 2u);
    const uint32_t guesses[2] = {(bytes + x->cluster - 1) / x->cluster * x->cluster, (bytes + 4095) / 4096 * 4096};
    const uint32_t most = x->wide ? 16u << 20 : 0x10000u * 2;   /* FAT16's largest; FAT32 within 16 MB */
    x->buf = malloc(x->cluster);
    for (uint32_t i = 0, fat_bytes = 0; x->buf && fat_bytes <= most; i++) {
        fat_bytes = i < 2 ? guesses[i] : (i - 1) * 4096;
        x->data = 0x1000 + (uint64_t)fat_bytes;
        char name[43];
        if (fat_bytes >= bytes && read_cluster(x, *root) && safe_name(x->buf, name)) {
            x->fat = malloc(fat_bytes);
            return x->fat && image_read(g, 0x1000, x->fat, fat_bytes);
        }
    }
    return false;
}

/* ---------------------------------------------------------- the cache */

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    return remove(path);
}

bool nc_chihiro_gdrom_is(const char *path)
{
    if (!is_chd_name(path)) {
        return false;
    }
    Gd g;
    const bool gd = gd_open(&g, path);
    gd_close(&g);
    return gd;
}

static const char *extract(const char *chd, const char *folder)
{
    Gd g;
    if (!gd_open(&g, chd)) {
        return "The file isn't a GD-ROM image.";
    }
    Pic pic;
    const char *why = NULL;
    if (!find_pic(&g, chd, &pic)) {
        why = "The GD-ROM's security PIC isn't beside it: put its .pic or .data, or the .zip holding it, in the same folder.";
    } else {
        why = open_image(&g, &pic);
    }
    Fatx x = {0};
    uint32_t root;
    if (!why && !fatx_open(&x, &g, &root)) {
        why = "The game image isn't a FATX volume xbased can read.";
    }
    if (!why) {
        char part[1100];
        snprintf(part, sizeof(part), "%s.part", folder);
        nftw(part, remove_entry, 16, FTW_DEPTH | FTW_PHYS);     /* a write cut short before */
        nc_log("xbased-native-chihiro", "GD-ROM %s: writing %s (%s, %u MB)", chd, folder, pic.name,
               g.image_size >> 20);
        if (!write_dir(&x, root, part, 0) || rename(part, folder)) {
            nftw(part, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
            why = "The game's files couldn't be written to the cache folder.";
        }
    }
    free(x.fat);
    free(x.buf);
    gd_close(&g);
    return why;
}

const char *nc_chihiro_gdrom_folder(const char *path, char *out, size_t cap)
{
    if (!is_chd_name(path)) {
        return "The file isn't a GD-ROM image.";
    }
    if (!g_cache[0]) {
        return "There is no folder to write the GD-ROM's files to.";
    }
    const char *a = strrchr(path, '/'), *b = strrchr(path, '\\');
    const char *base = a > b ? a + 1 : b ? b + 1 : path;
    const int n = snprintf(out, cap, "%s/%.*s", g_cache, (int)(strlen(base) - 4), base);
    if (n < 0 || (size_t)n >= cap) {
        return "The cache folder's path is too long.";
    }
    pthread_mutex_lock(&g_lock);
    struct stat st;
    const char *why = NULL;
    if (stat(out, &st) || !S_ISDIR(st.st_mode)) {
        mkdir(g_cache, 0775);
        why = extract(path, out);
    }
    pthread_mutex_unlock(&g_lock);
    if (why) {
        nc_log("xbased-native-chihiro", "GD-ROM %s: %s", path, why);
    }
    return why;
}
#endif
