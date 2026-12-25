/* host_heap.c: malloc for the x32 world in the window's heap range, and the ranges of W_MAPS for
 * mappings and stacks (port/docs/X32.md).  The same on every host: it only asks host_commit for
 * memory, host_decommit and host_discard to give it back. */
#include "host.h"

#include <string.h>

/* ---- W_MAPS ------------------------------------------------------------------------- */
/* W_MAPS: a bump pointer and a first-fit list of freed ranges */
static pthread_mutex_t region_mu = PTHREAD_MUTEX_INITIALIZER;
static uint32_t region_top = W_MAPS;
static struct { uint32_t off, len; } region_free[512];
static int region_nfree;

uint32_t host_region_alloc(uint32_t len)
{
    len = (len + 0xffff) & ~0xffffu;
    pthread_mutex_lock(&region_mu);
    uint32_t r = 0;
    for (int i = 0; i < region_nfree; i++)
        if (region_free[i].len >= len) {
            r = region_free[i].off;
            region_free[i].off += len;
            region_free[i].len -= len;
            if (!region_free[i].len)
                region_free[i] = region_free[--region_nfree];
            break;
        }
    if (!r && (uint64_t)region_top + len <= W_MAPS_END) {
        r = region_top;
        region_top += len;
    }
    pthread_mutex_unlock(&region_mu);
    return r;
}

void host_region_free(uint32_t off, uint32_t len)
{
    len = (len + 0xffff) & ~0xffffu;
    host_decommit(off, len);
    pthread_mutex_lock(&region_mu);
    if (region_nfree < 512)
        region_free[region_nfree++] = (typeof(region_free[0])){off, len};
    pthread_mutex_unlock(&region_mu);
}

/* ---- malloc ------------------------------------------------------------------------- */
/* Blocks in W_HEAP.  Every block has a 16-byte header before it:
 * word 0 the size class (< NCLASS), LARGE (word 1: its length in bytes,
 * header included) or ALIGNED (word 1: the block it lies in).  Small blocks
 * come from runs of their class; large ones are page runs, first fit. */
#define HDR 16u
#define LARGE 0xFFFFFFFFu
#define ALIGNED 0xFFFFFFFEu
#define NCLASS 96
#define SMALL_MAX 65536u
static uint32_t cls_size[NCLASS], ncls;
static uint32_t cls_free[NCLASS];
static uint32_t heap_top = W_HEAP, heap_committed = W_HEAP;
static struct { uint32_t off, len; } big_free[4096];
static int nbig;
static pthread_mutex_t heap_mu = PTHREAD_MUTEX_INITIALIZER;

void host_heap_init(void)
{
    uint32_t s = 16;
    while (s <= SMALL_MAX && ncls < NCLASS) {
        cls_size[ncls++] = s;
        s = s < 1024 ? s + 16 : ((s + s / 4 + 63) & ~63u);
    }
}

static uint32_t cls_of(uint32_t n)
{
    uint32_t lo = 0, hi = ncls - 1;
    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;
        if (cls_size[m] >= n) hi = m; else lo = m + 1;
    }
    return lo;
}

static uint32_t heap_bump(uint32_t len)  /* page-aligned len */
{
    if ((uint64_t)heap_top + len > W_HEAP_END)
        return 0;
    uint32_t r = heap_top;
    heap_top += len;
    while (heap_top > heap_committed) {
        uint32_t step = 16u << 20;
        if (heap_committed + step > W_HEAP_END) step = W_HEAP_END - heap_committed;
        if (host_commit(heap_committed, step))
            host_fatal("out of memory (heap at 0x%08x)", heap_committed);
        heap_committed += step;
    }
    return r;
}

static uint32_t big_alloc(uint32_t len)
{
    for (int i = 0; i < nbig; i++)
        if (big_free[i].len >= len) {
            uint32_t r = big_free[i].off;
            big_free[i].off += len;
            big_free[i].len -= len;
            if (!big_free[i].len) {
                memmove(&big_free[i], &big_free[i + 1], (nbig - i - 1) * sizeof big_free[0]);
                nbig--;
            }
            return r;
        }
    return heap_bump(len);
}

