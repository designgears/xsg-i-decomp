/* Disc image reader: every kind of image the player may have, read as 2048-byte sectors (xsg_image.h). */
#include "xsg_image.h"
#include "xsg_image_dir.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <libchdr/cdrom.h>
#include <libchdr/chd.h>
#include <miniz.h>

#ifdef _WIN32
#include <io.h>
#endif

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

/* Recently decoded blocks (chdman's DVD default is 2 sectors a hunk, a CSO's 1; the game reads runs of
   sectors, and a file streamed in small pieces re-reads the same block). */
#define XSG_IMG_CACHE 16
/* Compressed bytes read ahead in one go (CSO, ZSO): a run of sectors costs one read, not one a sector. */
#define XSG_IMG_WINDOW (256 * 1024)
/* Raw sectors read in one go (.bin with 2352-byte sectors) */
#define XSG_IMG_RAW_RUN 64

enum { IM_PLAIN, IM_RAW, IM_CHD, IM_CHD_CD, IM_CSO, IM_DIR };

struct XsgImage {
    int kind;
    int fd;                 /* plain, raw, CSO: the file */
    chd_file* chd;
    XsgDir* dir;
    long long size;         /* the disc's size in 2048-byte sectors' bytes */
    uint32_t block;         /* bytes a cached block holds: a CHD hunk, a CSO block */
    pthread_mutex_t lock;   /* the file position on Windows, the CHD, the caches */
    struct {
        uint32_t num;       /* block number held, UINT32_MAX: empty */
        uint32_t age;
        uint8_t* data;
    } cache[XSG_IMG_CACHE];
    uint32_t clock;
    /* raw sectors (.bin, CD CHD): bytes a sector, where its 2048 data bytes start; a CD CHD's first frame */
    uint32_t sector, data_at, first;
    uint8_t* run;           /* raw: XSG_IMG_RAW_RUN sectors */
    /* CSO / ZSO */
    uint32_t* index;
    uint32_t blocks;
    int align, version, lz4;
    long long file_size;
    uint8_t *window, *packed;
    long long window_at;
    size_t window_n;
};

static int file_read(int fd, long long off, void* buf, size_t n) {
#ifdef _WIN32
    /* no pread: seek + read, under the image's lock */
    if (_lseeki64(fd, off, SEEK_SET) != off) return -1;
    for (size_t got = 0; got < n;) {
        const int r = _read(fd, (char*)buf + got, (unsigned)(n - got > (1u << 30) ? (1u << 30) : n - got));
        if (r <= 0) return -1;
        got += (size_t)r;
    }
    return 0;
#else
    for (size_t got = 0; got < n;) {
        const ssize_t r = pread(fd, (char*)buf + got, n - got, (off_t)(off + (long long)got));
        if (r <= 0) return -1;
        got += (size_t)r;
    }
    return 0;
#endif
}

static long long file_size_of(int fd) {
#ifdef _WIN32
    return _lseeki64(fd, 0, SEEK_END);
#else
    struct stat st;
    return fstat(fd, &st) == 0 ? (long long)st.st_size : -1;
#endif
}

/* for the folder reader (xsg_image_dir.c) */
int xsg_image_file_read(int fd, long long off, void* buf, size_t n) { return file_read(fd, off, buf, n); }
long long xsg_image_file_size(int fd) { return file_size_of(fd); }

static int has_pvd(const uint8_t* s) { return s[0] == 1 && !memcmp(s + 1, "CD001", 5); }

static const uint8_t kSync[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};

/* Where the 2048 data bytes of a raw sector start, from its header: 16 (mode 1) or 24 (mode 2 form 1); 0: no data sector */
static uint32_t raw_data_at(const uint8_t* s) {
    if (memcmp(s, kSync, 12)) return 0;
    return s[15] == 1 ? 16 : s[15] == 2 ? 24 : 0;
}

/* ---- block cache: CHD hunks and CSO blocks ---- */

static int load_block(XsgImage* im, uint32_t num, uint8_t* out);

/* The cached copy of block `num` (lock held), or NULL. */
static const uint8_t* block_of(XsgImage* im, uint32_t num) {
    int victim = 0;
    for (int i = 0; i < XSG_IMG_CACHE; ++i) {
        if (im->cache[i].num == num) { im->cache[i].age = ++im->clock; return im->cache[i].data; }
        if (im->cache[i].age < im->cache[victim].age) victim = i;
    }
    if (load_block(im, num, im->cache[victim].data) != 0) {
        im->cache[victim].num = UINT32_MAX;
        return NULL;
    }
    im->cache[victim].num = num;
    im->cache[victim].age = ++im->clock;
    return im->cache[victim].data;
}

