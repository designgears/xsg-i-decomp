/*
 * Memory card (libmc) stand-in: slot 1 (port 0) holds a formatted 8 MB PS2
 * card backed by a host directory, slot 2 (port 1) is empty.
 *
 *   [game] memcard_dir   host directory for port 0 (default: $HOME/.local/share/xsg/mc0), or a card
 *                        image (.ps2, as the Saves page exports): mounted read-only, for loading
 *   [game] memcard = 0   no card in either slot (the boot then waits for X)
 *
 * libmc is asynchronous: every call queues one command and sceMcSync fetches
 * its result.  Here each call completes at once and stores the result that
 * the next sceMcSync returns (cmd = the function number, result as libmc
 * gives it).  Paths are card-absolute ("/BASLUS-20469/..."); "*" globs work
 * in sceMcGetDir.
 *
 * A save is never left half written (a crash, a power cut, a full disk): a
 * file opened for writing is a copy beside it (NAME.xsgtmp), each write is
 * flushed to the disk, and sceMcClose renames it over NAME.  A file the game
 * deletes is kept as NAME.xsgold until what it writes in its place is whole:
 * the game deletes its save's data before writing the new one.  Neither shows
 * in sceMcGetDir; at start a .xsgold whose file is missing comes back.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include "xsg_settings.h"
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "xsg_rt.h"
#include "ps2_card.h"

enum { MC_FUNC_GETINFO = 1, MC_FUNC_OPEN, MC_FUNC_CLOSE, MC_FUNC_SEEK, MC_FUNC_READ,
       MC_FUNC_WRITE, MC_FUNC_FLUSH = 0xA, MC_FUNC_MKDIR, MC_FUNC_CHDIR, MC_FUNC_GETDIR,
       MC_FUNC_SETINFO, MC_FUNC_DELETE, MC_FUNC_FORMAT, MC_FUNC_UNFORMAT, MC_FUNC_GETENTSPACE };

static int pending_cmd = -1, pending_result;
static int first_info = 1;
static char root[1024];
static int enabled = -1;
static Ps2Card card;            /* memcard_dir names a card image: read from memory, never written */
static unsigned char *card_data;

static void done(int cmd, int result) { pending_cmd = cmd; pending_result = result; }

#define TMP_EXT ".xsgtmp"   /* a file being written */
#define OLD_EXT ".xsgold"   /* a file the game deleted, until its new one is whole (the same length) */

static int hidden(const char *name)
{
    const size_t n = strlen(name), k = strlen(TMP_EXT);
    return n > k && (!strcmp(name + n - k, TMP_EXT) || !strcmp(name + n - k, OLD_EXT));
}

#ifdef _WIN32
static int file_sync(int fd) { return _commit(fd); }
/* Replaces `to`.  A virus scanner or an indexer may hold a new file for a moment: about a second of tries, as pm_save.c */
static int file_move(const char *from, const char *to)
{
    for (int i = 0; i < 25; ++i) {
        if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return 0;
        const DWORD e = GetLastError();
        if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION)
            break;
        Sleep(40);
    }
    return -1;
}
static void dir_sync(const char *path) { (void)path; }   /* MOVEFILE_WRITE_THROUGH */
#else
static int file_sync(int fd) { return fsync(fd); }
static int file_move(const char *from, const char *to) { return rename(from, to); }
/* the rename itself on the disk */
static void dir_sync(const char *path)
{
    char dir[1200];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash)
        return;
    *slash = 0;
    const int fd = open(dir, O_RDONLY);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
}
#endif

enum { SWEEP_START, SWEEP_ALL, SWEEP_BACK };

/* A folder's files left by a write that did not end: its copies go, a deleted file whose new one never came back
   comes back.  SWEEP_ALL: every one goes (the folder is being deleted); SWEEP_BACK: only the deleted ones come back
   (a write failed: the game says so, and its old save is there again). */
