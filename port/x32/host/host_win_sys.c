/* host_win_sys.c: file descriptors, files, directories, time, sockets and sound for the x32
 * world on Windows (port/docs/X32.md, host_win.h).
 *
 * A descriptor is an index into this layer's table: 0-2 are the standard handles, then files
 * (CreateFileW; the offset is the file object's, shared by duplicates as on Linux, which pread
 * leaves alone), memfds (a section made at ftruncate, when its size is known),
 * sockets (Winsock; AF_UNIX on Windows 10 1803 and later) and small files held in memory
 * (/proc/self/cmdline). */
#include "host_win.h"

#include <afunix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ws2tcpip.h>

#define NFD 1024
struct hw_fd {
    int kind;
    HANDLE h;
    SOCKET s;
    int seekable, append, nonblock, cloexec, lflags;
    uint64_t pos;
    uint64_t size;       /* HW_SECTION: its size, 0 before ftruncate */
    char *buf;           /* HW_BUF */
    uint32_t buflen;
};
static struct hw_fd fds[NFD];
static SRWLOCK fmu = SRWLOCK_INIT;

void hw_fds_init(void)
{
    static const DWORD std[3] = {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    for (int i = 0; i < 3; i++) {
        fds[i].kind = HW_FILE;
        fds[i].h = GetStdHandle(std[i]);
        fds[i].seekable = fds[i].h && GetFileType(fds[i].h) == FILE_TYPE_DISK;
        fds[i].append = i > 0;
        fds[i].lflags = i ? 1 : 0;
    }
}

static int fd_new(struct hw_fd f, int from)
{
    AcquireSRWLockExclusive(&fmu);
    int r = -1;
    for (int i = from < 3 ? 3 : from; i < NFD; i++)
        if (fds[i].kind == HW_FREE) {
            fds[i] = f;
            r = i;
            break;
        }
    ReleaseSRWLockExclusive(&fmu);
    if (r < 0) host_set_errno(24);
    return r;
}

static struct hw_fd *fd_get(int fd)
{
    if (fd < 0 || fd >= NFD || fds[fd].kind == HW_FREE) {
        host_set_errno(9);
        return NULL;
    }
    return &fds[fd];
}

int hw_fd_kind(int fd) { return fd >= 0 && fd < NFD ? fds[fd].kind : HW_FREE; }
HANDLE hw_fd_handle(int fd) { return fd >= 0 && fd < NFD && (fds[fd].kind == HW_FILE || fds[fd].kind == HW_SECTION) ? fds[fd].h : NULL; }

int hw_fd_section(int fd, HANDLE *h, uint64_t *size)
{
    struct hw_fd *f = fd >= 0 && fd < NFD ? &fds[fd] : NULL;
    if (!f || f->kind != HW_SECTION || !f->h) return -1;
    *h = f->h;
    *size = f->size;
    return 0;
}

/* ---- files ------------------------------------------------------------------------------------ */
/* Linux's generic (i386) open flags */
#define L_O_ACCMODE 03
#define L_O_CREAT 0100
#define L_O_EXCL 0200
#define L_O_TRUNC 01000
#define L_O_APPEND 02000
#define L_O_NONBLOCK 04000
#define L_O_DIRECTORY 0200000
#define L_O_CLOEXEC 02000000

static int open_cmdline(int flags)   /* the restart reads its command line here (gpu_client.cpp) */
{
    uint32_t n = 0;
    for (int i = 0; i < hw_argc; i++) n += (uint32_t)strlen(hw_argv[i]) + 1;
    char *b = malloc(n ? n : 1), *o = b;
    for (int i = 0; i < hw_argc; i++) {
        size_t l = strlen(hw_argv[i]) + 1;
        memcpy(o, hw_argv[i], l);
        o += l;
    }
    return fd_new((struct hw_fd){.kind = HW_BUF, .buf = b, .buflen = n, .lflags = flags}, 3);
}

int x32h_open(x32p path, int flags, int mode)
{
    const char *p = S(path);
    if (!strcmp(p, "/proc/self/cmdline")) return open_cmdline(flags);
    if (!strncmp(p, "/proc/", 6)) {   /* /proc/sys/vm/mmap_min_addr and the like: the runtime has defaults */
        host_set_errno(2);
        return -1;
    }
    int acc = flags & L_O_ACCMODE;
    DWORD access = acc == 0 ? GENERIC_READ : acc == 1 ? GENERIC_WRITE : GENERIC_READ | GENERIC_WRITE;
    DWORD disp = (flags & L_O_CREAT) ? ((flags & L_O_EXCL) ? CREATE_NEW : (flags & L_O_TRUNC) ? CREATE_ALWAYS : OPEN_ALWAYS)
                                     : (flags & L_O_TRUNC) ? TRUNCATE_EXISTING : OPEN_EXISTING;
    /* opens folders too, as Linux does (the saves fsync their folder); the mode's bits have no
     * Windows meaning beyond read-only, which nothing here asks for */
    DWORD attr = FILE_FLAG_BACKUP_SEMANTICS | FILE_ATTRIBUTE_NORMAL;
    (void)mode;
    wchar_t *w = hw_path(p);
    if (!w) { host_set_errno(22); return -1; }
    HANDLE h = CreateFileW(w, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, disp, attr, NULL);
    DWORD e = GetLastError();
    free(w);
    if (h == INVALID_HANDLE_VALUE) return hw_fail_e(e);
    BY_HANDLE_FILE_INFORMATION bi;
    int dir = GetFileInformationByHandle(h, &bi) && (bi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    if ((dir && acc) || (!dir && (flags & L_O_DIRECTORY))) {
        CloseHandle(h);
        host_set_errno(dir ? 21 : 20);
        return -1;
    }
    int fd = fd_new((struct hw_fd){.kind = HW_FILE, .h = h, .seekable = GetFileType(h) == FILE_TYPE_DISK && !dir,
                                   .append = !!(flags & L_O_APPEND), .cloexec = !!(flags & L_O_CLOEXEC),
                                   .lflags = flags & (L_O_ACCMODE | L_O_APPEND | L_O_NONBLOCK)},
                    3);
    if (fd < 0) CloseHandle(h);
    return fd;
}

void hw_close_on_exec(void)
{
    for (int fd = 3; fd < NFD; fd++)
        if (fds[fd].kind && fds[fd].cloexec) x32h_close(fd);
}

int x32h_close(int fd)
{
    AcquireSRWLockExclusive(&fmu);
    struct hw_fd f = fd >= 3 && fd < NFD ? fds[fd] : (struct hw_fd){0};
    if (fd >= 3 && fd < NFD) memset(&fds[fd], 0, sizeof fds[fd]);
    ReleaseSRWLockExclusive(&fmu);
    if (fd >= 0 && fd < 3) return 0;   /* the standard handles stay: messages after a close still go somewhere */
    switch (f.kind) {
    case HW_FILE: case HW_SECTION: if (f.h) CloseHandle(f.h); return 0;
    case HW_SOCKET: closesocket(f.s); return 0;
    case HW_BUF: free(f.buf); return 0;
    default: host_set_errno(9); return -1;
    }
}

static int sock_recv(struct hw_fd *f, char *b, uint32_t n, int flags);
static int sock_send(struct hw_fd *f, const char *b, uint32_t n, int flags);

/* A file's offset is the one Windows keeps in the file object, which a duplicated or inherited handle shares, as
 * Linux's descriptors share theirs: the log the game hands xsg-gpu as its stdout is written by both, each after the
 * other.  pread/pwrite (at >= 0) give their offset and put the file's back: Windows moves it after any read or write
 * of a synchronous handle. */
static int32_t io(struct hw_fd *f, void *b, uint32_t n, int64_t at, int wr)
{
    DWORD done = 0;
    BOOL ok;
    if (f->seekable && (at >= 0 || (f->append && wr))) {
        OVERLAPPED o = {0};
        LARGE_INTEGER was = {0}, zero = {0};
        uint64_t off = at >= 0 ? (uint64_t)at : ~0ull;   /* all ones: at the end, whatever another writer did (O_APPEND) */
        o.Offset = (DWORD)off;
        o.OffsetHigh = (DWORD)(off >> 32);
        if (at >= 0) SetFilePointerEx(f->h, zero, &was, FILE_CURRENT);
        ok = wr ? WriteFile(f->h, b, n, &done, &o) : ReadFile(f->h, b, n, &done, &o);
        DWORD e = GetLastError();
        if (at >= 0) SetFilePointerEx(f->h, was, NULL, FILE_BEGIN);
        if (!ok && e == ERROR_HANDLE_EOF) ok = TRUE;
        if (!ok) return hw_fail_e(e);
    } else {
        if (!f->h || f->h == INVALID_HANDLE_VALUE) return wr ? (int32_t)n : 0;   /* no console: as /dev/null */
        ok = wr ? WriteFile(f->h, b, n, &done, NULL) : ReadFile(f->h, b, n, &done, NULL);
        if (!ok && (GetLastError() == ERROR_BROKEN_PIPE || GetLastError() == ERROR_HANDLE_EOF) && !wr) ok = TRUE;
    }
    return ok ? (int32_t)done : hw_fail();
}

int32_t x32h_read(int fd, x32p buf, uint32_t n)
{
    struct hw_fd *f = fd_get(fd);
    if (!f) return -1;
    if (f->kind == HW_SOCKET) return sock_recv(f, P(buf), n, 0);
    if (f->kind == HW_BUF) {
        uint32_t k = f->pos >= f->buflen ? 0 : f->buflen - (uint32_t)f->pos;
        if (k > n) k = n;
        memcpy(P(buf), f->buf + f->pos, k);
        f->pos += k;
        return (int32_t)k;
    }
    if (f->kind != HW_FILE) { host_set_errno(22); return -1; }
    return io(f, P(buf), n, -1, 0);
}

int32_t x32h_write(int fd, x32p buf, uint32_t n)
{
    struct hw_fd *f = fd_get(fd);
    if (!f) return -1;
    if (f->kind == HW_SOCKET) return sock_send(f, P(buf), n, 0);
    if (f->kind != HW_FILE) { host_set_errno(22); return -1; }
    return io(f, P(buf), n, -1, 1);
}

int32_t x32h_pread(int fd, x32p buf, uint32_t n, int64_t off)
{
    struct hw_fd *f = fd_get(fd);
    if (!f) return -1;
    if (f->kind != HW_FILE || !f->seekable) { host_set_errno(29); return -1; }
    return io(f, P(buf), n, off, 0);
}

int64_t x32h_lseek(int fd, int64_t off, int whence)
{
    struct hw_fd *f = fd_get(fd);
    if (!f) return -1;
    if (f->kind == HW_BUF) {
        int64_t b = whence == 0 ? 0 : whence == 1 ? (int64_t)f->pos : (int64_t)f->buflen;
        f->pos = (uint64_t)(b + off);
        return (int64_t)f->pos;
    }
    if (f->kind != HW_FILE || !f->seekable) { host_set_errno(29); return -1; }
    LARGE_INTEGER to, now;
    to.QuadPart = off;
    if (whence < 0 || whence > 2) { host_set_errno(22); return -1; }
    /* FILE_BEGIN, FILE_CURRENT, FILE_END are SEEK_SET, SEEK_CUR, SEEK_END; a negative result is refused (EINVAL) */
    if (!SetFilePointerEx(f->h, to, &now, (DWORD)whence)) return hw_fail();
    return now.QuadPart;
}

static int64_t unix_time(FILETIME t, uint32_t *ns)
{
    uint64_t v = (uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime;   /* 100 ns since 1601 */
    v -= 116444736000000000ull;
    if (ns) *ns = (uint32_t)(v % 10000000ull) * 100;
    return (int64_t)(v / 10000000ull);
}

static void stat_fill(struct x32h_stat *o, DWORD attr, uint64_t size, FILETIME a, FILETIME m, FILETIME c,
                      uint64_t ino, uint32_t nlink)
{
    memset(o, 0, sizeof *o);
    int dir = !!(attr & FILE_ATTRIBUTE_DIRECTORY);
    o->mode = (dir ? 0040000 | 0755 : 0100000 | 0644) & ~((attr & FILE_ATTRIBUTE_READONLY) && !dir ? 0222u : 0u);
    o->size = size;
    o->blocks = (size + 511) / 512;
    o->blksize = 4096;
    o->ino = ino;
    o->nlink = nlink ? nlink : 1;
    o->atime = unix_time(a, &o->atime_ns);
    o->mtime = unix_time(m, &o->mtime_ns);
    o->ctime = unix_time(c, &o->ctime_ns);
}

int x32h_fstat(int fd, x32p st)
{
    struct hw_fd *f = fd_get(fd);
    struct x32h_stat *o = P(st);
    if (!f) return -1;
    if (f->kind == HW_SECTION || f->kind == HW_BUF) {
        memset(o, 0, sizeof *o);
        o->mode = 0100000 | 0600;
        o->size = f->kind == HW_SECTION ? f->size : f->buflen;
        o->nlink = 1;
        return 0;
    }
    if (f->kind == HW_SOCKET) {
        memset(o, 0, sizeof *o);
        o->mode = 0140000 | 0777;
        return 0;
    }
    if (!f->seekable) {   /* a console or a pipe */
        memset(o, 0, sizeof *o);
        o->mode = (f->h && GetFileType(f->h) == FILE_TYPE_PIPE ? 0010000 : 0020000) | 0620;
        o->nlink = 1;
        return 0;
    }
    BY_HANDLE_FILE_INFORMATION bi;
    if (!GetFileInformationByHandle(f->h, &bi)) return hw_fail();
    stat_fill(o, bi.dwFileAttributes, (uint64_t)bi.nFileSizeHigh << 32 | bi.nFileSizeLow, bi.ftLastAccessTime,
              bi.ftLastWriteTime, bi.ftCreationTime, (uint64_t)bi.nFileIndexHigh << 32 | bi.nFileIndexLow,
              bi.nNumberOfLinks);
    return 0;
}

int x32h_stat(x32p path, x32p st)
{
    wchar_t *w = hw_path(S(path));
    if (!w) { host_set_errno(2); return -1; }
    WIN32_FILE_ATTRIBUTE_DATA d;
    BOOL ok = GetFileAttributesExW(w, GetFileExInfoStandard, &d);
    DWORD e = GetLastError();
    free(w);
    if (!ok) return hw_fail_e(e);
    stat_fill(P(st), d.dwFileAttributes, (uint64_t)d.nFileSizeHigh << 32 | d.nFileSizeLow, d.ftLastAccessTime,
              d.ftLastWriteTime, d.ftCreationTime, 0, 1);
    return 0;
}

int x32h_fsync(int fd)
{
    struct hw_fd *f = fd_get(fd);
    if (!f) return -1;
    if (f->kind != HW_FILE || !f->seekable) return 0;   /* a folder, a console: nothing to write out */
    return FlushFileBuffers(f->h) ? 0 : hw_fail();
}

int x32h_fchmod(int fd, unsigned mode)
{
    (void)mode;
    return fd_get(fd) ? 0 : -1;
}

int x32h_ftruncate(int fd, int64_t len)
{
    struct hw_fd *f = fd_get(fd);
    if (!f) return -1;
    if (f->kind == HW_SECTION) {
        /* a pagefile-backed section cannot grow: it is made here, once, at the 64 KB granularity
         * every view of it needs */
        if (f->h) {
            if ((uint64_t)len <= f->size) return 0;
            host_set_errno(22);
            return -1;
        }
        uint64_t sz = ((uint64_t)len + 0xffff) & ~0xffffull;
        f->h = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, (DWORD)(sz >> 32), (DWORD)sz, NULL);
        if (!f->h) return hw_fail();
        f->size = sz;
        return 0;
    }
    if (f->kind != HW_FILE || !f->seekable) { host_set_errno(22); return -1; }
    FILE_END_OF_FILE_INFO eof = {.EndOfFile.QuadPart = len};
    return SetFileInformationByHandle(f->h, FileEndOfFileInfo, &eof, sizeof eof) ? 0 : hw_fail();
}

int x32h_memfd_create(x32p name, unsigned flags)
{
    (void)name;
    return fd_new((struct hw_fd){.kind = HW_SECTION, .cloexec = flags & 1, .lflags = 2}, 3);
}

int x32h_fcntl(int fd, int cmd, int arg)
{
    struct hw_fd *f = fd_get(fd);
    if (!f) return -1;
    switch (cmd) {
    case 1: return f->cloexec;                       /* F_GETFD; FD_CLOEXEC is 1 */
    case 2: f->cloexec = arg & 1; return 0;           /* F_SETFD: only this program's children see it */
    case 3: return f->lflags | (f->nonblock ? L_O_NONBLOCK : 0);   /* F_GETFL */
    case 4:                                           /* F_SETFL */
        f->nonblock = !!(arg & L_O_NONBLOCK);
        if (f->kind == HW_SOCKET) {
            u_long nb = (u_long)f->nonblock;
            if (ioctlsocket(f->s, FIONBIO, &nb)) return hw_fail_e((DWORD)WSAGetLastError());
        }
        return 0;
    case 0: case 1030: {                              /* F_DUPFD, F_DUPFD_CLOEXEC */
        struct hw_fd c = *f;
        c.cloexec = cmd == 1030;
        if (c.kind == HW_FILE || c.kind == HW_SECTION) {
            if (c.h && !DuplicateHandle(GetCurrentProcess(), f->h, GetCurrentProcess(), &c.h, 0, FALSE, DUPLICATE_SAME_ACCESS))
                return hw_fail();
        } else {
            host_set_errno(22);
            return -1;
        }
        int r = fd_new(c, arg);
        if (r < 0 && c.h) CloseHandle(c.h);
        return r;
    }
    default: host_set_errno(22); return -1;
    }
}

static int path_call(x32p path, BOOL (WINAPI *fn)(LPCWSTR))
{
    wchar_t *w = hw_path(S(path));
    if (!w) { host_set_errno(2); return -1; }
    BOOL ok = fn(w);
    DWORD e = GetLastError();
    free(w);
    return ok ? 0 : hw_fail_e(e);
}

static BOOL WINAPI mkdir_w(LPCWSTR p) { return CreateDirectoryW(p, NULL); }
int x32h_mkdir(x32p path, int mode) { (void)mode; return path_call(path, mkdir_w); }
int x32h_rmdir(x32p path) { return path_call(path, RemoveDirectoryW); }
int x32h_unlink(x32p path) { return path_call(path, DeleteFileW); }

/* MoveFileEx replaces the target as rename(2) does; a virus scanner or the search indexer holding
 * either file for a moment makes it fail, so it tries again for up to 200 ms (as xsg-gpu's
 * gpu/win_files.cpp and the 32-bit build's saves do) */
int x32h_rename(x32p from, x32p to)
{
    wchar_t *a = hw_path(S(from)), *b = hw_path(S(to));
    DWORD e = ERROR_INVALID_NAME;
    BOOL ok = FALSE;
    for (int i = 0; a && b && i < 10; i++) {
        ok = MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);
        if (ok) break;
        e = GetLastError();
        if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION) break;
        Sleep(20);
    }
    free(a);
    free(b);
    return ok ? 0 : hw_fail_e(e);
}