static int cache_init(XsgImage* im, uint32_t bytes) {
    im->block = bytes;
    for (int i = 0; i < XSG_IMG_CACHE; ++i) {
        im->cache[i].num = UINT32_MAX;
        im->cache[i].data = (uint8_t*)malloc(bytes);
        if (!im->cache[i].data) return ENOMEM;
    }
    return 0;
}

/* ---- LZ4 block (ZSO, CSO v2): the documented format, decoded until the block is full ---- */

static int lz4_block(const uint8_t* ip, size_t in_n, uint8_t* dst, size_t out_n) {
    const uint8_t* const end = ip + in_n;
    uint8_t* op = dst;
    uint8_t* const oend = dst + out_n;
    while (ip < end) {
        const unsigned token = *ip++;
        size_t lit = token >> 4;
        if (lit == 15)
            for (unsigned b = 255; b == 255;) {
                if (ip >= end) return -1;
                lit += b = *ip++;
            }
        if (lit > (size_t)(end - ip) || lit > (size_t)(oend - op)) return -1;
        memcpy(op, ip, lit);
        op += lit, ip += lit;
        if (op == oend) return 0;           /* the last sequence has no match; what follows is padding */
        if (end - ip < 2) return -1;
        const size_t dist = ip[0] | (size_t)ip[1] << 8;
        ip += 2;
        size_t len = token & 15;
        if (len == 15)
            for (unsigned b = 255; b == 255;) {
                if (ip >= end) return -1;
                len += b = *ip++;
            }
        len += 4;
        if (!dist || dist > (size_t)(op - dst) || len > (size_t)(oend - op)) return -1;
        const uint8_t* from = op - dist;
        if (dist >= len) memcpy(op, from, len), op += len;
        else while (len--) *op++ = *from++;  /* overlapping: a repeated pattern */
        if (op == oend) return 0;
    }
    return -1;
}

/* ---- CSO v1/v2 and ZSO: a header, an index of block offsets, then the blocks ---- */

static int cso_open(XsgImage* im, const uint8_t* h) {
    im->lz4 = !memcmp(h, "ZISO", 4);
    long long total;
    uint32_t bs;
    memcpy(&total, h + 8, 8);
    memcpy(&bs, h + 16, 4);
    im->version = h[20];
    im->align = h[21];
    im->file_size = file_size_of(im->fd);
    if (total <= 0 || total > (1LL << 36) || bs < 2048 || bs > (1u << 20) || bs % 2048 || im->align > 31 || im->file_size <= 0) return EIO;
    im->size = total;
    im->blocks = (uint32_t)((total + bs - 1) / bs);
    im->index = (uint32_t*)malloc(((size_t)im->blocks + 1) * 4);
    im->window = (uint8_t*)malloc(XSG_IMG_WINDOW);
    im->packed = (uint8_t*)malloc(bs + 64);
    if (!im->index || !im->window || !im->packed) return ENOMEM;
    if (file_read(im->fd, 24, im->index, ((size_t)im->blocks + 1) * 4)) return EIO;
    im->window_at = -1;
    return cache_init(im, bs);
}

/* n compressed bytes at `at`, from the read-ahead window */
static const uint8_t* cso_bytes(XsgImage* im, long long at, size_t n) {
    if (im->window_at >= 0 && at >= im->window_at && at + (long long)n <= im->window_at + (long long)im->window_n)
        return im->window + (at - im->window_at);
    if (n > XSG_IMG_WINDOW) return file_read(im->fd, at, im->packed, n) ? NULL : im->packed;
    size_t want = XSG_IMG_WINDOW;
    if (at + (long long)want > im->file_size) want = (size_t)(im->file_size - at);
    if (want < n || file_read(im->fd, at, im->window, want)) return NULL;
    im->window_at = at, im->window_n = want;
    return im->window;
}

