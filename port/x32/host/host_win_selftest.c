/* host_win_selftest.c: `xsg64.exe --selftest`, a check of the Windows host layer that needs no
 * disc, opens no window and writes only to a folder of its own under %TEMP%, which it removes.
 *
 * Every piece the game leans on before its first picture gets a line "selftest: <name>: pass" or
 * "selftest: <name>: FAIL (<what>)", so that the first run on a Windows machine says what works:
 * the window and its placeholders, the runtime's aliased shared memory, threads with their
 * shadow stacks, futexes, fibers, setjmp, signals and alarm, the clocks, files, a socket, a
 * child with the renderer's shared mapping and named events (as xsg-gpu.exe gets it), kill and
 * waitpid, and a fault in a child with its report line.  The exit code is the number of
 * failures.  The x32 world's own code is not run: its constructors read settings and folders.
 *
 * Threads, fibers and signal handlers take x32 function pointers, which are tokens into
 * x32_fntab; for those tests a few entries are pointed at native functions here for the run. */
#include "host_win.h"

#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../runtime/xsg_win32_ipc.h"

extern const uint8_t x32_image[];
extern const uint32_t x32_image_size, x32_image_end;

static int fails;

static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...)
{
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    DWORD w;
    if (n > 0) WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), b, (DWORD)((size_t)n < sizeof b ? (size_t)n : sizeof b - 1), &w, NULL);
}

/* one result; detail says what was seen when it failed (or a measurement when it passed) */
static void result(const char *name, int ok, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void result(const char *name, int ok, const char *fmt, ...)
{
    char d[256] = "";
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(d, sizeof d, fmt, ap);
        va_end(ap);
    }
    if (!ok) fails++;
    out("selftest: %s: %s%s%s%s\n", name, ok ? "pass" : "FAIL", *d ? " (" : "", d, *d ? ")" : "");
}

static int errno_now(void) { return *(int32_t *)P(host_self->errno_off); }

static x32p xs(const char *s)   /* a string in the window */
{
    uint32_t n = (uint32_t)strlen(s) + 1, r = x32h_malloc(n);
    memcpy(P(r), s, n);
    return r;
}

