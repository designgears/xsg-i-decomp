/* host_guard.c: [debug] ps2_guard (port/runtime/ps2_image.c, port/docs/X32.md).  The original program's image
 * lies at its PS2 addresses in the window, so a pointer the port forgot to translate reads stale bytes or writes
 * where nobody looks, and nothing faults.  The guard protects those pages; a fault on one writes a line (the PS2
 * address, read or write, the function and its callers), opens the page as far as that access needs and returns,
 * so one run lists every place.  Linux only: the fault's read/write bit is in the x86-64 ucontext. */
#include "host.h"

#if defined(__linux__) && defined(__x86_64__)
#include <dlfcn.h>
#include <execinfo.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>

enum { PAGE = 4096, LIMIT = 0x02000000 / PAGE };
static unsigned char guard_prot[LIMIT];   /* per page: 0 not guarded, else 1 + the protection now */

int x32h_ps2_guard(x32p lo, x32p hi, int prot)
{
    lo &= ~(PAGE - 1u);
    hi = (hi + PAGE - 1) & ~(PAGE - 1u);
    if (hi > LIMIT * (uint32_t)PAGE || lo >= hi) return -1;
    if (mprotect(x32_base + lo, hi - lo, prot ? PROT_READ : PROT_NONE)) return -1;
    memset(guard_prot + lo / PAGE, 1 + (prot ? PROT_READ : PROT_NONE), (hi - lo) / PAGE);
    return 0;
}

static int put_name(char *b, int n, int size, uintptr_t a)
{
    Dl_info d;
    if (dladdr((void *)a, &d) && d.dli_sname)
        return n + snprintf(b + n, (size_t)(size - n), " %s+0x%lx", d.dli_sname, (unsigned long)(a - (uintptr_t)d.dli_saddr));
    return n + snprintf(b + n, (size_t)(size - n), " 0x%lx", (unsigned long)a);
}

int host_guard_hit(uintptr_t off, void *uc)
{
    if (off >= LIMIT * (uint64_t)PAGE || !guard_prot[off / PAGE]) return 0;
    const greg_t *g = ((const ucontext_t *)uc)->uc_mcontext.gregs;
    const int wr = (g[REG_ERR] & 2) != 0, now = guard_prot[off / PAGE] - 1;
    if (wr ? now & PROT_WRITE : now & PROT_READ) return 0;   /* not the guard's doing */
    char b[512];
    int n = snprintf(b, sizeof b, "[ps2 guard] %s PS2 0x%08lx by", wr ? "write to" : "read of", (unsigned long)off);
    const uintptr_t pc = (uintptr_t)g[REG_RIP];
    void *fr[12];
    const int k = backtrace(fr, 12);
    int i = 0;
    while (i < k && (uintptr_t)fr[i] != pc) i++;   /* the frames above the signal are the handler's */
    if (i == k) n = put_name(b, n, sizeof b, pc);
    for (int j = i; j < k && j < i + 4 && n < (int)sizeof b - 80; j++) n = put_name(b, n, sizeof b, (uintptr_t)fr[j]);
    n += snprintf(b + n, sizeof b - (size_t)n, " (last indirect call 0x%08x)\n", x32_lasttok);
    (void)!write(2, b, (size_t)n);
    const int prot = wr ? PROT_READ | PROT_WRITE : PROT_READ;
    mprotect(x32_base + (off & ~(uintptr_t)(PAGE - 1)), PAGE, prot);
    guard_prot[off / PAGE] = (unsigned char)(1 + prot);
    return 1;
}
#else
int x32h_ps2_guard(x32p lo, x32p hi, int prot)
{
    (void)lo, (void)hi, (void)prot;
    return -1;
}

int host_guard_hit(uintptr_t off, void *uc)
{
    (void)off, (void)uc;
    return 0;
}
#endif