static int cso_block(XsgImage* im, uint32_t num, uint8_t* out) {
    const uint32_t e0 = im->index[num], e1 = im->index[num + 1];
    const long long at = (long long)(e0 & 0x7FFFFFFFu) << im->align, to = (long long)(e1 & 0x7FFFFFFFu) << im->align;
    long long left = im->size - (long long)num * im->block;
    const size_t want = left < im->block ? (size_t)left : im->block;
    if (to < at || to - at > (long long)im->block + 64 || to > im->file_size) return -1;
    const size_t n = (size_t)(to - at);
    /* CSO v1, ZSO: the high bit marks a block stored as it is.  CSO v2: a block not smaller than a block is
       stored; else the high bit means LZ4, its absence deflate. */
    int stored = im->version >= 2 ? n >= im->block : !!(e0 & 0x80000000u);
    const int lz4 = im->lz4 || (im->version >= 2 && (e0 & 0x80000000u));
    const uint8_t* p = cso_bytes(im, at, stored ? (n < want ? n : want) : n);
    if (!p) return -1;
    if (stored) {
        if (n < want) return -1;
        memcpy(out, p, want);
        return 0;
    }
    if (lz4) return lz4_block(p, n, out, want);
    return tinfl_decompress_mem_to_mem(out, want, p, n, 0) == want ? 0 : -1;
}

/* ---- CHD ---- */

/* A CD CHD (chdman createcd): frames of 2352 bytes and 96 of subcode; the first data track holds the disc. */
static int chd_cd_open(XsgImage* im, const chd_header* h) {
    char meta[256];
    uint32_t len = 0;
    if (h->hunkbytes % CD_FRAME_SIZE) return EINVAL;
    for (int v2 = 1; v2 >= 0; --v2) {
        if (chd_get_metadata(im->chd, v2 ? CDROM_TRACK_METADATA2_TAG : CDROM_TRACK_METADATA_TAG, 0, meta, sizeof meta - 1,
                             &len, NULL, NULL) != CHDERR_NONE)
            continue;
        meta[len < sizeof meta ? len : sizeof meta - 1] = 0;
        char type[32] = "", pgtype[32] = "";
        int frames = 0, pregap = 0;
        const char* t = strstr(meta, "TYPE:");
        const char* f = strstr(meta, "FRAMES:");
        const char* g = strstr(meta, "PREGAP:");
        const char* pt = strstr(meta, "PGTYPE:");
        if (!t || !f) return EINVAL;
        sscanf(t + 5, "%31s", type);
        frames = atoi(f + 7);
        if (g) pregap = atoi(g + 7);
        if (pt) sscanf(pt + 7, "%31s", pgtype);
        /* where the 2048 data bytes sit in a frame, by the track's type (chdman's names) */
        static const struct { const char* type; uint32_t at; } kTypes[] = {
            {"MODE1", 0}, {"MODE1/2048", 0}, {"MODE2_FORM1", 0}, {"MODE1_RAW", 16}, {"MODE1/2352", 16},
            {"MODE2", 8}, {"MODE2_FORM_MIX", 8}, {"MODE2_RAW", 24}, {"MODE2/2352", 24}};
        int known = -1;
        for (size_t i = 0; i < sizeof kTypes / sizeof kTypes[0]; ++i)
            if (!strcmp(type, kTypes[i].type)) known = (int)i;
        if (known < 0 || frames <= 0) return EINVAL;   /* an audio track first: not this game */
        im->data_at = kTypes[known].at;
        im->first = pgtype[0] == 'V' ? (uint32_t)pregap : 0;   /* a pregap with its data in the file */
        im->sector = CD_FRAME_SIZE;
        im->size = (long long)frames * 2048;
        im->kind = IM_CHD_CD;
        return cache_init(im, h->hunkbytes);
    }
    return EINVAL;
}

static int load_block(XsgImage* im, uint32_t num, uint8_t* out) {
    if (im->kind == IM_CSO) return cso_block(im, num, out);
    return chd_read(im->chd, num, out) == CHDERR_NONE ? 0 : -1;
}

/* ---- opening ---- */

static int ends_with(const char* s, const char* tail) {
    const size_t n = strlen(s), t = strlen(tail);
    return n >= t && !strcasecmp(s + n - t, tail);
}

