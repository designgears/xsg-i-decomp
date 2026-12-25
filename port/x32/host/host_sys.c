/* host_sys.c: files, directories, time, sockets and sound for the x32 world
 * (port/docs/X32.md).  The x32 side passes Linux's numbers; where the
 * native OS differs, they are translated here. */
#include "host.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

/* ---- open flags ----------------------------------------------------------------------- */
/* Linux's generic (i386) values */
#define L_O_ACCMODE 03
#define L_O_CREAT 0100
#define L_O_EXCL 0200
#define L_O_NOCTTY 0400
#define L_O_TRUNC 01000
#define L_O_APPEND 02000
#define L_O_NONBLOCK 04000
#define L_O_DIRECTORY 0200000
#define L_O_NOFOLLOW 0400000
#define L_O_CLOEXEC 02000000

static const struct { int l, n; } oflags[] = {
    {L_O_CREAT, O_CREAT}, {L_O_EXCL, O_EXCL}, {L_O_NOCTTY, O_NOCTTY}, {L_O_TRUNC, O_TRUNC},
    {L_O_APPEND, O_APPEND}, {L_O_NONBLOCK, O_NONBLOCK}, {L_O_DIRECTORY, O_DIRECTORY},
    {L_O_NOFOLLOW, O_NOFOLLOW}, {L_O_CLOEXEC, O_CLOEXEC},
};

static int oflags_native(int l)
{
    int n = l & L_O_ACCMODE;
    for (size_t i = 0; i < sizeof oflags / sizeof *oflags; i++)
        if (l & oflags[i].l) n |= oflags[i].n;
    return n;
}

static int oflags_linux(int n)
{
    int l = n & O_ACCMODE;
    for (size_t i = 0; i < sizeof oflags / sizeof *oflags; i++)
        if (n & oflags[i].n) l |= oflags[i].l;
    return l;
}

/* ---- files ---------------------------------------------------------------------------- */
#ifdef __APPLE__
/* The menu's restart reads its command line from /proc/self/cmdline (gpu_client.cpp); macOS has no /proc: main's
   arguments, a NUL after each, through a pipe (a few hundred bytes, well under what a pipe holds) */
static int open_cmdline(void)
{
    int fd[2];
    if (pipe(fd)) return host_fail();
    for (int i = 0; i < host_argc; i++) (void)!write(fd[1], host_argv[i], strlen(host_argv[i]) + 1);
    close(fd[1]);
    return fd[0];
}
#endif

int x32h_open(x32p path, int flags, int mode)
{
#ifdef __APPLE__
    if (!strcmp(S(path), "/proc/self/cmdline")) return open_cmdline();
#endif
    return host_ret(open(S(path), oflags_native(flags), mode));
}
int x32h_close(int fd) { return host_ret(close(fd)); }
int32_t x32h_read(int fd, x32p buf, uint32_t n) { return host_ret((int)read(fd, P(buf), n)); }
int32_t x32h_write(int fd, x32p buf, uint32_t n) { return host_ret((int)write(fd, P(buf), n)); }
int32_t x32h_pread(int fd, x32p buf, uint32_t n, int64_t off) { return host_ret((int)pread(fd, P(buf), n, off)); }

int64_t x32h_lseek(int fd, int64_t off, int whence)
{
    off_t r = lseek(fd, off, whence);   /* SEEK_SET/CUR/END: 0 1 2 everywhere */
    return r < 0 ? host_fail() : r;
}

static void stat_out(const struct stat *s, x32p out)
{
    struct x32h_stat *o = P(out);
    memset(o, 0, sizeof *o);
    o->dev = s->st_dev;
    o->ino = s->st_ino;
    o->rdev = s->st_rdev;
    o->size = s->st_size;
    o->blocks = s->st_blocks;
    o->mode = s->st_mode;   /* the S_IF* and permission bits are the same on Linux and macOS */
    o->nlink = s->st_nlink;
    o->uid = s->st_uid;
    o->gid = s->st_gid;
    o->blksize = s->st_blksize;
#ifdef __APPLE__
    o->atime = s->st_atimespec.tv_sec; o->atime_ns = s->st_atimespec.tv_nsec;
    o->mtime = s->st_mtimespec.tv_sec; o->mtime_ns = s->st_mtimespec.tv_nsec;
    o->ctime = s->st_ctimespec.tv_sec; o->ctime_ns = s->st_ctimespec.tv_nsec;
#else
    o->atime = s->st_atim.tv_sec; o->atime_ns = s->st_atim.tv_nsec;
    o->mtime = s->st_mtim.tv_sec; o->mtime_ns = s->st_mtim.tv_nsec;
    o->ctime = s->st_ctim.tv_sec; o->ctime_ns = s->st_ctim.tv_nsec;
#endif
}

