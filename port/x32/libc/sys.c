/* sys.c: the system calls of the x32 world, over the host layer
 * (port/docs/X32.md): files, directories, memory, time, sockets,
 * processes, signals, dlopen (a stand-in libasound) and syscall(). */
#include "x32libc.h"

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* ---- files ------------------------------------------------------------------------------- */
int open(const char *path, int flags, ...)
{
    int mode = 0;
    if (flags & (O_CREAT | __O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, int);
        va_end(ap);
    }
    return x32h_open((void *)path, flags, mode);
}

int open64(const char *path, int flags, ...)
{
    int mode = 0;
    if (flags & (O_CREAT | __O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, int);
        va_end(ap);
    }
    return x32h_open((void *)path, flags, mode);
}

int creat(const char *path, mode_t mode) { return x32h_open((void *)path, O_WRONLY | O_CREAT | O_TRUNC, mode); }
int close(int fd) { return x32h_close(fd); }
ssize_t read(int fd, void *b, size_t n) { return x32h_read(fd, b, n); }
ssize_t write(int fd, const void *b, size_t n) { return x32h_write(fd, (void *)b, n); }
ssize_t pread64(int fd, void *b, size_t n, __off64_t off) { return x32h_pread(fd, b, n, off); }
ssize_t pread(int fd, void *b, size_t n, off_t off) { return x32h_pread(fd, b, n, off); }
__off64_t lseek64(int fd, __off64_t off, int whence) { return x32h_lseek(fd, off, whence); }

off_t lseek(int fd, off_t off, int whence)
{
    int64_t r = x32h_lseek(fd, off, whence);
    if (r > 0x7fffffff) { errno = EOVERFLOW; return -1; }
    return (off_t)r;
}

static void stat64_of(const struct x32h_stat *h, struct stat64 *s)
{
    memset(s, 0, sizeof *s);
    s->st_dev = h->dev;
    s->__st_ino = (__ino_t)h->ino;
    s->st_ino = h->ino;
    s->st_mode = h->mode;
    s->st_nlink = h->nlink;
    s->st_uid = h->uid;
    s->st_gid = h->gid;
    s->st_rdev = h->rdev;
    s->st_size = (__off64_t)h->size;
    s->st_blksize = h->blksize;
    s->st_blocks = (__blkcnt64_t)h->blocks;
    s->st_atim.tv_sec = (time_t)h->atime; s->st_atim.tv_nsec = h->atime_ns;
    s->st_mtim.tv_sec = (time_t)h->mtime; s->st_mtim.tv_nsec = h->mtime_ns;
    s->st_ctim.tv_sec = (time_t)h->ctime; s->st_ctim.tv_nsec = h->ctime_ns;
}

static int stat32_of(const struct x32h_stat *h, struct stat *s)
{
    if (h->size > 0x7fffffff) { errno = EOVERFLOW; return -1; }
    memset(s, 0, sizeof *s);
    s->st_dev = h->dev;
    s->st_ino = (__ino_t)h->ino;
    s->st_mode = h->mode;
    s->st_nlink = h->nlink;
    s->st_uid = h->uid;
    s->st_gid = h->gid;
    s->st_rdev = h->rdev;
    s->st_size = (off_t)h->size;
    s->st_blksize = h->blksize;
    s->st_blocks = (blkcnt_t)h->blocks;
    s->st_atim.tv_sec = (time_t)h->atime; s->st_atim.tv_nsec = h->atime_ns;
    s->st_mtim.tv_sec = (time_t)h->mtime; s->st_mtim.tv_nsec = h->mtime_ns;
    s->st_ctim.tv_sec = (time_t)h->ctime; s->st_ctim.tv_nsec = h->ctime_ns;
    return 0;
}

int fstat64(int fd, struct stat64 *s)
{
    struct x32h_stat h;
    if (x32h_fstat(fd, &h) < 0) return -1;
    stat64_of(&h, s);
    return 0;
}

