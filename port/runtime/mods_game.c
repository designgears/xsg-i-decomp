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
#include "xsg_mods_sound.h"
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
    uint64_t taken;         /* bytes the game read: a stream (voice, music, film) shows here that it played */
    int ended;              /* the end was reached and logged: a stream the game keeps open shows it played through */
    char path[64];
} mfd[MOD_FDS];
static pthread_mutex_t g_fd_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned g_cfg_seen = ~0u;

void xsg_mod_refresh(void)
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

static int slot(FILE *f, unsigned char *mem, uint32_t size, const char *path)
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
        mfd[i].taken = 0;
        mfd[i].ended = 0;
        snprintf(mfd[i].path, sizeof mfd[i].path, "%s", path);
    }
    pthread_mutex_unlock(&g_fd_lock);
    return i < MOD_FDS ? XSG_MOD_FD0 + i : -1;
}

void xsg_inspect_mod(const char *path, const char *file); /* inspect.cpp */

int xsg_mod_open(const char *path)
{
    xsg_mod_refresh();
    if (!xsg_mods_active() || !path)
        return -1;
    /* Films are named as on the disc ("\\DATA\\MOVIE\\MPEG2\\PROLOGUE.PSS;1", game_movie.c), the rest under the
     * archives' root (xgl_cd.c root_0); mods name both without it.  Any other "\\NAME;1" is at the disc's root
     * (the program, the overlays, the archives): not a mod's. */
    int len = (int)strlen(path);
    if (!strncasecmp(path, "\\data\\", 6)) {
        path += 6;
        len -= 6;
        if (len > 2 && !strcmp(path + len - 2, ";1"))
            len -= 2;
    } else if (path[0] == '\\')
        return -1;
    else if (!strncasecmp(path, "data\\", 5)) {
        path += 5;
        len -= 5;
    }
    char name[400], rel[410], file[1800];
    snprintf(name, sizeof name, "%.*s", len, path);
    path = name;
    snprintf(rel, sizeof rel, "files/%s", path);
    unsigned char *mem;
    uint32_t size;
    const char *mod;
    if (xsg_mods_sound_file(path, &mem, &size, &mod)) {   /* WAVs made into the disc's format (mods_sound.c) */
        const int fd = slot(NULL, mem, size, path);
        if (fd < 0)
            free(mem);
        xsg_inspect_mod(path, mod);
        return fd;
    }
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
        if (!xsg_mods_film_ok(path, file, f)) {
            fclose(f);
            return -1;
        }
        const int fd = slot(f, NULL, (uint32_t)size, path);
        if (fd < 0)
            fclose(f);
        xsg_logf("[mods] %s <- %s (%ld bytes)\n", path, file, size);
        xsg_inspect_mod(path, file);
        return fd;
    }
    if (xsg_text_file(path, &mem, &size) || xsg_tables_file(path, &mem, &size)) {
        const int fd = slot(NULL, mem, size, path);
        if (fd < 0)
            free(mem);
        xsg_inspect_mod(path, NULL);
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
    mfd[i].taken += (uint32_t)n;
    if (mfd[i].f && mfd[i].pos == mfd[i].size && !mfd[i].ended) {
        mfd[i].ended = 1;
        xsg_logf("[mods] %s: read to its end (%u bytes)\n", mfd[i].path, mfd[i].size);
    }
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
    if (mfd[i].f) {
        xsg_logf("[mods] %s: %llu bytes of the mod's %u read\n", mfd[i].path, (unsigned long long)mfd[i].taken, mfd[i].size);
        fclose(mfd[i].f);
    }
    free(mfd[i].mem);
    memset(&mfd[i], 0, sizeof mfd[i]);
    pthread_mutex_unlock(&g_fd_lock);
    return 0;
}
