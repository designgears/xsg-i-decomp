/* host_core.c: the start of the process, the window, memory, errno and
 * processes (port/docs/X32.md). */
#define _GNU_SOURCE   /* the sampler's REG_RIP and SIGEV_THREAD_ID */
#include "host.h"

#include <dlfcn.h>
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
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <link.h>
#endif
#if defined(__linux__) && defined(__x86_64__)
#include <ucontext.h>   /* (the sampler's; macOS has it only with _XOPEN_SOURCE) */
#endif
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#define XSYM(n) "_" n
#else
#define XSYM(n) n
#endif

extern char **environ;

char *x32_base;
__thread uint32_t x32_sp;
uint32_t x32_lasttok;
int host_argc;
char **host_argv;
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
    /* The whole window is reserved, so the kernel would take any fixed place; NOREPLACE must not be given what the
     * program's data, malloc (which grows into its range later) or the region allocator own. */
    if ((flags & L_MAP_FIXED_NOREPLACE) && addr && host_range_owned(a, len)) {
        host_set_errno(17);   /* EEXIST */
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

/* the pages' contents may go: big free blocks of the heap (host_heap.c) */
/* only the pages wholly inside [off, off+len): the heap's blocks start and end mid-page, beside live ones, and
   MADV_DONTNEED zeroes the whole of every page it is given */
void host_discard(uint32_t off, uint32_t len)
{
    static uint64_t page;
    if (!page) page = (uint64_t)sysconf(_SC_PAGESIZE);
    uint64_t s = ((uint64_t)off + page - 1) & ~(page - 1), e = ((uint64_t)off + len) & ~(page - 1);
    if (s < e) madvise(x32_base + s, e - s, MADV_DONTNEED);
}

/* ---- processes ------------------------------------------------------------------------- */
void x32h_exit(int code) { exit(code); }
void x32h_abort(void) { abort(); }
int x32h_getpid(void) { return getpid(); }
int x32h_message_box(x32p title, x32p text) { (void)title, (void)text; return -1; }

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

#if defined(__linux__) && defined(__x86_64__)
/* The x32 world has neither a timer nor an unwinder: the lowered functions' unwind tables are native, and so are
 * their names (F.<unit>.<name>: prof_report.py port/build/x32/xsg FILE). */
#define PROF_DEPTH 12
#define PROF_MAX (1u << 20)
extern char __executable_start, etext;
static void **prof_buf;
static volatile uint32_t prof_n;
static uint32_t prof_frame, prof_from;
static char *prof_path;

static void on_prof(int sig, siginfo_t *si, void *uc)
{
    (void)sig;
    (void)si;
    if (*(volatile uint32_t *)P(prof_frame) < prof_from || prof_n >= PROF_MAX) return;
    const uintptr_t pc = (uintptr_t)((ucontext_t *)uc)->uc_mcontext.gregs[REG_RIP];
    void **s = prof_buf + (size_t)prof_n++ * PROF_DEPTH;
    s[0] = (void *)pc;
    /* only from our own code: libgcc's unwinder faults in libc's hand-written routines (memcpy) */
    if (pc < (uintptr_t)&__executable_start || pc >= (uintptr_t)&etext) return;
    void *bt[PROF_DEPTH + 3];
    const int n = backtrace(bt, PROF_DEPTH + 3);
    /* bt[0] this handler, bt[1] the sigreturn trampoline, bt[2] the interrupted pc again */
    for (int i = 3, j = 1; i < n && j < PROF_DEPTH; i++, j++) s[j] = bt[i];
}

int x32h_prof_start(x32p path, int hz, x32p frame, uint32_t from)
{
    if (prof_buf || hz <= 0) return -1;
    prof_buf = calloc((size_t)PROF_MAX * PROF_DEPTH, sizeof *prof_buf);
    if (!prof_buf) return -1;
    prof_path = strdup(S(path)), prof_frame = frame, prof_from = from;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_prof;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGPROF, &sa, NULL);
    struct sigevent ev;
    memset(&ev, 0, sizeof ev);
    ev.sigev_notify = SIGEV_THREAD_ID;
    ev.sigev_signo = SIGPROF;
    ev._sigev_un._tid = gettid();
    timer_t t;
    const struct itimerspec its = {{0, 1000000000L / hz}, {0, 1000000000L / hz}};
    return timer_create(CLOCK_MONOTONIC, &ev, &t) == 0 && timer_settime(t, 0, &its, NULL) == 0 ? 0 : -1;
}

