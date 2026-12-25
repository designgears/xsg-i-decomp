/* host_core.c: the start of the process, the window, memory, errno and
 * processes (port/docs/X32.md). */
#include "host.h"

#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_vm.h>
#define XSYM(n) "_" n
#else
#define XSYM(n) n
#endif

extern char **environ;

char *x32_base;
__thread uint32_t x32_sp;
uint32_t x32_lasttok;
__thread struct host_thread *host_self;

extern const uint8_t x32_image[];
extern const uint32_t x32_image_size, x32_image_end;
extern void x32_ctors(void) __asm__(XSYM("F.main.x32_ctors"));
extern uint32_t x32_main(uint32_t argc, uint32_t argv) __asm__(XSYM("F.main.main"));
extern void x32_exit(uint32_t code) __asm__(XSYM("F.main.exit"));

void host_fatal(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "xsg (x32): ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    abort();
}

void x32_bad_call(void)
{
    host_fatal("call through a bad function pointer 0x%08x", x32_lasttok);
}

/* ---- errno ---------------------------------------------------------------------- */
int host_errno_from_native(int e)
{
    switch (e) {   /* the native number -> Linux's (the same numbers on Linux) */
    case EPERM: return 1; case ENOENT: return 2; case ESRCH: return 3; case EINTR: return 4;
    case EIO: return 5; case ENXIO: return 6; case E2BIG: return 7; case ENOEXEC: return 8;
    case EBADF: return 9; case ECHILD: return 10; case EAGAIN: return 11; case ENOMEM: return 12;
    case EACCES: return 13; case EFAULT: return 14; case EBUSY: return 16; case EEXIST: return 17;
    case EXDEV: return 18; case ENODEV: return 19; case ENOTDIR: return 20; case EISDIR: return 21;
    case EINVAL: return 22; case ENFILE: return 23; case EMFILE: return 24; case ENOTTY: return 25;
    case EFBIG: return 27; case ENOSPC: return 28; case ESPIPE: return 29; case EROFS: return 30;
    case EMLINK: return 31; case EPIPE: return 32; case EDOM: return 33; case ERANGE: return 34;
    case EDEADLK: return 35; case ENAMETOOLONG: return 36; case ENOSYS: return 38;
    case ENOTEMPTY: return 39; case ELOOP: return 40; case ENOTSOCK: return 88;
    case EOPNOTSUPP: return 95; case EAFNOSUPPORT: return 97; case EADDRINUSE: return 98;
    case EADDRNOTAVAIL: return 99; case ENETUNREACH: return 101; case ECONNABORTED: return 103;
    case ECONNRESET: return 104; case ENOBUFS: return 105; case EISCONN: return 106;
    case ENOTCONN: return 107; case ETIMEDOUT: return 110; case ECONNREFUSED: return 111;
    case EALREADY: return 114; case EINPROGRESS: return 115;
    default: return e;
    }
}

static int errno_to_native(int e)
{
#ifdef __APPLE__
    for (int n = 1; n < 256; n++)
        if (host_errno_from_native(n) == e)
            return n;
#endif
    return e;
}

void host_set_errno(int linux_errno)
{
    if (host_self)
        *(int32_t *)P(host_self->errno_off) = linux_errno;
}

int host_fail(void)
{
    host_set_errno(host_errno_from_native(errno));
    return -1;
}

x32p x32h_errno_location(void) { return host_self->errno_off; }

x32p x32h_strerror(int e)
{
    static uint32_t cache[256];
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    if (e < 0 || e > 255)
        e = 0;
    pthread_mutex_lock(&mu);
    if (!cache[e]) {
        const char *s = strerror(errno_to_native(e));
        uint32_t n = (uint32_t)strlen(s) + 1;
        cache[e] = x32h_malloc(n);
        memcpy(P(cache[e]), s, n);
    }
    pthread_mutex_unlock(&mu);
    return cache[e];
}

/* ---- the window ----------------------------------------------------------------- */
#define GUARD_BELOW (2ull << 30)  /* x32 lower adds signed offsets to a pointer */
#define GUARD_ABOVE (4ull << 30)

static void reserve_window(void)
{
    size_t len = GUARD_BELOW + (4ull << 30) + GUARD_ABOVE;
    int fl = MAP_PRIVATE | MAP_ANON;
#ifdef MAP_NORESERVE
    fl |= MAP_NORESERVE;
#endif
    char *r = mmap(NULL, len, PROT_NONE, fl, -1, 0);
    if (r == MAP_FAILED)
        host_fatal("cannot reserve the 4 GB window: %s", strerror(errno));
    x32_base = r + GUARD_BELOW;
}