int stat64(const char *path, struct stat64 *s)
{
    struct x32h_stat h;
    if (x32h_stat((void *)path, &h) < 0) return -1;
    stat64_of(&h, s);
    return 0;
}

int lstat64(const char *path, struct stat64 *s) { return stat64(path, s); }

int fstat(int fd, struct stat *s)
{
    struct x32h_stat h;
    return x32h_fstat(fd, &h) < 0 ? -1 : stat32_of(&h, s);
}

int stat(const char *path, struct stat *s)
{
    struct x32h_stat h;
    return x32h_stat((void *)path, &h) < 0 ? -1 : stat32_of(&h, s);
}

int lstat(const char *path, struct stat *s) { return stat(path, s); }

int access(const char *path, int mode)
{
    (void)mode;   /* existence is what the port asks */
    struct x32h_stat h;
    return x32h_stat((void *)path, &h) < 0 ? -1 : 0;
}

int fsync(int fd) { return x32h_fsync(fd); }
int fchmod(int fd, mode_t mode) { return x32h_fchmod(fd, mode); }
int ftruncate(int fd, off_t len) { return x32h_ftruncate(fd, len); }
int ftruncate64(int fd, __off64_t len) { return x32h_ftruncate(fd, len); }

int fcntl(int fd, int cmd, ...)
{
    va_list ap;
    va_start(ap, cmd);
    int arg = va_arg(ap, int);   /* every command the port uses takes an int or nothing */
    va_end(ap);
    return x32h_fcntl(fd, cmd, arg);
}

int fcntl64(int fd, int cmd, ...)
{
    va_list ap;
    va_start(ap, cmd);
    int arg = va_arg(ap, int);
    va_end(ap);
    return x32h_fcntl(fd, cmd, arg);
}

int mkdir(const char *path, mode_t mode) { return x32h_mkdir((void *)path, mode); }
int rmdir(const char *path) { return x32h_rmdir((void *)path); }
int unlink(const char *path) { return x32h_unlink((void *)path); }
int rename(const char *a, const char *b) { return x32h_rename((void *)a, (void *)b); }
ssize_t readlink(const char *path, char *buf, size_t n) { return x32h_readlink((void *)path, buf, n); }

/* directories */
struct __dirstream {
    int h;
    struct dirent64 e64;
    struct dirent e32;
};

DIR *opendir(const char *path)
{
    int h = x32h_opendir((void *)path);
    if (h < 0) return NULL;
    DIR *d = calloc(1, sizeof *d);
    if (!d) { x32h_closedir(h); errno = ENOMEM; return NULL; }
    d->h = h;
    return d;
}

static int next(DIR *d, struct x32h_dirent *e)
{
    int r = x32h_readdir(d->h, e);
    return r > 0;
}

struct dirent64 *readdir64(DIR *d)
{
    struct x32h_dirent e;
    if (!next(d, &e)) return NULL;
    memset(&d->e64, 0, sizeof d->e64);
    d->e64.d_ino = e.ino;
    d->e64.d_type = (unsigned char)e.type;
    d->e64.d_reclen = sizeof d->e64;
    memcpy(d->e64.d_name, e.name, e.namelen + 1);
    return &d->e64;
}

struct dirent *readdir(DIR *d)
{
    struct x32h_dirent e;
    if (!next(d, &e)) return NULL;
    memset(&d->e32, 0, sizeof d->e32);
    d->e32.d_ino = (__ino_t)e.ino;
    d->e32.d_type = (unsigned char)e.type;
    d->e32.d_reclen = sizeof d->e32;
    memcpy(d->e32.d_name, e.name, e.namelen + 1);
    return &d->e32;
}

int closedir(DIR *d)
{
    int r = x32h_closedir(d->h);
    free(d);
    return r;
}

/* ---- memory ------------------------------------------------------------------------------ */
void *mmap(void *a, size_t n, int prot, int flags, int fd, off_t off) { return x32h_mmap(a, n, prot, flags, fd, off); }
void *mmap64(void *a, size_t n, int prot, int flags, int fd, __off64_t off) { return x32h_mmap(a, n, prot, flags, fd, off); }
int munmap(void *a, size_t n) { return x32h_munmap(a, n); }
int mprotect(void *a, size_t n, int prot) { return x32h_mprotect(a, n, prot); }
int memfd_create(const char *name, unsigned flags) { return x32h_memfd_create((void *)name, flags); }