/* A .cue: the file of its first track, beside it.  Returns the path in out, or an errno. */
static int cue_file(const char* cue, char* out, size_t len) {
    FILE* f = fopen(cue, "rb");
    if (!f) return errno;
    char line[1200];
    int rc = EINVAL;
    while (rc == EINVAL && fgets(line, sizeof line, f)) {
        const char* p = line;
        while (*p == ' ' || *p == '\t' || (unsigned char)*p == 0xEF || (unsigned char)*p == 0xBB || (unsigned char)*p == 0xBF) p++;
        if (strncasecmp(p, "FILE", 4) || !isspace((unsigned char)p[4])) continue;
        p += 4;
        while (*p == ' ' || *p == '\t') p++;
        char name[1024];
        size_t n = 0;
        const char stop = *p == '"' ? '"' : ' ';
        if (*p == '"') p++;
        while (*p && *p != stop && *p != '\r' && *p != '\n' && n < sizeof name - 1) name[n++] = *p++;
        name[n] = 0;
        if (!n) continue;
        const char* slash = strrchr(cue, '/');
#ifdef _WIN32
        const char* bslash = strrchr(cue, '\\');
        if (bslash && (!slash || bslash > slash)) slash = bslash;
        const int absolute = name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':');
#else
        const int absolute = name[0] == '/';
#endif
        if (absolute || !slash) snprintf(out, len, "%s", name);
        else snprintf(out, len, "%.*s/%s", (int)(slash - cue), cue, name);
        rc = 0;
    }
    fclose(f);
    return rc;
}

XsgImage* xsg_image_open(const char* path, int* err) {
    int dummy;
    if (!err) err = &dummy;
    *err = 0;
    XsgImage* im = (XsgImage*)calloc(1, sizeof *im);
    if (!im) { *err = ENOMEM; return NULL; }
    im->fd = -1;
    pthread_mutex_init(&im->lock, NULL);
    struct stat st;
    char bin[1200];
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        im->dir = xsg_dir_open(path, err);
        if (!im->dir) goto fail;
        im->kind = IM_DIR;
        im->size = xsg_dir_size(im->dir);
        return im;
    }
    {   /* the SYSTEM.CNF of a folder of the disc's files: the folder (a file dialog picks files) */
        const char* base = strrchr(path, '/');
#ifdef _WIN32
        const char* b2 = strrchr(path, '\\');
        if (b2 && (!base || b2 > base)) base = b2;
#endif
        if (base && !strcasecmp(base + 1, "SYSTEM.CNF")) {
            char dir[1200];
            snprintf(dir, sizeof dir, "%.*s", (int)(base - path), path);
            im->dir = xsg_dir_open(dir, err);
            if (!im->dir) goto fail;
            im->kind = IM_DIR;
            im->size = xsg_dir_size(im->dir);
            return im;
        }
    }
    if (ends_with(path, ".cue")) {
        if ((*err = cue_file(path, bin, sizeof bin)) != 0) goto fail;
        path = bin;
    }
    im->fd = open(path, O_RDONLY | O_BINARY | O_CLOEXEC);
    if (im->fd < 0) { *err = errno; goto fail; }
    uint8_t h[64];
    if (file_read(im->fd, 0, h, 24) == 0 && !memcmp(h, "MComprHD", 8)) {
        close(im->fd);
        im->fd = -1;
        if (chd_open(path, CHD_OPEN_READ, NULL, &im->chd) != CHDERR_NONE) { *err = EIO; goto fail; }
        const chd_header* ch = chd_get_header(im->chd);
        if (!ch || !ch->hunkbytes) { *err = EIO; goto fail; }
        if (ch->unitbytes == CD_FRAME_SIZE) {          /* chdman createcd */
            if ((*err = chd_cd_open(im, ch)) != 0) goto fail;
            return im;
        }
        /* createdvd: 2048-byte units */
        if ((ch->unitbytes && ch->unitbytes != 2048) || ch->hunkbytes % 2048) { *err = EINVAL; goto fail; }
        im->kind = IM_CHD;
        im->size = (long long)ch->logicalbytes;
        if ((*err = cache_init(im, ch->hunkbytes)) != 0) goto fail;
        return im;
    }
    if (file_read(im->fd, 0, h, 24) == 0 && (!memcmp(h, "CISO", 4) || !memcmp(h, "ZISO", 4))) {
        im->kind = IM_CSO;
        if ((*err = cso_open(im, h)) != 0) goto fail;
        return im;
    }
    im->size = file_size_of(im->fd);
    if (im->size < 0) { *err = errno ? errno : EIO; goto fail; }
    im->kind = IM_PLAIN;
    uint8_t s[16];
    /* raw sectors: sector 16, the volume descriptor, has a sync pattern and a data header */
    if (!(file_read(im->fd, 16 * 2048, s, 6) == 0 && has_pvd(s)))
        for (uint32_t size = 2352; size <= 2448; size += 96)
            if (file_read(im->fd, 16LL * size, h, 32) == 0 && (im->data_at = raw_data_at(h)) != 0 &&
                has_pvd(h + im->data_at)) {
                im->kind = IM_RAW;
                im->sector = size;
                im->size = im->size / size * 2048;
                im->run = (uint8_t*)malloc((size_t)XSG_IMG_RAW_RUN * size);
                if (!im->run) { *err = ENOMEM; goto fail; }
                break;
            }
    return im;
