/* PS2 memory card images and .max save files (ps2_card.h).
 *
 * The card's file system: clusters of two 512-byte pages; the first erase block (clusters 0-7) holds the
 * superblock, cluster 8 the one indirect FAT cluster, which lists the 32 FAT clusters 9-40; files start at
 * cluster 41 and are numbered from there.  A directory is a file of 512-byte entries, "." and ".." first.
 * Blocks 1022 and 1023 are the card's spare blocks.  This is how a card formatted by the PS2's browser looks,
 * and how PCSX2 makes a new one. */
#include "ps2_card.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CL PS2_CARD_CLUSTER
#define ENTRY PS2_CARD_ENTRY
#define MAGIC "Sony PS2 Memory Card Format "
enum { CLUSTERS = 8192, IFC = 8, FAT0 = 9, ALLOC = 41, ALLOC_END = 8135 /* clusters from ALLOC: up to block 1022 */ };
enum { FAT_FREE = 0x7FFFFFFF, FAT_USED = 0x80000000u, FAT_END = 0xFFFFFFFFu };
enum { MODE_DIR = 0x8427, MODE_FILE = 0x8497, MODE_ROOT_UP = 0xA426 /* the root's "..": hidden */ };

static unsigned rd16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned rd32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }
static void wr16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8); }
static void wr32(unsigned char *p, unsigned v) { wr16(p, v & 0xFFFF), wr16(p + 2, v >> 16); }

/* ---- ECC: a Hamming code over each 128 bytes of a page, 3 bytes each, as the card's controller keeps it */

static unsigned parity(unsigned b)
{
    b ^= b >> 4;
    b ^= b >> 2;
    b ^= b >> 1;
    return b & 1;
}

static void ecc128(const unsigned char *s, unsigned char *out)
{
    static const unsigned char columns[7] = {0x55, 0x33, 0x0F, 0x00, 0xAA, 0xCC, 0xF0};
    unsigned cp = 0x77, lp0 = 0x7F, lp1 = 0x7F;
    for (unsigned i = 0; i < 128; ++i) {
        unsigned m = 0;
        for (unsigned k = 0; k < 7; ++k)
            m |= parity(s[i] & columns[k]) << k;
        cp ^= m;
        if (parity(s[i]))
            lp0 ^= ~i, lp1 ^= i;
    }
    out[0] = (unsigned char)cp, out[1] = (unsigned char)(lp0 & 0x7F), out[2] = (unsigned char)lp1;
}

/* ---- building one */

typedef struct {
    unsigned char *raw;         /* the card without ECC */
    uint32_t *fat;
    unsigned next;              /* the next free cluster, counted from ALLOC */
} Build;

static unsigned char *cluster(Build *b, unsigned n) { return b->raw + (size_t)(ALLOC + n) * CL; }
static unsigned clusters_of(size_t n) { return n ? (unsigned)((n + CL - 1) / CL) : 1; }

/* n bytes into a new chain of clusters; returns its first */
static unsigned put(Build *b, const void *data, size_t n)
{
    const unsigned first = b->next, k = clusters_of(n);
    for (unsigned i = 0; i < k; ++i) {
        unsigned char *c = cluster(b, first + i);
        const size_t at = (size_t)i * CL, part = n - at < CL ? n - at : CL;
        memset(c, 0, CL);   /* a cluster's unused end reads as zeros, as the browser leaves it */
        if (data && part)
            memcpy(c, (const unsigned char *)data + at, part);
        b->fat[first + i] = i + 1 < k ? FAT_USED | (first + i + 1) : FAT_END;
    }
    b->next += k;
    return first;
}

static void entry(unsigned char *e, unsigned mode, unsigned len, const unsigned char *clock, unsigned first, unsigned at, const char *name)
{
    memset(e, 0, ENTRY);
    wr16(e, mode);
    wr32(e + 4, len);
    memcpy(e + 8, clock, 8);
    wr32(e + 0x10, first);
    wr32(e + 0x14, at);
    memcpy(e + 0x18, clock, 8);
    strncpy((char *)e + 0x40, name, 32);
}

static unsigned dir_need(const Ps2CardDir *d)
{
    unsigned n = clusters_of((size_t)(d->nfiles + 2) * ENTRY);
    for (int i = 0; i < d->nfiles; ++i)
        n += clusters_of(d->files[i].size);
    return n;
}

