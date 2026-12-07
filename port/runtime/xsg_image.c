/* Disc image reader: plain file or DVD CHD (xsg_image.h). */
#include "xsg_image.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <libchdr/chd.h>

#ifdef _WIN32
#include <io.h>
#endif

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

/* Recently decompressed hunks (chdman's DVD default is 2 sectors a hunk; the game reads runs of
   sectors, and a file streamed in small pieces re-reads the same hunk). */
#define XSG_IMG_CACHE 16

struct XsgImage {
    int fd;                 /* plain file, or -1 */
    chd_file* chd;
    long long size;
    uint32_t hunk;          /* CHD bytes per hunk */
    pthread_mutex_t lock;   /* the CHD and its cache */
    struct {
        uint32_t num;       /* hunk number held, UINT32_MAX: empty */
        uint32_t age;
        uint8_t* data;
    } cache[XSG_IMG_CACHE];
    uint32_t clock;
};

static int is_chd(const char* path) {
    int fd = open(path, O_RDONLY | O_BINARY | O_CLOEXEC);
    if (fd < 0) return 0;
    char magic[8];
    const int ok = read(fd, magic, 8) == 8 && !memcmp(magic, "MComprHD", 8);
    close(fd);
    return ok;
}

XsgImage* xsg_image_open(const char* path, int* err) {
    int dummy;
    if (!err) err = &dummy;
    *err = 0;
    XsgImage* im = (XsgImage*)calloc(1, sizeof *im);
    if (!im) { *err = ENOMEM; return NULL; }
    im->fd = -1;
    pthread_mutex_init(&im->lock, NULL);
    if (is_chd(path)) {
        if (chd_open(path, CHD_OPEN_READ, NULL, &im->chd) != CHDERR_NONE) { *err = EIO; goto fail; }
        const chd_header* h = chd_get_header(im->chd);
        /* createdvd: 2048-byte units, no CD frame (createcd's 2448-byte units hold raw CD sectors) */
        if (!h || !h->hunkbytes || (h->unitbytes && h->unitbytes != 2048) || h->hunkbytes % 2048) { *err = EINVAL; goto fail; }
        im->size = (long long)h->logicalbytes;
        im->hunk = h->hunkbytes;
        for (int i = 0; i < XSG_IMG_CACHE; ++i) {
            im->cache[i].num = UINT32_MAX;
            im->cache[i].data = (uint8_t*)malloc(im->hunk);
            if (!im->cache[i].data) { *err = ENOMEM; goto fail; }
        }
        return im;
    }
    im->fd = open(path, O_RDONLY | O_BINARY | O_CLOEXEC);
    if (im->fd < 0) { *err = errno; goto fail; }
    struct stat st;
    if (fstat(im->fd, &st) != 0) { *err = errno; goto fail; }
    im->size = (long long)st.st_size;
    return im;
fail:
    xsg_image_close(im);
    return NULL;
}

/* The cached copy of hunk `num` (lock held), or NULL. */
static const uint8_t* hunk_of(XsgImage* im, uint32_t num) {
    int victim = 0;
    for (int i = 0; i < XSG_IMG_CACHE; ++i) {
        if (im->cache[i].num == num) { im->cache[i].age = ++im->clock; return im->cache[i].data; }
        if (im->cache[i].age < im->cache[victim].age) victim = i;
    }
    if (chd_read(im->chd, num, im->cache[victim].data) != CHDERR_NONE) {
        im->cache[victim].num = UINT32_MAX;
        return NULL;
    }
    im->cache[victim].num = num;
    im->cache[victim].age = ++im->clock;
    return im->cache[victim].data;
}

int xsg_image_read(XsgImage* im, long long off, void* buf, size_t n) {
    if (!im || off < 0 || off + (long long)n > im->size) return -1;
    if (im->fd >= 0) {
#ifdef _WIN32
        /* no pread: seek + read under the lock */
        pthread_mutex_lock(&im->lock);
        int rc = _lseeki64(im->fd, off, SEEK_SET) == off ? 0 : -1;
        for (size_t got = 0; !rc && got < n;) {
            const int r = _read(im->fd, (char*)buf + got, (unsigned)(n - got > (1u << 30) ? (1u << 30) : n - got));
            if (r <= 0) rc = -1;
            else got += (size_t)r;
        }
        pthread_mutex_unlock(&im->lock);
        return rc;
#else
        size_t got = 0;
        while (got < n) {
            const ssize_t r = pread(im->fd, (char*)buf + got, n - got, (off_t)(off + (long long)got));
            if (r <= 0) return -1;
            got += (size_t)r;
        }
        return 0;
#endif
    }
    pthread_mutex_lock(&im->lock);
    int rc = 0;
    for (size_t got = 0; got < n;) {
        const long long at = off + (long long)got;
        const uint32_t num = (uint32_t)(at / im->hunk), in = (uint32_t)(at % im->hunk);
        size_t k = im->hunk - in;
        if (k > n - got) k = n - got;
        const uint8_t* h = hunk_of(im, num);
        if (!h) { rc = -1; break; }
        memcpy((char*)buf + got, h + in, k);
        got += k;
    }
    pthread_mutex_unlock(&im->lock);
    return rc;
}

long long xsg_image_size(const XsgImage* im) { return im ? im->size : 0; }
int xsg_image_is_chd(const XsgImage* im) { return im && im->chd; }

void xsg_image_close(XsgImage* im) {
    if (!im) return;
    if (im->fd >= 0) close(im->fd);
    if (im->chd) chd_close(im->chd);
    for (int i = 0; i < XSG_IMG_CACHE; ++i) free(im->cache[i].data);
    pthread_mutex_destroy(&im->lock);
    free(im);
}
