/* A folder of the disc's files read as a disc (xsg_image_dir.h).
 *
 * The volume is laid out once, in memory: sectors 0-15 empty, the primary volume descriptor at 16, the
 * terminator at 17, then the directories (the folder first, then its subfolders, breadth first), then the
 * files, each from a sector of its own.  Names are the disc's: upper case, files with ";1" (a ";1" the copy
 * kept is dropped).  Both layers of the disc are in the one volume, so the game is told it has no second
 * layer (disc.c).  Only directory sectors are held in memory; file sectors are read from the files, a few of
 * which are kept open. */
#include "xsg_image_dir.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

#define DIR_MAX_NODES 20000
#define DIR_MAX_DEPTH 8
#define DIR_OPEN_FILES 16

typedef struct {
    char name[40];              /* on the disc: "XENOSAGA.00;1", "IOP" */
    char* path;
    int is_dir, parent, first, count, fd;
    long long size;             /* a file's bytes, a directory's records' bytes */
    uint32_t lsn, secs, used;
    unsigned char date[7];
} Node;

struct XsgDir {
    Node* n;
    int count;
    int* files, nfiles;         /* the files' nodes, by sector */
    unsigned char* meta;        /* sectors 0 .. meta_secs - 1 */
    uint32_t meta_secs, total_secs, clock;
    int open;
};

static void both32(unsigned char* p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = (unsigned char)(v >> 8 * i), p[7 - i] = (unsigned char)(v >> 8 * i);
}
static void both16(unsigned char* p, unsigned v) { p[0] = p[3] = (unsigned char)v, p[1] = p[2] = (unsigned char)(v >> 8); }

static void iso_date(unsigned char* d, time_t t) {
    struct tm tm;
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    d[0] = (unsigned char)tm.tm_year, d[1] = (unsigned char)(tm.tm_mon + 1), d[2] = (unsigned char)tm.tm_mday;
    d[3] = (unsigned char)tm.tm_hour, d[4] = (unsigned char)tm.tm_min, d[5] = (unsigned char)tm.tm_sec, d[6] = 0;
}

/* The disc's name for a file or folder; 0 when it can have none (hidden, too long, not ASCII). */
static int disc_name(char* out, const char* name, int is_dir) {
    size_t n = strlen(name);
    if (n >= 2 && !strcmp(name + n - 2, ";1")) n -= 2;
    if (!n || name[0] == '.' || n > 30) return 0;
    for (size_t i = 0; i < n; ++i) {
        const unsigned char c = (unsigned char)name[i];
        if (c < 0x21 || c > 0x7E || c == ';' || c == '/' || c == '\\') return 0;
        out[i] = (char)toupper(c);
    }
    snprintf(out + n, 40 - n, "%s", is_dir ? "" : ";1");
    return 1;
}

static int by_name(const void* a, const void* b) { return strcmp(((const Node*)a)->name, ((const Node*)b)->name); }

static size_t record_len(const char* name) {
    const size_t n = strlen(name);
    return 33 + n + !(n & 1);
}

static void record(unsigned char* r, const Node* x, const char* name, size_t nl) {
    const size_t len = 33 + nl + !(nl & 1);
    memset(r, 0, len);
    r[0] = (unsigned char)len;
    both32(r + 2, x->lsn);
    both32(r + 10, x->is_dir ? x->secs * 2048u : (uint32_t)x->size);
    memcpy(r + 18, x->date, 7);
    r[25] = x->is_dir ? 2 : 0;
    both16(r + 28, 1);
    r[32] = (unsigned char)nl;
    memcpy(r + 33, name, nl);
}

/* The records of one directory: ".", "..", then its entries, none across a sector's end */
static uint32_t dir_bytes(const XsgDir* d, const Node* x, unsigned char* out) {
    uint32_t at = 0;
    for (int i = -2; i < x->count; ++i) {
        const Node* c = i == -2 ? x : i == -1 ? &d->n[x->parent] : &d->n[x->first + i];
        const char* name = i == -2 ? "\0" : i == -1 ? "\1" : c->name;
        const size_t nl = i < 0 ? 1 : strlen(name);
        const size_t len = i < 0 ? 34 : record_len(name);
        if (at / 2048 != (at + (uint32_t)len - 1) / 2048) at = (at / 2048 + 1) * 2048;
        if (out) record(out + at, c, name, nl);
        at += (uint32_t)len;
    }
    return at;
}