int x32h_fstat(int fd, x32p st)
{
    struct stat s;
    if (fstat(fd, &s)) return host_fail();
    stat_out(&s, st);
    return 0;
}

int x32h_stat(x32p path, x32p st)
{
    struct stat s;
    if (stat(S(path), &s)) return host_fail();
    stat_out(&s, st);
    return 0;
}

int x32h_fsync(int fd) { return host_ret(fsync(fd)); }
int x32h_fchmod(int fd, unsigned mode) { return host_ret(fchmod(fd, (mode_t)mode)); }
int x32h_ftruncate(int fd, int64_t len) { return host_ret(ftruncate(fd, len)); }

int x32h_fcntl(int fd, int cmd, int arg)
{
    switch (cmd) {
    case 1: return host_ret(fcntl(fd, F_GETFD));                       /* F_GETFD; FD_CLOEXEC is 1 */
    case 2: return host_ret(fcntl(fd, F_SETFD, arg));
    case 3: { int r = fcntl(fd, F_GETFL); return r < 0 ? host_fail() : oflags_linux(r); }
    case 4: return host_ret(fcntl(fd, F_SETFL, oflags_native(arg)));
    case 0: return host_ret(fcntl(fd, F_DUPFD, arg));
    case 1030: return host_ret(fcntl(fd, F_DUPFD_CLOEXEC, arg));
    default: host_set_errno(22); return -1;
    }
}

int x32h_mkdir(x32p path, int mode) { return host_ret(mkdir(S(path), mode)); }
int x32h_rmdir(x32p path) { return host_ret(rmdir(S(path))); }
int x32h_unlink(x32p path) { return host_ret(unlink(S(path))); }
int x32h_rename(x32p from, x32p to) { return host_ret(rename(S(from), S(to))); }

int32_t x32h_readlink(x32p path, x32p buf, uint32_t n)
{
#ifdef __APPLE__
    if (!strcmp(S(path), "/proc/self/exe")) {   /* the runtime finds its own folder this way */
        char exe[4096], real[4096];
        uint32_t len = sizeof exe;
        if (_NSGetExecutablePath(exe, &len) || !realpath(exe, real)) { host_set_errno(2); return -1; }
        size_t l = strlen(real);
        if (l > n) l = n;
        memcpy(P(buf), real, l);
        return (int32_t)l;
    }
#endif
    return host_ret((int)readlink(S(path), P(buf), n));
}

/* directories: handles into a small table */
static pthread_mutex_t dir_mu = PTHREAD_MUTEX_INITIALIZER;
static DIR *dirs[256];

int x32h_opendir(x32p path)
{
    DIR *d = opendir(S(path));
    if (!d) return host_fail();
    pthread_mutex_lock(&dir_mu);
    int h = 0;
    for (int i = 1; i < 256; i++)
        if (!dirs[i]) { dirs[i] = d; h = i; break; }
    pthread_mutex_unlock(&dir_mu);
    if (!h) { closedir(d); host_set_errno(24); return -1; }
    return h;
}

int x32h_readdir(int h, x32p ent)
{
    DIR *d = h > 0 && h < 256 ? dirs[h] : NULL;
    if (!d) { host_set_errno(9); return -1; }
    errno = 0;
    struct dirent *e = readdir(d);
    if (!e) return errno ? host_fail() : 0;
    struct x32h_dirent *o = P(ent);
    o->ino = e->d_ino;
    o->type = e->d_type;   /* DT_* are the same on Linux and macOS */
    size_t l = strlen(e->d_name);
    if (l > 255) l = 255;
    memcpy(o->name, e->d_name, l);
    o->name[l] = 0;
    o->namelen = (uint32_t)l;
    return 1;
}