int ps2_card_build(unsigned char *out, const Ps2CardDir *dirs, int n, const unsigned char *root_clock)
{
    Build b;
    int fit = 0;
    unsigned used = 0;
    /* as many as fit, the root's own entries counted */
    while (fit < n) {
        const unsigned more = dir_need(&dirs[fit]);
        if (clusters_of((size_t)(fit + 3) * ENTRY) + used + more > ALLOC_END)
            break;
        used += more;
        ++fit;
    }
    b.raw = malloc((size_t)CLUSTERS * CL);
    b.fat = malloc(sizeof(uint32_t) * 256 * 32);
    if (!b.raw || !b.fat) {
        free(b.raw);
        free(b.fat);
        return -1;
    }
    memset(b.raw, 0xFF, (size_t)CLUSTERS * CL);     /* erased flash */
    for (unsigned i = 0; i < 256 * 32; ++i)
        b.fat[i] = i < ALLOC_END ? FAT_FREE : FAT_END;
    b.next = 0;

    /* the superblock */
    unsigned char *s = b.raw;
    memset(s, 0, 0x154);
    memcpy(s, MAGIC, 28);
    memcpy(s + 0x1C, "1.2.0.0", 7);
    wr16(s + 0x28, 512);
    wr16(s + 0x2A, 2);
    wr16(s + 0x2C, 16);
    wr16(s + 0x2E, 0xFF00);
    wr32(s + 0x30, CLUSTERS);
    wr32(s + 0x34, ALLOC);
    wr32(s + 0x38, ALLOC_END);
    wr32(s + 0x3C, 0);
    wr32(s + 0x40, 1023);
    wr32(s + 0x44, 1022);
    wr32(s + 0x50, IFC);
    memset(s + 0xD0, 0xFF, 128);    /* no bad blocks */
    s[0x150] = 2;                   /* a PS2 card */
    s[0x151] = 0x52;                /* ECC, bad blocks can be marked, erased bytes read 0xFF */

    /* the root first, so that it is cluster 0 */
    unsigned char *root = calloc((size_t)(fit + 2), ENTRY);
    const unsigned root_first = put(&b, NULL, (size_t)(fit + 2) * ENTRY);
    for (int i = 0; root && i < fit; ++i) {
        const Ps2CardDir *d = &dirs[i];
        unsigned char *list = calloc((size_t)(d->nfiles + 2), ENTRY);
        if (!list)
            break;
        const unsigned first = put(&b, NULL, (size_t)(d->nfiles + 2) * ENTRY);
        entry(list, MODE_DIR, (unsigned)d->nfiles + 2, d->clock, root_first, (unsigned)i + 2, ".");
        entry(list + ENTRY, MODE_DIR, 0, d->clock, 0, 0, "..");
        for (int k = 0; k < d->nfiles; ++k) {
            const unsigned at = put(&b, d->files[k].data, d->files[k].size);
            entry(list + (size_t)(k + 2) * ENTRY, MODE_FILE, d->files[k].size, d->clock, at, 0, d->files[k].name);
        }
        for (unsigned k = 0, m = clusters_of((size_t)(d->nfiles + 2) * ENTRY); k < m; ++k) {
            const size_t at = (size_t)k * CL, len = (size_t)(d->nfiles + 2) * ENTRY;
            memcpy(cluster(&b, first + k), list + at, len - at < CL ? len - at : CL);
        }
        free(list);
        entry(root + (size_t)(i + 2) * ENTRY, MODE_DIR, (unsigned)d->nfiles + 2, d->clock, first, 0, d->name);
    }
    if (root) {
        entry(root, MODE_DIR, (unsigned)fit + 2, root_clock, 0, 0, ".");
        entry(root + ENTRY, MODE_ROOT_UP, 0, root_clock, 0, 0, "..");
        for (unsigned k = 0, m = clusters_of((size_t)(fit + 2) * ENTRY); k < m; ++k) {
            const size_t at = (size_t)k * CL, len = (size_t)(fit + 2) * ENTRY;
            memcpy(cluster(&b, root_first + k), root + at, len - at < CL ? len - at : CL);
        }
    }

    /* the FAT, through its indirect cluster */
    unsigned char *ifc = b.raw + (size_t)IFC * CL;
    for (unsigned i = 0; i < 32; ++i) {
        wr32(ifc + i * 4, FAT0 + i);
        for (unsigned k = 0; k < 256; ++k)
            wr32(b.raw + (size_t)(FAT0 + i) * CL + k * 4, b.fat[i * 256 + k]);
    }

    for (size_t p = 0; p < PS2_CARD_PAGES; ++p) {
        unsigned char *o = out + p * 528;
        memcpy(o, b.raw + p * 512, 512);
        for (unsigned k = 0; k < 4; ++k)
            ecc128(o + k * 128, o + 512 + k * 3);
        memset(o + 524, 0, 4);
    }
    const int ok = root != NULL;
    free(root);
    free(b.raw);
    free(b.fat);
    return ok ? fit : -1;
}