void xsg_dir_close(XsgDir* d) {
    if (!d) return;
    for (int i = 0; i < d->count; ++i) {
        if (d->n[i].fd >= 0) close(d->n[i].fd);
        free(d->n[i].path);
    }
    free(d->n);
    free(d->files);
    free(d->meta);
    free(d);
}

XsgDir* xsg_dir_open(const char* path, int* err) {
    XsgDir* d = (XsgDir*)calloc(1, sizeof *d);
    int cap = 64, rc = ENOMEM;
    if (!d || !(d->n = (Node*)calloc((size_t)cap, sizeof(Node)))) { free(d); *err = ENOMEM; return NULL; }
    struct stat st;
    if (stat(path, &st) != 0) { *err = errno; xsg_dir_close(d); return NULL; }
    Node* root = &d->n[0];
    root->path = strdup(path);
    root->is_dir = 1, root->fd = -1;
    iso_date(root->date, st.st_mtime);
    d->count = 1;
    int depth_end = 1, depth = 0;
    /* breadth first: each folder's entries go in one run, sorted by name */
    for (int at = 0; at < d->count; ++at) {
        if (at == depth_end) depth_end = d->count, ++depth;
        if (!d->n[at].is_dir) continue;
        if (depth >= DIR_MAX_DEPTH) { rc = ELOOP; goto fail; }
        DIR* dir = opendir(d->n[at].path);
        if (!dir) { rc = errno; goto fail; }
        d->n[at].first = d->count;
        struct dirent* e;
        while ((e = readdir(dir))) {
            char name[40], full[2048];
            snprintf(full, sizeof full, "%s/%s", d->n[at].path, e->d_name);
            if (stat(full, &st) != 0 || !(S_ISDIR(st.st_mode) || S_ISREG(st.st_mode)) ||
                !disc_name(name, e->d_name, S_ISDIR(st.st_mode)))
                continue;
            if (S_ISREG(st.st_mode) && (long long)st.st_size > 0xFFFFFFFFLL) { closedir(dir); rc = EFBIG; goto fail; }
            if (d->count == cap) {
                if (cap >= DIR_MAX_NODES) { closedir(dir); rc = E2BIG; goto fail; }
                Node* more = (Node*)realloc(d->n, sizeof(Node) * (size_t)cap * 2);
                if (!more) { closedir(dir); goto fail; }
                d->n = more;
                memset(d->n + cap, 0, sizeof(Node) * (size_t)cap);
                cap *= 2;
            }
            Node* x = &d->n[d->count++];
            snprintf(x->name, sizeof x->name, "%s", name);
            x->path = strdup(full);
            x->is_dir = S_ISDIR(st.st_mode);
            x->size = x->is_dir ? 0 : (long long)st.st_size;
            x->parent = at, x->fd = -1;
            iso_date(x->date, st.st_mtime);
            if (!x->path) { closedir(dir); goto fail; }
        }
        closedir(dir);
        d->n[at].count = d->count - d->n[at].first;
        qsort(d->n + d->n[at].first, (size_t)d->n[at].count, sizeof(Node), by_name);
        for (int i = d->n[at].first; i < d->count; ++i) d->n[i].parent = at;
    }
    int has_cnf = 0;
    for (int i = 0; i < d->n[0].count; ++i) has_cnf |= !strcmp(d->n[d->n[0].first + i].name, "SYSTEM.CNF;1");
    if (!has_cnf) { rc = ENOENT; goto fail; }
    uint32_t lsn = 18;
    for (int i = 0; i < d->count; ++i)
        if (d->n[i].is_dir) {
            d->n[i].lsn = lsn;
            d->n[i].secs = (dir_bytes(d, &d->n[i], NULL) + 2047) / 2048;
            lsn += d->n[i].secs;
        }
    d->meta_secs = lsn;
    if (!(d->files = (int*)malloc(sizeof(int) * (size_t)d->count))) goto fail;
    for (int i = 0; i < d->count; ++i)
        if (!d->n[i].is_dir) {
            d->files[d->nfiles++] = i;
            d->n[i].lsn = lsn;
            d->n[i].secs = (uint32_t)((d->n[i].size + 2047) / 2048);
            lsn += d->n[i].secs;
        }
    d->total_secs = lsn;
    d->meta = (unsigned char*)calloc(d->meta_secs, 2048);
    if (!d->meta) goto fail;
    for (int i = 0; i < d->count; ++i)
        if (d->n[i].is_dir) dir_bytes(d, &d->n[i], d->meta + (size_t)d->n[i].lsn * 2048);
    unsigned char* pvd = d->meta + 16 * 2048;
    pvd[0] = 1, memcpy(pvd + 1, "CD001", 5), pvd[6] = 1;
    memset(pvd + 8, ' ', 64);
    memcpy(pvd + 40, "XSG_FOLDER", 10);
    both32(pvd + 80, d->total_secs);
    both16(pvd + 120, 1), both16(pvd + 124, 1), both16(pvd + 128, 2048);
    record(pvd + 156, &d->n[0], "\0", 1);
    pvd[881] = 1;
    unsigned char* end = d->meta + 17 * 2048;
    end[0] = 255, memcpy(end + 1, "CD001", 5), end[6] = 1;
    return d;
fail:
    xsg_dir_close(d);
    *err = rc;
    return NULL;
}

