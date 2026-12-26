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
static int fds[MAX_FD] = {-1, -1, -1, -1, -1, -1, -1, -1};
static struct { Ps2CardEntry e; size_t at; } cards[MAX_FD];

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

int sceMcOpen(int port, int slot, const char *name, int mode)
{
    char p[1200];
    int fd = -1, i;
    STUB_LOG("port=%d %s mode=%#x", port, name, mode);
    if (!card_present(port, slot)) { done(MC_FUNC_OPEN, -10); return 0; }
    if (card_data) { done(MC_FUNC_OPEN, card_open(name, mode)); return 0; }
    host_path(p, sizeof p, name);
    int fl = (mode & 3) == 1 ? O_RDONLY : (mode & 3) == 2 ? O_WRONLY : O_RDWR;
    if (mode & 0x200) fl |= O_CREAT; /* SCE_CREAT */
    for (i = 0; i < MAX_FD && fds[i] != -1; i++) {}
    if (i < MAX_FD)
        fd = open(p, fl, 0644);
    if (fd < 0) { done(MC_FUNC_OPEN, -4); return 0; } /* not found */
    fds[i] = fd;
    done(MC_FUNC_OPEN, i);
    return 0;
}
static int hfd(int fd) { return fd >= 0 && fd < MAX_FD ? fds[fd] : -1; }
int sceMcClose(int fd)
{
    if (hfd(fd) == CARD_FD) { fds[fd] = -1; done(MC_FUNC_CLOSE, 0); }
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
int sceMcWrite(int fd, const void *b, int s)
{
    int r = hfd(fd) == CARD_FD ? -5 : hfd(fd) >= 0 ? (int)write(fds[fd], b, s) : -4;
    STUB_LOG("fd=%d %d -> %d", fd, s, r);
    done(MC_FUNC_WRITE, r < 0 ? -4 : r);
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
    done(MC_FUNC_DELETE, (unlink(p) == 0 || rmdir(p) == 0) ? 0 : -4);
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
            if (fnmatch(pat, e->d_name, 0) != 0)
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