/* ---- reading one */

int ps2_card_open(Ps2Card *c, unsigned char *d, size_t n)
{
    if (n < 16 * CL || memcmp(d, MAGIC, 28) || rd16(d + 0x28) != 512 || rd16(d + 0x2A) != 2)
        return -1;
    if (n % 528 == 0 && n / 1056 >= rd32(d + 0x30)) {      /* with ECC: each page followed by 16 bytes */
        const size_t pages = n / 528;
        for (size_t i = 1; i < pages; ++i)
            memmove(d + i * 512, d + i * 528, 512);
        n = pages * 512;
    }
    c->d = d;
    c->clusters = n / CL;
    c->alloc = rd32(d + 0x34);
    c->root = rd32(d + 0x3C);
    return c->alloc < c->clusters && c->root < c->clusters ? 0 : -1;
}

static const unsigned char *raw_cluster(const Ps2Card *c, unsigned n) { return n < c->clusters ? c->d + (size_t)n * CL : NULL; }

static unsigned next_of(const Ps2Card *c, unsigned n)   /* ~0u: the end, or a broken chain */
{
    if (n >= 32u * 256u * 256u)
        return ~0u;
    const unsigned char *p = raw_cluster(c, rd32(c->d + 0x50 + n / 65536 * 4));
    p = p ? raw_cluster(c, rd32(p + n / 256 % 256 * 4)) : NULL;
    const unsigned e = p ? rd32(p + n % 256 * 4) : 0;
    return e & FAT_USED && e != FAT_END ? e & 0x7FFFFFFFu : ~0u;
}

/* The k-th cluster of a chain; NULL past its end */
static const unsigned char *chain_at(const Ps2Card *c, unsigned first, size_t k)
{
    unsigned at = first;
    for (size_t i = 0; i < k && at != ~0u && i <= c->clusters; ++i)
        at = next_of(c, at);
    return at < c->clusters - c->alloc ? raw_cluster(c, c->alloc + at) : NULL;
}

static void entry_of(const unsigned char *e, Ps2CardEntry *out)
{
    out->mode = (unsigned short)rd16(e);
    out->size = rd32(e + 4);
    memcpy(out->created, e + 8, 8);
    out->cluster = rd32(e + 0x10);
    memcpy(out->modified, e + 0x18, 8);
    memcpy(out->name, e + 0x40, 32);
    out->name[32] = 0;
}

static int dir_entry(const Ps2Card *c, unsigned first, unsigned i, Ps2CardEntry *out)
{
    const unsigned char *p = chain_at(c, first, i / 2);
    if (!p)
        return -1;
    entry_of(p + i % 2 * ENTRY, out);
    return 0;
}

/* a path's folder: its first cluster and its entries; -1 if there is none */
static int dir_of(const Ps2Card *c, const char *path, unsigned *first, unsigned *count, Ps2CardEntry *self)
{
    Ps2CardEntry e;
    if (dir_entry(c, c->root, 0, &e))
        return -1;
    *first = c->root, *count = e.size;
    if (self)
        *self = e;
    while (*path) {
        while (*path == '/')
            ++path;
        if (!*path)
            break;
        size_t n = strcspn(path, "/");
        unsigned i = 0;
        for (; i < *count && i < 4096; ++i)
            if (dir_entry(c, *first, i, &e) == 0 && e.mode & 0x8000 && strlen(e.name) == n && !memcmp(e.name, path, n))
                break;
        if (i >= *count || i >= 4096 || (e.mode & 0x20) == 0)
            return -1;
        *first = e.cluster, *count = e.size;
        if (self)
            *self = e;
        path += n;
    }
    return 0;
}

int ps2_card_find(const Ps2Card *c, const char *path, Ps2CardEntry *e)
{
    char dir[256];
    const char *slash = strrchr(path, '/');
    const char *name = slash ? slash + 1 : path;
    unsigned first, count;
    snprintf(dir, sizeof dir, "%.*s", slash ? (int)(slash - path) : 0, path);
    if (!*name)
        return dir_of(c, dir, &first, &count, e);
    if (dir_of(c, dir, &first, &count, NULL))
        return -1;
    for (unsigned i = 0; i < count && i < 4096; ++i)
        if (dir_entry(c, first, i, e) == 0 && e->mode & 0x8000 && !strcmp(e->name, name))
            return 0;
    return -1;
}