static void sweep(const char *dir, int how)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d)
        return;
    while ((e = readdir(d))) {
        char p[2400], to[2400];
        if (!hidden(e->d_name))
            continue;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        snprintf(to, sizeof to, "%.*s", (int)(strlen(p) - strlen(TMP_EXT)), p);
        struct stat st;
        const int old = strstr(e->d_name, OLD_EXT) != NULL;
        if (how != SWEEP_ALL && old && stat(to, &st) != 0) {
            xsg_logf("[mc] %s: its new version was never finished; the old one is back\n", to);
            file_move(p, to);
        } else if (how == SWEEP_ALL || (how == SWEEP_START && (!old || stat(to, &st) == 0))) {
            unlink(p);
        }
    }
    closedir(d);
}

#ifndef _WIN32
/* Releases up to 0.1.48 kept the card in ~/.local/share/xsg/mc0 whatever XDG_DATA_HOME said: while the new place has no
   card, a card there is the one (pm_save.c card_dir asks too, for the saves it takes over). */
void xsg_mc_legacy(char *dir, size_t n)
{
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    char old[1024];
    struct stat st;
    if (!x || !*x || !h || !*h)
        return;
    snprintf(old, sizeof old, "%s/.local/share/xsg/mc0", h);
    if (strcmp(old, dir) && stat(dir, &st) != 0 && stat(old, &st) == 0 && S_ISDIR(st.st_mode))
        snprintf(dir, n, "%s", old);
}
#endif

static void sweep_card(void);

static int card_present(int port, int slot)
{
    static unsigned gen = ~0u;
    if (gen != xsg_cfg_gen) {   /* live: game.memcard / memcard_dir re-read after a settings.ini reload */
        gen = xsg_cfg_gen;
        enabled = -1;
    }
    if (enabled < 0) {
        const char *e = xsg_cfg("game.memcard");
        enabled = !(e && e[0] == '0');
        const char *d = xsg_cfg("game.memcard_dir");
        if (d && *d)
            snprintf(root, sizeof root, "%s", d);
        else {
#ifdef _WIN32
            /* %LOCALAPPDATA%\xsg\mc0, as xsg-gpu's menu */
            char d[1024];
            snprintf(root, sizeof root, "%s", *xsg_w32_dir("LOCALAPPDATA", d, sizeof d) ? d : ".");
#else
            const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");   /* the Mac host sets it */
            if (x && *x)
                snprintf(root, sizeof root, "%s", x);
            else {
                snprintf(root, sizeof root, "%s/.local", h ? h : "/tmp");
                mkdir(root, 0755);
                snprintf(root, sizeof root, "%s/.local/share", h ? h : "/tmp");
            }
            mkdir(root, 0755);
#endif
            const size_t n = strlen(root);
            snprintf(root + n, sizeof root - n, "/xsg");
            mkdir(root, 0755);
            snprintf(root + n, sizeof root - n, "/xsg/mc0");
#ifndef _WIN32
            xsg_mc_legacy(root, sizeof root);
#endif
        }
        free(card_data);
        card_data = NULL;
        struct stat st;
        if (enabled && stat(root, &st) == 0 && S_ISREG(st.st_mode)) {
            FILE *f = st.st_size <= 8LL * PS2_CARD_BYTES ? fopen(root, "rb") : NULL;   /* PCSX2 makes 8 to 64 MB */
            card_data = f ? malloc((size_t)st.st_size) : NULL;
            if (!card_data || fread(card_data, 1, (size_t)st.st_size, f) != (size_t)st.st_size ||
                ps2_card_open(&card, card_data, (size_t)st.st_size) != 0) {
                free(card_data);
                card_data = NULL;
                enabled = 0;
                xsg_logf("[mc] %s is not a PS2 memory card image\n", root);
            }
            if (f)
                fclose(f);
        } else if (enabled) {
            mkdir(root, 0755);
            sweep_card();
        }
        xsg_logf("[mc] port 0: %s%s\n", enabled ? root : "no card", card_data ? " (a card image, read-only)" : "");
    }
    return enabled && port == 0 && slot == 0;
}

