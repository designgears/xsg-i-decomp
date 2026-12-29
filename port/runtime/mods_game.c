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
#include "xsg_mods_models.h"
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
    uint32_t *fix, nfix, rest;  /* a file in two (rest_open): where its offsets to the rest are, and where that is */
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
    xsg_mods_models_scan();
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
        xsg_logf("[mods] %d. %s (%s)%s: %d files, %d texts, %d tables, %d textures, %d fonts, %d languages, %d models%s%s\n", i + 1, m.id, m.dir,
                 m.on ? "" : " off", m.files[0], m.files[1], m.files[2], m.files[3], m.files[4], m.files[5], m.files[6], m.problem[0] ? "; " : "",
                 m.problem);
    }
}

/* A mod's model may be bigger than the room the game keeps for the disc's (its places in RAM are fixed:
 * port/docs/MODS.md, "Models").  port/tools/mods/xsg_models.py then writes the file in two: first what goes
 * there (the headers and the parts' records), then the rest (the geometry, the pictures), and after them the
 * places in the first that are offsets to the rest:
 *   first, rest, u32 fix[nfix], u32 first's size, u32 nfix, "XSGRELOC"
 * The game is handed the first only.  The rest goes to memory of the port's own, outside the PS2's (DMA and
 * VIF take an address there as the host's, gs_bridge.cpp Ptr), once for each file, as it never changes; and
 * the offsets are made to reach it as the first is read (xsg_mod_read).  Without such a file nothing is mapped. */
#define REST_ROOM 0x08000000u
#define REST_FILES 256
static uint32_t g_room, g_room_used;
static int g_room_tried;
static struct { char *file; uint32_t at, size; } g_rest[REST_FILES];

/* the file's place in g_rest, or the first free one (REST_FILES: none is left) */
static int rest_slot(const char *file)
{
    int i = 0;
    while (i < REST_FILES && g_rest[i].file && strcmp(g_rest[i].file, file))
        i++;
    return i;
}

static uint32_t rest_place(const char *file, uint32_t n)
{
    const int i = rest_slot(file);
    if (i < REST_FILES && g_rest[i].file && n <= g_rest[i].size)
        return g_rest[i].at;    /* (a file that grew since gets a new place, the old one stays unused) */
    if (!g_room && !g_room_tried) {
        /* the first three are free in the native builds; the x32 builds keep malloc there (port/x32/host/host.h)
         * and refuse them, and have the fourth free, between the scratchpad and their mmap range */
        static const uint32_t at[] = {0x50000000u, 0x60000000u, 0x44000000u, 0x74000000u};
        g_room_tried = 1;
        for (int k = 0; k < 4 && !g_room; k++)
            if (xsg_map_at(at[k], REST_ROOM))
                g_room = at[k];
        xsg_logf(g_room ? "[mods] room for big models: %u MB at 0x%08x\n" : "[mods] no room for big models could be had\n",
                 REST_ROOM >> 20, g_room);
    }
    n = (n + 63) & ~63u;
    if (!g_room || i == REST_FILES || REST_ROOM - g_room_used < n)
        return 0;
    if (!g_rest[i].file)
        g_rest[i].file = strdup(file);
    g_rest[i].at = g_room + g_room_used;
    g_rest[i].size = n;
    g_room_used += n;
    return g_rest[i].at;
}

/* the size of the rest of a file in two, 0 for a plain one */
static uint32_t rest_size(const char *file)
{
    unsigned char t[16];
    uint32_t head, n;
    long size = 0;
    FILE *f = xsg_mods_fopen(file, "rb");
    const int two = f && !fseek(f, -16, SEEK_END) && (size = ftell(f)) >= 0 && fread(t, 1, 16, f) == 16 && !memcmp(t + 8, "XSGRELOC", 8);
    if (f)
        fclose(f);
    if (!two)
        return 0;
    memcpy(&head, t, 4);
    memcpy(&n, t + 4, 4);
    const unsigned long long left = 4ull * n + head;
    return left < (unsigned long long)size ? (uint32_t)(size - left) : 0;
}

/* Room for the made model `path` and all that go with it, a body with its faces and those with their other bodies: the
 * disc's face on a mod's body, or a mod's on the disc's, would be drawn with the other's pictures. */
static int rest_together(const char *path)
{
    char file[1800];
    unsigned long long need = 0;
    int files = 0, used = rest_slot("");
    for (int k = 0; xsg_mods_models_with(path, k, file, sizeof file); k++) {
        const uint32_t n = file[0] ? rest_size(file) : 0;
        const int i = rest_slot(file);
        if (n && !(i < REST_FILES && g_rest[i].file && n <= g_rest[i].size))
            need += (n + 63ull) & ~63ull, files++;
    }
    if (need > REST_ROOM - g_room_used || used + files > REST_FILES) {
        xsg_logf("[mods] %s: the mod's is not used, there is no more room for big models (it and the models shown with it "
                 "take %llu KB, %u KB are left); the disc's is used\n", path, need >> 10, (REST_ROOM - g_room_used) >> 10);
        return 0;
    }
    for (int k = 0; files && xsg_mods_models_with(path, k, file, sizeof file); k++) {
        const uint32_t n = file[0] ? rest_size(file) : 0;
        if (n && !rest_place(file, n))
            return 0;           /* (no room could be had at all: rest_place says so) */
    }
    return 1;
}