int ps2_card_list(const Ps2Card *c, const char *path, Ps2CardEntry *out, int max)
{
    unsigned first, count;
    if (dir_of(c, path, &first, &count, NULL))
        return -1;
    int n = 0;
    for (unsigned i = 0; i < count && i < 4096; ++i) {
        Ps2CardEntry e;
        if (dir_entry(c, first, i, &e) || !(e.mode & 0x8000))
            continue;
        if (n < max)
            out[n] = e;
        ++n;
    }
    return n;
}

size_t ps2_card_read(const Ps2Card *c, const Ps2CardEntry *e, size_t off, void *buf, size_t n)
{
    size_t got = 0;
    if (off >= e->size)
        return 0;
    if (n > e->size - off)
        n = e->size - off;
    while (got < n) {
        const unsigned char *p = chain_at(c, e->cluster, (off + got) / CL);
        if (!p)
            break;
        const size_t in = (off + got) % CL, part = n - got < CL - in ? n - got : CL - in;
        memcpy((unsigned char *)buf + got, p + in, part);
        got += part;
    }
    return got;
}

unsigned ps2_card_free(const Ps2Card *c)
{
    unsigned n = 0;
    const unsigned end = rd32(c->d + 0x38);
    for (unsigned i = 0; i < end && i < 32u * 256u * 256u; ++i) {
        const unsigned char *p = raw_cluster(c, rd32(c->d + 0x50 + i / 65536 * 4));
        p = p ? raw_cluster(c, rd32(p + i / 256 % 256 * 4)) : NULL;
        n += p && !(rd32(p + i % 256 * 4) & FAT_USED);
    }
    return n;
}

/* ---- .max: LZARI (H. Okumura's 1989 LZSS with arithmetic coding: a 4 KB window of spaces at first, matches
   of 3 to 60 bytes, the characters' model adaptive, the positions' fixed) */

enum { N = 4096, F = 60, THRESHOLD = 2, N_CHAR = 256 - THRESHOLD + F, M = 15 };
#define Q1 (1u << M)
#define Q2 (2 * Q1)
#define Q3 (3 * Q1)
#define Q4 (4 * Q1)
#define MAX_CUM (Q1 - 1)

typedef struct {
    const unsigned char *in;
    size_t n, at;
    unsigned mask, byte;
    uint32_t low, high, value;
    int sym_to_char[N_CHAR + 1];      /* the encoder's other half, char_to_sym, is not needed here */
    unsigned sym_freq[N_CHAR + 1], sym_cum[N_CHAR + 1], pos_cum[N + 1];
    unsigned char text[N];
} Lzari;

static unsigned bit(Lzari *z)
{
    if ((z->mask >>= 1) == 0) {
        z->byte = z->at < z->n ? z->in[z->at++] : 0;
        z->mask = 128;
    }
    return (z->byte & z->mask) != 0;
}

static void model_start(Lzari *z)
{
    z->sym_cum[N_CHAR] = 0;
    for (int sym = N_CHAR; sym >= 1; --sym) {
        z->sym_to_char[sym] = sym - 1;
        z->sym_freq[sym] = 1;
        z->sym_cum[sym - 1] = z->sym_cum[sym] + z->sym_freq[sym];
    }
    z->sym_freq[0] = 0;
    z->pos_cum[N] = 0;
    for (int i = N; i >= 1; --i)
        z->pos_cum[i - 1] = z->pos_cum[i] + 10000 / (i + 200);
}

static void model_update(Lzari *z, int sym)
{
    int i;
    if (z->sym_cum[0] >= MAX_CUM) {
        unsigned c = 0;
        for (i = N_CHAR; i > 0; --i) {
            z->sym_cum[i] = c;
            c += (z->sym_freq[i] = (z->sym_freq[i] + 1) >> 1);
        }
        z->sym_cum[0] = c;
    }
    for (i = sym; z->sym_freq[i] == z->sym_freq[i - 1]; --i) {}
    if (i < sym) {
        const int ch_i = z->sym_to_char[i];
        z->sym_to_char[i] = z->sym_to_char[sym], z->sym_to_char[sym] = ch_i;
    }
    z->sym_freq[i]++;
    while (--i >= 0)
        z->sym_cum[i]++;
}