static void *wfix(uint32_t off, uint32_t len, int prot, int flags, int fd, off_t fo)
{
    return mmap(x32_base + off, len, prot, flags | MAP_FIXED, fd, fo);
}

int host_commit(uint32_t off, uint32_t len)
{
    return wfix(off, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0) == MAP_FAILED ? -1 : 0;
}

void host_decommit(uint32_t off, uint32_t len)
{
    int fl = MAP_PRIVATE | MAP_ANON;
#ifdef MAP_NORESERVE
    fl |= MAP_NORESERVE;
#endif
    wfix(off, len, PROT_NONE, fl, -1, 0);
}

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

/* ---- mmap ------------------------------------------------------------------------- */
#define L_MAP_SHARED 0x01
#define L_MAP_PRIVATE 0x02
#define L_MAP_FIXED 0x10
#define L_MAP_ANONYMOUS 0x20
#define L_MAP_FIXED_NOREPLACE 0x100000

static int prot_native(int p) { return p & (PROT_READ | PROT_WRITE | PROT_EXEC); }

x32p x32h_mmap(x32p addr, uint32_t len, int prot, int flags, int fd, int64_t off)
{
    int nf = (flags & L_MAP_SHARED ? MAP_SHARED : MAP_PRIVATE) | (flags & L_MAP_ANONYMOUS ? MAP_ANON : 0);
    uint32_t a = addr;
    int fixed = flags & (L_MAP_FIXED | L_MAP_FIXED_NOREPLACE);
    if (!fixed || !a) {
        a = host_region_alloc(len);
        if (!a) {
            host_set_errno(12);
            return (x32p)-1;
        }
    }
    if ((uint64_t)a + len > (1ull << 32) || (a < W_IMAGE && a + len > W_TOKENS)) {
        host_set_errno(22);
        return (x32p)-1;
    }
    if (wfix(a, len, prot_native(prot), nf, flags & L_MAP_ANONYMOUS ? -1 : fd, (off_t)off) == MAP_FAILED) {
        int e = errno;
        if (!fixed || !addr)
            host_region_free(a, len);
        errno = e;
        host_fail();
        return (x32p)-1;
    }
    return a;
}

int x32h_munmap(x32p addr, uint32_t len)
{
    if (addr >= W_MAPS && addr < W_MAPS_END)
        host_region_free(addr, len);
    else
        host_decommit(addr, len);
    return 0;
}

int x32h_mprotect(x32p addr, uint32_t len, int prot)
{
    return host_ret(mprotect(x32_base + addr, len, prot_native(prot)));
}

int x32h_memfd_create(x32p name, unsigned flags)
{
#ifdef __APPLE__
    char nm[64];
    static int seq;
    snprintf(nm, sizeof nm, "/xsg-%d-%d", (int)getpid(), __sync_add_and_fetch(&seq, 1));
    int fd = shm_open(nm, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd >= 0)
        shm_unlink(nm);
    if (fd >= 0 && (flags & 1))
        fcntl(fd, F_SETFD, FD_CLOEXEC);
    return host_ret(fd);
#else
    return host_ret(memfd_create(S(name), flags));
#endif
}

int x32h_mem_read(x32p dst, x32p src, uint32_t n)
{
#ifdef __APPLE__
    mach_vm_size_t got = 0;
    return mach_vm_read_overwrite(mach_task_self(), (mach_vm_address_t)(x32_base + src), n,
                                  (mach_vm_address_t)(x32_base + dst), &got) == KERN_SUCCESS && got == n;
#else
    struct iovec l = {x32_base + dst, n}, r = {x32_base + src, n};
    return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == (ssize_t)n;
#endif
}

int x32h_mem_write(x32p dst, x32p src, uint32_t n)
{
#ifdef __APPLE__
    return mach_vm_write(mach_task_self(), (mach_vm_address_t)(x32_base + dst),
                         (vm_offset_t)(x32_base + src), n) == KERN_SUCCESS;
#else
    struct iovec l = {x32_base + src, n}, r = {x32_base + dst, n};
    return process_vm_writev(getpid(), &l, 1, &r, 1, 0) == (ssize_t)n;
#endif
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

static void heap_init(void)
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
        madvise(x32_base + off, len, MADV_DONTNEED);
}