int32_t x32h_readlink(x32p path, x32p buf, uint32_t n)
{
    if (strcmp(S(path), "/proc/self/exe")) {   /* the runtime finds its own folder this way; no other links */
        host_set_errno(22);
        return -1;
    }
    const char *e = hw_exe_path();
    size_t l = strlen(e);
    if (!l) { host_set_errno(2); return -1; }
    if (l > n) l = n;
    memcpy(P(buf), e, l);
    return (int32_t)l;
}

/* directories: FindFirstFileW handles in a small table */
struct hw_dir {
    HANDLE find;
    WIN32_FIND_DATAW d;
    int have;
};
static struct hw_dir *dirs[256];
static SRWLOCK dmu = SRWLOCK_INIT;

int x32h_opendir(x32p path)
{
    const char *p = S(path);
    size_t l = strlen(p);
    char *pat = malloc(l + 3);
    memcpy(pat, p, l);
    strcpy(pat + l, l && (p[l - 1] == '/' || p[l - 1] == '\\') ? "*" : "/*");
    wchar_t *w = hw_path(pat);
    free(pat);
    if (!w) { host_set_errno(2); return -1; }
    struct hw_dir *d = calloc(1, sizeof *d);
    d->find = FindFirstFileExW(w, FindExInfoBasic, &d->d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    DWORD e = GetLastError();
    free(w);
    if (d->find == INVALID_HANDLE_VALUE) {
        free(d);
        return hw_fail_e(e == ERROR_FILE_NOT_FOUND ? ERROR_PATH_NOT_FOUND : e);
    }
    d->have = 1;
    AcquireSRWLockExclusive(&dmu);
    int h = 0;
    for (int i = 1; i < 256; i++)
        if (!dirs[i]) { dirs[i] = d; h = i; break; }
    ReleaseSRWLockExclusive(&dmu);
    if (!h) {
        FindClose(d->find);
        free(d);
        host_set_errno(24);
        return -1;
    }
    return h;
}

int x32h_readdir(int h, x32p ent)
{
    struct hw_dir *d = h > 0 && h < 256 ? dirs[h] : NULL;
    if (!d) { host_set_errno(9); return -1; }
    if (!d->have) {
        if (!FindNextFileW(d->find, &d->d)) return GetLastError() == ERROR_NO_MORE_FILES ? 0 : hw_fail();
    }
    d->have = 0;
    struct x32h_dirent *o = P(ent);
    char *s = hw_utf8(d->d.cFileName);
    size_t l = s ? strlen(s) : 0;
    if (l > 255) l = 255;
    memcpy(o->name, s ? s : "", l);
    o->name[l] = 0;
    o->namelen = (uint32_t)l;
    o->ino = 0;
    o->type = d->d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? 4 : 8;   /* DT_DIR, DT_REG */
    free(s);
    return 1;
}

int x32h_closedir(int h)
{
    AcquireSRWLockExclusive(&dmu);
    struct hw_dir *d = h > 0 && h < 256 ? dirs[h] : NULL;
    if (d) dirs[h] = NULL;
    ReleaseSRWLockExclusive(&dmu);
    if (!d) { host_set_errno(9); return -1; }
    FindClose(d->find);
    free(d);
    return 0;
}

/* ---- time --------------------------------------------------------------------------------------- */
static int64_t qpc_ns(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return c.QuadPart / f.QuadPart * 1000000000ll + c.QuadPart % f.QuadPart * 1000000000ll / f.QuadPart;
}

static int64_t clock_ns(int clock)   /* Linux's clock ids; -1 for an unknown one */
{
    FILETIME a, b, k, u;
    switch (clock) {
    case 0: case 5: {   /* REALTIME (_COARSE) */
        GetSystemTimePreciseAsFileTime(&a);
        uint64_t v = ((uint64_t)a.dwHighDateTime << 32 | a.dwLowDateTime) - 116444736000000000ull;
        return (int64_t)v * 100;
    }
    case 1: case 4: case 6: case 7: return qpc_ns();   /* MONOTONIC, _RAW, _COARSE, BOOTTIME */
    case 2:
        GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
        return (int64_t)(((uint64_t)k.dwHighDateTime << 32 | k.dwLowDateTime) + ((uint64_t)u.dwHighDateTime << 32 | u.dwLowDateTime)) * 100;
    case 3:
        GetThreadTimes(GetCurrentThread(), &a, &b, &k, &u);
        return (int64_t)(((uint64_t)k.dwHighDateTime << 32 | k.dwLowDateTime) + ((uint64_t)u.dwHighDateTime << 32 | u.dwLowDateTime)) * 100;
    default: return -1;
    }
}

int x32h_clock_gettime(int clock, x32p sec, x32p nsec)
{
    int64_t t = clock_ns(clock);
    if (t < 0) { host_set_errno(22); return -1; }
    int64_t s = t / 1000000000;
    memcpy(P(sec), &s, 8);
    *(int32_t *)P(nsec) = (int32_t)(t % 1000000000);
    return 0;
}

/* Vblank pacing and the sound clock sleep to absolute CLOCK_MONOTONIC deadlines: a
 * high-resolution waitable timer per thread (Windows 10 1803 and later) gets within a fraction of
 * a millisecond, as in the 32-bit build (runtime/win32/platform_win32.c) */
int x32h_nanosleep(int clock, int abs, int64_t sec, int32_t nsec)
{
    static __thread HANDLE t;
    int64_t want = sec * 1000000000 + nsec;
    if (abs) {
        int64_t now = clock_ns(clock);
        if (now < 0) return 22;
        want -= now;
    }
    if (want <= 0) {
        SwitchToThread();   /* sched_yield */
        return 0;
    }
    if (!t) {
        t = CreateWaitableTimerExW(NULL, NULL, 2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
        if (!t) t = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS);
    }
    LARGE_INTEGER due = {.QuadPart = -(want / 100 > 0 ? want / 100 : 1)};
    if (t && SetWaitableTimer(t, &due, 0, NULL, NULL, FALSE))
        WaitForSingleObject(t, INFINITE);
    else
        Sleep((DWORD)(want / 1000000 + 1));
    return 0;
}

static void tm_out(const struct tm *t, int64_t gmtoff, x32p out)
{
    struct x32h_tm *o = P(out);
    memset(o, 0, sizeof *o);
    o->sec = t->tm_sec; o->min = t->tm_min; o->hour = t->tm_hour; o->mday = t->tm_mday;
    o->mon = t->tm_mon; o->year = t->tm_year; o->wday = t->tm_wday; o->yday = t->tm_yday;
    o->isdst = t->tm_isdst; o->gmtoff = gmtoff;
    snprintf(o->zone, sizeof o->zone, "%s", gmtoff ? "LOC" : "UTC");
}

static void tm_in(x32p in, struct tm *t)
{
    const struct x32h_tm *o = P(in);
    memset(t, 0, sizeof *t);
    t->tm_sec = o->sec; t->tm_min = o->min; t->tm_hour = o->hour; t->tm_mday = o->mday;
    t->tm_mon = o->mon; t->tm_year = o->year; t->tm_wday = o->wday; t->tm_yday = o->yday;
    t->tm_isdst = o->isdst;
}

int x32h_gmtime(int64_t t, x32p tm)
{
    __time64_t tt = t;
    struct tm r;
    if (_gmtime64_s(&r, &tt)) { host_set_errno(75); return -1; }
    tm_out(&r, 0, tm);
    return 0;
}

int x32h_localtime(int64_t t, x32p tm)
{
    __time64_t tt = t;
    struct tm r;
    if (_localtime64_s(&r, &tt)) { host_set_errno(75); return -1; }
    struct tm c = r;
    tm_out(&r, (int64_t)_mkgmtime64(&c) - t, tm);
    return 0;
}

int64_t x32h_mktime(x32p tm)
{
    struct tm t;
    tm_in(tm, &t);
    int64_t r = _mktime64(&t);
    struct tm c = t;
    tm_out(&t, r < 0 ? 0 : (int64_t)_mkgmtime64(&c) - r, tm);
    return r;
}

uint32_t x32h_strftime(x32p buf, uint32_t n, x32p fmt, x32p tm)
{
    struct tm t;
    tm_in(tm, &t);
    return (uint32_t)strftime(P(buf), n, S(fmt), &t);   /* the invalid-parameter handler (host_win_proc.c) makes a bad %x return 0 */
}

/* ---- sockets -------------------------------------------------------------------------------- */
#define L_AF_UNIX 1
#define L_AF_INET 2
#define L_AF_INET6 10
#define L_SOCK_NONBLOCK 04000
#define L_SOCK_CLOEXEC 02000000
#define L_MSG_PEEK 0x2
#define L_MSG_DONTWAIT 0x40
#define L_MSG_WAITALL 0x100

static int af_native(int a) { return a == L_AF_UNIX ? AF_UNIX : a == L_AF_INET ? AF_INET : a == L_AF_INET6 ? AF_INET6 : -1; }

static int wsa_fail(void) { return hw_fail_e((DWORD)WSAGetLastError()); }

static int wsa_init(void)
{
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    static int ok;
    BOOL pending;
    if (InitOnceBeginInitialize(&once, 0, &pending, NULL) && pending) {
        WSADATA d;
        ok = WSAStartup(MAKEWORD(2, 2), &d) == 0;
        InitOnceComplete(&once, 0, NULL);
    }
    return ok;
}

static int sock_fd(SOCKET s, int flags)
{
    struct hw_fd f = {.kind = HW_SOCKET, .s = s, .lflags = 2, .cloexec = !!(flags & L_SOCK_CLOEXEC),
                      .nonblock = !!(flags & L_SOCK_NONBLOCK)};
    u_long nb = (u_long)f.nonblock;   /* always: Winsock's accept gives the listening socket's mode, Linux's blocking */
    ioctlsocket(s, FIONBIO, &nb);
    int fd = fd_new(f, 3);
    if (fd < 0) closesocket(s);
    return fd;
}

int x32h_socket(int domain, int type, int proto)
{
    int af = af_native(domain);
    if (af < 0) { host_set_errno(97); return -1; }
    if (!wsa_init()) { host_set_errno(97); return -1; }
    SOCKET s = socket(af, type & 0xf, proto);
    if (s == INVALID_SOCKET) return wsa_fail();
    return sock_fd(s, type);
}

/* a Linux sockaddr (16-bit family first; the rest of AF_UNIX, AF_INET and AF_INET6 is laid out as
 * on Windows) -> the native one */
static int sa_native(x32p addr, uint32_t len, struct sockaddr_storage *out, int *olen)
{
    const uint8_t *a = P(addr);
    if (len < 2 || len > sizeof *out) return -1;
    int af = af_native(a[0] | a[1] << 8);
    if (af < 0) return -1;
    memset(out, 0, sizeof *out);
    memcpy(out, a, len);
    out->ss_family = (ADDRESS_FAMILY)af;
    *olen = (int)len;
    return 0;
}

static SOCKET sock_of(int fd)
{
    struct hw_fd *f = fd_get(fd);
    if (f && f->kind != HW_SOCKET) { host_set_errno(88); return INVALID_SOCKET; }
    return f ? f->s : INVALID_SOCKET;
}

int x32h_bind(int fd, x32p addr, uint32_t len)
{
    SOCKET s = sock_of(fd);
    struct sockaddr_storage a;
    int l;
    if (s == INVALID_SOCKET) return -1;
    if (sa_native(addr, len, &a, &l)) { host_set_errno(22); return -1; }
    return bind(s, (struct sockaddr *)&a, l) ? wsa_fail() : 0;
}

int x32h_listen(int fd, int backlog)
{
    SOCKET s = sock_of(fd);
    if (s == INVALID_SOCKET) return -1;
    return listen(s, backlog) ? wsa_fail() : 0;
}

int x32h_accept4(int fd, x32p addr, x32p len, int flags)
{
    SOCKET s = sock_of(fd);
    if (s == INVALID_SOCKET) return -1;
    struct sockaddr_storage a;
    int l = sizeof a;
    SOCKET c = accept(s, (struct sockaddr *)&a, &l);
    if (c == INVALID_SOCKET) return wsa_fail();
    if (a.ss_family != AF_UNIX) {
        /* the runtime's one TCP server is the lockstep agent (agent.c), a line and its answer each game
           frame, which Nagle's delay would hold back; the C library has no setsockopt to ask for it */
        BOOL one = TRUE;
        setsockopt(c, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
    }
    if (addr && len) {   /* back to Linux's family numbers */
        uint32_t room = *(uint32_t *)P(len);
        uint16_t fam = a.ss_family == AF_UNIX ? L_AF_UNIX : a.ss_family == AF_INET ? L_AF_INET : L_AF_INET6;
        memcpy(&a, &fam, 2);
        memcpy(P(addr), &a, (uint32_t)l < room ? (uint32_t)l : room);
        *(uint32_t *)P(len) = (uint32_t)l;
    }
    return sock_fd(c, flags);
}

static int msg_native(int f)
{
    return (f & L_MSG_PEEK ? MSG_PEEK : 0) | (f & L_MSG_WAITALL ? MSG_WAITALL : 0);
}

/* MSG_DONTWAIT has no Winsock flag: the socket is non-blocking for that one call */
static int with_dontwait(struct hw_fd *f, int flags, int on)
{
    if (!(flags & L_MSG_DONTWAIT) || f->nonblock) return 0;
    u_long nb = (u_long)on;
    return ioctlsocket(f->s, FIONBIO, &nb);
}

static int sock_recv(struct hw_fd *f, char *b, uint32_t n, int flags)
{
    with_dontwait(f, flags, 1);
    int r = recv(f->s, b, (int)n, msg_native(flags));
    int e = WSAGetLastError();
    with_dontwait(f, flags, 0);
    return r == SOCKET_ERROR ? hw_fail_e((DWORD)e) : r;
}

static int sock_send(struct hw_fd *f, const char *b, uint32_t n, int flags)
{
    with_dontwait(f, flags, 1);
    int r = send(f->s, b, (int)n, 0);
    int e = WSAGetLastError();
    with_dontwait(f, flags, 0);
    return r == SOCKET_ERROR ? hw_fail_e((DWORD)e) : r;
}

int32_t x32h_recv(int fd, x32p buf, uint32_t n, int flags)
{
    struct hw_fd *f = fd_get(fd);
    if (!f) return -1;
    if (f->kind != HW_SOCKET) { host_set_errno(88); return -1; }
    return sock_recv(f, P(buf), n, flags);
}

int32_t x32h_send(int fd, x32p buf, uint32_t n, int flags)
{
    struct hw_fd *f = fd_get(fd);
    if (!f) return -1;
    if (f->kind != HW_SOCKET) { host_set_errno(88); return -1; }
    return sock_send(f, P(buf), n, flags);
}

/* ---- sound ------------------------------------------------------------------------------------- */
/* The sound goes to xsg-gpu, which plays it through SDL3 (as on Linux and the Mac); the runtime's
 * own ALSA output (audio.c) is a fallback that has no device here. */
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