fail:
    xsg_image_close(im);
    return NULL;
}

/* ---- reading ---- */

static int read_blocks(XsgImage* im, long long off, void* buf, size_t n) {
    for (size_t got = 0; got < n;) {
        const long long at = off + (long long)got;
        const uint32_t num = (uint32_t)(at / im->block), in = (uint32_t)(at % im->block);
        size_t k = im->block - in;
        if (k > n - got) k = n - got;
        const uint8_t* b = block_of(im, num);
        if (!b) return -1;
        memcpy((char*)buf + got, b + in, k);
        got += k;
    }
    return 0;
}

/* CD CHD: each 2048 bytes from their frame in a hunk */
static int read_cd(XsgImage* im, long long off, void* buf, size_t n) {
    const uint32_t per = im->block / CD_FRAME_SIZE;
    for (size_t got = 0; got < n;) {
        const long long at = off + (long long)got;
        const uint32_t frame = im->first + (uint32_t)(at / 2048), in = (uint32_t)(at % 2048);
        size_t k = 2048 - in;
        if (k > n - got) k = n - got;
        const uint8_t* b = block_of(im, frame / per);
        if (!b) return -1;
        memcpy((char*)buf + got, b + (frame % per) * CD_FRAME_SIZE + im->data_at + in, k);
        got += k;
    }
    return 0;
}

/* raw sectors: a run of whole sectors in one read, their data bytes copied out */
static int read_raw(XsgImage* im, long long off, void* buf, size_t n) {
    for (size_t got = 0; got < n;) {
        const long long at = off + (long long)got;
        const long long lsn = at / 2048;
        const uint32_t in = (uint32_t)(at % 2048);
        size_t secs = (in + (n - got) + 2047) / 2048;
        if (secs > XSG_IMG_RAW_RUN) secs = XSG_IMG_RAW_RUN;
        if (file_read(im->fd, lsn * im->sector, im->run, secs * im->sector)) return -1;
        for (size_t i = 0; i < secs && got < n; ++i) {
            const uint32_t from = i ? 0 : in;
            size_t k = 2048 - from;
            if (k > n - got) k = n - got;
            memcpy((char*)buf + got, im->run + i * im->sector + im->data_at + from, k);
            got += k;
        }
    }
    return 0;
}

int xsg_image_read(XsgImage* im, long long off, void* buf, size_t n) {
    if (!im || off < 0 || off + (long long)n > im->size) return -1;
#ifndef _WIN32
    if (im->kind == IM_PLAIN) return file_read(im->fd, off, buf, n);   /* pread needs no lock */
#endif
    pthread_mutex_lock(&im->lock);
    int rc;
    switch (im->kind) {
    case IM_PLAIN: rc = file_read(im->fd, off, buf, n); break;
    case IM_RAW: rc = read_raw(im, off, buf, n); break;
    case IM_CHD_CD: rc = read_cd(im, off, buf, n); break;
    case IM_DIR: rc = xsg_dir_read(im->dir, off, buf, n); break;
    default: rc = read_blocks(im, off, buf, n); break;
    }
    pthread_mutex_unlock(&im->lock);
    return rc;
}

long long xsg_image_size(const XsgImage* im) { return im ? im->size : 0; }

const char* xsg_image_kind(const XsgImage* im) {
    if (!im) return "";
    switch (im->kind) {
    case IM_RAW: return im->sector == 2352 ? "raw 2352-byte sectors" : "raw 2448-byte sectors";
    case IM_CHD: return "CHD";
    case IM_CHD_CD: return "CD CHD";
    case IM_CSO: return im->lz4 ? "ZSO" : im->version >= 2 ? "CSO v2" : "CSO";
    case IM_DIR: return "folder";
    default: return "";
    }
}

void xsg_image_close(XsgImage* im) {
    if (!im) return;
    if (im->fd >= 0) close(im->fd);
    if (im->chd) chd_close(im->chd);
    xsg_dir_close(im->dir);
    for (int i = 0; i < XSG_IMG_CACHE; ++i) free(im->cache[i].data);
    free(im->run);
    free(im->index);
    free(im->window);
    free(im->packed);
    pthread_mutex_destroy(&im->lock);
    free(im);
}