int x32h_closedir(int h)
{
    pthread_mutex_lock(&dir_mu);
    DIR *d = h > 0 && h < 256 ? dirs[h] : NULL;
    if (d) dirs[h] = NULL;
    pthread_mutex_unlock(&dir_mu);
    if (!d) { host_set_errno(9); return -1; }
    return host_ret(closedir(d));
}

/* ---- time ------------------------------------------------------------------------------ */
static int clock_native(int c)
{
    switch (c) {   /* Linux's clock ids */
    case 0: return CLOCK_REALTIME;
    case 1: return CLOCK_MONOTONIC;
    case 2: return CLOCK_PROCESS_CPUTIME_ID;
    case 3: return CLOCK_THREAD_CPUTIME_ID;
    case 4: return CLOCK_MONOTONIC_RAW;
#ifdef __APPLE__
    case 5: return CLOCK_REALTIME;   /* REALTIME_COARSE */
    case 6: return CLOCK_MONOTONIC;  /* MONOTONIC_COARSE */
    case 7: return CLOCK_MONOTONIC;  /* BOOTTIME */
#else
    case 5: return CLOCK_REALTIME_COARSE;
    case 6: return CLOCK_MONOTONIC_COARSE;
    case 7: return CLOCK_BOOTTIME;
#endif
    default: return -1;
    }
}

int x32h_clock_gettime(int clock, x32p sec, x32p nsec)
{
    struct timespec t;
    int c = clock_native(clock);
    if (c < 0) { host_set_errno(22); return -1; }
    if (clock_gettime(c, &t)) return host_fail();
    int64_t s = t.tv_sec;
    memcpy(P(sec), &s, 8);
    *(int32_t *)P(nsec) = (int32_t)t.tv_nsec;
    return 0;
}

int x32h_nanosleep(int clock, int abs, int64_t sec, int32_t nsec)
{
    int c = clock_native(clock);
    if (c < 0) return 22;
    struct timespec t = {sec, nsec};
#ifdef __APPLE__
    if (abs) {   /* no clock_nanosleep: how long until then */
        struct timespec now;
        clock_gettime(c, &now);
        int64_t d = (t.tv_sec - now.tv_sec) * 1000000000LL + (t.tv_nsec - now.tv_nsec);
        if (d <= 0) return 0;
        t.tv_sec = d / 1000000000;
        t.tv_nsec = d % 1000000000;
    }
    return nanosleep(&t, NULL) ? host_errno_from_native(errno) : 0;
#else
    int r = clock_nanosleep(c, abs ? TIMER_ABSTIME : 0, &t, NULL);
    return r ? host_errno_from_native(r) : 0;
#endif
}

static void tm_out(const struct tm *t, x32p out)
{
    struct x32h_tm *o = P(out);
    memset(o, 0, sizeof *o);
    o->sec = t->tm_sec; o->min = t->tm_min; o->hour = t->tm_hour; o->mday = t->tm_mday;
    o->mon = t->tm_mon; o->year = t->tm_year; o->wday = t->tm_wday; o->yday = t->tm_yday;
    o->isdst = t->tm_isdst; o->gmtoff = t->tm_gmtoff;
    if (t->tm_zone) strncpy(o->zone, t->tm_zone, sizeof o->zone - 1);
}

static void tm_in(x32p in, struct tm *t)
{
    const struct x32h_tm *o = P(in);
    memset(t, 0, sizeof *t);
    t->tm_sec = o->sec; t->tm_min = o->min; t->tm_hour = o->hour; t->tm_mday = o->mday;
    t->tm_mon = o->mon; t->tm_year = o->year; t->tm_wday = o->wday; t->tm_yday = o->yday;
    t->tm_isdst = o->isdst; t->tm_gmtoff = o->gmtoff;
    t->tm_zone = o->zone[0] ? (char *)o->zone : NULL;
}

int x32h_gmtime(int64_t t, x32p tm)
{
    time_t tt = t;
    struct tm r;
    if (!gmtime_r(&tt, &r)) { host_set_errno(75); return -1; }
    tm_out(&r, tm);
    return 0;
}

int x32h_localtime(int64_t t, x32p tm)
{
    time_t tt = t;
    struct tm r;
    if (!localtime_r(&tt, &r)) { host_set_errno(75); return -1; }
    tm_out(&r, tm);
    return 0;
}