/* narrows [low, high) to [lo, hi) of total and shifts out the settled bits */
static void narrow(Lzari *z, unsigned lo, unsigned hi, unsigned total)
{
    const uint32_t range = z->high - z->low;
    z->high = z->low + (uint32_t)((uint64_t)range * hi / total);
    z->low += (uint32_t)((uint64_t)range * lo / total);
    for (;;) {
        if (z->low >= Q2)
            z->value -= Q2, z->low -= Q2, z->high -= Q2;
        else if (z->low >= Q1 && z->high <= Q3)
            z->value -= Q1, z->low -= Q1, z->high -= Q1;
        else if (z->high > Q2)
            break;
        z->low += z->low, z->high += z->high;
        z->value = 2 * z->value + bit(z);
    }
}

static int decode_char(Lzari *z)
{
    const uint32_t range = z->high - z->low;
    const unsigned x = (unsigned)(((uint64_t)(z->value - z->low + 1) * z->sym_cum[0] - 1) / range);
    int i = 1, j = N_CHAR;
    while (i < j) {
        const int k = (i + j) / 2;
        if (z->sym_cum[k] > x)
            i = k + 1;
        else
            j = k;
    }
    narrow(z, z->sym_cum[i], z->sym_cum[i - 1], z->sym_cum[0]);
    const int ch = z->sym_to_char[i];
    model_update(z, i);
    return ch;
}

static int decode_position(Lzari *z)
{
    const uint32_t range = z->high - z->low;
    const unsigned x = (unsigned)(((uint64_t)(z->value - z->low + 1) * z->pos_cum[0] - 1) / range);
    int i = 1, j = N;
    while (i < j) {
        const int k = (i + j) / 2;
        if (z->pos_cum[k] > x)
            i = k + 1;
        else
            j = k;
    }
    --i;
    narrow(z, z->pos_cum[i + 1], z->pos_cum[i], z->pos_cum[0]);
    return i;
}

static int lzari(const unsigned char *in, size_t n, unsigned char *out, size_t size)
{
    Lzari *z = calloc(1, sizeof *z);
    if (!z)
        return -1;
    z->in = in, z->n = n, z->high = Q4;
    for (int i = 0; i < M + 2; ++i)
        z->value = 2 * z->value + bit(z);
    model_start(z);
    memset(z->text, ' ', N - F);
    unsigned r = N - F;
    size_t count = 0;
    while (count < size) {
        const int c = decode_char(z);
        if (c < 256) {
            out[count++] = z->text[r++] = (unsigned char)c;
            r &= N - 1;
        } else {
            const unsigned from = (r - (unsigned)decode_position(z) - 1) & (N - 1);
            const int len = c - 255 + THRESHOLD;
            for (int k = 0; k < len && count < size; ++k) {
                out[count++] = z->text[r++] = z->text[(from + (unsigned)k) & (N - 1)];
                r &= N - 1;
            }
        }
    }
    free(z);
    return count == size ? 0 : -1;
}

/* Header: "Ps2PowerSave", a CRC, the folder's name, icon.sys's, the packed length, the number of files; then the
   unpacked length and the LZARI stream.  Unpacked, each file is its length, its name (32 bytes) and its data,
   the next one starting 8 bytes before a 16-byte boundary. */
int ps2_max_open(const unsigned char *d, size_t n, char dir[33], Ps2MaxFile *files, int max, unsigned char **block)
{
    *block = NULL;
    if (n < 0x5C || memcmp(d, "Ps2PowerSave", 12))
        return -1;
    const unsigned count = rd32(d + 0x54), size = rd32(d + 0x58);
    if (!count || count > 64 || !size || size > (64u << 20))
        return -1;
    memcpy(dir, d + 0x10, 32);
    dir[32] = 0;
    unsigned char *b = malloc(size);
    if (!b || lzari(d + 0x5C, n - 0x5C, b, size) != 0) {
        free(b);
        return -1;
    }
    int k = 0;
    size_t at = 0;
    for (unsigned i = 0; i < count && k < max && size - at >= 36; ++i) {
        const unsigned len = rd32(b + at);
        memcpy(files[k].name, b + at + 4, 32);
        files[k].name[32] = 0;
        at += 36;
        if (len > size - at)
            break;
        files[k].data = b + at, files[k].size = len;
        ++k;
        at = ((at + len + 8 + 15) & ~(size_t)15) - 8;
        if (at > size)
            break;
    }
    *block = b;
    return k;
}