/* 0: f is a plain file; 1: in two, its rest put in place; -1: in two but broken or no room (the disc's file is used) */
static int rest_open(FILE *f, long size, const char *file, const char *path, uint32_t *first, uint32_t **fix,
                     uint32_t *nfix, uint32_t *rest)
{
    unsigned char t[16];
    if (size < 16 || fseek(f, size - 16, SEEK_SET) || fread(t, 1, 16, f) != 16 || memcmp(t + 8, "XSGRELOC", 8))
        return fseek(f, 0, SEEK_SET) ? -1 : 0;
    uint32_t head, n;
    memcpy(&head, t, 4);
    memcpy(&n, t + 4, 4);
    const char *why = "it is broken";
    if (n < (uint32_t)size / 4 && 16 + 4ull * n + head <= (unsigned long long)size) {
        const uint32_t len = (uint32_t)size - 16 - 4 * n - head;
        *fix = malloc(4 * (size_t)n + 4);
        int ok = *fix && !fseek(f, head + len, SEEK_SET) && fread(*fix, 4, n, f) == n;
        for (uint32_t k = 0; ok && k < n; k++)
            ok = (*fix)[k] % 4 == 0 && (*fix)[k] + 4 <= head;
        if (ok) {
            why = "there is no more room for big models";
            *rest = rest_place(file, len);
            if (*rest && !fseek(f, head, SEEK_SET) && fread((void *)(uintptr_t)*rest, 1, len, f) == len) {
                *first = head;
                *nfix = n;
                xsg_logf("[mods] %s: %u bytes in the game's room, %u at 0x%08x\n", path, head, len, *rest);
                return 1;
            }
        }
        free(*fix);
        *fix = NULL;
    }
    xsg_logf("[mods] %s: %s cannot be used, %s; the disc's is used\n", path, file, why);
    return -1;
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

/* The name under a mod's files/ of a path as the game gives it, into name; 0 for a file no mod can have. */
static int mod_name(const char *path, char *name, size_t size)
{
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
        return 0;
    else if (!strncasecmp(path, "data\\", 5)) {
        path += 5;
        len -= 5;
    }
    snprintf(name, size, "%.*s", len, path);
    return 1;
}

int xsg_mod_has(const char *path)
{
    char name[400], rel[410], file[1800], from[1100];
    xsg_mod_refresh();
    if (!xsg_mods_active() || !path || !mod_name(path, name, sizeof name))
        return 0;
    snprintf(rel, sizeof rel, "files/%s", name);
    return xsg_mods_find(rel, file, sizeof file) || xsg_mods_models_file(name, file, sizeof file, from, sizeof from);
}

int xsg_mod_open(const char *path)
{
    char name[400], rel[410], file[1800], from[1100];
    xsg_mod_refresh();
    if (!xsg_mods_active() || !path || !mod_name(path, name, sizeof name))
        return -1;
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
    /* a model a mod has as a .glb, made into the disc's kind (mods_models.c) */
    const int made = xsg_mods_models_file(path, file, sizeof file, from, sizeof from);
    if (made && !rest_together(path))
        return -1;
    if (made || xsg_mods_find(rel, file, sizeof file)) {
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
        uint32_t first = (uint32_t)size, *fix = NULL, nfix = 0, rest = 0;
        const int two = rest_open(f, size, file, path, &first, &fix, &nfix, &rest);
        if (two < 0) {
            fclose(f);
            return -1;
        }
        const int fd = slot(f, NULL, first, path);
        if (fd < 0) {
            fclose(f);
            free(fix);
        } else {
            mfd[fd - XSG_MOD_FD0].fix = fix;
            mfd[fd - XSG_MOD_FD0].nfix = nfix;
            mfd[fd - XSG_MOD_FD0].rest = rest;
        }
        xsg_logf("[mods] %s <- %s (%ld bytes%s%s)\n", path, made ? from : file, size, made ? ", made: " : "", made ? file : "");
        xsg_inspect_mod(path, made ? from : file);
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
    /* An offset to the rest: it was from the first's start to the rest's right after it.  The game reads the
     * file into one buffer, so that starts at buf - pos. */
    const uint32_t start = (uint32_t)(uintptr_t)buf - mfd[i].pos;
    for (uint32_t k = 0; k < mfd[i].nfix; k++) {
        const uint32_t o = mfd[i].fix[k];
        if (o < mfd[i].pos || o + 4 > mfd[i].pos + (uint32_t)n)
            continue;
        uint32_t v;
        memcpy(&v, (unsigned char *)buf + (o - mfd[i].pos), 4);
        v += mfd[i].rest - start - mfd[i].size;
        memcpy((unsigned char *)buf + (o - mfd[i].pos), &v, 4);
    }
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
    free(mfd[i].fix);
    memset(&mfd[i], 0, sizeof mfd[i]);
    pthread_mutex_unlock(&g_fd_lock);
    return 0;
}