static void host_path(char *out, size_t n, const char *name)
{
    while (*name == '/')
        name++;
    snprintf(out, n, "%s/%s", root, name);
}

int sceMcInit(void) { STUB_LOG(""); return 0; }

int sceMcSync(int mode, int *cmd, int *result)
{
    (void)mode;
    if (pending_cmd < 0)
        return -1; /* nothing in flight */
    if (cmd) *cmd = pending_cmd;
    if (result) *result = pending_result;
    pending_cmd = -1;
    return 1;
}

int sceMcGetInfo(int port, int slot, int *type, int *free_, int *format)
{
    STUB_LOG("port=%d slot=%d", port, slot);
    if (!card_present(port, slot)) {
        if (type) *type = 0;
        if (free_) *free_ = 0;
        if (format) *format = 0;
        done(MC_FUNC_GETINFO, -10); /* no card */
        return 0;
    }
    if (type) *type = 2;      /* PS2 card */
    if (free_) *free_ = card_data ? (int)ps2_card_free(&card) : 8000; /* free clusters (1 KiB) */
    if (format) *format = 1;
    /* the first query after power-on reports "new card" (-1), then 0 */
    done(MC_FUNC_GETINFO, first_info ? -1 : 0);
    first_info = 0;
    return 0;
}

#define MAX_FD 8
#define CARD_FD (-2)   /* in fds[]: a file of the card image, at cards[] */
#define DEAD_FD (-3)   /* in fds[]: a write that failed, its file let go; the slot waits for a close the game may never make */
static int fds[MAX_FD] = {-1, -1, -1, -1, -1, -1, -1, -1};
static struct { Ps2CardEntry e; size_t at; } cards[MAX_FD];

/* What a write that did not end left, in the card's folders (one level, as the game's); not while a file is open */
static void sweep_card(void)
{
    for (int i = 0; i < MAX_FD; i++)
        if (fds[i] != -1)
            return;
    DIR *d = opendir(root);
    struct dirent *e;
    if (!d)
        return;
    while ((e = readdir(d))) {
        char p[2400];
        struct stat st;
        snprintf(p, sizeof p, "%s/%s", root, e->d_name);
        if (e->d_name[0] != '.' && stat(p, &st) == 0 && S_ISDIR(st.st_mode))
            sweep(p, SWEEP_START);
    }
    closedir(d);
    sweep(root, SWEEP_START);
}

/* the card image's answers; -5: no permission, as libmc gives for a protected card */
static int card_open(const char *name, int mode)
{
    int i;
    if ((mode & 3) != 1 || mode & 0x200)
        return -5;
    for (i = 0; i < MAX_FD && fds[i] != -1; i++) {}
    if (i == MAX_FD)
        return -7;   /* too many open */
    if (ps2_card_find(&card, name, &cards[i].e) != 0 || cards[i].e.mode & 0x20)
        return -4;
    cards[i].at = 0;
    fds[i] = CARD_FD;
    return i;
}

/* the card's answers when the disk will not take a file: -3 full, else -4; what the game deleted in that folder comes back */
static int write_failed_in(const char *p)
{
    const int r = errno == ENOSPC ? -3 : -4;
    char dir[1200];
    snprintf(dir, sizeof dir, "%s", p);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = 0;
        sweep(dir, SWEEP_BACK);
    }
    return r;
}

static char writing[MAX_FD][1200];   /* a file opened for writing: its name (fds[] is its NAME.xsgtmp) */