static void big_release(uint32_t off, uint32_t len)
{
    int i = 0;
    while (i < nbig && big_free[i].off < off) i++;
    if (i > 0 && big_free[i - 1].off + big_free[i - 1].len == off) {
        big_free[i - 1].len += len;
        if (i < nbig && off + len == big_free[i].off) {
            big_free[i - 1].len += big_free[i].len;
            memmove(&big_free[i], &big_free[i + 1], (nbig - i - 1) * sizeof big_free[0]);
            nbig--;
        }
    } else if (i < nbig && off + len == big_free[i].off) {
        big_free[i].off = off;
        big_free[i].len += len;
    } else if (nbig < 4096) {
        memmove(&big_free[i + 1], &big_free[i], (nbig - i) * sizeof big_free[0]);
        big_free[i].off = off;
        big_free[i].len = len;
        nbig++;
    }
    if (len >= (1u << 20))
        host_discard(off, len);
}

static uint32_t heap_alloc_locked(uint32_t n)
{
    if (n == 0) n = 1;
    /* The largest class lies below SMALL_MAX: anything bigger is a page run, or cls_of would hand out a block too small. */
    if (n <= cls_size[ncls - 1] - HDR) {
        uint32_t c = cls_of(n + HDR);
        uint32_t b = cls_free[c];
        if (b) {
            cls_free[c] = *(uint32_t *)P(b + HDR);
        } else {
            uint32_t sz = cls_size[c], run = sz <= 4096 ? 65536 : sz * 8;
            uint32_t r = big_alloc(run);
            if (!r) return 0;
            for (uint32_t o = sz; o + sz <= run; o += sz) {   /* the rest onto the free list */
                *(uint32_t *)P(r + o) = c;
                *(uint32_t *)P(r + o + HDR) = cls_free[c];
                cls_free[c] = r + o;
            }
            b = r;
        }
        *(uint32_t *)P(b) = c;
        return b + HDR;
    }
    if (n > 0xF0000000u) return 0;
    uint32_t len = (n + HDR + 4095) & ~4095u;
    uint32_t b = big_alloc(len);
    if (!b) return 0;
    ((uint32_t *)P(b))[0] = LARGE;
    ((uint32_t *)P(b))[1] = len;
    return b + HDR;
}

static uint32_t block_of(uint32_t p) { return ((uint32_t *)P(p - HDR))[0] == ALIGNED ? ((uint32_t *)P(p - HDR))[1] : p; }

static uint32_t usable(uint32_t p)
{
    uint32_t *h = P(p - HDR);
    if (h[0] == ALIGNED) {
        uint32_t b = h[1];
        return usable(b) - (p - b);
    }
    return h[0] == LARGE ? h[1] - HDR : cls_size[h[0]] - HDR;
}

static void heap_free_locked(uint32_t p)
{
    p = block_of(p);
    uint32_t *h = P(p - HDR);
    if (h[0] == LARGE) {
        big_release(p - HDR, h[1]);
        return;
    }
    if (h[0] >= ncls)
        host_fatal("free of a bad pointer 0x%08x", p);
    *(uint32_t *)P(p) = cls_free[h[0]];
    cls_free[h[0]] = p - HDR;
}

x32p x32h_malloc(uint32_t n)
{
    pthread_mutex_lock(&heap_mu);
    uint32_t r = heap_alloc_locked(n);
    pthread_mutex_unlock(&heap_mu);
    if (!r) host_set_errno(12);
    return r;
}

x32p x32h_calloc(uint32_t n, uint32_t size)
{
    uint64_t t = (uint64_t)n * size;
    if (t > 0xF0000000u) {
        host_set_errno(12);
        return 0;
    }
    uint32_t r = x32h_malloc((uint32_t)t);
    if (r) memset(P(r), 0, t);
    return r;
}

void x32h_free(x32p p)
{
    if (!p) return;
    pthread_mutex_lock(&heap_mu);
    heap_free_locked(p);
    pthread_mutex_unlock(&heap_mu);
}

x32p x32h_realloc(x32p p, uint32_t n)
{
    if (!p) return x32h_malloc(n);
    if (!n) {
        x32h_free(p);
        return 0;
    }
    uint32_t have = usable(p);
    if (n <= have && n >= have / 2) return p;
    uint32_t r = x32h_malloc(n);
    if (!r) return 0;
    memcpy(P(r), P(p), n < have ? n : have);
    x32h_free(p);
    return r;
}

x32p x32h_memalign(uint32_t align, uint32_t n)
{
    if (align <= 16) return x32h_malloc(n);
    if (align & (align - 1)) {
        host_set_errno(22);
        return 0;
    }
    uint32_t b = x32h_malloc(n + align + HDR);
    if (!b) return 0;
    uint32_t p = (b + HDR + align - 1) & ~(align - 1);
    ((uint32_t *)P(p - HDR))[0] = ALIGNED;
    ((uint32_t *)P(p - HDR))[1] = b;
    return p;
}