static uint32_t heap_alloc_locked(uint32_t n)
{
    if (n == 0) n = 1;
    if (n <= SMALL_MAX - HDR) {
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

/* ---- processes ------------------------------------------------------------------------- */
void x32h_exit(int code) { exit(code); }
void x32h_abort(void) { abort(); }
int x32h_getpid(void) { return getpid(); }

static int sig_native(int s)
{
#ifdef __APPLE__
    switch (s) {
    case 10: return SIGUSR1; case 12: return SIGUSR2; case 17: return SIGCHLD; case 18: return SIGCONT;
    case 19: return SIGSTOP; case 20: return SIGTSTP; case 7: return SIGBUS; case 23: return SIGURG;
    }
#endif
    return s;
}

int x32h_kill(int pid, int sig) { return host_ret(kill(pid, sig_native(sig))); }

/* signals: x32 handlers for the ones the runtime asks for (SIGALRM, the
 * [debug] timeout); a fault's handler is only noted, fault_report calls it */
static uint32_t sig_handler[65];

static void on_signal(int nsig)
{
    for (int s = 1; s < 65; s++) {
        if (sig_native(s) != nsig || sig_handler[s] <= 1) continue;
        int e = errno;
        uint32_t sp = x32_sp;
        x32_sp = (sp - 0x10000) & ~15u;   /* below whatever the interrupted code was building */
        ((void (*)(uint32_t, uint32_t, uint32_t))x32_fn(sig_handler[s]))((uint32_t)s, 0, 0);
        x32_sp = sp;
        errno = e;
        return;
    }
}

static int is_fault(int s) { return s == 4 || s == 5 || s == 7 || s == 8 || s == 11; }

int x32h_signal(int sig, x32p handler, int siginfo)
{
    (void)siginfo;
    if (sig < 1 || sig > 64) { host_set_errno(22); return -1; }
    sig_handler[sig] = handler;
    if (is_fault(sig)) return 0;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = handler == 0 ? SIG_DFL : handler == 1 ? SIG_IGN : on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    return host_ret(sigaction(sig_native(sig), &sa, NULL));
}

int x32h_raise(int sig)
{
    if (sig == 6) x32h_abort();
    return host_ret(raise(sig_native(sig)));
}

unsigned x32h_alarm(unsigned s) { return alarm(s); }

void x32h_backtrace_fd(int fd)
{
    void *bt[64];
    backtrace_symbols_fd(bt, backtrace(bt, 64), fd);
}

/* a fault: where, in native code and in the window; then the game's own report (host_main.c on_fault: the
 * frame, the overlay, into the log file) if it set one, else the native stack here; then the default action */
static void fault_report(int sig, siginfo_t *si, void *uc)
{
    (void)uc;
    static volatile sig_atomic_t in_report;
    char b[256];
    uintptr_t a = (uintptr_t)si->si_addr, base = (uintptr_t)x32_base;
    int n, in_window = a >= base - (2ull << 30) && a < base + (8ull << 30);
    if (in_window)
        n = snprintf(b, sizeof b, "xsg (x32): signal %d at window offset %+lld (last indirect call 0x%08x)\n",
                     sig, (long long)(a - base), x32_lasttok);
    else
        n = snprintf(b, sizeof b, "xsg (x32): signal %d at native address %p (last indirect call 0x%08x)\n",
                     sig, si->si_addr, x32_lasttok);
    (void)!write(2, b, (size_t)n);
    int s = 1;
    while (s < 65 && (sig_native(s) != sig || !is_fault(s))) s++;
    uint32_t sp = x32_sp;
    if (s < 65 && sig_handler[s] > 1 && sp && !in_report) {
        in_report = 1;
        /* i386 siginfo_t (128 bytes, si_addr at 12, 0 outside the window), a zero ucontext_t, below the frame */
        uint32_t info = ((sp - 0x10000) & ~15u) - 1024;
        memset(P(info), 0, 1024);
        *(int32_t *)P(info) = s;
        *(uint32_t *)P(info + 12) = in_window ? (uint32_t)(a - base) : 0;
        x32_sp = info;
        ((void (*)(uint32_t, uint32_t, uint32_t))x32_fn(sig_handler[s]))((uint32_t)s, info, info + 128);
        x32_sp = sp;
    } else {
        x32h_backtrace_fd(2);
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

static void fault_init(void)
{
    static char alt[65536];
    stack_t ss = {.ss_sp = alt, .ss_size = sizeof alt};
    sigaltstack(&ss, NULL);
    void *prime[2];
    backtrace(prime, 2);   /* loads the unwinder now, not in the handler */
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = fault_report;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP};
    for (size_t i = 0; i < sizeof sigs / sizeof *sigs; i++) sigaction(sigs[i], &sa, NULL);
}

int x32h_waitpid(int pid, x32p status, int options)
{
    int st = 0;
    int r = waitpid(pid, &st, options & 1 ? WNOHANG : 0);
    if (r < 0) return host_fail();
    if (status) *(int32_t *)P(status) = st;
    return r;
}

static char **native_strings(uint32_t arr)
{
    uint32_t *a = P(arr);
    int n = 0;
    while (a[n]) n++;
    char **v = calloc(n + 1, sizeof *v);
    for (int i = 0; i < n; i++) v[i] = (char *)P(a[i]);
    return v;
}

int x32h_spawn(x32p pid, x32p path, x32p actions, int nactions, x32p argv, x32p envp)
{
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    for (int i = 0; i < nactions; i++) {
        int32_t *p = P(actions + 8 * i);
        posix_spawn_file_actions_adddup2(&fa, p[0], p[1]);
    }
    char **av = native_strings(argv), **ev = envp ? native_strings(envp) : environ;
    pid_t child;
    int r = posix_spawn(&child, S(path), &fa, NULL, av, ev);
    posix_spawn_file_actions_destroy(&fa);
    free(av);
    if (envp) free(ev);
    if (r) {   /* posix_spawn (port/x32/libc) reads -1 and errno, as from every other call */
        host_set_errno(host_errno_from_native(r));
        return -1;
    }
    if (pid) *(int32_t *)P(pid) = child;
    return 0;
}

int x32h_execv(x32p path, x32p argv)
{
    char **av = native_strings(argv);
    execv(S(path), av);
    free(av);
    return host_fail();
}

static uint32_t env_off;
x32p x32h_environ(void) { return env_off; }

int x32h_hardware_concurrency(void)
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
}

void x32h_write_stderr(x32p s, uint32_t n) { (void)!write(2, P(s), n); }

/* ---- formatting ---------------------------------------------------------------------- */
int x32h_fmt_double(x32p buf, uint32_t n, x32p spec, double v)
{
    char f[64];
    const char *s = S(spec);
    size_t j = 0;
    for (size_t i = 0; s[i] && j < sizeof f - 1; i++)
        if (s[i] != 'l' && s[i] != 'L' && s[i] != 'q')
            f[j++] = s[i];
    f[j] = 0;
    return snprintf(buf ? (char *)P(buf) : NULL, n, f, v);
}

double x32h_strtod(x32p s, x32p end)
{
    char *e;
    double d = strtod(S(s), &e);
    if (end) *(uint32_t *)P(end) = OFF(e);
    return d;
}

/* ---- start --------------------------------------------------------------------------------- */
static uint32_t copy_str(const char *s)
{
    uint32_t n = (uint32_t)strlen(s) + 1, r = x32h_malloc(n);
    memcpy(P(r), s, n);
    return r;
}

int main(int argc, char **argv)
{
    reserve_window();
    if (host_commit(W_IMAGE, x32_image_end - W_IMAGE))
        host_fatal("cannot map the data image: %s", strerror(errno));
    memcpy(P(W_IMAGE), x32_image, x32_image_size);
    heap_init();
    host_threads_init();
    signal(SIGPIPE, SIG_IGN);
    fault_init();

    uint32_t av = x32h_malloc(4 * (argc + 1));
    for (int i = 0; i < argc; i++) ((uint32_t *)P(av))[i] = copy_str(argv[i]);
    ((uint32_t *)P(av))[argc] = 0;
#ifdef __APPLE__
    /* the game and xsg-gpu find their folders through the XDG names: settings and saves go to
     * Application Support/xsg, caches to Caches/xsg, as Mac programs keep them */
    const char *home = getenv("HOME");
    if (home && *home) {
        char d[4096];
        snprintf(d, sizeof d, "%s/Library/Application Support", home);
        setenv("XDG_CONFIG_HOME", d, 0);
        setenv("XDG_DATA_HOME", d, 0);
        snprintf(d, sizeof d, "%s/Library/Caches", home);
        setenv("XDG_CACHE_HOME", d, 0);
    }
#endif
    int ne = 0;
    while (environ[ne]) ne++;
    env_off = x32h_malloc(4 * (ne + 1));
    for (int i = 0; i < ne; i++) ((uint32_t *)P(env_off))[i] = copy_str(environ[i]);
    ((uint32_t *)P(env_off))[ne] = 0;

    x32_ctors();
    x32_exit(x32_main(argc, av));
    return 0;
}