int x32h_prof_dump(void)
{
    if (!prof_path) return -1;
    const uint32_t n = prof_n;
    prof_n = PROF_MAX;   /* no more samples */
    FILE *f = fopen(prof_path, "w");
    free(prof_path);
    prof_path = NULL;
    if (!f) return -1;
    for (uint32_t i = 0; i < n; i++) {
        void **s = prof_buf + (size_t)i * PROF_DEPTH;
        for (int j = 0; j < PROF_DEPTH && s[j]; j++) fprintf(f, j ? " %lx" : "%lx", (unsigned long)(uintptr_t)s[j]);
        fputc('\n', f);
    }
    fclose(f);
    return (int)n;
}
#else
int x32h_prof_start(x32p path, int hz, x32p frame, uint32_t from)
{
    (void)path, (void)hz, (void)frame, (void)from;
    return -1;
}
int x32h_prof_dump(void) { return -1; }
#endif

/* ---- the crash report's native part (x32h_crash_text) ------------------------------------------------------ */
static char crash_text[12288], build_hex[48];
static int crash_len;

static void ct(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void ct(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int left = (int)sizeof crash_text - crash_len, n = vsnprintf(crash_text + crash_len, (size_t)left, fmt, ap);
    va_end(ap);
    if (n > 0) crash_len += n < left ? n : left - 1;
}

/* an address by the function it is in: the lowered game's are F.<unit>.<name>, exported (build_x32.py) */
static void ct_name(uintptr_t a)
{
    Dl_info d;
    if (dladdr((void *)a, &d) && d.dli_fname) {
        const char *m = strrchr(d.dli_fname, '/');
        m = m ? m + 1 : d.dli_fname;
        if (d.dli_sname)
            ct("0x%lx %s+0x%lx (%s)\n", (unsigned long)a, d.dli_sname, (unsigned long)(a - (uintptr_t)d.dli_saddr), m);
        else
            ct("0x%lx %s+0x%lx\n", (unsigned long)a, m, (unsigned long)(a - (uintptr_t)d.dli_fbase));
    } else {
        ct("0x%lx\n", (unsigned long)a);
    }
}

#ifdef __linux__
/* the program's own NT_GNU_BUILD_ID: the first object dl_iterate_phdr gives */
static int note_of(struct dl_phdr_info *i, size_t n, void *arg)
{
    (void)n, (void)arg;
    for (int k = 0; k < i->dlpi_phnum; ++k) {
        if (i->dlpi_phdr[k].p_type != PT_NOTE) continue;
        const unsigned char *p = (const unsigned char *)(i->dlpi_addr + i->dlpi_phdr[k].p_vaddr),
                            *end = p + i->dlpi_phdr[k].p_memsz;
        while (p + 12 <= end) {
            const ElfW(Nhdr) *h = (const ElfW(Nhdr) *)p;
            const unsigned char *desc = p + 12 + ((h->n_namesz + 3) & ~3u);
            if (h->n_type == NT_GNU_BUILD_ID && h->n_namesz == 4 && !memcmp(p + 12, "GNU", 4)) {
                for (unsigned b = 0, o = 0; b < h->n_descsz && o + 3 <= sizeof build_hex; ++b, o += 2)
                    snprintf(build_hex + o, 3, "%02x", desc[b]);
                return 1;
            }
            p = desc + ((h->n_descsz + 3) & ~3u);
        }
    }
    return 1;
}
#elif defined(__APPLE__)
/* the program's LC_UUID, written as `dwarfdump --uuid` and macOS's own crash logs write it */
static void uuid_of(void)
{
    const struct mach_header_64 *h = (const struct mach_header_64 *)_dyld_get_image_header(0);
    const struct load_command *c = (const struct load_command *)(h + 1);
    for (uint32_t k = 0; k < h->ncmds; ++k, c = (const struct load_command *)((const char *)c + c->cmdsize)) {
        if (c->cmd != LC_UUID) continue;
        const uint8_t *u = ((const struct uuid_command *)c)->uuid;
        snprintf(build_hex, sizeof build_hex, "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                 u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
        return;
    }
}
#endif

/* what the fault was, the registers that matter, the stack from the faulting function out */
static void crash_note(const char *line, siginfo_t *si, void *uc)
{
    (void)si, (void)uc;
    crash_len = 0;
    ct("[fatal] %s", line);
    uintptr_t pc = 0;
#if defined(__linux__) && defined(__x86_64__)
    extern char __executable_start, etext;
    const greg_t *g = ((const ucontext_t *)uc)->uc_mcontext.gregs;
    pc = (uintptr_t)g[REG_RIP];
    const uintptr_t sp = (uintptr_t)g[REG_RSP];
    const int in_text = pc >= (uintptr_t)&__executable_start && pc < (uintptr_t)&etext;
    ct("[fatal] rip ");
    ct_name(pc);
    ct("[fatal] rsp %016lx rbp %016lx, the game's stack pointer (window) %08x\n", (unsigned long)sp,
       (unsigned long)g[REG_RBP], x32_sp);
    ct("[fatal] rax %016lx rbx %016lx rcx %016lx rdx %016lx\n", (unsigned long)g[REG_RAX], (unsigned long)g[REG_RBX],
       (unsigned long)g[REG_RCX], (unsigned long)g[REG_RDX]);
    ct("[fatal] rsi %016lx rdi %016lx r8  %016lx r9  %016lx\n", (unsigned long)g[REG_RSI], (unsigned long)g[REG_RDI],
       (unsigned long)g[REG_R8], (unsigned long)g[REG_R9]);
    ct("[fatal] r12 %016lx r13 %016lx r14 %016lx r15 %016lx (window base %p)\n", (unsigned long)g[REG_R12],
       (unsigned long)g[REG_R13], (unsigned long)g[REG_R14], (unsigned long)g[REG_R15], (void *)x32_base);
    if (!in_text && sp) {   /* a call through a bad pointer: the caller's return address is on top */
        ct("[fatal] [rsp] (the return address if rip is a bad call target) ");
        ct_name(*(const uintptr_t *)sp);
    }
#elif defined(__APPLE__) && defined(__aarch64__)
    const struct __darwin_arm_thread_state64 *s = &((const ucontext_t *)uc)->uc_mcontext->__ss;
    pc = (uintptr_t)__darwin_arm_thread_state64_get_pc(*s);
    ct("[fatal] pc ");
    ct_name(pc);
    ct("[fatal] lr ");
    ct_name((uintptr_t)__darwin_arm_thread_state64_get_lr(*s));
    uintptr_t bottom = 0, top = 0;
    const int known = host_stack_of((uintptr_t)__darwin_arm_thread_state64_get_sp(*s), &bottom, &top);
    ct("[fatal] sp %016lx fp %016lx (%s %016lx..%016lx), the game's stack pointer (window) %08x (window base %p)\n",
       (unsigned long)__darwin_arm_thread_state64_get_sp(*s), (unsigned long)__darwin_arm_thread_state64_get_fp(*s),
       known ? "on the stack" : "on no stack known, the thread's", (unsigned long)bottom, (unsigned long)top, x32_sp,
       (void *)x32_base);
#endif
    ct("[fatal] native stack, innermost first (addr2line -f -e <xsg> ADDR; build id %s):\n", build_hex[0] ? build_hex : "-");
#if defined(__APPLE__) && defined(__aarch64__)
    /* the frame records from the fault's own fp, within its stack: libsystem's backtrace ends at the signal's frame
       (this handler runs on the alternate stack, the game often on a coroutine's); the lowered game keeps x29 a frame
       record here (lower.cpp) */
    ct("  #0  ");
    ct_name(pc);
    uintptr_t fp = (uintptr_t)__darwin_arm_thread_state64_get_fp(*s);
    for (int i = 1; known && i < 64 && fp >= bottom && fp + 16 <= top && !(fp & 7); ++i) {
        const uintptr_t *r = (const uintptr_t *)fp;   /* {the caller's record, the return address} */
        if (!r[1]) break;
        ct("  #%-2d ", i);
        ct_name(r[1]);
        if (r[0] <= fp) break;
        fp = r[0];
    }
#else
    void *bt[64];
    const int n = backtrace(bt, 64);
    int from = 0;   /* bt[0] this handler, then the signal's trampoline, then the faulting function */
    for (int i = 0; i < n; i++)
        if ((uintptr_t)bt[i] == pc) { from = i; break; }
    for (int i = from; i < n; i++) {
        ct("  #%-2d ", i - from);
        ct_name((uintptr_t)bt[i]);
    }
#endif
}

int x32h_crash_text(x32p buf, uint32_t size)
{
    if (!size) return 0;
    const int n = crash_len < (int)size ? crash_len : (int)size - 1;
    memcpy(P(buf), crash_text, (size_t)n);
    ((char *)P(buf))[n] = 0;
    return n;
}

void x32h_build_id(x32p buf, uint32_t size)
{
    if (size) snprintf(P(buf), size, "%s", build_hex);
}

void x32h_system_name(x32p buf, uint32_t size)
{
#ifdef __APPLE__
    if (size) snprintf(P(buf), size, "macOS");
#else
    if (size) snprintf(P(buf), size, "Linux");
#endif
}

/* a fault: where, in native code and in the window; then the game's own report (host_main.c on_fault: the
 * frame, the overlay, the native part from x32h_crash_text, into the log and a report file) if it set one, else
 * the native part here; then the default action */
static void fault_report(int sig, siginfo_t *si, void *uc)
{
    static volatile sig_atomic_t in_report;
    char b[256];
    uintptr_t a = (uintptr_t)si->si_addr, base = (uintptr_t)x32_base;
    int n, in_window = a >= base - (2ull << 30) && a < base + (8ull << 30);
    if (sig == SIGSEGV && in_window && a >= base && host_guard_hit(a - base, uc)) return;
    if (in_window)
        n = snprintf(b, sizeof b, "xsg (x32): signal %d at window offset %+lld (last indirect call 0x%08x)\n",
                     sig, (long long)(a - base), x32_lasttok);
    else
        n = snprintf(b, sizeof b, "xsg (x32): signal %d at native address %p (last indirect call 0x%08x)\n",
                     sig, si->si_addr, x32_lasttok);
    (void)!write(2, b, (size_t)n);
    if (!in_report) crash_note(b + 11, si, uc);   /* (past "xsg (x32): ") */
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
        (void)!write(2, crash_text, (size_t)crash_len);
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
#ifdef __linux__
    dl_iterate_phdr(note_of, NULL);
#elif defined(__APPLE__)
    uuid_of();
#endif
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

int x32h_waitid(int pid, x32p out, int options)
{
    siginfo_t si;
    memset(&si, 0, sizeof si);
    if (waitid(P_PID, (id_t)pid, &si, WEXITED | (options & 1 ? WNOHANG : 0) | (options & 2 ? WNOWAIT : 0)) < 0) return host_fail();
    int32_t *o = P(out);
    o[0] = si.si_pid;
    o[1] = !si.si_pid ? 0 : si.si_code == CLD_EXITED ? (si.si_status & 0xff) << 8 : si.si_status & 0x7f;
    return 0;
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
    const char *p = S(path);
#ifdef __APPLE__
    char exe[4096];
    uint32_t len = sizeof exe;
    if (!strcmp(p, "/proc/self/exe") && !_NSGetExecutablePath(exe, &len))   /* the menu's restart (gpu_client.cpp) */
        p = exe;
#endif
    execv(p, av);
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

/* Before the environment is copied into the window: the folders the runtime finds through the XDG names
 * (an XDG_* the user set stays) */
static void host_os_env(void)
{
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
}

int main(int argc, char **argv)
{
    reserve_window();
    if (host_commit(W_IMAGE, x32_image_end - W_IMAGE))
        host_fatal("cannot map the data image: %s", strerror(errno));
    memcpy(P(W_IMAGE), x32_image, x32_image_size);
    host_heap_init();
    host_threads_init();
    signal(SIGPIPE, SIG_IGN);
    fault_init();

    host_argc = argc, host_argv = argv;
    uint32_t av = x32h_malloc(4 * (argc + 1));
    for (int i = 0; i < argc; i++) ((uint32_t *)P(av))[i] = copy_str(argv[i]);
    ((uint32_t *)P(av))[argc] = 0;
    host_os_env();
    int ne = 0;
    while (environ[ne]) ne++;
    env_off = x32h_malloc(4 * (ne + 1));
    for (int i = 0; i < ne; i++) ((uint32_t *)P(env_off))[i] = copy_str(environ[i]);
    ((uint32_t *)P(env_off))[ne] = 0;

    x32_ctors();
    x32_exit(x32_main(argc, av));
    return 0;
}