static ssize_t vm_copy(const struct iovec *l, unsigned long nl, const struct iovec *r, unsigned long nr, int wr)
{
    ssize_t done = 0;
    unsigned long li = 0, ri = 0;
    size_t lo = 0, ro = 0;
    while (li < nl && ri < nr) {
        size_t k = l[li].iov_len - lo;
        if (r[ri].iov_len - ro < k) k = r[ri].iov_len - ro;
        if (k) {
            char *lp = (char *)l[li].iov_base + lo, *rp = (char *)r[ri].iov_base + ro;
            if (!(wr ? x32h_mem_write(rp, lp, k) : x32h_mem_read(lp, rp, k))) {
                if (!done) { errno = EFAULT; return -1; }
                return done;
            }
            done += (ssize_t)k;
        }
        lo += k;
        ro += k;
        if (lo == l[li].iov_len) { li++; lo = 0; }
        if (ro == r[ri].iov_len) { ri++; ro = 0; }
    }
    return done;
}

/* only on this process (the agent's checked reads of its own memory) */
ssize_t process_vm_readv(pid_t pid, const struct iovec *l, unsigned long nl, const struct iovec *r,
                         unsigned long nr, unsigned long flags)
{
    (void)pid; (void)flags;
    return vm_copy(l, nl, r, nr, 0);
}

ssize_t process_vm_writev(pid_t pid, const struct iovec *l, unsigned long nl, const struct iovec *r,
                          unsigned long nr, unsigned long flags)
{
    (void)pid; (void)flags;
    return vm_copy(l, nl, r, nr, 1);
}

/* ---- time --------------------------------------------------------------------------------- */
int clock_gettime(clockid_t c, struct timespec *t)
{
    int64_t s;
    int32_t ns;
    if (x32h_clock_gettime(c, &s, &ns) < 0) return -1;
    t->tv_sec = (time_t)s;
    t->tv_nsec = ns;
    return 0;
}

int gettimeofday(struct timeval *restrict tv, void *restrict tz)
{
    (void)tz;
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    tv->tv_sec = t.tv_sec;
    tv->tv_usec = t.tv_nsec / 1000;
    return 0;
}

time_t time(time_t *out)
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    if (out) *out = t.tv_sec;
    return t.tv_sec;
}

int clock_nanosleep(clockid_t c, int flags, const struct timespec *t, struct timespec *rem)
{
    const struct timespec want = *t;   /* (rem may be t: std::this_thread::sleep_for passes one for both) */
    if (rem) rem->tv_sec = rem->tv_nsec = 0;
    return x32h_nanosleep(c, flags & TIMER_ABSTIME, want.tv_sec, want.tv_nsec);
}

int nanosleep(const struct timespec *t, struct timespec *rem)
{
    int e = clock_nanosleep(CLOCK_MONOTONIC, 0, t, rem);
    if (e) { errno = e; return -1; }
    return 0;
}

int usleep(useconds_t us)
{
    struct timespec t = {(time_t)(us / 1000000), (long)(us % 1000000) * 1000};
    return nanosleep(&t, NULL);
}

unsigned sleep(unsigned s)
{
    struct timespec t = {(time_t)s, 0};
    nanosleep(&t, NULL);
    return 0;
}

static char zone_local[16];

static void tm_of(const struct x32h_tm *h, struct tm *t, char *zone)
{
    t->tm_sec = h->sec; t->tm_min = h->min; t->tm_hour = h->hour; t->tm_mday = h->mday;
    t->tm_mon = h->mon; t->tm_year = h->year; t->tm_wday = h->wday; t->tm_yday = h->yday;
    t->tm_isdst = h->isdst; t->tm_gmtoff = (long)h->gmtoff;
    if (zone) {
        memcpy(zone, h->zone, 16);
        zone[15] = 0;
        t->tm_zone = zone;
    }
}