int64_t x32h_mktime(x32p tm)
{
    struct tm t;
    tm_in(tm, &t);
    t.tm_zone = NULL;
    time_t r = mktime(&t);
    tm_out(&t, tm);
    return r;
}

uint32_t x32h_strftime(x32p buf, uint32_t n, x32p fmt, x32p tm)
{
    struct tm t;
    tm_in(tm, &t);
    return (uint32_t)strftime(P(buf), n, S(fmt), &t);
}

/* ---- sockets ---------------------------------------------------------------------------- */
#define L_AF_UNIX 1
#define L_AF_INET 2
#define L_AF_INET6 10
#define L_SOCK_NONBLOCK 04000
#define L_SOCK_CLOEXEC 02000000
#define L_MSG_PEEK 0x2
#define L_MSG_DONTWAIT 0x40
#define L_MSG_WAITALL 0x100
#define L_MSG_NOSIGNAL 0x4000

static int af_native(int a) { return a == L_AF_UNIX ? AF_UNIX : a == L_AF_INET ? AF_INET : a == L_AF_INET6 ? AF_INET6 : -1; }

static int sock_flags(int fd, int fl)
{
    if (fl & L_SOCK_NONBLOCK) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    if (fl & L_SOCK_CLOEXEC) fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fd;
}

int x32h_socket(int domain, int type, int proto)
{
    int af = af_native(domain);
    if (af < 0) { host_set_errno(97); return -1; }
    int fd = socket(af, type & 0xf, proto);
    if (fd < 0) return host_fail();
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    return sock_flags(fd, type);
}

/* a Linux sockaddr (a 16-bit family first) -> the native one */
static int sa_native(x32p addr, uint32_t len, struct sockaddr_storage *out, socklen_t *olen)
{
    const uint8_t *a = P(addr);
    if (len < 2 || len > sizeof *out) return -1;
    memset(out, 0, sizeof *out);
    int af = af_native(a[0] | a[1] << 8);
    if (af < 0) return -1;
    memcpy(out, a, len);
    ((struct sockaddr *)out)->sa_family = (sa_family_t)af;
#ifdef __APPLE__
    ((struct sockaddr *)out)->sa_len = (uint8_t)len;
#endif
    *olen = len;
    return 0;
}

int x32h_bind(int fd, x32p addr, uint32_t len)
{
    struct sockaddr_storage s;
    socklen_t l;
    if (sa_native(addr, len, &s, &l)) { host_set_errno(22); return -1; }
    /* the guest's C library has no setsockopt; a game started again by exec (Restart) binds the
       agent's port while the old connection still waits in TIME_WAIT, which only this allows.  On
       POSIX it never lets two sockets listen on one port. */
    if (s.ss_family == AF_INET || s.ss_family == AF_INET6) {
        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    }
    return host_ret(bind(fd, (struct sockaddr *)&s, l));
}

int x32h_listen(int fd, int backlog) { return host_ret(listen(fd, backlog)); }

int x32h_accept4(int fd, x32p addr, x32p len, int flags)
{
    struct sockaddr_storage s;
    socklen_t l = sizeof s;
    int c = accept(fd, (struct sockaddr *)&s, &l);
    if (c < 0) return host_fail();
    if (addr && len) {   /* back to Linux's layout */
        uint32_t room = *(uint32_t *)P(len);
        uint16_t fam = s.ss_family == AF_UNIX ? L_AF_UNIX : s.ss_family == AF_INET ? L_AF_INET : L_AF_INET6;
        uint8_t tmp[sizeof s];
        memcpy(tmp, &s, l);
        tmp[0] = (uint8_t)fam;
        tmp[1] = (uint8_t)(fam >> 8);
        memcpy(P(addr), tmp, l < room ? l : room);
        *(uint32_t *)P(len) = l;
    }
    return sock_flags(c, flags);
}

static int msg_native(int f)
{
    int n = 0;
    if (f & L_MSG_PEEK) n |= MSG_PEEK;
    if (f & L_MSG_DONTWAIT) n |= MSG_DONTWAIT;
    if (f & L_MSG_WAITALL) n |= MSG_WAITALL;
#ifdef MSG_NOSIGNAL
    if (f & L_MSG_NOSIGNAL) n |= MSG_NOSIGNAL;
#endif
    return n;
}