long long xsg_dir_size(const XsgDir* d) { return d ? (long long)d->total_secs * 2048 : 0; }

static int file_fd(XsgDir* d, Node* x) {
    x->used = ++d->clock;
    if (x->fd >= 0) return x->fd;
    if (d->open >= DIR_OPEN_FILES) {         /* close the one read longest ago */
        Node* old = NULL;
        for (int i = 0; i < d->count; ++i)
            if (d->n[i].fd >= 0 && (!old || d->n[i].used < old->used)) old = &d->n[i];
        if (old) close(old->fd), old->fd = -1, --d->open;
    }
    x->fd = open(x->path, O_RDONLY | O_BINARY | O_CLOEXEC);
    if (x->fd >= 0) ++d->open;
    return x->fd;
}

/* The file holding sector lsn, or NULL */
static Node* file_at(XsgDir* d, uint32_t lsn) {
    int lo = 0, hi = d->nfiles - 1;
    Node* best = NULL;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        Node* x = &d->n[d->files[mid]];
        if (x->lsn <= lsn) best = x, lo = mid + 1;
        else hi = mid - 1;
    }
    return best && lsn < best->lsn + best->secs ? best : NULL;
}

int xsg_dir_read(XsgDir* d, long long off, void* buf, size_t n) {
    unsigned char* out = (unsigned char*)buf;
    while (n) {
        const uint32_t lsn = (uint32_t)(off / 2048);
        size_t k;
        if (lsn < d->meta_secs) {
            k = (size_t)((long long)d->meta_secs * 2048 - off);
            if (k > n) k = n;
            memcpy(out, d->meta + off, k);
        } else {
            Node* x = file_at(d, lsn);
            if (!x) return -1;
            const long long in = off - (long long)x->lsn * 2048, end = (long long)x->secs * 2048;
            k = (size_t)(end - in < (long long)n ? end - in : (long long)n);
            size_t data = in < x->size ? (size_t)(x->size - in < (long long)k ? x->size - in : (long long)k) : 0;
            const int fd = data ? file_fd(d, x) : 0;
            if (fd < 0 || (data && xsg_image_file_read(fd, in, out, data))) return -1;
            memset(out + data, 0, k - data);   /* the rest of its last sector */
        }
        out += k, off += (long long)k, n -= k;
    }
    return 0;
}