static double now_ms(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

/* ---- x32 function pointers for native functions ------------------------------------------- */
#define NTOK 4
static void *saved_fn[NTOK];
static int tokens_ok;

static uint32_t token(int i, void *fn)
{
    x32_fntab[i] = fn;
    return W_TOKENS + 16u * (uint32_t)i;
}

static int tokens_open(void)
{
    DWORD old;
    if (x32_nfn < NTOK || !VirtualProtect(x32_fntab, NTOK * sizeof *x32_fntab, PAGE_READWRITE, &old)) return 0;
    memcpy(saved_fn, x32_fntab, sizeof saved_fn);
    return tokens_ok = 1;
}

static void tokens_close(void)
{
    DWORD old;
    if (!tokens_ok) return;
    memcpy(x32_fntab, saved_fn, sizeof saved_fn);
    VirtualProtect(x32_fntab, NTOK * sizeof *x32_fntab, PAGE_READONLY, &old);
}

/* ---- the window ----------------------------------------------------------------------------- */
static void t_window(void)
{
    const uint32_t a = 0x00100000, n = 0x100000;
    int ok = !host_commit(a, n);
    if (ok) {
        memset(P(a), 0x5a, n);
        ok = ((volatile uint8_t *)P(a))[n - 1] == 0x5a;
    }
    host_decommit(a, n);
    uint32_t src = x32h_malloc(4);
    int gone = !x32h_mem_read(src, a, 4);
    int again = !host_commit(a, n) && ((volatile uint8_t *)P(a))[123] == 0;
    host_decommit(a, n);
    int hole = !x32h_mem_read(src, 0x100, 4);
    x32h_free(src);
    result("window commit/decommit", ok && gone && again && hole, "write %d, gone after decommit %d, zero again %d, hole unreadable %d",
           ok, gone, again, hole);

    uint32_t m = x32h_mmap(0, 0x30000, 3, 0x22 /* PRIVATE|ANONYMOUS */, -1, 0);
    int in_maps = m >= W_MAPS && m < W_MAPS_END;
    if (in_maps) ((volatile uint32_t *)P(m))[0x2ffff / 4] = 1;
    result("mmap anywhere", in_maps && !x32h_munmap(m, 0x30000), "at 0x%08x", m);

    /* the runtime's fixed maps: the PS2's hardware ranges, private, never on top of each other */
    uint32_t hw1 = x32h_mmap(0x10000000, 0x10000, 3, 0x100022 /* NOREPLACE */, -1, 0);
    uint32_t hw2 = x32h_mmap(0x12000000, 0x2000, 3, 0x100022, -1, 0);
    uint32_t dup = x32h_mmap(0x10000000, 0x10000, 3, 0x100022, -1, 0);
    int e = errno_now();
    result("fixed maps", hw1 == 0x10000000 && hw2 == 0x12000000 && dup == (uint32_t)-1 && e == 17,
           "0x%08x 0x%08x, again 0x%08x errno %d", hw1, hw2, dup, e);
    x32h_munmap(0x10000000, 0x10000);
    x32h_munmap(0x12000000, 0x2000);
}

/* EE RAM as the runtime maps it: one memfd, three views of the same pages */
static void t_aliases(void)
{
    const uint32_t len = 0x1f0000, at[3] = {0x00010000, 0x20010000, 0x30010000};
    int fd = x32h_memfd_create(xs("xsg-ee-ram"), 1);
    int ok = fd >= 0 && !x32h_ftruncate(fd, 0x200000);
    uint32_t v[3] = {0};
    for (int i = 0; i < 3 && ok; i++) {
        v[i] = x32h_mmap(at[i], len, 3, 0x100001 /* SHARED|NOREPLACE */, fd, 0x10000);
        ok = v[i] == at[i];
    }
    int same = 0;
    if (ok) {
        ((volatile uint32_t *)P(at[0]))[0x1234] = 0xfeedf00d;
        ((volatile uint32_t *)P(at[2]))[len / 4 - 1] = 0x600df00d;
        same = ((volatile uint32_t *)P(at[1]))[0x1234] == 0xfeedf00d &&
               ((volatile uint32_t *)P(at[2]))[0x1234] == 0xfeedf00d &&
               ((volatile uint32_t *)P(at[0]))[len / 4 - 1] == 0x600df00d;
    }
    result("aliased views", ok && same, "fd %d, views 0x%08x 0x%08x 0x%08x, same pages %d, errno %d", fd, v[0], v[1],
           v[2], same, errno_now());
    for (int i = 0; i < 3; i++)
        if (v[i] == at[i]) x32h_munmap(at[i], len);
    if (fd >= 0) x32h_close(fd);
}

/* ---- threads, futexes, fibers, setjmp, signals ------------------------------------------------ */
static uint32_t thread_fn(uint32_t arg)
{
    struct host_thread *t = host_self;
    int ok = t && t->tid == x32h_thread_self() && x32_sp > t->stack_off && x32_sp <= t->stack_off + 0x10000 + t->stack_len;
    host_set_errno((int)arg);   /* each thread's own errno */
    Sleep(5);
    return ok && errno_now() == (int)arg ? arg * 3 : 0;
}

static uint32_t waiter_fn(uint32_t addr) { return (uint32_t)x32h_futex_wait(addr, 0, 5000000000ll, 0); }

static void t_threads(void)
{
    if (!tokens_ok) { result("threads", 0, "x32_fntab has fewer than %d entries", NTOK); return; }
    uint32_t tok = token(0, (void *)thread_fn), tids = x32h_malloc(16), rets = x32h_malloc(16);
    int ok = 1;
    for (int i = 0; i < 4; i++) ok &= x32h_thread_create(tids + 4 * i, tok, (uint32_t)(i + 1), 0, 0) == 0;
    for (int i = 0; i < 4 && ok; i++) ok &= x32h_thread_join(((uint32_t *)P(tids))[i], rets + 4 * i) == 0;
    uint32_t *r = P(rets);
    result("threads", ok && r[0] == 3 && r[1] == 6 && r[2] == 9 && r[3] == 12, "results %u %u %u %u", r[0], r[1], r[2], r[3]);
    x32h_free(tids);
    x32h_free(rets);
}

static void t_futex(void)
{
    uint32_t w = x32h_calloc(1, 8);
    double t0 = now_ms();
    int to = x32h_futex_wait(w, 0, 20000000, 0);
    double waited = now_ms() - t0;
    int mis = x32h_futex_wait(w, 5, -1, 0);
    result("futex timeout", to == 110 && waited >= 19.5 && waited < 200, "%d after %.1f ms", to, waited);
    result("futex value differs", mis == 11, "%d", mis);
    if (!tokens_ok) return;
    uint32_t tid = x32h_malloc(4), ret = x32h_malloc(4);
    int ok = x32h_thread_create(tid, token(1, (void *)waiter_fn), w, 0, 0) == 0;
    Sleep(50);
    t0 = now_ms();
    __atomic_store_n((uint32_t *)P(w), 1, __ATOMIC_SEQ_CST);
    x32h_futex_wake(w, 1, 0);
    ok = ok && x32h_thread_join(*(uint32_t *)P(tid), ret) == 0;
    double woke = now_ms() - t0;
    result("futex wait/wake", ok && *(uint32_t *)P(ret) == 0 && woke < 1000, "returned %u, %.1f ms after the wake",
           *(uint32_t *)P(ret), woke);
}

static uint32_t uc_main, uc_co, co_count;
static void co_fn(uint32_t arg)
{
    co_count += arg;
    x32h_ctx_swap(uc_co, uc_main);
    co_count += arg * 10;
}

static void t_fibers(void)
{
    if (!tokens_ok) return;
    uc_main = x32h_calloc(1, 1024);
    uc_co = x32h_calloc(1, 1024);
    uint32_t stack = x32h_malloc(0x10000), args = x32h_malloc(4);
    *(uint32_t *)P(args) = 7;
    uint32_t sp = x32_sp;
    x32h_ctx_make(uc_co, token(2, (void *)co_fn), 1, args, stack, 0x10000, uc_main);
    x32h_ctx_swap(uc_main, uc_co);
    uint32_t first = co_count, sp1 = x32_sp;
    x32h_ctx_swap(uc_main, uc_co);   /* it ends, and its uc_link brings it back here */
    result("fibers", first == 7 && co_count == 77 && sp1 == sp && x32_sp == sp, "counts %u %u, shadow stack kept %d",
           first, co_count, sp1 == sp && x32_sp == sp);
}

static void t_setjmp(void)
{
    static jmp_buf nb;   /* aligned as the C runtime wants it: it restores xmm6-15 from it */
    uint32_t env = x32h_malloc(16), sp = x32_sp;
    volatile int pass = 0;
    int r = _setjmp(nb, NULL);   /* as x32 lower calls it: no frame, so no unwind on longjmp */
    if (!r) {
        x32h_jmpbuf_set(env, nb);
        pass = 1;
        x32_sp -= 256;
        x32h_longjmp(env, 7);
    }
    result("setjmp/longjmp", r == 7 && pass == 1 && x32_sp == sp, "returned %d, shadow stack back %d", r, x32_sp == sp);
    x32h_free(env);
}

static volatile LONG got_sig[65];
static void sig_fn(uint32_t s, uint32_t info, uint32_t uc)
{
    (void)info; (void)uc;
    if (s < 65) InterlockedIncrement(&got_sig[s]);
}

static void t_signals(void)
{
    if (!tokens_ok) return;
    uint32_t tok = token(3, (void *)sig_fn);
    x32h_signal(10, tok, 0);
    x32h_raise(10);
    x32h_raise(17);   /* SIGCHLD: ignored by default */
    result("raise", got_sig[10] == 1, "handler ran %ld times", got_sig[10]);
    x32h_signal(14, tok, 0);
    x32h_alarm(1);
    double t0 = now_ms();
    while (!got_sig[14] && now_ms() - t0 < 3000) Sleep(10);
    double at = now_ms() - t0;
    result("alarm", got_sig[14] == 1 && at > 900 && at < 2000, "after %.0f ms", at);
}

/* ---- clocks and files -------------------------------------------------------------------------- */
static void t_clocks(void)
{
    uint32_t sec = x32h_malloc(8), nsec = x32h_malloc(4);
    x32h_clock_gettime(0, sec, nsec);
    int64_t real = *(int64_t *)P(sec);
    int64_t unix_now = (int64_t)time(NULL);
    result("realtime clock", real - unix_now < 3 && unix_now - real < 3, "%lld against time() %lld", (long long)real,
           (long long)unix_now);
    double worst = 0, sum = 0;
    int early = 0;
    for (int i = 0; i < 10; i++) {
        double t0 = now_ms();
        x32h_nanosleep(1, 0, 0, 2000000);
        double d = now_ms() - t0;
        early |= d < 1.9;
        sum += d;
        if (d > worst) worst = d;
    }
    x32h_clock_gettime(1, sec, nsec);   /* an absolute deadline 5 ms on, as the vblank pacing sleeps */
    int64_t due = *(int64_t *)P(sec) * 1000000000 + *(int32_t *)P(nsec) + 5000000;
    double t0 = now_ms();
    x32h_nanosleep(1, 1, due / 1000000000, (int32_t)(due % 1000000000));
    double abs_ms = now_ms() - t0;
    result("sleep precision", !early && sum / 10 < 4.0 && abs_ms > 4.5 && abs_ms < 8,
           "2 ms sleeps: mean %.2f ms, worst %.2f ms; 5 ms deadline after %.2f ms", sum / 10, worst, abs_ms);
    uint32_t tm = x32h_calloc(1, sizeof(struct x32h_tm)), buf = x32h_malloc(64);
    x32h_localtime(real, tm);
    uint32_t n = x32h_strftime(buf, 64, xs("%Y%m%d-%H%M%S"), tm);
    result("local time", n == 15, "%s", n ? (char *)P(buf) : "(nothing)");
}

static int has(const char *b, int n, const char *s)   /* s in b[0..n), which may hold NULs */
{
    int l = (int)strlen(s);
    for (int i = 0; i + l <= n; i++)
        if (!memcmp(b + i, s, (size_t)l)) return 1;
    return 0;
}

static void t_files(char *tmp)
{
    uint32_t buf = x32h_malloc(4096);
    int n = x32h_readlink(xs("/proc/self/exe"), buf, 4095);
    ((char *)P(buf))[n > 0 ? n : 0] = 0;
    result("own path", n > 0 && !strcmp(P(buf), hw_exe_path()), "%s", (char *)P(buf));

    int fd = x32h_open(xs("/proc/self/cmdline"), 0, 0);
    n = fd >= 0 ? x32h_read(fd, buf, 4095) : -1;
    if (fd >= 0) x32h_close(fd);
    result("own command line", n > 0 && has(P(buf), n, "--selftest"), "%d bytes", n);

    char a[MAX_PATH * 4], b[MAX_PATH * 4];
    snprintf(a, sizeof a, "%s/a.txt", tmp);
    snprintf(b, sizeof b, "%s/b.txt", tmp);
    fd = x32h_open(xs(b), 0101 | 01000, 0644);   /* an old b.txt, which the rename replaces */
    x32h_close(fd);
    fd = x32h_open(xs(a), 0101 | 01000, 0644);   /* O_WRONLY|O_CREAT|O_TRUNC */
    int w = x32h_write(fd, xs("hello"), 5);
    x32h_close(fd);
    fd = x32h_open(xs(a), 02001, 0);   /* O_WRONLY|O_APPEND */
    w += x32h_write(fd, xs(" world"), 6);
    x32h_close(fd);
    fd = x32h_open(xs(a), 0, 0);
    char *p = P(buf);
    memset(p, 0, 64);
    int pr = x32h_pread(fd, buf, 4, 1);
    int ok1 = pr == 4 && !memcmp(p, "ello", 4);
    int rd = x32h_read(fd, buf, 64);
    int ok2 = rd == 11 && !memcmp(p, "hello world", 11);   /* pread left the position at 0 */
    int64_t end = x32h_lseek(fd, 0, 2);
    uint32_t st = x32h_calloc(1, sizeof(struct x32h_stat));
    x32h_fstat(fd, st);
    struct x32h_stat *s = P(st);
    int ok3 = end == 11 && s->size == 11 && (s->mode & 0170000) == 0100000;
    x32h_close(fd);
    int rn = x32h_rename(xs(a), xs(b));
    int sb = x32h_stat(xs(b), st), sa = x32h_stat(xs(a), st);
    int ent = 0, dh = x32h_opendir(xs(tmp));
    uint32_t de = x32h_malloc(sizeof(struct x32h_dirent));
    while (dh > 0 && x32h_readdir(dh, de) == 1)
        ent += !strcmp(((struct x32h_dirent *)P(de))->name, "b.txt");
    if (dh > 0) x32h_closedir(dh);
    int un = x32h_unlink(xs(b));
    result("files", w == 11 && ok1 && ok2 && ok3 && !rn && !sb && sa == -1 && ent == 1 && !un,
           "wrote %d, pread %d, read %d, size %lld, rename %d, stat after %d/%d, listed %d, unlink %d", w, ok1, ok2,
           (long long)end, rn, sb, sa, ent, un);
}

static void t_socket(void)
{
    int s = x32h_socket(2, 1 | 02000000, 0);   /* AF_INET, SOCK_STREAM|SOCK_CLOEXEC */
    uint32_t sa = x32h_calloc(1, 16);
    uint8_t *p = P(sa);
    p[0] = 2;                     /* AF_INET, Linux's number */
    p[4] = 127; p[7] = 1;         /* 127.0.0.1, port 0 */
    int b = s >= 0 ? x32h_bind(s, sa, 16) : -1, l = s >= 0 ? x32h_listen(s, 1) : -1;
    result("socket", s >= 0 && !b && !l, "fd %d, bind %d, listen %d, errno %d", s, b, l, errno_now());
    if (s >= 0) x32h_close(s);
}

/* ---- children ---------------------------------------------------------------------------- */
static uint32_t argv_of(const char *const *a)
{
    int n = 0;
    while (a[n]) n++;
    uint32_t v = x32h_calloc((uint32_t)n + 1, 4);
    for (int i = 0; i < n; i++) ((uint32_t *)P(v))[i] = xs(a[i]);
    return v;
}

static int spawn(const char *mode, const char *extra, int fd, int to)
{
    const char *a[] = {hw_exe_path(), mode, extra, NULL};
    uint32_t pid = x32h_malloc(4), act = x32h_malloc(8);
    ((int32_t *)P(act))[0] = fd;
    ((int32_t *)P(act))[1] = to;
    int r = x32h_spawn(pid, xs(hw_exe_path()), act, fd >= 0 ? 1 : 0, argv_of(a), x32h_environ());
    return r ? -1 : *(int32_t *)P(pid);
}

static int wait_child(int pid, int *status)
{
    uint32_t st = x32h_malloc(4);
    int r = x32h_waitpid(pid, st, 0);
    *status = *(int32_t *)P(st);
    return r;
}

/* the renderer's way in: a memfd at fd 3, its handle value in argv, named events on its words */
static void t_child(void)
{
    int fd = x32h_memfd_create(xs("xsg-gpu-ring"), 1);
    x32h_ftruncate(fd, 0x10000);
    uint32_t m = x32h_mmap(0, 0x10000, 3, 0x01, fd, 0);
    int pid = m != (uint32_t)-1 ? spawn("--selftest-child", "3", fd, 3) : -1;
    x32h_close(fd);
    volatile uint32_t *w = m != (uint32_t)-1 ? P(m) : NULL;
    int got = 0;
    double t0 = now_ms();
    if (pid > 0) {
        Sleep(50);
        __atomic_store_n(&w[0], 1, __ATOMIC_SEQ_CST);
        x32h_futex_wake(m, 1, 1);
        while (w[1] != 0x600d && now_ms() - t0 < 5000) x32h_futex_wait(m + 4, w[1], 100000000, 1);
        got = w[1] == 0x600d;
    }
    double ms = now_ms() - t0;
    int st = -1, r = pid > 0 ? wait_child(pid, &st) : -1;
    result("child with shared memory", pid > 0 && got && r == pid && st == 0,
           "pid %d, answer %s after %.0f ms, waitpid %d status 0x%x", pid, got ? "seen" : "missing", ms, r, st);
    if (m != (uint32_t)-1) x32h_munmap(m, 0x10000);

    pid = spawn("--selftest-sleep", NULL, -1, -1);
    Sleep(100);
    int k = pid > 0 ? x32h_kill(pid, 15) : -1;
    r = pid > 0 ? wait_child(pid, &st) : -1;
    result("kill and waitpid", pid > 0 && !k && r == pid && st == 15, "kill %d, waitpid %d status 0x%x", k, r, st);
}

/* a fault in a child: its exit code and its report line, as the game's log would get them */
static void t_fault(const char *tmp)
{
    char log[MAX_PATH * 4];
    snprintf(log, sizeof log, "%s/fault.txt", tmp);
    int fd = x32h_open(xs(log), 0102 | 01000, 0644);   /* O_RDWR|O_CREAT|O_TRUNC */
    int pid = fd >= 0 ? spawn("--selftest-fault", NULL, fd, 2) : -1;
    int st = -1, r = pid > 0 ? wait_child(pid, &st) : -1;
    uint32_t buf = x32h_calloc(1, 4096);
    int n = fd >= 0 ? x32h_pread(fd, buf, 4095, 0) : -1;
    if (fd >= 0) x32h_close(fd);
    x32h_unlink(xs(log));
    const char *t = P(buf), *line = strstr(t, "signal 11 at window offset +256");
    int frames = strstr(t, "#0 ") != NULL && strstr(t, "exception 0xc0000005") != NULL;
    const char *nl = line ? strchr(line, '\n') : NULL;
    result("fault report", r == pid && st == (139 << 8) && line && frames, "status 0x%x, %d bytes, report %.*s", st, n,
           line ? (int)(nl ? nl - line : (ptrdiff_t)strlen(line)) : 7, line ? line : "missing");
    if (!line || !frames) out("%s", t);
}

/* ---- the child modes ------------------------------------------------------------------------------ */
static int child_main(int argc, char **argv)   /* as xsg-gpu.exe: a handle value and --parent=<pid> */
{
    unsigned long long h = 0;
    unsigned long parent = 0;
    for (int i = 2; i < argc; i++) {
        if (!strncmp(argv[i], "--parent=", 9)) parent = strtoul(argv[i] + 9, NULL, 0);
        else h = strtoull(argv[i], NULL, 0);
    }
    volatile uint32_t *m = h ? MapViewOfFile((HANDLE)(uintptr_t)h, FILE_MAP_ALL_ACCESS, 0, 0, 0) : NULL;
    if (!m || !parent) return 2;
    xsg_w32_ipc_init(m, parent);
    double t0 = now_ms();
    while (m[0] != 1) {
        if (now_ms() - t0 > 5000) return 3;
        struct timespec ts = {0, 100000000};
        xsg_w32_futex(&m[0], FUTEX_WAIT, 0, &ts);
    }
    m[1] = 0x600d;
    xsg_w32_futex(&m[1], FUTEX_WAKE, 1, NULL);
    return 0;
}

static int fault_main(void)
{
    if (hw_window_reserve()) return 2;
    *(volatile uint32_t *)(x32_base + 0x100) = 1;   /* the window's start is never mapped */
    return 1;
}

/* Neighbours of every kind of size, each filled to its last byte, keep what was written in them */
static void t_heap_sizes(void)
{
    uint32_t bad = 0;
    for (uint32_t n = 1; n < 70000 && !bad; n += n < 1100 ? 1 : 61) {
        uint32_t b[9];
        for (int i = 0; i < 9; i++) memset(P(b[i] = x32h_malloc(n)), i + 1, n);
        for (int i = 0; i < 9; i++) {
            const uint8_t *m = P(b[i]);
            if (m[0] != i + 1 || m[n - 1] != i + 1 || memcmp(m, m + 1, n - 1)) bad = n;
        }
        for (int i = 0; i < 9 && !bad; i++) x32h_free(b[i]);
    }
    result("heap sizes", !bad, "%u bytes", bad);
}

/* ---- the run --------------------------------------------------------------------------------------- */
int hw_selftest(int argc, char **argv)
{
    if (!strcmp(argv[1], "--selftest-child")) return child_main(argc, argv);
    if (!strcmp(argv[1], "--selftest-fault")) return fault_main();
    if (!strcmp(argv[1], "--selftest-sleep")) { Sleep(30000); return 0; }

    out("selftest: xsg64 %s\n", hw_exe_path());
    int w = hw_window_reserve();
    result("window reserve", !w, "at %p", (void *)x32_base);
    if (w) {
        out("selftest: %d failed (the rest needs the window)\n", fails);
        return fails;
    }
    if (host_commit(W_IMAGE, x32_image_end - W_IMAGE)) {
        result("data image", 0, "error %lu", GetLastError());
        return fails;
    }
    memcpy(P(W_IMAGE), x32_image, x32_image_size);
    host_heap_init();
    hw_fds_init();
    host_threads_init();
    hw_term_init();
    uint32_t p = x32h_malloc(100), q = x32h_malloc(1 << 20);
    result("heap", p >= W_HEAP && q >= W_HEAP && q < W_HEAP_END, "0x%08x 0x%08x", p, q);
    t_heap_sizes();
    tokens_open();

    wchar_t wt[MAX_PATH];
    GetTempPathW(MAX_PATH, wt);
    char *t8 = hw_utf8(wt), tmp[MAX_PATH * 4];
    snprintf(tmp, sizeof tmp, "%sxsg64-selftest-%lu", t8 ? t8 : "", GetCurrentProcessId());
    free(t8);
    for (char *c = tmp; *c; c++)
        if (*c == '\\') *c = '/';
    int md = x32h_mkdir(xs(tmp), 0755);
    result("temp folder", !md, "%s", tmp);

    t_window();
    t_aliases();
    t_threads();
    t_futex();
    t_fibers();
    t_setjmp();
    t_signals();
    t_clocks();
    if (!md) t_files(tmp);
    t_socket();
    t_child();
    if (!md) t_fault(tmp);
    if (!md) result("temp folder removed", !x32h_rmdir(xs(tmp)), "errno %d", errno_now());

    tokens_close();
    out("selftest: %d failed\n", fails);
    return fails;
}