static void x32tm_of(const struct tm *t, struct x32h_tm *h)
{
    memset(h, 0, sizeof *h);
    h->sec = t->tm_sec; h->min = t->tm_min; h->hour = t->tm_hour; h->mday = t->tm_mday;
    h->mon = t->tm_mon; h->year = t->tm_year; h->wday = t->tm_wday; h->yday = t->tm_yday;
    h->isdst = t->tm_isdst; h->gmtoff = t->tm_gmtoff;
    if (t->tm_zone) strncpy(h->zone, t->tm_zone, sizeof h->zone - 1);
}

struct tm *gmtime_r(const time_t *t, struct tm *out)
{
    struct x32h_tm h;
    if (x32h_gmtime(*t, &h) < 0) return NULL;
    tm_of(&h, out, NULL);
    out->tm_zone = "GMT";
    return out;
}

struct tm *localtime_r(const time_t *t, struct tm *out)
{
    struct x32h_tm h;
    if (x32h_localtime(*t, &h) < 0) return NULL;
    tm_of(&h, out, zone_local);
    return out;
}

struct tm *gmtime(const time_t *t) { static struct tm r; return gmtime_r(t, &r); }
struct tm *localtime(const time_t *t) { static struct tm r; return localtime_r(t, &r); }

time_t mktime(struct tm *t)
{
    struct x32h_tm h;
    x32tm_of(t, &h);
    int64_t r = x32h_mktime(&h);
    tm_of(&h, t, zone_local);
    return (time_t)r;
}

size_t strftime(char *restrict buf, size_t n, const char *restrict fmt, const struct tm *restrict t)
{
    struct x32h_tm h;
    x32tm_of(t, &h);
    return x32h_strftime(buf, n, (void *)fmt, &h);
}

/* ---- sockets -------------------------------------------------------------------------------- */
int socket(int d, int t, int p) { return x32h_socket(d, t, p); }
int bind(int fd, const struct sockaddr *a, socklen_t n) { return x32h_bind(fd, (void *)a, n); }
int listen(int fd, int n) { return x32h_listen(fd, n); }
int accept4(int fd, struct sockaddr *a, socklen_t *n, int fl) { return x32h_accept4(fd, a, n, fl); }
int accept(int fd, struct sockaddr *a, socklen_t *n) { return x32h_accept4(fd, a, n, 0); }
ssize_t recv(int fd, void *b, size_t n, int fl) { return x32h_recv(fd, b, n, fl); }
ssize_t send(int fd, const void *b, size_t n, int fl) { return x32h_send(fd, (void *)b, n, fl); }

/* ---- processes -------------------------------------------------------------------------------- */
pid_t getpid(void) { return x32h_getpid(); }
int kill(pid_t p, int s) { return x32h_kill(p, s); }
pid_t waitpid(pid_t p, int *st, int o) { return x32h_waitpid(p, st, o); }
int waitid(idtype_t t, id_t id, siginfo_t *si, int o)
{
    int out[2];
    if (t != P_PID || !(o & WEXITED)) { errno = EINVAL; return -1; }   /* (one child's end: all the port asks) */
    if (x32h_waitid((int)id, out, (o & WNOHANG ? 1 : 0) | (o & WNOWAIT ? 2 : 0)) < 0) return -1;
    memset(si, 0, sizeof *si);
    if (out[0]) {
        si->si_signo = SIGCHLD;
        si->si_pid = out[0];
        si->si_code = WIFEXITED(out[1]) ? CLD_EXITED : CLD_KILLED;
        si->si_status = WIFEXITED(out[1]) ? WEXITSTATUS(out[1]) : WTERMSIG(out[1]);
    }
    return 0;
}
int execv(const char *path, char *const argv[]) { return x32h_execv((void *)path, (void *)argv); }