int32_t x32h_recv(int fd, x32p buf, uint32_t n, int flags) { return host_ret((int)recv(fd, P(buf), n, msg_native(flags))); }
int32_t x32h_send(int fd, x32p buf, uint32_t n, int flags) { return host_ret((int)send(fd, P(buf), n, msg_native(flags))); }

/* ---- sound -------------------------------------------------------------------------------- */
/* Linux: ALSA, opened at run time as audio.c does natively (no build
 * dependency).  The calls return ALSA's values: frames, or -errno. */
#ifndef __APPLE__
static struct {
    int (*open)(void **, const char *, int, int);
    int (*set_params)(void *, int, int, unsigned, unsigned, int, unsigned);
    long (*writei)(void *, const void *, unsigned long);
    long (*avail)(void *);
    int (*recover)(void *, int, int);
    int (*drop)(void *);
    int (*close)(void *);
} alsa;
static void *pcms[8];

static int alsa_load(void)
{
    static int state;   /* 0 untried, 1 there, -1 missing */
    if (state) return state;
    void *h = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    state = -1;
    if (!h) return state;
    *(void **)&alsa.open = dlsym(h, "snd_pcm_open");
    *(void **)&alsa.set_params = dlsym(h, "snd_pcm_set_params");
    *(void **)&alsa.writei = dlsym(h, "snd_pcm_writei");
    *(void **)&alsa.avail = dlsym(h, "snd_pcm_avail_update");
    *(void **)&alsa.recover = dlsym(h, "snd_pcm_recover");
    *(void **)&alsa.drop = dlsym(h, "snd_pcm_drop");
    *(void **)&alsa.close = dlsym(h, "snd_pcm_close");
    if (alsa.open && alsa.set_params && alsa.writei && alsa.avail && alsa.recover && alsa.drop && alsa.close)
        state = 1;
    return state;
}

static void *pcm_of(int h) { return h > 0 && h < 8 ? pcms[h] : NULL; }

int x32h_audio_open(unsigned rate, unsigned channels, unsigned latency_us)
{
    if (alsa_load() < 0) return -19;   /* -ENODEV */
    int h = 0;
    for (int i = 1; i < 8; i++)
        if (!pcms[i]) { h = i; break; }
    if (!h) return -24;
    void *pcm;
    int r = alsa.open(&pcm, "default", 0 /* PLAYBACK */, 1 /* NONBLOCK, as audio.c asks */);
    if (r < 0) return r;
    r = alsa.set_params(pcm, 2 /* S16_LE */, 3 /* RW_INTERLEAVED */, channels, rate, 1, latency_us);
    if (r < 0) { alsa.close(pcm); return r; }
    pcms[h] = pcm;
    return h;
}

int32_t x32h_audio_write(int h, x32p frames, uint32_t n)
{
    void *p = pcm_of(h);
    return p ? (int32_t)alsa.writei(p, P(frames), n) : -9;
}

int32_t x32h_audio_avail(int h) { void *p = pcm_of(h); return p ? (int32_t)alsa.avail(p) : -9; }
int x32h_audio_recover(int h, int err) { void *p = pcm_of(h); return p ? alsa.recover(p, err, 1) : -9; }
int x32h_audio_drop(int h) { void *p = pcm_of(h); return p ? alsa.drop(p) : -9; }

int x32h_audio_close(int h)
{
    void *p = pcm_of(h);
    if (!p) return -9;
    pcms[h] = NULL;
    return alsa.close(p);
}
#else
/* macOS: CoreAudio comes later (port/docs/X32.md); until then no device */
int x32h_audio_open(unsigned rate, unsigned channels, unsigned latency_us)
{
    (void)rate; (void)channels; (void)latency_us;
    return -19;
}
int32_t x32h_audio_write(int h, x32p frames, uint32_t n) { (void)h; (void)frames; (void)n; return -9; }
int32_t x32h_audio_avail(int h) { (void)h; return -9; }
int x32h_audio_recover(int h, int err) { (void)h; (void)err; return -9; }
int x32h_audio_drop(int h) { (void)h; return -9; }
int x32h_audio_close(int h) { (void)h; return -9; }
#endif
