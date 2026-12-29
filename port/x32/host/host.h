/* host.h: the native host layer's own declarations (port/docs/X32.md). */
#ifndef X32_HOST_H
#define X32_HOST_H

#define _GNU_SOURCE
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#include "x32abi.h"

/* The window: 4 GB the x32 world sees as its whole address space; an x32
 * pointer is an offset into it.  What lies where (offsets): */
#define W_TOKENS 0x04000000u    /* function tokens (x32 link), never mapped */
#define W_TOKENS_END 0x08000000u
#define W_IMAGE 0x08000000u     /* the program's data (x32 link) */
#define W_HEAP 0x40000000u      /* malloc */
#define W_HEAP_END 0x70000000u
#define W_MAPS 0x80000000u      /* mmap without an address, thread stacks */
#define W_MAPS_END 0xF0000000u
/* below W_IMAGE, 0x10000000..0x40000000 and 0x70000000..0x80000000: the
 * PS2's ranges, which the runtime maps itself at their addresses */

extern char *x32_base;
extern __thread uint32_t x32_sp;  /* the shadow stack pointer of this thread (x32 lower) */
extern uint32_t x32_lasttok;
extern void *x32_fntab[];
extern const uint32_t x32_nfn;
extern int host_argc;     /* main's, for /proc/self/cmdline where there is no /proc (host_sys.c) */
extern char **host_argv;

/* a range the host hands out itself (the program's data, malloc, the region allocator): no fixed mmap may take it */
static inline int host_range_owned(uint32_t a, uint32_t len)
{
    uint64_t e = (uint64_t)a + len;
    return (a < 0x10000000u && e > W_IMAGE) || (a < W_HEAP_END && e > W_HEAP) || (a < W_MAPS_END && e > W_MAPS);
}

#define P(off) ((void *)(x32_base + (uint32_t)(off)))
#define OFF(p) ((uint32_t)((char *)(p) - x32_base))

void host_fatal(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));

/* the native code of an x32 function pointer */
static inline void *x32_fn(uint32_t tok)
{
    uint32_t i = (tok - W_TOKENS) >> 4;
    if ((tok & 15) || i >= x32_nfn)
        host_fatal("call through a bad function pointer 0x%08x", tok);
    return x32_fntab[i];
}

/* errno: from the native errno after a failed call */
int host_errno_from_native(int e);
int host_fail(void);                 /* sets the x32 errno from errno, returns -1 */
static inline int host_ret(int r) { return r < 0 ? host_fail() : r; }
void host_set_errno(int linux_errno);

/* window ranges for mappings and stacks (W_MAPS) */
uint32_t host_region_alloc(uint32_t len);
void host_region_free(uint32_t off, uint32_t len);
int host_commit(uint32_t off, uint32_t len);   /* make [off, off+len) read/write memory */
void host_decommit(uint32_t off, uint32_t len);  /* back to reserved */
void host_discard(uint32_t off, uint32_t len);   /* committed still, but the contents may go */
void host_heap_init(void);                       /* host_heap.c: before the first x32h_malloc */

/* threads */
struct host_thread {
    uint32_t tid;
    uint32_t errno_off;            /* the thread's errno, in the window */
    uint32_t stack_off, stack_len; /* its shadow stack */
    uint32_t start, arg, ret;
    int detached, done;
#ifdef _WIN32
    void *native;                  /* its thread's HANDLE (host_win_thread.c) */
#else
    pthread_t native;
#endif
};
extern __thread struct host_thread *host_self;
void host_threads_init(void);       /* the main thread */
#ifdef __APPLE__
int host_stack_of(uintptr_t sp, uintptr_t *lo, uintptr_t *hi);   /* the native stack holding sp */
#endif
int host_guard_hit(uintptr_t off, void *uc);   /* host_guard.c: 1 when a fault at window offset off was the guard's */

/* strings from the x32 world */
static inline const char *S(x32p p) { return p ? (const char *)P(p) : NULL; }

#endif