/* file actions: only dup2, kept as (fd, newfd) pairs in __actions */
int posix_spawn_file_actions_init(posix_spawn_file_actions_t *fa)
{
    memset(fa, 0, sizeof *fa);
    return 0;
}

int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *fa)
{
    free(fa->__actions);
    memset(fa, 0, sizeof *fa);
    return 0;
}

int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *fa, int fd, int newfd)
{
    if (fa->__used == fa->__allocated) {
        int cap = fa->__allocated ? 2 * fa->__allocated : 8;
        int *a = realloc(fa->__actions, (size_t)cap * 2 * sizeof(int));
        if (!a) return ENOMEM;
        fa->__actions = (void *)a;
        fa->__allocated = cap;
    }
    int *a = (int *)fa->__actions;
    a[2 * fa->__used] = fd;
    a[2 * fa->__used + 1] = newfd;
    fa->__used++;
    return 0;
}

int posix_spawn(pid_t *restrict pid, const char *restrict path, const posix_spawn_file_actions_t *fa,
                const posix_spawnattr_t *restrict attr, char *const argv[restrict], char *const envp[restrict])
{
    (void)attr;
    int r = x32h_spawn(pid, (void *)path, fa ? (void *)fa->__actions : NULL, fa ? fa->__used : 0,
                       (void *)argv, (void *)(envp ? envp : environ));
    return r < 0 ? errno : 0;
}

/* ---- signals ------------------------------------------------------------------------------------ */
/* the host keeps its own reporter for faults; SIGALRM and the like call the
 * x32 handler on the thread the signal comes to */
int sigaction(int sig, const struct sigaction *restrict sa, struct sigaction *restrict old)
{
    if (old) memset(old, 0, sizeof *old);
    if (!sa) return 0;
    uint32_t h = (uint32_t)(uintptr_t)sa->sa_handler;   /* SIG_DFL 0, SIG_IGN 1, or a function */
    return x32h_signal(sig, (void *)(uintptr_t)h, (sa->sa_flags & SA_SIGINFO) != 0);
}

__sighandler_t signal(int sig, __sighandler_t h)
{
    return x32h_signal(sig, (void *)h, 0) < 0 ? SIG_ERR : SIG_DFL;
}

int sigaltstack(const stack_t *restrict ss, stack_t *restrict old)
{
    (void)ss;
    if (old) memset(old, 0, sizeof *old);
    return 0;
}

int raise(int sig) { return x32h_raise(sig); }
unsigned alarm(unsigned s) { return x32h_alarm(s); }
int sigemptyset(sigset_t *s) { memset(s, 0, sizeof *s); return 0; }
int sigfillset(sigset_t *s) { memset(s, 0xff, sizeof *s); return 0; }
int sigaddset(sigset_t *s, int n) { (void)s; (void)n; return 0; }
int sigprocmask(int how, const sigset_t *s, sigset_t *old) { (void)how; (void)s; if (old) memset(old, 0, sizeof *old); return 0; }
int pthread_sigmask(int how, const sigset_t *s, sigset_t *old) { sigprocmask(how, s, old); return 0; }

/* prof.c's sampler: none here */
int timer_create(clockid_t c, struct sigevent *restrict e, timer_t *restrict t)
{
    (void)c; (void)e; (void)t;
    errno = ENOSYS;
    return -1;
}

int timer_settime(timer_t t, int f, const struct itimerspec *restrict v, struct itimerspec *restrict o)
{
    (void)t; (void)f; (void)v; (void)o;
    errno = EINVAL;
    return -1;
}

/* no unwinder for the lowered code: the host's fault report shows the native stack */
int backtrace(void **b, int n) { (void)b; (void)n; return 0; }
/* the x32 world has no unwinder of its own: the native stack names the lowered functions (F.<unit>.<name>) */
void backtrace_symbols_fd(void *const *b, int n, int fd) { (void)b; (void)n; x32h_backtrace_fd(fd); }

/* ---- dlopen: libasound.so.2 only, a stand-in over the host's sound -------------------------------- */
struct pcm { int h; unsigned rate, channels; };