/* A copy of NAME to write in (of its contents, unless the game opens it to truncate, SCE_TRUNC) */
static int open_write(int i, const char *p, int mode)
{
    char tmp[1300], buf[16384];
    struct stat st;
    const int had = stat(p, &st) == 0 && S_ISREG(st.st_mode);
    if (!had && !(mode & 0x200))
        return -4;   /* not found */
    snprintf(tmp, sizeof tmp, "%s" TMP_EXT, p);
    const int fd = open(tmp, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return write_failed_in(p);
    const int in = had && !(mode & 0x400) ? open(p, O_RDONLY) : -1;
    int n = 0, w = 1;
    while (in >= 0 && w > 0 && (n = (int)read(in, buf, sizeof buf)) > 0)
        for (int at = 0; at < n && w > 0; at += w)
            w = (int)write(fd, buf + at, (size_t)(n - at));
    const int bad = n < 0 || w <= 0 || (had && !(mode & 0x400) && in < 0);
    if (bad && w == 0)
        errno = ENOSPC;   /* a write that took nothing: the disk is full */
    const int err = errno;
    if (in >= 0)
        close(in);
    if (bad) {
        close(fd);
        unlink(tmp);
        errno = err;
        return write_failed_in(p);
    }
    lseek(fd, 0, SEEK_SET);
    fds[i] = fd;
    snprintf(writing[i], sizeof writing[i], "%s", p);
    return i;
}

int sceMcOpen(int port, int slot, const char *name, int mode)
{
    char p[1200];
    int fd = -1, i;
    STUB_LOG("port=%d %s mode=%#x", port, name, mode);
    if (!card_present(port, slot)) { done(MC_FUNC_OPEN, -10); return 0; }
    if (card_data) { done(MC_FUNC_OPEN, card_open(name, mode)); return 0; }
    host_path(p, sizeof p, name);
    for (i = 0; i < MAX_FD && fds[i] != -1; i++) {}
    if (i == MAX_FD)       /* one whose write failed and which the game never closed (DEAD_FD) */
        for (i = 0; i < MAX_FD && fds[i] != DEAD_FD; i++) {}
    if (i == MAX_FD) { done(MC_FUNC_OPEN, -7); return 0; } /* too many open */
    if ((mode & 3) != 1 || mode & 0x200) { done(MC_FUNC_OPEN, open_write(i, p, mode)); return 0; }
    fd = open(p, O_RDONLY);
    if (fd < 0) { done(MC_FUNC_OPEN, -4); return 0; } /* not found */
    fds[i] = fd;
    writing[i][0] = 0;
    done(MC_FUNC_OPEN, i);
    return 0;
}
static int hfd(int fd) { return fd >= 0 && fd < MAX_FD ? fds[fd] : -1; }

/* A written file replaces its old one here, or goes, with the old one kept (also one the game deleted before) */
static int close_write(int fd)
{
    char tmp[1300], old[1300];
    const char *p = writing[fd];
    snprintf(tmp, sizeof tmp, "%s" TMP_EXT, p);
    snprintf(old, sizeof old, "%s" OLD_EXT, p);
    int ok = file_sync(fds[fd]) == 0;
    close(fds[fd]);
    ok = ok && file_move(tmp, p) == 0;
    if (ok) {
        unlink(old);
        dir_sync(p);
    } else {
        xsg_logf("[mc] %s: could not be written; the card keeps the one it had\n", p);
        unlink(tmp);
        write_failed_in(p);
    }
    writing[fd][0] = 0;
    return ok ? 0 : -4;
}

int sceMcClose(int fd)
{
    if (hfd(fd) == CARD_FD) { fds[fd] = -1; done(MC_FUNC_CLOSE, 0); }
    else if (hfd(fd) == DEAD_FD) { fds[fd] = -1; done(MC_FUNC_CLOSE, -4); }
    else if (hfd(fd) >= 0 && writing[fd][0]) { done(MC_FUNC_CLOSE, close_write(fd)); fds[fd] = -1; }
    else if (hfd(fd) >= 0) { close(fds[fd]); fds[fd] = -1; done(MC_FUNC_CLOSE, 0); }
    else done(MC_FUNC_CLOSE, -4);
    return 0;
}
int sceMcRead(int fd, void *b, int s)
{
    if (hfd(fd) == CARD_FD) {
        const int r = s < 0 ? -4 : (int)ps2_card_read(&card, &cards[fd].e, cards[fd].at, b, (size_t)s);
        if (r > 0) cards[fd].at += (size_t)r;
        done(MC_FUNC_READ, r);
        return 0;
    }
    int r = hfd(fd) >= 0 ? (int)read(fds[fd], b, s) : -4;
    STUB_LOG("fd=%d %d -> %d", fd, s, r);
    done(MC_FUNC_READ, r < 0 ? -4 : r);
    return 0;
}
/* Whole and on the disk, or the card's error: the game reads a write's answer, not always its close's (xgl_mc.c
   create_sub2), so that a full disk is said where the game listens */
int sceMcWrite(int fd, const void *b, int s)
{
    if (hfd(fd) == CARD_FD || (hfd(fd) >= 0 && !writing[fd][0])) { done(MC_FUNC_WRITE, -5); return 0; }
    if (hfd(fd) < 0 || s < 0) { done(MC_FUNC_WRITE, -4); return 0; }
    int n = 0, w = 0;
    while (n < s && (w = (int)write(fds[fd], (const char *)b + n, (size_t)(s - n))) > 0)
        n += w;
    if (n == s && file_sync(fds[fd]) == 0) {
        done(MC_FUNC_WRITE, n);
    } else {
        /* The game leaves a file whose write failed open (create_sub2's store_error): let it go now, so that a
           later save is not held up by it (Windows will not rename over a file still open) */
        const int err = w == 0 ? ENOSPC : errno;   /* a write that took nothing: the disk is full */
        char tmp[1300];
        snprintf(tmp, sizeof tmp, "%s" TMP_EXT, writing[fd]);
        xsg_logf("[mc] %s: could not be written (%s); the card keeps the one it had\n", writing[fd], strerror(err));
        close(fds[fd]);
        unlink(tmp);
        fds[fd] = DEAD_FD;
        errno = err;
        done(MC_FUNC_WRITE, write_failed_in(writing[fd]));
        writing[fd][0] = 0;
    }
    STUB_LOG("fd=%d %d -> %d", fd, s, pending_result);
    return 0;
}
int sceMcSeek(int fd, int off, int whence)
{
    if (hfd(fd) == CARD_FD) {
        const long long to = (whence == 0 ? 0 : whence == 1 ? (long long)cards[fd].at : cards[fd].e.size) + off;
        if (to >= 0) cards[fd].at = (size_t)to;
        done(MC_FUNC_SEEK, to < 0 ? -4 : (int)to);
        return 0;
    }
    int r = hfd(fd) >= 0 ? (int)lseek(fds[fd], off, whence) : -4;
    done(MC_FUNC_SEEK, r);
    return 0;
}
int sceMcFlush(int fd) { done(MC_FUNC_FLUSH, 0); return 0; }
int sceMcMkdir(int port, int slot, const char *name)
{
    char p[1200];
    STUB_LOG("%s", name);
    if (!card_present(port, slot)) { done(MC_FUNC_MKDIR, -10); return 0; }
    if (card_data) { done(MC_FUNC_MKDIR, -5); return 0; }
    host_path(p, sizeof p, name);
    done(MC_FUNC_MKDIR, mkdir(p, 0755) == 0 ? 0 : (errno == EEXIST ? -4 : -5));
    return 0;
}
int sceMcDelete(int port, int slot, const char *name)
{
    char p[1200];
    STUB_LOG("%s", name);
    if (!card_present(port, slot)) { done(MC_FUNC_DELETE, -10); return 0; }
    if (card_data) { done(MC_FUNC_DELETE, -5); return 0; }
    host_path(p, sizeof p, name);
    /* a file is set aside, not deleted: the game deletes its save's data before it writes the new one */
    char old[1300];
    struct stat st;
    snprintf(old, sizeof old, "%s" OLD_EXT, p);
    if (stat(p, &st) != 0)
        done(MC_FUNC_DELETE, -4);
    else if (S_ISDIR(st.st_mode)) {
        sweep(p, SWEEP_ALL);
        done(MC_FUNC_DELETE, rmdir(p) == 0 ? 0 : -4);
    } else
        done(MC_FUNC_DELETE, file_move(p, old) == 0 ? 0 : -4);
    return 0;
}

struct mc_tm { unsigned char resv2, sec, min, hour, day, month; unsigned short year; };
struct mc_dirent { /* sceMcTblGetDir, 64 bytes */
    struct mc_tm create, modify;
    unsigned int size;
    unsigned short attr, resv1;
    unsigned int resv2, pda;
    char name[32];
};

static void to_mctm(struct mc_tm *t, time_t s)
{
    struct tm tm;
    gmtime_r(&s, &tm);
    t->resv2 = 0; t->sec = tm.tm_sec; t->min = tm.tm_min; t->hour = tm.tm_hour;
    t->day = tm.tm_mday; t->month = tm.tm_mon + 1; t->year = tm.tm_year + 1900;
}

static int card_dir(const char *name, int maxent, void *table)
{
    char dir[1200];
    snprintf(dir, sizeof dir, "%s", name);
    char *slash = strrchr(dir, '/');
    const char *pat = slash ? slash + 1 : dir;
    if (slash) *slash = 0;
    else pat = name, dir[0] = 0;
    Ps2CardEntry e[128];
    const int k = ps2_card_list(&card, dir, e, 128);
    int n = 0;
    for (int i = 0; i < k && i < 128 && n < maxent; i++) {
        if (fnmatch(pat, e[i].name, 0) != 0)
            continue;
        struct mc_dirent *o = (struct mc_dirent *)table + n++;
        memset(o, 0, sizeof *o);
        memcpy(&o->create, e[i].created, 8);    /* the card keeps sceMcTblGetDir's own date layout */
        memcpy(&o->modify, e[i].modified, 8);
        o->size = e[i].size;
        o->attr = e[i].mode;
        snprintf(o->name, sizeof o->name, "%s", e[i].name);
    }
    return n;
}

int sceMcGetDir(int port, int slot, const char *name, unsigned mode, int maxent, void *table)
{
    char p[1200], dir[1200];
    STUB_LOG("%s max=%d", name, maxent);
    if (!card_present(port, slot)) { done(MC_FUNC_GETDIR, -10); return 0; }
    if (card_data) { done(MC_FUNC_GETDIR, card_dir(name, maxent, table)); return 0; }
    host_path(p, sizeof p, name);
    snprintf(dir, sizeof dir, "%s", p);
    char *slash = strrchr(dir, '/');
    const char *pat = slash ? slash + 1 : "*";
    if (slash) *slash = 0;
    DIR *d = opendir(dir);
    int n = 0;
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) && n < maxent) {
            if (fnmatch(pat, e->d_name, 0) != 0 || hidden(e->d_name))
                continue;
            struct mc_dirent *o = (struct mc_dirent *)table + n;
            struct stat st;
            char fp[2400];
            snprintf(fp, sizeof fp, "%s/%s", dir, e->d_name);
            if (stat(fp, &st) != 0)
                continue;
            memset(o, 0, sizeof *o);
            to_mctm(&o->create, st.st_ctime);
            to_mctm(&o->modify, st.st_mtime);
            o->size = (unsigned)st.st_size;
            o->attr = S_ISDIR(st.st_mode) ? 0x8427 : 0x8497;
            snprintf(o->name, sizeof o->name, "%s", e->d_name);
            n++;
        }
        closedir(d);
    }
    done(MC_FUNC_GETDIR, n);
    return 0;
}
int sceMcFormat(int port, int slot) { done(MC_FUNC_FORMAT, card_present(port, slot) ? 0 : -10); return 0; }
int sceMcUnformat(int port, int slot) { done(MC_FUNC_UNFORMAT, card_present(port, slot) ? 0 : -10); return 0; }
int sceMcChdir(int port, int slot, const char *n, char *cur) { done(MC_FUNC_CHDIR, 0); return 0; }
int sceMcSetFileInfo(int port, int slot, const char *n, const char *info, unsigned v) { done(MC_FUNC_SETINFO, 0); return 0; }
int sceMcGetEntSpace(int port, int slot, const char *n) { done(MC_FUNC_GETENTSPACE, 8000); return 0; }
