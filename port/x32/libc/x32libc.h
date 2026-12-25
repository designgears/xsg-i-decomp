/* x32libc.h: what the pieces of the x32 libc (port/x32/libc) share.
 *
 * The x32 libc is the C library of the x32 world: the game, the runtime
 * and these files are compiled against the i386 glibc headers, so its
 * functions have glibc's names and i386 structure layouts; it does the
 * system's work through the host layer (port/x32/host, x32abi.h).  See
 * port/docs/X32.md. */
#ifndef X32LIBC_H
#define X32LIBC_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#define X32_WORLD 1
#include "../host/x32abi.h"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

/* a host call's result: < 0 means it failed and has set errno */
#define X32_RET(x) ((x) < 0 ? -1 : (x))

/* stdio: write everything buffered (exit, fflush(NULL)) */
void x32_stdio_flush_all(void);

/* printf's core: out(c, ctx) for each character; returns the count */
int x32_vformat(void (*out)(const char *s, size_t n, void *ctx), void *ctx, const char *fmt, __builtin_va_list ap);

/* the environment (copied into the window by the host) */
extern char **environ;

#endif