static int a_open(struct pcm **out, const char *name, int stream, int mode)
{
    (void)name; (void)stream; (void)mode;
    struct pcm *p = calloc(1, sizeof *p);
    if (!p) return -ENOMEM;
    *out = p;
    return 0;
}

static int a_set_params(struct pcm *p, int format, int access, unsigned channels, unsigned rate, int resample,
                        unsigned latency)
{
    (void)resample;
    if (format != 2 || access != 3) return -EINVAL;   /* S16_LE, RW_INTERLEAVED: what audio.c asks */
    if (p->h > 0) x32h_audio_close(p->h);
    int h = x32h_audio_open(rate, channels, latency);
    if (h < 0) return h;
    p->h = h;
    p->rate = rate;
    p->channels = channels;
    return 0;
}

static long a_writei(struct pcm *p, const void *b, unsigned long n) { return x32h_audio_write(p->h, (void *)b, n); }
static int a_recover(struct pcm *p, int err, int silent) { (void)silent; return x32h_audio_recover(p->h, err); }
static int a_drop(struct pcm *p) { return x32h_audio_drop(p->h); }
static long a_avail(struct pcm *p) { return x32h_audio_avail(p->h); }

static int a_close(struct pcm *p)
{
    int r = p->h > 0 ? x32h_audio_close(p->h) : 0;
    free(p);
    return r;
}

static const char *dl_err;
#define DL_ALSA ((void *)0x10)
#define DL_SELF ((void *)0x20)

void *dlopen(const char *name, int flags)
{
    (void)flags;
    if (!name) return DL_SELF;
    if (!strcmp(name, "libasound.so.2")) {
        /* only when the host has a device (as the real one is only there when installed) */
        int h = x32h_audio_open(48000, 2, 100000);
        if (h >= 0) {
            x32h_audio_close(h);
            return DL_ALSA;
        }
    }
    dl_err = "x32: no such library";
    return NULL;
}

void *dlsym(void *h, const char *name)
{
    static const struct { const char *n; void *f; } alsa[] = {
        {"snd_pcm_open", (void *)a_open}, {"snd_pcm_set_params", (void *)a_set_params},
        {"snd_pcm_writei", (void *)a_writei}, {"snd_pcm_recover", (void *)a_recover},
        {"snd_pcm_close", (void *)a_close}, {"snd_pcm_drop", (void *)a_drop},
        {"snd_pcm_avail_update", (void *)a_avail},
    };
    if (h == DL_ALSA)
        for (size_t i = 0; i < sizeof alsa / sizeof *alsa; i++)
            if (!strcmp(alsa[i].n, name)) return alsa[i].f;
    dl_err = "x32: no such symbol";
    return NULL;
}

char *dlerror(void)
{
    const char *e = dl_err;
    dl_err = NULL;
    return (char *)e;
}

int dlclose(void *h) { (void)h; return 0; }

/* ---- syscall(): the futex, as gpu_client.cpp uses it ------------------------------------------------ */
long syscall(long n, ...)
{
    va_list ap;
    va_start(ap, n);
    long r;
    if (n == SYS_futex) {
        uint32_t *addr = va_arg(ap, uint32_t *);
        int op = va_arg(ap, int), val = va_arg(ap, int);
        const struct timespec *ts = va_arg(ap, const struct timespec *);
        int shared = !(op & 128);
        int e;
        switch (op & 127) {
        case 0:   /* FUTEX_WAIT, a relative timeout */
            e = x32h_futex_wait(addr, (uint32_t)val, ts ? (int64_t)ts->tv_sec * 1000000000 + ts->tv_nsec : -1, shared);
            r = e ? (errno = e, -1) : 0;
            break;
        case 1:   /* FUTEX_WAKE */
            r = x32h_futex_wake(addr, val, shared);
            break;
        default:
            errno = ENOSYS;
            r = -1;
        }
    } else if (n == SYS_gettid) {
        r = (long)x32h_thread_self();
    } else {
        errno = ENOSYS;
        r = -1;
    }
    va_end(ap);
    return r;
}
