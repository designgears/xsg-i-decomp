/*
 * Mods, game side: a mod's files/ and texts reach the game's loader as host files (xsg_mods_game.h,
 * port/docs/MODS.md).  The loader (src/main/xgl_cd.c xglCdGetFilePos) asks xsg_mod_open about every file
 * before it looks in the disc's archives; streams (voices, music, films) and whole-file reads alike then go
 * through sceRead (disc.c), which hands descriptors from XSG_MOD_FD0 on to here.  A file that starts with
 * the game's "ARX" header is unpacked by the game as ever; any other is taken as it is.
 *
 * Without a mod in use xsg_mod_open is a compare of the settings' change count and one of the mod count.
 */
#include "xsg_mods.h"
#include "xsg_mods_game.h"
#include "xsg_rt.h"
#include "xsg_settings.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

const char *xsg_mods_cfg(const char *key) { return xsg_cfg(key); }

#define MOD_FDS 8   /* the game has one file and a stream or two open at once */

static struct {
    int used;
    FILE *f;                /* a mod's own file, or */
    unsigned char *mem;     /* a file with a mod's texts put in */
    uint32_t size, pos;
} mfd[MOD_FDS];
static pthread_mutex_t g_fd_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned g_cfg_seen = ~0u;

static void refresh(void)
{
    if (g_cfg_seen == xsg_cfg_gen)
        return;
    g_cfg_seen = xsg_cfg_gen;
    if (!xsg_mods_refresh())
        return;
    xsg_text_reset();
    const int n = xsg_mods_count();
    if (!n) {
        xsg_logf("[mods] none\n");
        return;
    }
    for (int i = 0; i < n; i++) {
        XsgMod m;
        xsg_mods_get(i, &m);
        for (char *c = m.problem; *c; c++)   /* one line in the log */
            if (*c == '\n')
                *c = ' ';
        xsg_logf("[mods] %d. %s (%s)%s: %d files, %d texts, %d tables, %d textures, %d fonts%s%s\n", i + 1, m.id, m.dir,
                 m.on ? "" : " off", m.files[0], m.files[1], m.files[2], m.files[3], m.files[4], m.problem[0] ? "; " : "",
                 m.problem);
    }
}

static int slot(FILE *f, unsigned char *mem, uint32_t size)
{
    pthread_mutex_lock(&g_fd_lock);
    int i = 0;
    while (i < MOD_FDS && mfd[i].used)
        i++;
    if (i < MOD_FDS) {
        mfd[i].used = 1;
        mfd[i].f = f;
        mfd[i].mem = mem;
        mfd[i].size = size;
        mfd[i].pos = 0;
    }
    pthread_mutex_unlock(&g_fd_lock);
    return i < MOD_FDS ? XSG_MOD_FD0 + i : -1;
}

int xsg_mod_open(const char *path)
{
    refresh();
    /* "\\NAME;1" is a file at the disc's root (the program, the archives): not a mod's */
    if (!xsg_mods_active() || !path || path[0] == '\\')
        return -1;
    if (!strncasecmp(path, "data\\", 5))   /* the archives' root (xgl_cd.c root_0): mods name files without it */
        path += 5;
    char rel[400], file[1800];
    snprintf(rel, sizeof rel, "files/%s", path);
    if (xsg_mods_find(rel, file, sizeof file)) {
        FILE *f = xsg_mods_fopen(file, "rb");
        long size = -1;
        if (f && fseek(f, 0, SEEK_END) == 0)
            size = ftell(f);
        if (size < 0 || size > 0x7fffffff || fseek(f, 0, SEEK_SET)) {
            xsg_logf("[mods] %s: %s cannot be read, the disc's is used\n", path, file);
            if (f)
                fclose(f);
            return -1;
        }
        const int fd = slot(f, NULL, (uint32_t)size);
        if (fd < 0)
            fclose(f);
        xsg_logf("[mods] %s <- %s (%ld bytes)\n", path, file, size);
        return fd;
    }
    unsigned char *mem;
    uint32_t size;
    if (xsg_text_file(path, &mem, &size)) {
        const int fd = slot(NULL, mem, size);
        if (fd < 0)
            free(mem);
        return fd;
    }
    return -1;
}

static int valid(int fd) { return fd >= XSG_MOD_FD0 && fd < XSG_MOD_FD0 + MOD_FDS && mfd[fd - XSG_MOD_FD0].used; }

int xsg_mod_read(int fd, void *buf, int n)
{
    if (!valid(fd))
        return -1;
    const int i = fd - XSG_MOD_FD0;
    if (n > (int)(mfd[i].size - mfd[i].pos))
        n = (int)(mfd[i].size - mfd[i].pos);
    if (n <= 0)
        return 0;
    if (mfd[i].mem)
        memcpy(buf, mfd[i].mem + mfd[i].pos, (size_t)n);
    else if (fseek(mfd[i].f, (long)mfd[i].pos, SEEK_SET) || fread(buf, 1, (size_t)n, mfd[i].f) != (size_t)n)
        return -1;
    mfd[i].pos += (uint32_t)n;
    return n;
}

int xsg_mod_seek(int fd, int off, int whence)
{
    if (!valid(fd))
        return -1;
    const int i = fd - XSG_MOD_FD0;
    const long long base = whence == 0 ? 0 : whence == 1 ? (long long)mfd[i].pos : (long long)mfd[i].size;
    long long to = base + off;
    if (to < 0)
        to = 0;
    mfd[i].pos = to > mfd[i].size ? mfd[i].size : (uint32_t)to;
    return (int)mfd[i].pos;
}

int xsg_mod_close(int fd)
{
    if (!valid(fd))
        return -1;
    const int i = fd - XSG_MOD_FD0;
    pthread_mutex_lock(&g_fd_lock);
    if (mfd[i].f)
        fclose(mfd[i].f);
    free(mfd[i].mem);
    memset(&mfd[i], 0, sizeof mfd[i]);
    pthread_mutex_unlock(&g_fd_lock);
    return 0;
}
