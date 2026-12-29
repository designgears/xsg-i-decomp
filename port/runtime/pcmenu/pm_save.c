/* The native PC menu, game side: saves.  See pm_save.h; the rules are in port/docs/spec/save.md. */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "pm_save.h"
#include "pm_visit.h"
#include "pm_resume.h"
#include "pm_newgame.h"
#include "pm_common.h"
#include "../areamap.h"
#include "pm_book.h"
#include "pm_scene_music.h"

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <time.h>

#include "../crash.h"
#include "../ps2_card.h"
#include "../xsg_mix.h"
#include "../xsg_rt.h"
#include "../xsg_play.h"
#include "../xsg_settings.h"

/* ---- the game's --------------------------------------------------------------------------------- */

typedef struct { /* include/shared.h XglClock */
    unsigned char status, second, minute, hour, day, month;
    unsigned short year;
} GameClock;

extern unsigned char SaveData[];
extern unsigned char GameLoopState[];
extern unsigned char orgData[];         /* 0x180 a party id, from id 1 */
extern unsigned char MapUnit[];
extern unsigned char enepc[];
extern long long moneyBox;
extern GameClock _CountTime;
extern void *jthreadResetFunc;          /* a scene change waits for the script VM (runtime.c) */
extern char *char_name_6[], *char_name2_7[];

extern void GamePushSaveDataUser(void), GamePopSaveDataUser(void);
extern void FileCheckSumGet(void *source, long long *checksum);
extern int MenuScenarioNoGet(void);
extern int MapGetNo(void);
extern void MapChange2(int map_id);
extern void xsg_ach_progress_save(const char *save), xsg_ach_progress_load(const char *save);   /* achievements.c */
extern void xsg_ach_progress_keep(void), xsg_ach_progress_back(void);
extern void xsg_ach_progress_begin(int taken);
extern char *MapGetName(int map_id);
extern GameClock *PartyTimeUpDate(void);
extern void PartyTimePauseEnd(void);
extern int PartyAllPartyGet(int *out, int mode);
extern int PartyAllPartyGet2(int *out, void *party_state);
extern void xglClockRead(GameClock *clock);
extern unsigned int xglClockDayTime2UInt(GameClock *clock);
extern int xglCdSync(void);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern int xglJpegDecode(void *request);
extern void xglMcWriteMapName(char *icon_sys, int slot);
extern void xglSoundEffectNormalID(int sound_id, int variant);
extern int WIN_checkActiveWindow(void);
extern int SCRIPT_sceneChangeTimeGet(void);
extern int SCRIPT_talkIgnoreGet(void);
extern int SCRIPT_getEventActiveFlag(void);
extern int SCRIPT_getCfTime(void);
extern int xsg_theater_on(void);        /* pm_theater.c: what runs is no game of the player's */
extern int xsg_pm_ask_title(void);      /* pm_system.c: the game's own soft reset, from wherever it is */
extern int xsg_in_game;
extern void tyaElevatorTask(void *peer, int field_offset);
/* xgl_jpeg.c: the encoder's header (quantizers and Huffman tables included), base quantizers, order */
extern unsigned char headerALL[0x26F], LQTableOrg_1[64], CQTableOrg_2[64], ZigZag[64];
int pm_save_thumb_ok(const unsigned char *jpeg, int size);  /* pm_thumb.c */

/* GameLoopState (game.c GameLoopStateLayout_CG) */
enum { GL_ACTOR = 0x04, GL_KIND = 0x0C, GL_FLAGS = 0x10, GL_SCENE = 0x18, GL_BATTLE = 0x1C, GL_ENTRANCE = 0x52,
       GL_POS = 0x200, GL_ROT = 0x210, GL_STATUS = 0x29F40 };
/* SaveData (file.c FileSaveDataPush, game.c GamePushSaveDataUser: its block starts at 0x50) */
enum { SV_VERSION = 0, SV_CHECKSUM = 8, SV_SAVES = 0x10, SV_CLEARS = 0x14, SV_CLOCK = 0x60, SV_PLAY = 0x68, SV_FLAGS = 0x74,
       SV_PARTY = 0x10078, SV_SCENE = 0x10200, SV_POS = 0x10230, SV_ROT = 0x10240, SV_MAP = 0x10250, SV_PART = 0x10252,
       SV_ORG = 0x10404, SV_MONEY = 0x15088, SV_THUMB = 0x15390, SV_THUMB_SIZE = 0x1000,
       SV_OPTIONS = 0x28, SV_OPTIONS_END = 0x48, SV_RADAR = 0x100a6 /* pm_options.c */ };
#define ORG_STRIDE 0x180
#define ORG_LEVEL 0x14
#define IMG PM_SAVE_IMAGE_SIZE
#define MAP_CLEAR 10            /* file.c FILE_UNIT_MAP_NO: "Episode 1 End" */
#define PS2_THUMB_W 128
#define PS2_THUMB_H 112
#define PS2_NAME "BASLUS-20469Xeno"     /* + two digits, from 00 (xgl_mc.c xglMcSetFullPath) */

static int rd32(const void *p) { int v; memcpy(&v, p, 4); return v; }
static unsigned rdu32(const void *p) { unsigned v; memcpy(&v, p, 4); return v; }
static int rd16(const void *p) { short v; memcpy(&v, p, 2); return v; }
static unsigned rdu16(const void *p) { unsigned short v; memcpy(&v, p, 2); return v; }
static long long rd64(const void *p) { long long v; memcpy(&v, p, 8); return v; }

static int gl_kind(void) { return (int)rdu16(GameLoopState + GL_KIND); }
static unsigned gl_flags(void) { return rdu32(GameLoopState + GL_FLAGS); }
static unsigned gl_scene(void) { return rdu32(GameLoopState + GL_SCENE); }
static unsigned char *gl_actor(void) { return (unsigned char *)(uintptr_t)rdu32(GameLoopState + GL_ACTOR); }

static uint32_t crc32_of(const void *data, size_t n)
{
    static uint32_t table[256];
    const unsigned char *p = data;
    uint32_t c = ~0u;
    if (!table[1])
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t v = i;
            for (int k = 0; k < 8; ++k)
                v = v & 1 ? v >> 1 ^ 0xEDB88320u : v >> 1;
            table[i] = v;
        }
    while (n--)
        c = c >> 8 ^ table[(c ^ *p++) & 255];
    return ~c;
}

/* ---- files: paths are UTF-8 with '/' ------------------------------------------------------------ */

#define PATH_MAX_ 1200

static void path_join(char *out, const char *dir, const char *name) { snprintf(out, PATH_MAX_, "%s/%s", dir, name); }

#ifdef _WIN32
/* Settings files may still hold paths in the ANSI code page: what is not UTF-8 is taken as that. */
static const wchar_t *wide(const char *s, wchar_t *w)
{
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, PATH_MAX_) &&
        !MultiByteToWideChar(CP_ACP, 0, s, -1, w, PATH_MAX_))
        w[0] = 0;
    for (wchar_t *c = w; *c; ++c)
        if (*c == L'/')
            *c = L'\\';
    return w;
}

static void narrow(char *out, int n, const wchar_t *w)
{
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL))
        out[0] = 0;
    for (char *c = out; *c; ++c)
        if (*c == '\\')
            *c = '/';
}

static FILE *fs_open(const char *path, const char *mode)
{
    wchar_t w[PATH_MAX_], m[8];
    return _wfopen(wide(path, w), wide(mode, m));
}
static int fs_sync(FILE *f) { return fflush(f) || _commit(_fileno(f)); }
static int fs_mkdir(const char *path)
{
    wchar_t w[PATH_MAX_];
    return CreateDirectoryW(wide(path, w), NULL) || GetLastError() == ERROR_ALREADY_EXISTS ? 0 : -1;
}
static int fs_is(const char *path, int dir)
{
    wchar_t w[PATH_MAX_];
    const DWORD a = GetFileAttributesW(wide(path, w));
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY) == !dir;
}
/* Replaces `to`.  A virus scanner or an indexer may hold a new file for a moment, often longer than a few frames: about a
   second of tries (the writes run on their own thread). */
static int fs_move(const char *from, const char *to)
{
    wchar_t a[PATH_MAX_], b[PATH_MAX_];
    wide(from, a), wide(to, b);
    for (int i = 0; i < 25; ++i) {
        if (MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return 0;
        const DWORD e = GetLastError();
        if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION)
            break;
        Sleep(40);
    }
    return -1;
}
static void fs_remove(const char *path)
{
    wchar_t w[PATH_MAX_];
    DeleteFileW(wide(path, w));
}
#else
static FILE *fs_open(const char *path, const char *mode) { return fopen(path, mode); }
static int fs_sync(FILE *f) { return fflush(f) || fsync(fileno(f)); }
static int fs_mkdir(const char *path) { return mkdir(path, 0755) == 0 || errno == EEXIST ? 0 : -1; }
static int fs_is(const char *path, int dir)
{
    struct stat st;
    return stat(path, &st) == 0 && !!S_ISDIR(st.st_mode) == !!dir;
}
static int fs_move(const char *from, const char *to)
{
    char dir[PATH_MAX_];
    if (rename(from, to) != 0)
        return -1;
    snprintf(dir, sizeof dir, "%s", to);    /* the rename itself on the disk */
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = 0;
        int fd = open(dir, O_RDONLY);
        if (fd >= 0) {
            fsync(fd);
            close(fd);
        }
    }
    return 0;
}
static void fs_remove(const char *path) { unlink(path); }
#endif

static int fs_mkdirs(const char *path)
{
    char p[PATH_MAX_];
    snprintf(p, sizeof p, "%s", path);
    for (char *c = p + 1; *c; ++c)
        if (*c == '/' && c[-1] != ':' && c[-1] != '/') {
            *c = 0;
            fs_mkdir(p);
            *c = '/';
        }
    fs_mkdir(p);
    return fs_is(p, 1) ? 0 : -1;
}

typedef struct {
    char name[256];
    int is_dir;
    long long size, mtime;      /* mtime: any unit, only compared */
} FsEntry;

/* Everything in a folder, malloc'd (free it); the count, or -1. */
static int fs_list(const char *dir, FsEntry **out)
{
    FsEntry *v = NULL;
    int n = 0, cap = 0;
    *out = NULL;
#ifdef _WIN32
    char pat[PATH_MAX_];
    wchar_t w[PATH_MAX_];
    WIN32_FIND_DATAW fd;
    path_join(pat, dir, "*");
    HANDLE h = FindFirstFileW(wide(pat, w), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    do {
        FsEntry e;
        narrow(e.name, sizeof e.name, fd.cFileName);
        e.is_dir = !!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
        e.size = (long long)fd.nFileSizeHigh << 32 | fd.nFileSizeLow;
        e.mtime = (long long)fd.ftLastWriteTime.dwHighDateTime << 32 | fd.ftLastWriteTime.dwLowDateTime;
#else
    DIR *d = opendir(dir);
    struct dirent *de;
    if (!d)
        return -1;
    while ((de = readdir(d))) {
        FsEntry e;
        char p[PATH_MAX_];
        struct stat st;
        snprintf(e.name, sizeof e.name, "%s", de->d_name);
        path_join(p, dir, e.name);
        if (stat(p, &st) != 0)
            continue;
        e.is_dir = !!S_ISDIR(st.st_mode);
        e.size = (long long)st.st_size;
        e.mtime = (long long)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
#endif
        if (!e.name[0] || !strcmp(e.name, ".") || !strcmp(e.name, ".."))
            continue;
        if (n == cap) {
            FsEntry *nv = realloc(v, (size_t)(cap = cap ? cap * 2 : 64) * sizeof *v);
            if (!nv)
                break;
            v = nv;
        }
        v[n++] = e;
#ifdef _WIN32
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    }
    closedir(d);
#endif
    *out = v;
    return n;
}

/* The first `part` bytes of a file (all of a shorter one), malloc'd, and its whole size; NULL when it cannot be
   read or is larger than max. */
static unsigned char *fs_read_part(const char *path, size_t *n, size_t max, size_t part)
{
    FILE *f = fs_open(path, "rb");
    unsigned char *b = NULL;
    long size;
    *n = 0;
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0 && (size_t)size <= max && fseek(f, 0, SEEK_SET) == 0) {
        if (part > (size_t)size)
            part = (size_t)size;
        if ((b = malloc(part)) != NULL && fread(b, 1, part, f) != part) {
            free(b);
            b = NULL;
        }
        if (b)
            *n = (size_t)size;
    }
    fclose(f);
    return b;
}
static unsigned char *fs_read(const char *path, size_t *n, size_t max) { return fs_read_part(path, n, max, max); }

/* Size and time of one file, as fs_list gives them; 0 if it is there */
static int fs_stat(const char *path, long long *size, long long *mtime)
{
#ifdef _WIN32
    wchar_t w[PATH_MAX_];
    WIN32_FIND_DATAW fd;
    const HANDLE f = FindFirstFileW(wide(path, w), &fd);
    if (f == INVALID_HANDLE_VALUE)
        return -1;
    FindClose(f);
    *size = (long long)fd.nFileSizeHigh << 32 | fd.nFileSizeLow;
    *mtime = (long long)fd.ftLastWriteTime.dwHighDateTime << 32 | fd.ftLastWriteTime.dwLowDateTime;
#else
    struct stat st;
    if (stat(path, &st) != 0)
        return -1;
    *size = (long long)st.st_size;
    *mtime = (long long)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
#endif
    return 0;
}

/* Writes b to a new file next to `path` and gets it onto the disk; the caller moves it into place. */
static int fs_write_tmp(const char *path, char *tmp, const void *b, size_t n)
{
    snprintf(tmp, PATH_MAX_, "%s.tmp", path);
    FILE *f = fs_open(tmp, "wb");
    if (!f)
        return -1;
    int bad = fwrite(b, 1, n, f) != n;
    bad |= fs_sync(f) != 0;
    bad |= fclose(f) != 0;
    if (bad)
        fs_remove(tmp);
    return bad ? -1 : 0;
}

static int ends_with(const char *s, const char *tail)
{
    const size_t a = strlen(s), b = strlen(tail);
    return a >= b && !strcmp(s + a - b, tail);
}

/* stem + ext in dir, or stem-2, stem-3, ... if that is taken */
static void unique_name(char *out, int size, const char *dir, const char *stem, const char *ext)
{
    char p[PATH_MAX_];
    for (int i = 1; i < 10000; ++i) {
        if (i == 1)
            snprintf(out, (size_t)size, "%.48s%s", stem, ext);
        else
            snprintf(out, (size_t)size, "%.48s-%d%s", stem, i, ext);
        path_join(p, dir, out);
        if (!fs_is(p, 0) && !fs_is(p, 1))
            return;
    }
}

/* ---- the game's save image ---------------------------------------------------------------------- */

static long long image_sum(const unsigned char *img)
{
    long long sum = 0;
    FileCheckSumGet((void *)(uintptr_t)img, &sum);
    return sum;
}

/* What the PS2's list accepts (file.c FileObjectDataInput): save version 3 and its checksum. */
static int image_ok(const unsigned char *img)
{
    return rd64(img + SV_VERSION) == 3 && rd64(img + SV_CHECKSUM) == image_sum(img);
}

static int image_flag(const unsigned char *img, int bit)
{
    return img[SV_FLAGS + (bit >> 3)] >> (bit & 7) & 1;
}

/* menu_1.c MenuScenarioNoGet on a save image: the last story flag set, by these ranges */
static int image_scenario(const unsigned char *img)
{
    static const struct { short no, start, end; } r[] = {
        {500, 500, 500}, {400, 400, 399}, {399, 399, 300}, {197, 197, 100}, {56, 56, 1},
    };
    int no = 0;
    for (size_t i = 0; i < sizeof r / sizeof r[0]; ++i) {
        no = r[i].no;
        for (int f = r[i].start; f >= r[i].end; --f, --no)
            if (image_flag(img, f))
                return no;
    }
    return no;
}

static int part_of(int scenario) /* file.c:594 */
{
    return scenario >= 0x12D ? 3 : scenario >= 0x65 ? 2 : 1;
}

/* The play time record is a date: day 1 is the first (party.c PartyTimeInit, PartyTimeDispChange). */
static int play_seconds(const unsigned char *clock)
{
    GameClock c;
    memcpy(&c, clock, sizeof c);
    return (c.day ? c.day - 1 : 0) * 86400 + c.hour * 3600 + c.minute * 60 + c.second;
}

/* Money is 64 bits in the save; the game keeps it at 999,999,999 or less. */
static int money_of(long long m) { return m < 0 ? 0 : m > 0x7fffffff ? 0x7fffffff : (int)m; }

static void member_name(char *out, int size, int id, int scenario)
{
    const char *s = id >= 1 && id <= 12 ? char_name_6[id] : NULL;
    if (id == 5 && scenario < 0x6C)     /* menu_1.c MenuCharNameGet */
        s = char_name2_7[0];
    pm_text(out, size, s);
}

/* ---- places: endou\savemap.bin, the PS2's own list of the maps one can save in ------------------ */

#define PLACE_SIZE 0x46         /* area[33], place[33], map number (menu_1.c SaveMapText) */
#define PLACE_N 37
static unsigned char g_places[0x1000] __attribute__((aligned(64)));
static int g_places_ok;

static void places_load(void)
{
    if (!g_places_ok && xglCdSync() == 0)
        g_places_ok = xglCdReadFile("data\\endou\\savemap.bin", g_places, 0, 1) >= PLACE_N * PLACE_SIZE;
}

static void place_text(char *out, const unsigned char *s)
{
    char raw[34];
    memcpy(raw, s, 33);
    raw[33] = 0;
    pm_text(out, PM_NAME, raw);
    for (char *p = out; (p = strstr(p, "##")) != NULL; ++p)     /* the font's escape for one '#' */
        memmove(p, p + 1, strlen(p));
    pm_place(out);
}

/* The area and the place of a map.  Rooms without a save point are not in the PS2's list: they get the
   area of a listed map of the same set ("MC_VOK..": Woglinde) and no place. */
static void map_text(int map, char *area, char *place, char *map_name)
{
    const char *name = map >= 0 && map < 0x71E ? MapGetName(map) : NULL;
    area[0] = place[0] = 0;
    snprintf(map_name, 16, "%s", name ? name : "");
    if (!g_places_ok)
        return;
    for (int i = 0; i < PLACE_N; ++i) {
        const unsigned char *e = g_places + i * PLACE_SIZE;
        if (rd16(e + 0x42) == map) {
            place_text(area, e);
            place_text(place, e + 33);
            return;
        }
    }
    for (int i = 0; name && i < PLACE_N; ++i) {
        const unsigned char *e = g_places + i * PLACE_SIZE;
        const int m = rd16(e + 0x42);
        const char *n = m >= 11 && m < 0x71E && m != 40 ? MapGetName(m) : NULL; /* 40: the simulator, in MC_VOK */
        if (n && !strncmp(n, name, 6)) {
            place_text(area, e);
            return;
        }
    }
}

/* ---- pictures ----------------------------------------------------------------------------------- */

#define THUMB_MAX_W 640
#define THUMB_MAX_H 360
static unsigned char *g_thumb;          /* of the saves made in the menu that is open: RGB, g_thumb_w x g_thumb_h */
static int g_thumb_w, g_thumb_h;

/* A save of the field's that is still being written has a picture of its own (PmSavePicture): it is not waited for.
   The menu's own saves have ended when their command is answered (save_to). */
unsigned char *pm_save_thumb(int w, int h)
{
    free(g_thumb);
    g_thumb = NULL;
    g_thumb_w = g_thumb_h = 0;
    if (w >= 8 && h >= 8 && w <= THUMB_MAX_W && h <= THUMB_MAX_H && (g_thumb = calloc((size_t)w * (size_t)h, 3)) != NULL)
        g_thumb_w = w, g_thumb_h = h;
    return g_thumb;
}

typedef struct {
    unsigned char *out;
    int n, max, bits;
    unsigned acc;
} JpegBits;

static void jpeg_byte(JpegBits *j, int b)
{
    if (j->n < j->max)
        j->out[j->n] = (unsigned char)b;
    j->n++;                             /* past max: too large, the caller sees it */
}

static void jpeg_put(JpegBits *j, unsigned code, int len)
{
    j->acc = j->acc << len | (code & ((1u << len) - 1));
    j->bits += len;
    while (j->bits >= 8) {
        const int b = (int)(j->acc >> (j->bits - 8) & 255);
        jpeg_byte(j, b);
        if (b == 255)
            jpeg_byte(j, 0);
        j->bits -= 8;
    }
    j->acc &= (1u << j->bits) - 1;
}

typedef struct { unsigned short code; unsigned char len; } JpegCode;

static void jpeg_codes(JpegCode *t, const unsigned char *dht)   /* 16 counts, then the symbols */
{
    const unsigned char *sym = dht + 16;
    unsigned code = 0;
    memset(t, 0, 256 * sizeof *t);
    for (int len = 1; len <= 16; ++len, code <<= 1)
        for (int k = dht[len - 1]; k > 0; --k, ++sym) {
            t[*sym].code = (unsigned short)code++;
            t[*sym].len = (unsigned char)len;
        }
}

static void jpeg_value(JpegBits *j, const JpegCode *t, int run, int v)
{
    int len = 0;
    for (int a = v < 0 ? -v : v; a; a >>= 1)
        ++len;
    jpeg_put(j, t[run << 4 | len].code, t[run << 4 | len].len);
    if (len)
        jpeg_put(j, (unsigned)(v < 0 ? v - 1 : v), len);
}

/* The picture the PS2 would show for this save: 128 x 112, in the format xglJpegEncode writes (its own
   header and Huffman tables, 4:4:4), at most 0x1000 bytes.  Not needed by the port; it keeps the save
   image complete, so an exported save works on a PS2 (which would hang on an empty one). */
static int jpeg_try(unsigned char *out, const unsigned char *rgb, int quality)
{
    static JpegCode dc[2][256], ac[2][256];
    unsigned char q[2][64];
    float cs[8][8];
    int pred[3] = {0, 0, 0};
    JpegBits j = {out, 0, SV_THUMB_SIZE, 0, 0};

    for (int i = 0; i < 64; ++i)
        for (int c = 0; c < 2; ++c) {
            const int v = ((c ? CQTableOrg_2 : LQTableOrg_1)[i] * (5000 / quality) + 50) / 100;
            q[c][i] = (unsigned char)(v < 1 ? 1 : v > 255 ? 255 : v);
        }
    memcpy(out, headerALL, 0x26F);
    j.n = 0x26F;
    for (int i = 0; i < 64; ++i) {
        out[25 + i] = q[0][ZigZag[i]];
        out[94 + i] = q[1][ZigZag[i]];
    }
    out[163] = 0, out[164] = PS2_THUMB_H, out[165] = 0, out[166] = PS2_THUMB_W;
    out[169] = 0x11;                    /* 4:4:4 */
    jpeg_codes(dc[0], headerALL + 0xB6);
    jpeg_codes(ac[0], headerALL + 0xD7);
    jpeg_codes(dc[1], headerALL + 0x18E);
    jpeg_codes(ac[1], headerALL + 0x1AF);
    for (int u = 0; u < 8; ++u)
        for (int x = 0; x < 8; ++x)
            cs[u][x] = (u ? 0.5f : 0.35355339f) * cosf((float)((2 * x + 1) * u) * 3.14159265f / 16.0f);

    for (int by = 0; by < PS2_THUMB_H; by += 8)
        for (int bx = 0; bx < PS2_THUMB_W; bx += 8)
            for (int c = 0; c < 3; ++c) {
                static const float k[3][4] = {
                    {0.299f, 0.587f, 0.114f, -128.0f}, {-0.16874f, -0.33126f, 0.5f, 0}, {0.5f, -0.41869f, -0.08131f, 0}};
                const int t = c > 0;
                float px[8][8], tmp[8][8];
                int f[64], run = 0;
                for (int y = 0; y < 8; ++y)
                    for (int x = 0; x < 8; ++x) {
                        const unsigned char *p = rgb + ((by + y) * PS2_THUMB_W + bx + x) * 3;
                        px[y][x] = p[0] * k[c][0] + p[1] * k[c][1] + p[2] * k[c][2] + k[c][3];
                    }
                for (int y = 0; y < 8; ++y)
                    for (int u = 0; u < 8; ++u) {
                        tmp[y][u] = 0;
                        for (int x = 0; x < 8; ++x)
                            tmp[y][u] += px[y][x] * cs[u][x];
                    }
                for (int v = 0; v < 8; ++v)
                    for (int u = 0; u < 8; ++u) {
                        float s = 0;
                        for (int y = 0; y < 8; ++y)
                            s += tmp[y][u] * cs[v][y];
                        s /= q[t][v * 8 + u];
                        f[v * 8 + u] = (int)(s < 0 ? s - 0.5f : s + 0.5f);
                    }
                jpeg_value(&j, dc[t], 0, f[0] - pred[c]);
                pred[c] = f[0];
                for (int i = 1; i < 64; ++i) {
                    const int v = f[ZigZag[i]];
                    if (!v) {
                        ++run;
                        continue;
                    }
                    for (; run > 15; run -= 16)
                        jpeg_put(&j, ac[t][0xF0].code, ac[t][0xF0].len);
                    jpeg_value(&j, ac[t], run, v);
                    run = 0;
                }
                if (run)
                    jpeg_put(&j, ac[t][0].code, ac[t][0].len);
            }
    if (j.bits)
        jpeg_put(&j, 0x7f, 8 - j.bits);
    jpeg_byte(&j, 0xFF);
    jpeg_byte(&j, 0xD9);
    return j.n <= j.max ? j.n : -1;
}

/* A save's picture (w x h RGB; black without one), scaled to the PS2's size, into the save image. */
static void image_thumb_set(unsigned char *dst, const unsigned char *rgb, int w, int h)
{
    static const int quality[] = {30, 20, 12, 6, 3};    /* the PS2 uses 30 and stops the game when it is too large */
    unsigned char *small = calloc(PS2_THUMB_W * PS2_THUMB_H, 3);
    memset(dst, 0, SV_THUMB_SIZE);
    if (!small)
        return;
    for (int y = 0; rgb && y < PS2_THUMB_H; ++y)
        for (int x = 0; x < PS2_THUMB_W; ++x) {
            const int x0 = x * w / PS2_THUMB_W, y0 = y * h / PS2_THUMB_H;
            int x1 = (x + 1) * w / PS2_THUMB_W, y1 = (y + 1) * h / PS2_THUMB_H, s[3] = {0, 0, 0};
            x1 += x1 <= x0, y1 += y1 <= y0;
            for (int v = y0; v < y1; ++v)
                for (int u = x0; u < x1; ++u)
                    for (int c = 0; c < 3; ++c)
                        s[c] += rgb[(v * w + u) * 3 + c];
            for (int c = 0; c < 3; ++c)
                small[(y * PS2_THUMB_W + x) * 3 + c] = (unsigned char)(s[c] / ((x1 - x0) * (y1 - y0)));
        }
    for (size_t i = 0; i < sizeof quality / sizeof quality[0]; ++i) {
        memset(dst, 0, SV_THUMB_SIZE);
        if (jpeg_try(dst, small, quality[i]) > 0)
            break;
    }
    free(small);
}

/* A PS2 save's own picture as RGB (malloc'd), by the game's decoder.  That one trusts its input: only a
   picture the game itself could have written is given to it (pm_thumb.c). */
static unsigned char *image_thumb_get(const unsigned char *jpeg)
{
    struct { uint32_t source, destination; unsigned char zero[24]; } req;
    unsigned char *rgba, *rgb;

    if (!pm_save_thumb_ok(jpeg, SV_THUMB_SIZE))
        return NULL;
    rgba = calloc(PS2_THUMB_W * PS2_THUMB_H, 4);
    rgb = malloc(PS2_THUMB_W * PS2_THUMB_H * 3);
    if (rgba && rgb) {
        memset(&req, 0, sizeof req);
        req.source = (uint32_t)(uintptr_t)jpeg;
        req.destination = (uint32_t)(uintptr_t)rgba;
        xglJpegDecode(&req);
        for (int i = 0; i < PS2_THUMB_W * PS2_THUMB_H; ++i)
            memcpy(rgb + i * 3, rgba + i * 4, 3);
    } else {
        free(rgb);
        rgb = NULL;
    }
    free(rgba);
    return rgb;
}

/* ---- the folder and its list -------------------------------------------------------------------- */

typedef struct {
    PmSaveFile h;               /* of the .bak when flags has BACKUP */
    PmSaveEntry e;
    long long mtime, size;
} Slot;

static char g_save_dir[PM_SAVE_DIR], g_problem[PM_MSG], g_path[PM_SAVE_DIR];
static Slot *g_slots;           /* newest first */
static int g_n, g_gen, g_ctx, g_last_id, g_deleted_id;

/* A stable id for a file name (FNV-1a), never 0 */
static int id_of(const char *file)
{
    uint32_t h = 2166136261u;
    for (; *file; ++file)
        h = (h ^ (unsigned char)*file) * 16777619u;
    h &= 0x7fffffff;
    return h ? (int)h : 1;
}

static Slot *slot_of(int id)
{
    for (int i = 0; i < g_n; ++i)
        if (g_slots[i].e.id == id)
            return &g_slots[i];
    return NULL;
}

/* The folder on Windows was "Xenosaga Episode I" up to v0.1.52: the first start under the new name takes the old one over,
   saves, texture packs and all.  Where it cannot be renamed (a file in it is open), it stays the one in use until it can. */
static void from_old_name(char *dir)
{
    static const char added[] = " Redux";
    const size_t n = strlen(dir), k = sizeof added - 1;
    char old[PM_SAVE_DIR];
    for (char *c = dir; *c; ++c)
        if (*c == '\\')
            *c = '/';
    if (n <= k || n >= sizeof old || strcmp(dir + n - k, added) || fs_is(dir, 1))
        return;
    memcpy(old, dir, n + 1);
    old[n - k] = 0;
    if (!fs_is(old, 1))
        return;
    if (fs_move(old, dir) == 0)
        xsg_logf("[save] folder renamed: %s -> %s\n", old, dir);
    else
        memcpy(dir, old, n - k + 1);
}

static void default_dir(char *out, size_t size)
{
#ifdef _WIN32
    /* the user's Saved Games folder, wherever it was moved to; shell32 is asked at run time so that the
       game needs no further import library */
    typedef HRESULT(WINAPI * KnownFolder)(const GUID *, DWORD, HANDLE, wchar_t **);
    typedef void(WINAPI * TaskFree)(void *);
    static const GUID saved_games = {0x4C5C32FF, 0xBB9D, 0x43B0, {0xB5, 0xB4, 0x2D, 0x72, 0xE5, 0x4E, 0xAA, 0xA4}};
    HMODULE shell = LoadLibraryW(L"shell32.dll"), ole = LoadLibraryW(L"ole32.dll");
    KnownFolder known = shell ? (KnownFolder)(void *)GetProcAddress(shell, "SHGetKnownFolderPath") : NULL;
    TaskFree release = ole ? (TaskFree)(void *)GetProcAddress(ole, "CoTaskMemFree") : NULL;
    char base[PM_SAVE_DIR] = "";
    wchar_t *w = NULL;
    if (known && release) {
        if (known(&saved_games, 0x8000 /* KF_FLAG_CREATE */, NULL, &w) == S_OK && w)
            narrow(base, sizeof base, w);
        release(w);
    }
    if (!base[0]) {
        const wchar_t *home = _wgetenv(L"USERPROFILE");
        narrow(base, sizeof base, home ? home : L".");
        strncat(base, "/Saved Games", sizeof base - strlen(base) - 1);
    }
    snprintf(out, size, "%.480s/Xenosaga Episode I Redux", base);
    from_old_name(out);
#else
    /* XSG_WIN_SAVES: the 64-bit game on Windows, whose runtime is this Linux code, gets the folder
       above from its host (port/x32/host/host_win_core.c) */
    const char *w = getenv("XSG_WIN_SAVES"), *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (w && *w) {
        snprintf(out, size, "%.500s", w);
        from_old_name(out);
    } else if (x && *x)
        snprintf(out, size, "%s/xsg/saves", x);
    else
        snprintf(out, size, "%s/.local/share/xsg/saves", h && *h ? h : ".");
#endif
}

static int g_listed;            /* g_slots is what g_save_dir holds, but for changes made by other programs */
static int job_end(int wait);

/* Settles which folder the saves are in: g_save_dir. */
static void dir_name(void)
{
    static unsigned gen = ~0u;
    if (gen != xsg_cfg_gen) {
        job_end(1);
        char was[PM_SAVE_DIR];
        const char *d = xsg_cfg("game.save_dir");
        gen = xsg_cfg_gen;
        memcpy(was, g_save_dir, sizeof was);
        if (d)
            snprintf(g_save_dir, sizeof g_save_dir, "%s", d);
        else
            default_dir(g_save_dir, sizeof g_save_dir);
        for (char *c = g_save_dir; *c; ++c)
            if (*c == '\\')
                *c = '/';
        for (size_t n = strlen(g_save_dir); n > 1 && g_save_dir[n - 1] == '/' && g_save_dir[n - 2] != ':'; --n)
            g_save_dir[n - 1] = 0;
        if (strcmp(was, g_save_dir)) {       /* another folder: another list */
            g_n = g_listed = 0;
            xsg_logf("[save] folder: %s\n", g_save_dir);
        }
    }
}

/* The save folder, made if need be; 0 when it can be used.  wait: for the writer first (it writes there). */
static int dir_ready(int wait)
{
    if (wait)
        job_end(1);
    dir_name();
    g_problem[0] = 0;
    if (fs_mkdirs(g_save_dir) != 0) {
        TF(g_problem, sizeof g_problem, "The save folder cannot be created: %.200s", g_save_dir);
        return -1;
    }
    return 0;
}

enum { FILE_GOOD, FILE_DAMAGED, FILE_NEWER };
#define FILE_LIMIT (sizeof(PmSaveFile) + IMG + THUMB_MAX_W * THUMB_MAX_H * 3 + 65536)

/* b: the first `got` bytes of a file of n */
static int check_file(const unsigned char *b, size_t n, size_t got, PmSaveFile *h)
{
    memset(h, 0, sizeof *h);
    if (!b || got < sizeof *h)
        return FILE_DAMAGED;
    memcpy(h, b, sizeof *h);
    if (memcmp(h->magic, PM_SAVE_MAGIC, 8))
        return FILE_DAMAGED;
    if (h->version > PM_SAVE_VERSION)
        return FILE_NEWER;
    const uint32_t crc = h->header_crc;
    h->header_crc = 0;
    if (h->header_size != sizeof *h || crc32_of(h, sizeof *h) != crc)
        return FILE_DAMAGED;
    h->header_crc = crc;
    if (h->image_size != IMG || h->image_offset > got || got - h->image_offset < IMG ||
        crc32_of(b + h->image_offset, IMG) != h->image_crc || h->party_n < 0 || h->party_n > 6)
        return FILE_DAMAGED;
    /* a bad picture does not make a bad save; it is checked where it was read */
    if (h->thumb_format != PM_THUMB_RGB8 || h->thumb_w < 1 || h->thumb_h < 1 || h->thumb_w > THUMB_MAX_W ||
        h->thumb_h > THUMB_MAX_H || h->thumb_size != (uint32_t)(h->thumb_w * h->thumb_h * 3) || h->thumb_offset > n ||
        n - h->thumb_offset < h->thumb_size ||
        (got == n && crc32_of(b + h->thumb_offset, h->thumb_size) != h->thumb_crc))
        h->thumb_format = PM_THUMB_NONE;
    return FILE_GOOD;
}

#define FILE_PART (sizeof(PmSaveFile) + IMG)    /* the picture comes after: the list needs none of it */

/* The save of a file: its image, malloc'd and 16-aligned enough for the game's copies, or NULL. */
static unsigned char *read_save(const char *file, const char *suffix, PmSaveFile *h, int *state)
{
    char p[PATH_MAX_];
    size_t n;
    snprintf(p, sizeof p, "%s/%s%s", g_save_dir, file, suffix);
    unsigned char *b = fs_read_part(p, &n, FILE_LIMIT, FILE_PART), *img = NULL;
    *state = check_file(b, n, n < FILE_PART ? n : FILE_PART, h);
    if (*state == FILE_GOOD && (img = malloc(IMG)) != NULL) {
        memcpy(img, b + h->image_offset, IMG);
        if (!image_ok(img)) {
            free(img);
            img = NULL;
        }
    }
    if (*state == FILE_GOOD && !img)
        *state = FILE_DAMAGED;
    free(b);
    return img;
}

static void entry_fill(Slot *s)
{
    const PmSaveFile *h = &s->h;
    PmSaveEntry *e = &s->e;     /* file, id, flags, note are set */
    e->kind = h->kind;
    e->flags |= h->flags & 0xff;
    e->time_lo = h->time_lo, e->time_hi = h->time_hi;
    e->year = h->clock[0], e->month = h->clock[1], e->day = h->clock[2];
    e->hour = h->clock[3], e->minute = h->clock[4], e->second = h->clock[5];
    e->play_seconds = h->play_seconds;
    e->scenario = h->scenario, e->part = h->part, e->disc = h->disc, e->map = h->map, e->scene = h->scene;
    e->money = h->money, e->saves = h->saves, e->card_slot = h->card_slot, e->round = h->round;
    e->mix = xsg_mix_of(h->mix, (int)sizeof h->mix, &e->mix_seed);
    e->can_entrance = h->entry_valid != 0;
    e->resume = h->resume == PM_RESUME_ENTRANCE && h->entry_valid ? PM_RESUME_ENTRANCE : PM_RESUME_EXACT;
    e->party_n = h->party_n;
    for (int i = 0; i < h->party_n; ++i) {
        e->party[i].id = h->party[i].id;
        e->party[i].level = h->party[i].level;
        member_name(e->party[i].name, sizeof e->party[i].name, h->party[i].id, h->scenario);
    }
    e->thumb_format = h->thumb_format;
    if (h->thumb_format) {
        e->thumb_w = h->thumb_w, e->thumb_h = h->thumb_h;
        e->thumb_offset = (int)h->thumb_offset, e->thumb_size = (int)h->thumb_size;
        snprintf(e->thumb_file, sizeof e->thumb_file, "%.74s%s", e->file, e->flags & PM_SAVEF_BACKUP ? ".bak" : "");
    }
    snprintf(e->name, sizeof e->name, "%.47s", h->name);
    snprintf(e->area, sizeof e->area, "%.47s", h->area);
    snprintf(e->place, sizeof e->place, "%.47s", h->place);
    pm_place(e->area);          /* (saves from before these were written out) */
    pm_place(e->place);
    e->loadable = 1;
    if (e->flags & PM_SAVEF_CLEAR) {
        e->loadable = 0;
        snprintf(e->note, sizeof e->note, "%s", _("Clear data: made after the ending, it cannot be continued."));
    }
}

/* Lists one file.  `gone`: only its .bak is left. */
static void slot_read(Slot *s, const char *file, int gone)
{
    int state = FILE_DAMAGED;
    memset(s, 0, sizeof *s);
    snprintf(s->e.file, sizeof s->e.file, "%s", file);
    s->e.id = id_of(file);
    unsigned char *img = gone ? NULL : read_save(file, "", &s->h, &state);
    if (img) {
        entry_fill(s);
    } else if (state == FILE_NEWER) {
        memset(&s->h, 0, sizeof s->h);
        s->e.flags = PM_SAVEF_NEWER;
        snprintf(s->e.note, sizeof s->e.note, "%s", _("This save was made by a newer version of the game."));
    } else {
        img = read_save(file, ".bak", &s->h, &state);
        s->e.flags = PM_SAVEF_DAMAGED;
        if (img) {
            s->e.flags |= PM_SAVEF_BACKUP;
            TF(s->e.note, sizeof s->e.note, gone ? N_("This save's file is missing. Its previous version, shown here, will be used.")
                     : N_("This save's file is damaged. Its previous version, shown here, will be used."));
            entry_fill(s);
        } else {
            memset(&s->h, 0, sizeof s->h);
            snprintf(s->e.note, sizeof s->e.note, "%s", _("This save is damaged and has no previous version. The file was left as it is."));
        }
        xsg_logf("[save] %s is %s; %s\n", file, gone ? "missing" : "damaged", img ? "using its .bak" : "no good .bak");
    }
    free(img);
}

static long long slot_time(const Slot *s) { return (long long)((uint64_t)s->h.time_hi << 32 | s->h.time_lo); }

static int newest_first(const void *a, const void *b)
{
    const long long x = slot_time(a), y = slot_time(b);
    return x != y ? (x < y ? 1 : -1) : strcmp(((const Slot *)b)->e.file, ((const Slot *)a)->e.file);
}

/* The newest loadable save, for a crash report (crash.c): the list is newest first */
static void note_newest(void)
{
    for (int i = 0; i < g_n; ++i) {
        const PmSaveEntry *e = &g_slots[i].e;
        if (!e->loadable)
            continue;
        char place[2 * PM_NAME + 2];
        snprintf(place, sizeof place, "%s%s%s", e->area, e->area[0] && e->place[0] ? ", " : "", e->place);
        xsg_crash_save(e->kind, slot_time(&g_slots[i]), e->name, place);
        return;
    }
}

/* Reads the folder; only files that changed since are opened. */
static int scan(void)
{
    FsEntry *v = NULL;
    Slot *slots;
    int n = 0, changed = 0;

    if (dir_ready(0) != 0)   /* a menu opens while an autosave is written: what is there now, its own comes by slot_put */
        return -1;
    const int nv = fs_list(g_save_dir, &v);
    if (nv < 0) {
        TF(g_problem, sizeof g_problem, "The save folder cannot be read: %.200s", g_save_dir);
        return -1;
    }
    slots = calloc((size_t)nv + 1, sizeof *slots);
    for (int i = 0; slots && i < nv; ++i) {
        char file[PM_SAVE_FILE];
        int gone = 0;
        if (v[i].is_dir || strlen(v[i].name) >= sizeof file)
            continue;
        snprintf(file, sizeof file, "%.79s", v[i].name);
        if (ends_with(file, PM_SAVE_EXT ".bak")) {  /* listed by itself only when its save is not there */
            file[strlen(file) - 4] = 0;
            for (int k = 0; k < nv && !gone; ++k)
                gone = !strcmp(v[k].name, file);
            if (gone)
                continue;
            gone = 1;
        } else if (!ends_with(file, PM_SAVE_EXT)) {
            continue;
        }
        const Slot *old = slot_of(id_of(file));
        if (old && old->mtime == v[i].mtime && old->size == v[i].size) {
            slots[n++] = *old;
            continue;
        }
        slot_read(&slots[n], file, gone);
        slots[n].mtime = v[i].mtime;
        slots[n++].size = v[i].size;
        changed = 1;
    }
    free(v);
    if (!slots)
        return -1;
    qsort(slots, (size_t)n, sizeof *slots, newest_first);
    if (changed || n != g_n)
        ++g_gen;
    free(g_slots);
    g_slots = slots;
    g_n = n;
    g_listed = 1;
    note_newest();
    return 0;
}

/* A file this process has just written: into the list without reading it back */
static void slot_put(const char *file, const PmSaveFile *h, long long size, long long mtime)
{
    Slot *s = slot_of(id_of(file));
    if (!s) {
        Slot *v = realloc(g_slots, ((size_t)g_n + 1) * sizeof *v);
        if (!v)
            return;
        g_slots = v;
        s = &g_slots[g_n++];
    }
    memset(s, 0, sizeof *s);
    snprintf(s->e.file, sizeof s->e.file, "%s", file);
    s->e.id = id_of(file);
    s->h = *h;
    s->size = size, s->mtime = mtime;
    entry_fill(s);
    qsort(g_slots, (size_t)g_n, sizeof *g_slots, newest_first);
    ++g_gen;
    note_newest();
}

/* ---- writing ------------------------------------------------------------------------------------ */

enum { KEEP_NONE, KEEP_BAK };

/* Puts a save file in place: a temporary file, onto the disk, then renamed over the old one, which first
   becomes the .bak.  A damaged old file never replaces a good .bak: it is set aside as .damaged. */
static int put_file(const char *file, PmSaveFile *head, const unsigned char *img, const unsigned char *thumb, int keep)
{
    char path[PATH_MAX_], tmp[PATH_MAX_], bak[PATH_MAX_];
    PmSaveFile h = *head;
    const size_t tn = thumb ? (size_t)h.thumb_w * (size_t)h.thumb_h * 3 : 0, total = sizeof h + IMG + tn;
    unsigned char *b = malloc(total);
    int rc = -1, moved = 0;

    if (!b)
        return -1;
    memcpy(h.magic, PM_SAVE_MAGIC, 8);
    h.version = PM_SAVE_VERSION;
    h.header_size = sizeof h;
    h.image_offset = sizeof h;
    h.image_size = IMG;
    h.image_crc = crc32_of(img, IMG);
    h.thumb_format = tn ? PM_THUMB_RGB8 : PM_THUMB_NONE;
    h.thumb_offset = tn ? (uint32_t)(sizeof h + IMG) : 0;
    h.thumb_size = (uint32_t)tn;
    h.thumb_crc = tn ? crc32_of(thumb, tn) : 0;
    if (!tn)
        h.thumb_w = h.thumb_h = 0;
    h.header_crc = 0;
    h.header_crc = crc32_of(&h, sizeof h);
    *head = h;
    memcpy(b, &h, sizeof h);
    memcpy(b + sizeof h, img, IMG);
    if (tn)
        memcpy(b + sizeof h + IMG, thumb, tn);

    path_join(path, g_save_dir, file);
    snprintf(bak, sizeof bak, "%.1190s.bak", path);
    if (fs_write_tmp(path, tmp, b, total) == 0) {
        if (fs_is(path, 0)) {
            PmSaveFile old;
            int state;
            unsigned char *was = read_save(file, "", &old, &state);
            free(was);
            if (!was) {
                char aside[PM_SAVE_FILE + 24], stem[PM_SAVE_FILE];
                snprintf(stem, sizeof stem, "%.70s", file);
                unique_name(aside, sizeof aside, g_save_dir, stem, ".damaged");
                path_join(bak, g_save_dir, aside);
                moved = fs_move(path, bak) == 0;
            } else if (keep == KEEP_BAK) {
                moved = fs_move(path, bak) == 0;
            }
        }
        rc = fs_move(tmp, path);
        if (rc != 0) {
            fs_remove(tmp);
            if (moved)
                fs_move(bak, path);
        }
    }
    free(b);
    return rc;
}

static void set_time(PmSaveFile *h, time_t t)
{
    const long long v = (long long)t;
    const struct tm *p = localtime(&t);
    h->time_lo = (uint32_t)v;
    h->time_hi = (uint32_t)((uint64_t)v >> 32);
    if (p) {
        h->clock[0] = p->tm_year + 1900, h->clock[1] = p->tm_mon + 1, h->clock[2] = p->tm_mday;
        h->clock[3] = p->tm_hour, h->clock[4] = p->tm_min, h->clock[5] = p->tm_sec;
    }
}

static void header_sum(PmSaveFile *h, const unsigned char *img)
{
    const long long sum = rd64(img + SV_CHECKSUM);
    h->game_sum_lo = (uint32_t)sum;
    h->game_sum_hi = (uint32_t)((uint64_t)sum >> 32);
}

/* All a header says that is in the save image itself */
static void header_of(PmSaveFile *h, unsigned char *img)
{
    int ids[16] = {0};
    h->play_seconds = play_seconds(img + SV_PLAY);
    h->scenario = image_scenario(img);
    h->part = part_of(h->scenario);
    h->disc = 1;
    h->map = rd16(img + SV_MAP);
    h->scene = rd32(img + SV_SCENE);
    h->money = money_of(rd64(img + SV_MONEY));
    h->saves = rd32(img + SV_SAVES);
    header_sum(h, img);
    if (h->map == MAP_CLEAR)
        h->flags |= PM_SAVEF_CLEAR;
    map_text(h->map, h->area, h->place, h->map_name);
    const int n = PartyAllPartyGet2(ids, img + SV_PARTY);   /* as the PS2's list (file.c:234) */
    for (int i = 0; i < n && i < 6; ++i)
        if (ids[i] >= 1 && ids[i] <= 32) {
            h->party[h->party_n].id = ids[i];
            h->party[h->party_n++].level = img[SV_ORG + (ids[i] - 1) * ORG_STRIDE + ORG_LEVEL];
        }
}

/* ---- the writer's thread ------------------------------------------------------------------------ */

/* A save is made in two steps.  The game's thread copies its state (image_make, a fraction of a millisecond);
   the writer does the rest: the picture, the checksums, the file, and getting it onto the disk, which takes 10
   to 20 ms on an SSD and far longer on a hard disk that was asleep.  There is one at a time, and whatever else
   touches the folder or the list waits for it (job_end); the list belongs to the game's thread. */
static struct {
    pthread_t thread;
    int busy, threaded, done;
    int hurry;                  /* somebody waits for it: a picture that is not there yet is not waited for */
    int ended;                  /* one that nobody waited for is done: its kind (pm_save_ended) */
    int keep, rc;
    char file[PM_SAVE_FILE];
    PmSaveFile h;
    unsigned char *img, *thumb;
    PmSavePicture later;        /* take: where the picture comes from; else it is g_thumb */
    long long size, mtime;
    double ms, held;            /* what the writer took, and what the game stood still for */
} g_job;

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6;
}

static void *write_job(void *unused)
{
    const double t0 = now_ms();
    char path[PATH_MAX_];
    const int w = g_job.h.thumb_w, h = g_job.h.thumb_h;
    long long sum;

    (void)unused;
    if (g_job.later.take) {
        g_job.thumb = calloc((size_t)w * (size_t)h, 3);
        if (g_job.thumb && !g_job.later.take(g_job.later.seq, g_job.thumb, w, h)) {
            free(g_job.thumb);
            g_job.thumb = NULL;
        }
    }
    image_thumb_set(g_job.img + SV_THUMB, g_job.thumb, w, h);
    sum = image_sum(g_job.img);
    memcpy(g_job.img + SV_CHECKSUM, &sum, 8);
    header_sum(&g_job.h, g_job.img);
    fs_mkdirs(g_save_dir);
    g_job.rc = put_file(g_job.file, &g_job.h, g_job.img, g_job.thumb, g_job.keep);
    path_join(path, g_save_dir, g_job.file);
    fs_stat(path, &g_job.size, &g_job.mtime);
    g_job.ms = now_ms() - t0;
    __atomic_store_n(&g_job.done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static void job_start(void)
{
    pthread_attr_t a;
    g_job.busy = 1;
    g_job.done = g_job.ended = g_job.hurry = 0;
    crc32_of("", 0);            /* its table, before two threads want it */
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256 << 10);
    g_job.threaded = pthread_create(&g_job.thread, &a, write_job, NULL) == 0;
    pthread_attr_destroy(&a);
    if (!g_job.threaded)
        write_job(NULL);
}

/* Takes in what the writer did, if it is done; wait: when it is. */
static int job_end(int wait)
{
    if (!g_job.busy || (!wait && !__atomic_load_n(&g_job.done, __ATOMIC_ACQUIRE)))
        return 0;
    __atomic_store_n(&g_job.hurry, 1, __ATOMIC_RELEASE);
    if (g_job.threaded)
        pthread_join(g_job.thread, NULL);
    g_job.busy = 0;
    free(g_job.img);
    if (g_job.later.take)
        free(g_job.thumb);
    g_job.img = g_job.thumb = NULL;
    if (g_job.rc == 0) {
        slot_put(g_job.file, &g_job.h, g_job.size, g_job.mtime);
        if (g_job.h.kind == PM_SAVE_MANUAL)
            g_last_id = id_of(g_job.file);
    }
    g_job.ended = g_job.h.kind;
    xsg_logf("[save] %s %s/%s in %.1f ms, the game waited %.2f ms\n", g_job.rc ? "could not write" : "wrote", g_save_dir,
             g_job.file, g_job.ms, g_job.later.take ? g_job.held : g_job.held + g_job.ms);
    return 1;
}

static int job_result(PmReply *r)
{
    r->val[0] = id_of(g_job.file);
    g_job.ended = 0;
    if (g_job.rc != 0)
        return pm_deny(r, "The save could not be written, and your saves are as they were. Is the disk full or the folder protected?");
    return r->code = PM_OK;
}

int pm_save_busy(void) { return g_job.busy; }
void pm_save_finish(void) { job_end(1); }

int pm_save_ended(PmReply *r)
{
    job_end(0);
    const int kind = g_job.busy ? 0 : g_job.ended;
    if (!kind)
        return 0;
    memset(r, 0, sizeof *r);
    job_result(r);
    if (kind == PM_SAVE_QUICKSAVE)
        xglSoundEffectNormalID(r->code == PM_OK ? 0x19 : PM_SFX_DENY, 0);
    return kind;
}

/* ---- the room the player is in ------------------------------------------------------------------ */

static struct {
    unsigned scene;
    int valid, entrance, age, autosaved;
    float pos[4], rot[4];
} g_room;
static PmSaveFile g_carry;      /* the save just loaded: its room's entrance is still the one to go back to */
static int g_carry_set;
static struct { int set; float pos[4], rot[4]; } g_face;        /* loaded at the exact place: where the player looked */
static time_t g_auto_time;
static int g_scene_since;        /* a scene autosave was made after the last room autosave */
static int g_auto_scenario = -1;

static int field_scene(unsigned id) { return !(id & 0xF0000000u) && id < 9990; }

/* A lift (Unit.initElevator) starts at its first height when the room is set up again: a player saved
   beside or on it could be left where it no longer reaches. */
static int room_has_lift(void)
{
    for (int i = 0; i < 64; ++i) {
        const unsigned char *u = MapUnit + i * 0x300;
        if (rd16(u + 0xA4) >= 0 && rdu32(u + 0x0C) == (unsigned)(uintptr_t)tyaElevatorTask)
            return 1;
    }
    return 0;
}

int pm_save_safe(int in_menu, char *why, int size, int *exact)
{
    const unsigned flags = gl_flags(), scene = gl_scene();
    const unsigned char *a = gl_actor();
    const char *no = NULL;
    float pos[4] = {0, 0, 0, 0};
    const int map = MapGetNo();

    if (exact)
        *exact = 0;
    if (a)
        memcpy(pos, a + 0x10, sizeof pos);
    if (g_ctx == PM_SAVE_CTX_TITLE)
        no = _("There is no game in progress to save.");
    else if (xsg_theater_on())
        no = _("Nothing is saved in the Theater.");
    else if (gl_kind() == 5 || rdu32(GameLoopState + GL_BATTLE))
        no = _("You cannot save during a battle.");
    else if (gl_kind() != 2 || SCRIPT_getEventActiveFlag() || !field_scene(scene))
        no = _("You cannot save during an event.");
    else if (!in_menu && (flags & 0x04000000))      /* a menu, or a minigame (runtime.c minigameExec) */
        no = _("You cannot save here.");
    else if (scene == 140 || scene == 160)          /* the drill game's rooms: its state is only the script's */
        no = _("You cannot save during the drill game.");
    else if (map <= MAP_CLEAR || !a)
        no = _("You cannot save here.");
    else if ((flags & 0x90000000) || jthreadResetFunc || xglCdSync() || SCRIPT_getCfTime() < 10)
        no = _("You cannot save while the room is loading.");
    /* what keeps the camp menu shut (game.c:2218), talking and a floor trigger's script included */
    else if ((flags & (0x238000 | 0x100000 | 0x3000)) || SCRIPT_talkIgnoreGet() || SCRIPT_sceneChangeTimeGet())
        no = _("You cannot save during an event.");
    else if (!in_menu && (WIN_checkActiveWindow() || GameLoopState[GL_STATUS]))
        no = _("You cannot save right now.");
    else if (rd16(enepc + a[0x80] * 0x38B0 + 0x3830))   /* the state of climbing a ladder (get_ladder.c), or caught */
        no = _("You cannot save while climbing or being attacked.");
    else if (!isfinite(pos[0]) || !isfinite(pos[1]) || !isfinite(pos[2]) || pos[1] < -900.0f)
        no = _("You cannot save here.");
    else if (pm_visit_unsafe(scene))
        no = _("You can save again after leaving this room.");
    if (why && size > 0)
        snprintf(why, (size_t)size, "%s", no ? no : "");
    if (exact)
        *exact = !no && !room_has_lift();
    return !no;
}

int pm_save_tick(void)
{
    static int last_time;
    const int t = SCRIPT_getCfTime();
    const unsigned scene = gl_scene();
    unsigned char *a = gl_actor();

    g_ctx = PM_SAVE_CTX_NONE;   /* the field runs: whatever menu was open is closed */
    pm_visit_tick(scene);
    if (gl_kind() != 2 || !a || xsg_theater_on())
        return 0;
    if (!g_room.valid || g_room.scene != scene || t < last_time) {  /* the scripts' room clock restarts with the room */
        memset(&g_room, 0, sizeof g_room);
        g_room.valid = 1;
        g_room.scene = scene;
        g_room.entrance = rd16(GameLoopState + GL_ENTRANCE);
        memcpy(g_room.pos, a + 0x10, 16);
        memcpy(g_room.rot, a + 0x50, 16);
        if (g_carry_set && (unsigned)g_carry.scene == scene) {
            g_room.autosaved = 1;       /* nothing has happened since the load */
            if (g_face.set && !memcmp(a + 0x10, g_face.pos, 12)) {
                /* the PS2 saved the direction but puts back only the position (game.c Game): the player looked the
                   way the room's script had set for entrance 0 */
                memcpy(a + 0x50, g_face.rot, 16);
                memcpy(a + 0x9E4, &g_face.rot[1], 4);   /* target_angle: else he turns back at once */
            }
            if (g_carry.entry_valid) {
                g_room.entrance = g_carry.entrance;
                memcpy(g_room.pos, g_carry.entry_pos, 16);
                memcpy(g_room.rot, g_carry.entry_rot, 16);
            }
        }
        g_carry_set = g_face.set = 0;
    }
    last_time = t;
    ++g_room.age;
    if (g_room.autosaved || g_room.age < 30 || g_job.busy || !xsg_cfg_on("game.autosave"))
        return 0;
    /* one a room, not more than one a minute unless the story moved on, or a scene was saved since: Continue is then the
       field the scene ended in, not the scene again */
    if (time(NULL) - g_auto_time < 60 && MenuScenarioNoGet() == g_auto_scenario && !g_scene_since)
        return 0;
    return pm_save_safe(0, NULL, 0, NULL);
}

/* ---- saving ------------------------------------------------------------------------------------- */

static int at_save_point(void)      /* game.c:2474: a save symbol, or an EVS terminal */
{
    return g_ctx == PM_SAVE_CTX_POINT || (g_ctx == PM_SAVE_CTX_NONE && gl_kind() == 2 && (gl_flags() & 0x20400000));
}

static int can_write(char *why, int size)
{
    if (size > 0)
        why[0] = 0;
    if (g_ctx == PM_SAVE_CTX_TITLE) {
        snprintf(why, (size_t)size, "%s", _("There is no game in progress to save."));
        return 0;
    }
    if (g_ctx == PM_SAVE_CTX_PAUSE) {
        snprintf(why, (size_t)size, "%s", _("Save in the menu or with a quicksave."));
        return 0;
    }
    if (g_ctx == PM_SAVE_CTX_BREAK || at_save_point())
        return 1;
    if (xsg_cfg_on("game.save_anywhere"))
        return pm_save_safe(1, why, size, NULL);
    snprintf(why, (size_t)size, "%s", _("You can only save at a save point. A quicksave works almost anywhere."));
    return 0;
}

/* Brings SaveData up to date the way the PS2 does before writing a card (file.c FileSaveDataPush, and
   GameStateSave for the position), and copies it; the picture and the checksum are the writer's.
   GameStateSave itself is not called: it would also overwrite the camera the camp menu puts back when it
   closes. */
static void image_make(unsigned char *img, int by_hand)
{
    const unsigned char *a = gl_actor();
    const int map = MapGetNo();
    const short map16 = (short)map;
    const long long version = 3;
    int count;

    if (g_ctx != PM_SAVE_CTX_BREAK && a) {  /* a story break resumes in an event, which places the player */
        memcpy(GameLoopState + GL_POS, a + 0x10, 16);
        memcpy(GameLoopState + GL_ROT, a + 0x50, 16);
    }
    GamePushSaveDataUser();
    memcpy(SaveData + SV_MAP, &map16, 2);
    if (map == MAP_CLEAR) {
        count = rd32(SaveData + SV_CLEARS) + 1;
        memcpy(SaveData + SV_CLEARS, &count, 4);
    }
    memcpy(SaveData + SV_VERSION, &version, 8);
    SaveData[SV_PART] = (unsigned char)part_of(MenuScenarioNoGet());
    if (by_hand) {
        count = rd32(SaveData + SV_SAVES) + 1;
        memcpy(SaveData + SV_SAVES, &count, 4);
    }
    PartyTimeUpDate();
    xglClockRead((GameClock *)(SaveData + SV_CLOCK));
    memcpy(img, SaveData, IMG);
}

/* A name as typed: no control characters, no blanks around it, no half of a UTF-8 character at its end */
static void clean_name(char *out, const char *text)
{
    int n = 0, lead;
    for (int i = 0; i < PM_NAME - 1 && text[i]; ++i)
        if ((unsigned char)text[i] >= 0x20 && text[i] != 0x7f && (n || text[i] != ' '))
            out[n++] = text[i];
    for (lead = n; lead > 0 && ((unsigned char)out[lead - 1] & 0xC0) == 0x80; --lead) {}
    if (lead > 0 && (unsigned char)out[lead - 1] >= 0xC0) {
        const unsigned char b = (unsigned char)out[lead - 1];
        if (n - lead + 1 < (b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : 2))
            n = lead - 1;
    }
    while (n && out[n - 1] == ' ')
        --n;
    memset(out + n, 0, (size_t)(PM_NAME - n));
}

static int g_scene_save;         /* pm_save_scene's: the start of a cutscene; 2: it went on with the room's music */

/* later: the game goes on meanwhile (pm_save_ended says when it is written); NULL: a menu, which waits. */
static int save_to(PmReply *r, int kind, const char *file, const char *name, int exact, const PmSavePicture *later)
{
    PmSaveFile *h = &g_job.h;
    unsigned char *img;
    const int field = g_ctx != PM_SAVE_CTX_BREAK && !at_save_point();
    const double t0 = now_ms();

    job_end(1);
    if (!(img = malloc(IMG)))
        return pm_deny(r, "There is not enough memory to save.");
    places_load();
    memset(h, 0, sizeof *h);
    h->kind = kind;
    h->flags = (field ? PM_SAVEF_FIELD : 0) | (xsg_cheats_used() ? PM_SAVEF_CHEATS : 0) | (g_scene_save ? PM_SAVEF_SCENE : 0);
    h->round = pm_newgame_round();
    image_make(img, kind == PM_SAVE_MANUAL);
    header_of(h, img);
    xsg_areamap_store(h->trail, (int)sizeof h->trail);
    xsg_areamap_store_story(h->trail_story, (int)sizeof h->trail_story);
    xsg_book_store(h->book, (int)sizeof h->book);
    xsg_mix_store(h->mix, (int)sizeof h->mix);
    set_time(h, time(NULL));
    memcpy(h->name, name, PM_NAME);
    h->resume = PM_RESUME_EXACT;
    if (g_scene_save)           /* the way the scene was jumped into, which its script may ask (Runtime.jumpEvent) */
        h->entrance = rd16(GameLoopState + GL_ENTRANCE);
    if (g_scene_save == 2)
        pm_scene_music_keep(&h->music);
    if (g_ctx != PM_SAVE_CTX_BREAK && g_room.valid && g_room.scene == gl_scene()) {
        h->entry_valid = 1;
        h->entrance = g_room.entrance;
        memcpy(h->entry_pos, g_room.pos, 16);
        memcpy(h->entry_rot, g_room.rot, 16);
        if (kind == PM_SAVE_AUTO || (field && !exact))
            h->resume = PM_RESUME_ENTRANCE;
    }
    h->thumb_w = later ? later->w : g_thumb_w, h->thumb_h = later ? later->h : g_thumb_h;
    memset(&g_job.later, 0, sizeof g_job.later);
    if (later)
        g_job.later = *later;
    g_job.thumb = later ? NULL : g_thumb;
    g_job.img = img;
    g_job.keep = kind == PM_SAVE_AUTO ? KEEP_NONE : KEEP_BAK;
    snprintf(g_job.file, sizeof g_job.file, "%s", file);
    char ach[PATH_MAX_];
    path_join(ach, g_save_dir, file);
    xsg_ach_progress_save(ach);     /* what the achievements counted belongs to this save */
    g_job.held = now_ms() - t0;
    job_start();
    r->val[0] = id_of(file);
    if (later)
        return r->code = PM_OK;
    job_end(1);
    return job_result(r);
}

static int write_manual(const PmCmd *c, PmReply *r)
{
    char why[PM_MSG], file[PM_SAVE_FILE], name[PM_NAME];
    int exact = 1;

    if (!can_write(why, sizeof why))
        return pm_deny(r, "%s", why);
    if (dir_ready(1) != 0)
        return pm_deny(r, "%s", g_problem);
    clean_name(name, c->text);
    if (c->arg[0]) {
        const Slot *s = slot_of(c->arg[0]);
        if (!s)
            return pm_bad(r, "save: no such save");
        if (s->e.flags & PM_SAVEF_NEWER)
            return pm_deny(r, "That save was made by a newer version of the game and is left alone.");
        if (s->h.kind == PM_SAVE_AUTO || s->h.kind == PM_SAVE_QUICKSAVE)
            return pm_deny(r, "Autosaves and the quicksave are written by the game. Choose another save.");
        if (s->e.flags & PM_SAVEF_CLEAR && pm_newgame_round())     /* what a New Game+ starts from stays as it is */
            return pm_deny(r, "This is the clear data of a finished game. Make a new save instead.");
        snprintf(file, sizeof file, "%s", s->e.file);
        if (!name[0])
            memcpy(name, s->h.name, PM_NAME);
    } else {
        char stem[40] = "save";
        const time_t t = time(NULL);
        const struct tm *p = localtime(&t);
        if (p)
            strftime(stem, sizeof stem, "%Y%m%d-%H%M%S", p);
        unique_name(file, sizeof file, g_save_dir, stem, PM_SAVE_EXT);
    }
    if (g_ctx != PM_SAVE_CTX_BREAK && !at_save_point())
        pm_save_safe(1, NULL, 0, &exact);
    const int rc = save_to(r, PM_SAVE_MANUAL, file, name, exact, NULL);
    xglSoundEffectNormalID(rc == PM_OK ? 0x19 : PM_SFX_DENY, 0);    /* file.c FILE_SE_SAVE_DONE */
    return rc;
}

static int save_quick(PmReply *r, const PmSavePicture *later)
{
    static const char none[PM_NAME];
    char why[PM_MSG];
    int exact;
    dir_name();
    if (!pm_save_safe(!later, why, sizeof why, &exact))
        return pm_deny(r, "%s", why);
    if (!exact && !(g_room.valid && g_room.scene == gl_scene()))
        return pm_deny(r, "You cannot save next to a lift.");
    const int rc = save_to(r, PM_SAVE_QUICKSAVE, "quick" PM_SAVE_EXT, none, exact, later);
    if (!later || rc != PM_OK)
        xglSoundEffectNormalID(rc == PM_OK ? 0x19 : PM_SFX_DENY, 0);
    return rc;
}

int pm_save_quick(PmReply *r, const PmSavePicture *p)
{
    memset(r, 0, sizeof *r);
    return save_quick(r, p);
}

int pm_save_auto(PmReply *r, const PmSavePicture *p)
{
    static const char none[PM_NAME];
    char why[PM_MSG], file[PM_SAVE_FILE], best[PM_SAVE_FILE] = "";
    long long best_time = 0;
    long keep = xsg_cfg_int("game.autosave_keep", 3);
    int exact;

    memset(r, 0, sizeof *r);
    if (!pm_save_safe(0, why, sizeof why, &exact))
        return pm_deny(r, "%s", why);
    /* tried: a full disk is not asked again every frame */
    g_room.autosaved = 1;
    g_auto_time = time(NULL);
    g_scene_since = 0;
    g_auto_scenario = MenuScenarioNoGet();
    dir_name();
    if (!g_listed && scan() != 0)   /* the title has read it */
        return pm_deny(r, "%s", g_problem);
    keep = keep < 1 ? 1 : keep > 20 ? 20 : keep;
    for (int i = 1; i <= keep; ++i) {   /* a free name, else the oldest */
        snprintf(file, sizeof file, "auto-%d" PM_SAVE_EXT, i);
        const Slot *s = slot_of(id_of(file));
        if (!s || !best[0] || slot_time(s) < best_time) {
            memcpy(best, file, sizeof best);
            best_time = s ? slot_time(s) : 0;
        }
        if (!s)
            break;
    }
    return save_to(r, PM_SAVE_AUTO, best, none, exact, p);
}

/* The scene's first picture is still dark at its start: the writer waits for the one pm_save_scene_picture asks for a
   little later, three seconds at most, and not at all once somebody waits for the save. */
static unsigned g_scene_seq;
static int (*g_scene_take)(unsigned seq, void *rgb, int w, int h);

static int scene_take(unsigned unused, void *rgb, int w, int h)
{
    unsigned seq = 0;
    (void)unused;
    for (int i = 0; i < 600 && !(seq = __atomic_load_n(&g_scene_seq, __ATOMIC_ACQUIRE)); ++i) {
        if (__atomic_load_n(&g_job.hurry, __ATOMIC_ACQUIRE))
            return 0;
#ifdef _WIN32
        Sleep(5);
#else
        const struct timespec ts = {0, 5 * 1000 * 1000};
        nanosleep(&ts, NULL);
#endif
    }
    return seq && seq != ~0u && g_scene_take(seq, rgb, w, h);
}

void pm_save_scene_picture(unsigned seq)
{
    __atomic_store_n(&g_scene_seq, seq ? seq : ~0u, __ATOMIC_RELEASE);  /* ~0: none can come */
}

static int scene_save(PmReply *r, const PmSavePicture *p, const char *file, int keep_music)
{
    static const char none[PM_NAME];
    const int ctx = g_ctx;
    PmSavePicture later = *p;
    int rc;

    memset(r, 0, sizeof *r);
    if (xsg_theater_on() || g_ctx == PM_SAVE_CTX_TITLE)
        return pm_deny(r, "No scene autosave now.");
    dir_name();
    if (!g_listed && scan() != 0)
        return pm_deny(r, "%s", g_problem);
    /* it resumes in the event as a story break's save does: the scene places the player */
    g_ctx = PM_SAVE_CTX_BREAK;
    g_scene_save = keep_music ? 2 : 1;
    job_end(1);                 /* the scene before's: its picture is no longer waited for */
    g_scene_take = p->take;
    g_scene_seq = 0;
    later.take = scene_take;
    rc = save_to(r, PM_SAVE_AUTO, file, none, 1, &later);
    g_scene_since |= rc == PM_OK;
    g_scene_save = 0;
    g_ctx = ctx;
    return rc;
}

int pm_save_scene(PmReply *r, const PmSavePicture *p, int keep_music)
{
    if (!xsg_cfg_on("game.autosave_scenes"))
        return memset(r, 0, sizeof *r), pm_deny(r, "No scene autosave now.");
    return scene_save(r, p, "scene" PM_SAVE_EXT, keep_music);
}

int pm_save_probe(PmReply *r, const PmSavePicture *p, unsigned scene, int keep_music)
{
    char file[PM_SAVE_FILE];

    snprintf(file, sizeof file, "probe-%s%04u" PM_SAVE_EXT, scene >> 28 == 1 ? "ev" : "cf", scene & 0xFFFF);
    return scene_save(r, p, file, keep_music);
}

/* ---- a fight that may be lost (pm_fight.c) -------------------------------------------------------- */

/* What a save holds, kept in memory: a fight changes nothing else of the game's.  The position is the one that
   Game_Data_Push has just stored. */
static unsigned char *g_fight;

int pm_save_keep(void)
{
    if (!g_fight && !(g_fight = malloc(IMG)))
        return 0;
    GamePushSaveDataUser();
    PartyTimeUpDate();
    memcpy(g_fight, SaveData, IMG);
    xsg_ach_progress_keep();
    xsg_book_keep();
    return 1;
}

void pm_save_put_back(void)
{
    unsigned char options[SV_OPTIONS_END - SV_OPTIONS];
    const unsigned char radar = SaveData[SV_RADAR];

    memcpy(options, SaveData + SV_OPTIONS, sizeof options);     /* set during the fight: they stay */
    memcpy(SaveData, g_fight, IMG);
    memcpy(SaveData + SV_OPTIONS, options, sizeof options);
    SaveData[SV_RADAR] = radar;
    GamePopSaveDataUser();
    PartyTimePauseEnd();        /* the lost fight is not play time, as after a load */
    xsg_ach_progress_back();
    xsg_book_back();
}

/* ---- loading ------------------------------------------------------------------------------------ */

static unsigned char *g_pending;
static PmSaveFile g_pending_h;
static int g_pending_mode;
static unsigned g_pending_at;   /* the vblank it was asked for */
static int g_scene_map = -1;    /* a loaded scene save's map, until its scene is jumped to */

/* A scene goes on in the map of the room or scene before it, and one that sets no location of its own would have
   none after a load: no ground, and -1 from getLocation (runtime.c).  So the map it was saved in is loaded at the
   load's jump, before that scene's own autosave reads it (image_make). */
void pm_save_scene_jumped(void)
{
    const int map = g_scene_map;

    g_scene_map = -1;
    if (map >= 0 && map != MapGetNo())
        MapChange2(map);
}

/* What the PS2's load screen leaves behind (file.c:3281): SaveData replaced.  Game() takes the rest out of
   it once Title() has started it with GameLoopState.kindDetail 1 (game.c:2668).  Expects TitleGameInit()
   to have run.  ENTRANCE changes only where that leads. */
static void apply(const unsigned char *img, const PmSaveFile *h, int mode)
{
    memcpy(SaveData, img, IMG);
    xsg_areamap_restore(h->trail, (int)sizeof h->trail, h->scenario);
    xsg_areamap_restore_story(h->trail_story, (int)sizeof h->trail_story);
    xsg_book_restore(h->book, (int)sizeof h->book);
    xsg_mix_restore(h->mix, (int)sizeof h->mix);
    g_scene_map = -1;
    if (h->flags & PM_SAVEF_SCENE) {
        const short door = (short)h->entrance;
        memcpy(GameLoopState + GL_ENTRANCE, &door, 2);
        pm_scene_music_later(&h->music);
        g_scene_map = rd16(img + SV_MAP);
    }
    if (mode == PM_RESUME_ENTRANCE) {
        const short door = (short)h->entrance;
        memcpy(SaveData + SV_POS, h->entry_pos, 16);
        memcpy(SaveData + SV_ROT, h->entry_rot, 16);
        memcpy(GameLoopState + GL_ENTRANCE, &door, 2);
    }
    g_face.set = mode == PM_RESUME_EXACT;
    memcpy(g_face.pos, img + SV_POS, 16);
    {
        float pos[4];
        memcpy(pos, SaveData + SV_POS, 16);
        pm_visit_loaded(SaveData + SV_FLAGS, rdu32(img + SV_SCENE), pos);
    }
    memcpy(g_face.rot, img + SV_ROT, 16);
    if (mode == PM_RESUME_EXACT && (h->flags & PM_SAVEF_FIELD)) {   /* away from a save point: the room may have changed */
        float entry_pos[4], entry_rot[4];
        memcpy(entry_pos, h->entry_pos, 16);
        memcpy(entry_rot, h->entry_rot, 16);
        pm_resume_arm(rdu32(img + SV_SCENE), g_face.pos, h->entry_valid, entry_pos, entry_rot);
    }
    PartyTimePauseEnd();    /* the time spent on the load screen is not play time */
    g_carry = *h;
    g_carry_set = 1;
    xsg_cheats_loaded((h->flags & PM_SAVEF_CHEATS) != 0);
    pm_newgame_round_set(h->round);
    g_auto_time = time(NULL);
    g_auto_scenario = h->scenario;
    xsg_logf("[save] loaded: scene %#x, map %s, %s\n", (unsigned)h->scene, h->map_name,
             mode == PM_RESUME_ENTRANCE ? "at the entrance" : "at the saved position");
}

/* The reset it waits for is pressed for half a minute (pm_system.c): one that was not taken by then is off. */
int pm_save_pending(void)
{
    if (g_pending && xsg_frame - g_pending_at > 2400) {
        free(g_pending);
        g_pending = NULL;
        xsg_ach_progress_begin(0);
        xsg_logf("[save] the load was not reached and is dropped\n");
    }
    return g_pending != NULL;
}

int pm_save_take_pending(void)
{
    if (!g_pending)
        return 0;
    apply(g_pending, &g_pending_h, g_pending_mode);
    free(g_pending);
    g_pending = NULL;
    xsg_ach_progress_begin(1);     /* it skips the title's choices: play goes on without a stop at the title */
    return 1;
}

int pm_save_clears(PmSaveEntry *out, int max)
{
    int n = 0;
    if (scan() != 0)
        return 0;
    for (int i = 0; i < g_n && n < max; ++i)
        if (g_slots[i].e.flags & PM_SAVEF_CLEAR && g_slots[i].e.kind)
            out[n++] = g_slots[i].e;
    return n;
}

unsigned char *pm_save_image(int id, PmSaveFile *h)
{
    const Slot *s = slot_of(id);
    unsigned char *img;
    int state;
    if (!s)
        return NULL;
    img = read_save(s->e.file, "", h, &state);
    return img ? img : read_save(s->e.file, ".bak", h, &state);
}

static int load(const PmCmd *c, PmReply *r)
{
    const Slot *s = NULL;
    PmSaveFile h;
    unsigned char *img;
    int state, mode = c->arg[1], from_bak = 0;

    if (xsg_theater_on())
        return pm_deny(r, "Leave the Theater to load a save.");
    if (scan() != 0)
        return pm_deny(r, "%s", g_problem);
    if (c->arg[0] > 0) {
        s = slot_of(c->arg[0]);
        if (!s)
            return pm_bad(r, "load: no such save");
    } else if (c->arg[0] == 0) {
        s = slot_of(id_of("quick" PM_SAVE_EXT));
        if (!s)
            return pm_deny(r, "There is no quicksave yet.");
    } else {
        for (int i = 0; i < g_n && !s; ++i)
            if (g_slots[i].e.loadable)
                s = &g_slots[i];
        if (!s)
            return pm_deny(r, "There is no save to load.");
    }
    if (mode < PM_RESUME_DEFAULT || mode > PM_RESUME_ENTRANCE)
        return pm_bad(r, "load: resume mode");
    if (!s->e.loadable)
        return pm_deny(r, "%s", s->e.note);
    if (g_ctx == PM_SAVE_CTX_BREAK)
        return pm_deny(r, "You cannot load right now.");

    img = read_save(s->e.file, "", &h, &state);
    if (!img) {
        img = read_save(s->e.file, ".bak", &h, &state);
        from_bak = 1;
    }
    if (!img)
        return pm_deny(r, "This save is damaged and has no previous version. The file was left as it is.");
    if (h.map == MAP_CLEAR) {
        free(img);
        return pm_deny(r, "Clear data: made after the ending, it cannot be continued.");
    }
    if (mode == PM_RESUME_ENTRANCE && !h.entry_valid) {
        free(img);
        return pm_deny(r, "This save does not know the room's entrance.");
    }
    if (mode == PM_RESUME_DEFAULT)
        mode = h.resume == PM_RESUME_ENTRANCE && h.entry_valid ? PM_RESUME_ENTRANCE : PM_RESUME_EXACT;
    if (from_bak)
        TF(r->msg, sizeof r->msg, "The last write of this save did not finish or was damaged. Its previous version of %04d-%02d-%02d %02d:%02d was loaded.",
                 h.clock[0], h.clock[1], h.clock[2], h.clock[3], h.clock[4]);
    r->val[1] = from_bak;
    r->val[2] = mode;
    const int id = s->e.id;
    char ach[PATH_MAX_];
    path_join(ach, g_save_dir, s->e.file);
    if (g_ctx == PM_SAVE_CTX_TITLE && !xsg_in_game) {    /* a lost game (game_over.c) only looks like the title's */
        apply(img, &h, mode);
        free(img);
        xsg_ach_progress_load(ach);
        g_last_id = id;
        r->val[0] = 1;
    } else {
        /* back to the title the way the pad's soft reset goes, out of a battle or a scene too; that starts it */
        if (!xsg_pm_ask_title()) {
            free(img);
            return pm_deny(r, "Choose Continue to load a save.");
        }
        free(g_pending);
        g_pending = img;
        g_pending_h = h;
        g_pending_mode = mode;
        g_pending_at = xsg_frame;
        xsg_ach_progress_load(ach);
        g_last_id = id;
        r->val[0] = 2;
    }
    xglSoundEffectNormalID(0x1A, 0);    /* file.c FILE_SE_LOAD_DONE */
    return r->code = PM_OK;
}

/* ---- the list's own ops -------------------------------------------------------------------------- */

static int rename_save(const PmCmd *c, PmReply *r)
{
    const Slot *s = slot_of(c->arg[0]);
    char file[PM_SAVE_FILE], p[PATH_MAX_];
    PmSaveFile h;
    int state, rc = -1;
    size_t n;

    if (!s)
        return pm_bad(r, "rename: no such save");
    if (s->e.flags & (PM_SAVEF_DAMAGED | PM_SAVEF_NEWER))
        return pm_deny(r, "This save cannot be renamed. %s", s->e.note);
    snprintf(file, sizeof file, "%s", s->e.file);
    path_join(p, g_save_dir, file);
    unsigned char *img = read_save(file, "", &h, &state);
    unsigned char *b = fs_read(p, &n, FILE_LIMIT);
    if (img && b) {
        clean_name(h.name, c->text);
        /* the .bak stays what it is: the content did not change */
        rc = put_file(file, &h, img, h.thumb_format ? b + h.thumb_offset : NULL, KEEP_NONE);
    }
    free(img);
    free(b);
    scan();
    if (rc != 0)
        return pm_deny(r, "The save could not be renamed.");
    r->val[0] = c->arg[0];
    return r->code = PM_OK;
}

static int delete_save(const PmCmd *c, PmReply *r)
{
    const Slot *s = slot_of(c->arg[0]);
    char dir[PATH_MAX_], file[PM_SAVE_FILE], stem[PM_SAVE_FILE], to[PM_SAVE_FILE], a[PATH_MAX_], b[PATH_MAX_];

    if (!s)
        return pm_bad(r, "delete: no such save");
    snprintf(file, sizeof file, "%s", s->e.file);
    snprintf(stem, sizeof stem, "%s", file);
    stem[strlen(stem) - strlen(PM_SAVE_EXT)] = 0;
    path_join(dir, g_save_dir, "deleted");
    if (fs_mkdirs(dir) != 0)
        return pm_deny(r, "The save could not be deleted.");
    unique_name(to, sizeof to, dir, stem, PM_SAVE_EXT);
    snprintf(a, sizeof a, "%s/%s", g_save_dir, file);
    snprintf(b, sizeof b, "%.1100s/%s", dir, to);
    const int gone = !fs_is(a, 0);      /* only a .bak is left */
    if (!gone && fs_move(a, b) != 0)
        return pm_deny(r, "The save could not be deleted. Is it open in another program?");
    snprintf(a, sizeof a, "%s/%s.bak", g_save_dir, file);
    snprintf(b, sizeof b, "%.1100s/%s.bak", dir, to);
    if (fs_is(a, 0) && fs_move(a, b) != 0 && gone)
        return pm_deny(r, "The save could not be deleted. Is it open in another program?");
    snprintf(a, sizeof a, "%s/%s.rach", g_save_dir, file);   /* what the achievements counted goes along */
    snprintf(b, sizeof b, "%.1100s/%s.rach", dir, to);
    if (fs_is(a, 0) && fs_move(a, b) != 0)
        fs_remove(a);   /* a later save of that name must not take it over */
    g_deleted_id = r->val[0] = id_of(to);
    if (g_last_id == c->arg[0])
        g_last_id = 0;
    scan();
    return r->code = PM_OK;
}

static int undelete_save(const PmCmd *c, PmReply *r)
{
    const int id = c->arg[0] ? c->arg[0] : g_deleted_id;
    char dir[PATH_MAX_], from[PM_SAVE_FILE] = "", stem[PM_SAVE_FILE], to[PM_SAVE_FILE], a[PATH_MAX_], b[PATH_MAX_];
    FsEntry *v;

    if (dir_ready(1) != 0)
        return pm_deny(r, "%s", g_problem);
    path_join(dir, g_save_dir, "deleted");
    const int n = fs_list(dir, &v);
    for (int i = 0; i < n && !from[0]; ++i) {
        char name[PM_SAVE_FILE];
        if (v[i].is_dir || strlen(v[i].name) >= sizeof name)
            continue;
        snprintf(name, sizeof name, "%.79s", v[i].name);
        if (ends_with(name, ".bak"))
            name[strlen(name) - 4] = 0;
        if (ends_with(name, PM_SAVE_EXT) && id_of(name) == id)
            memcpy(from, name, sizeof from);
    }
    free(v);
    if (!id || !from[0])
        return pm_deny(r, "There is no deleted save to bring back.");
    snprintf(stem, sizeof stem, "%s", from);
    stem[strlen(stem) - strlen(PM_SAVE_EXT)] = 0;
    unique_name(to, sizeof to, g_save_dir, stem, PM_SAVE_EXT);
    static const char *const with[] = {"", ".bak", ".rach"};   /* .rach: the achievements' progress, not needed */
    for (int i = 0; i < 3; ++i) {
        snprintf(a, sizeof a, "%.1100s/%s%s", dir, from, with[i]);
        snprintf(b, sizeof b, "%s/%s%s", g_save_dir, to, with[i]);
        if (fs_is(a, 0) && fs_move(a, b) != 0 && i < 2)
            return pm_deny(r, "The save could not be brought back.");
    }
    if (id == g_deleted_id)
        g_deleted_id = 0;
    r->val[0] = id_of(to);
    scan();
    return r->code = PM_OK;
}

/* ---- PS2 saves: importing ----------------------------------------------------------------------- */

typedef struct {
    int found, imported, already, bad;
    int asked;          /* the player pointed at it: also what was imported (and deleted) before */
    int last;           /* the id of the last one that came in */
} Import;

static int ledger_has(const char *key)
{
    char p[PATH_MAX_], line[128];
    int has = 0;
    path_join(p, g_save_dir, "imported.txt");
    FILE *f = fs_open(p, "rb");
    while (f && !has && fgets(line, sizeof line, f))
        has = !strncmp(line, key, 16);
    if (f)
        fclose(f);
    return has;
}

static void ledger_add(const char *key, int number)
{
    char p[PATH_MAX_];
    path_join(p, g_save_dir, "imported.txt");
    FILE *f = fs_open(p, "ab");
    if (f) {
        fprintf(f, "%s file %02d\n", key, number);
        fclose(f);
    }
}

/* Seconds since 1970 of a UTC date (days from civil, Howard Hinnant) */
static long long utc_of(int y, int m, int d, int hh, int mm, int ss)
{
    y -= m <= 2;
    const int era = y / 400, yoe = y - era * 400;
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return ((long long)era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + hh * 3600 + mm * 60 + ss;
}

/* One PS2 save.  number: its file number on the card, 1..99.  ps2_clock: the time in it is a PS2's, whose
   clock chip runs on Japanese time wherever it is (this game shows it as it is); the port's own memory
   card folder has local time. */
static void import_image(Import *im, const unsigned char *data, size_t n, int number, int ps2_clock)
{
    PmSaveFile h;
    GameClock k;
    char key[24], stem[40], file[PM_SAVE_FILE];
    time_t t;

    ++im->found;
    unsigned char *img = n >= IMG ? malloc(IMG) : NULL;
    if (img)
        memcpy(img, data, IMG);
    if (!img || !image_ok(img)) {
        ++im->bad;
        free(img);
        return;
    }
    memset(&h, 0, sizeof h);
    h.kind = PM_SAVE_MANUAL;
    h.flags = PM_SAVEF_IMPORTED;
    h.resume = PM_RESUME_EXACT;
    h.card_slot = number;
    header_of(&h, img);
    snprintf(key, sizeof key, "%08x%08x", (unsigned)h.game_sum_hi, (unsigned)h.game_sum_lo);
    int have = !im->asked && ledger_has(key);
    for (int i = 0; i < g_n && !have; ++i)
        have = g_slots[i].h.game_sum_lo == h.game_sum_lo && g_slots[i].h.game_sum_hi == h.game_sum_hi &&
               !(g_slots[i].e.flags & (PM_SAVEF_DAMAGED | PM_SAVEF_NEWER));
    if (have) {
        ++im->already;
        free(img);
        return;
    }
    memcpy(&k, img + SV_CLOCK, sizeof k);
    if (ps2_clock) {
        t = (time_t)(utc_of(k.year, k.month, k.day, k.hour, k.minute, k.second) - 9 * 3600);
    } else {
        struct tm tm;
        memset(&tm, 0, sizeof tm);
        tm.tm_year = k.year - 1900, tm.tm_mon = k.month - 1, tm.tm_mday = k.day;
        tm.tm_hour = k.hour, tm.tm_min = k.minute, tm.tm_sec = k.second;
        tm.tm_isdst = -1;
        t = mktime(&tm);
    }
    set_time(&h, t < 0 ? 0 : t);
    unsigned char *rgb = image_thumb_get(img + SV_THUMB);
    h.thumb_w = PS2_THUMB_W, h.thumb_h = PS2_THUMB_H;
    snprintf(stem, sizeof stem, "ps2-%s", key);
    unique_name(file, sizeof file, g_save_dir, stem, PM_SAVE_EXT);
    if (put_file(file, &h, img, rgb, KEEP_NONE) == 0) {
        ++im->imported;
        im->last = id_of(file);
        ledger_add(key, number);
        scan();                 /* so that a second copy of it is seen as such */
    } else {
        ++im->bad;
    }
    free(rgb);
    free(img);
}

/* "BASLUS-20469Xeno07" -> file 8; 0: another game's */
static int save_number(const char *name)
{
    const size_t n = strlen(PS2_NAME);
    if (strncmp(name, PS2_NAME, n) || name[n] < '0' || name[n] > '9' || name[n + 1] < '0' || name[n + 1] > '9' || name[n + 2])
        return 0;
    return (name[n] - '0') * 10 + name[n + 1] - '0' + 1;
}

/* ---- a memory card's file system.  Clusters of 1024 bytes; a directory is a file of 512-byte entries:
   mode at 0 (0x8000 in use, 0x20 folder, 0x10 file), length at 4 (a folder's: its entries), first cluster
   at 0x10, name at 0x40.  The FAT is found through two levels of cluster lists. */
#define MC_CLUSTER 1024
#define MC_ENTRY 512
#define MC_MAGIC "Sony PS2 Memory Card Format "

typedef struct {
    const unsigned char *d;
    size_t clusters;            /* whole ones in the image */
    unsigned alloc;             /* the first cluster of file data */
} Card;

static const unsigned char *mc_cluster(const Card *c, unsigned n) { return n < c->clusters ? c->d + (size_t)n * MC_CLUSTER : NULL; }

static unsigned mc_next(const Card *c, unsigned n) /* 0xFFFFFFFF: the last one, or a broken chain */
{
    if (n >= 32u * 256u * 256u)
        return ~0u;
    const unsigned char *p = mc_cluster(c, rdu32(c->d + 0x50 + n / 65536 * 4));
    p = p ? mc_cluster(c, rdu32(p + n / 256 % 256 * 4)) : NULL;
    const unsigned e = p ? rdu32(p + n % 256 * 4) : 0;
    return e & 0x80000000u && e != 0xFFFFFFFFu ? e & 0x7FFFFFFFu : ~0u;
}

/* n bytes of a file, malloc'd; NULL if its chain ends early */
static unsigned char *mc_file(const Card *c, unsigned first, size_t n)
{
    unsigned char *b = n && n <= c->clusters * MC_CLUSTER ? malloc(n) : NULL;
    unsigned at = first;
    for (size_t got = 0; b && got < n; got += MC_CLUSTER, at = mc_next(c, at)) {
        const unsigned char *p = at < c->clusters ? mc_cluster(c, c->alloc + at) : NULL;
        if (!p) {
            free(b);
            return NULL;
        }
        memcpy(b + got, p, n - got < MC_CLUSTER ? n - got : MC_CLUSTER);
    }
    return b;
}

static void entry_name(char *out, const unsigned char *e)
{
    memcpy(out, e + 0x40, 32);
    out[32] = 0;
}

static int import_card(Import *im, unsigned char *d, size_t n)
{
    Card c;
    char name[33];

    if (n < 16 * MC_CLUSTER || memcmp(d, MC_MAGIC, 28) || rdu16(d + 0x28) != 512 || rdu16(d + 0x2A) != 2)
        return -1;
    /* with ECC every page of 512 bytes is followed by 16 more */
    if (n % 528 == 0 && n / 1056 >= rdu32(d + 0x30)) {
        const size_t pages = n / 528;
        for (size_t i = 1; i < pages; ++i)
            memmove(d + i * 512, d + i * 528, 512);
        n = pages * 512;
    }
    c.d = d;
    c.clusters = n / MC_CLUSTER;
    c.alloc = rdu32(d + 0x34);
    const unsigned root = rdu32(d + 0x3C);
    const unsigned char *dot = c.alloc < c.clusters && root < c.clusters ? mc_cluster(&c, c.alloc + root) : NULL;
    unsigned count = dot ? rdu32(dot + 4) : 0;
    unsigned char *dir = count <= 4096 ? mc_file(&c, root, (size_t)count * MC_ENTRY) : NULL;
    if (!dir)
        return -1;
    for (unsigned i = 2; i < count; ++i) {
        const unsigned char *e = dir + (size_t)i * MC_ENTRY;
        entry_name(name, e);
        const int number = save_number(name);
        const unsigned files = rdu32(e + 4);
        if ((rdu16(e) & 0x8020) != 0x8020 || !number || files > 64)
            continue;
        unsigned char *sub = mc_file(&c, rdu32(e + 0x10), (size_t)files * MC_ENTRY);
        for (unsigned k = 2; sub && k < files; ++k) {
            const unsigned char *f = sub + (size_t)k * MC_ENTRY;
            char inner[33];
            entry_name(inner, f);
            if ((rdu16(f) & 0x8010) != 0x8010 || strcmp(inner, name) || rdu32(f + 4) != IMG)
                continue;
            unsigned char *b = mc_file(&c, rdu32(f + 0x10), IMG);
            import_image(im, b, b ? IMG : 0, number, 1);
            free(b);
        }
        free(sub);
    }
    free(dir);
    return 0;
}

/* .psu (EMS): the folder's entry, then each file's entry and its data padded to 1024 bytes */
static int import_psu(Import *im, const unsigned char *d, size_t n)
{
    char dir[33], name[33];
    if (n < 3 * MC_ENTRY || (rdu16(d) & 0x8020) != 0x8020 || rdu32(d + 4) > 64)
        return -1;
    entry_name(dir, d);
    const int number = save_number(dir);
    size_t at = MC_ENTRY;
    for (unsigned i = 0; i < rdu32(d + 4) && n - at >= MC_ENTRY; ++i) {
        const unsigned char *e = d + at;
        const size_t len = rdu16(e) & 0x10 ? rdu32(e + 4) : 0;
        at += MC_ENTRY;
        if (len > n - at)
            break;
        entry_name(name, e);
        if (number && !strcmp(name, dir) && len == IMG)
            import_image(im, d + at, len, number, 1);
        const size_t step = (len + 1023) & ~(size_t)1023;
        if (step > n - at)
            break;
        at += step;
    }
    return 0;
}

/* .max (Action Replay Max): one save folder, packed */
static int import_max(Import *im, const unsigned char *d, size_t n)
{
    char dir[33];
    Ps2MaxFile f[16];
    unsigned char *block;
    const int k = ps2_max_open(d, n, dir, f, 16, &block);
    if (k < 0)
        return -1;
    const int number = save_number(dir);
    for (int i = 0; i < k; ++i)
        if (number && !strcmp(f[i].name, dir) && f[i].size == IMG)
            import_image(im, f[i].data, IMG, number, 1);
    free(block);
    return 0;
}

/* Other tools' files of one save (.psv from a PS3, SharkPort .sps, X-Port .xps) keep the save's data as it is,
   behind headers of their own: it is found by what the game itself checks, version 3 and its checksum.  Only
   in a file that names this game's folder, so that nothing else is searched through. */
static int import_found(Import *im, const unsigned char *d, size_t n)
{
    static const unsigned char version[8] = {3};
    const size_t game = strlen(PS2_NAME) - 4, full = strlen(PS2_NAME) + 2;   /* "BASLUS-20469", "...Xeno07" */
    char dir[40] = "";
    size_t at = 0;
    while (at + game <= n && memcmp(d + at, PS2_NAME, game))
        ++at;
    if (at + game > n)
        return -1;
    if (n - at >= full)
        snprintf(dir, sizeof dir, "%.*s", (int)full, (const char *)d + at);
    const int number = save_number(dir), before = im->found;
    unsigned char *img = malloc(IMG);   /* aligned, as the checksum reads it */
    for (at = 0; img && at + IMG <= n; ++at) {
        if (memcmp(d + at, version, 8))
            continue;
        memcpy(img, d + at, IMG);
        if (image_ok(img)) {
            import_image(im, img, IMG, number ? number : 1, 1);
            at += IMG - 1;
        }
    }
    free(img);
    return im->found > before ? 0 : -1;
}

/* Any one file, by what is in it.  0: it is something this reads. */
static int import_file(Import *im, const char *path, const char *name, int ps2_clock)
{
    size_t n;
    int rc = -1;
    unsigned char *b = fs_read(path, &n, 80u << 20);
    if (!b)
        return -1;
    if (n > 28 && !memcmp(b, MC_MAGIC, 28)) {
        rc = import_card(im, b, n);
    } else if (n == IMG) {
        const int number = save_number(name);
        import_image(im, b, n, number ? number : 1, ps2_clock);
        rc = 0;
    } else if (n > 8 && !memcmp(b, PM_SAVE_MAGIC, 8)) { /* one of the port's own, from another machine */
        char stem[PM_SAVE_FILE], file[PM_SAVE_FILE], to[PATH_MAX_], tmp[PATH_MAX_];
        PmSaveFile h;
        ++im->found;
        for (const char *q = name; *q; ++q)     /* its name only: a whole path (Windows: backslashes) would name folders */
            if (*q == '/' || *q == '\\')
                name = q + 1;
        snprintf(stem, sizeof stem, "%.40s", name);
        char *dot = strrchr(stem, '.');
        if (dot)
            *dot = 0;
        unique_name(file, sizeof file, g_save_dir, stem, PM_SAVE_EXT);
        path_join(to, g_save_dir, file);
        if (check_file(b, n, n, &h) == FILE_GOOD && fs_write_tmp(to, tmp, b, n) == 0 && fs_move(tmp, to) == 0)
            ++im->imported, im->last = id_of(file);
        else
            ++im->bad;
        rc = 0;
    } else if (n > 12 && !memcmp(b, "Ps2PowerSave", 12)) {
        rc = import_max(im, b, n);
    } else {
        const int before = im->found;
        rc = import_psu(im, b, n);
        if (rc != 0 || im->found == before)
            rc = import_found(im, b, n);
    }
    free(b);
    return rc;
}

/* A folder: the port's own memory card or a PCSX2 folder card (one folder a save), or loose files. */
static int import_dir(Import *im, const char *dir)
{
    FsEntry *v;
    char p[PATH_MAX_];
    const int n = fs_list(dir, &v);
    if (n < 0)
        return -1;
    path_join(p, dir, "_pcsx2_superblock");
    const int pcsx2 = fs_is(p, 0);
    for (int i = 0; i < n; ++i) {
        if (v[i].is_dir) {
            if (!save_number(v[i].name))
                continue;
            snprintf(p, sizeof p, "%.1000s/%s/%s", dir, v[i].name, v[i].name);
            if (fs_is(p, 0) && import_file(im, p, v[i].name, pcsx2) != 0)
                ++im->found, ++im->bad;
        } else if (v[i].size >= IMG) {
            path_join(p, dir, v[i].name);
            import_file(im, p, v[i].name, 1);
        }
    }
    free(v);
    return 0;
}

#ifndef _WIN32
extern void xsg_mc_legacy(char *dir, size_t n);   /* memcard.c: the folder of releases up to 0.1.48 */
#endif

/* The folder port/runtime/memcard.c keeps slot 1 in */
static void card_dir(char *out)
{
    const char *d = xsg_cfg("game.memcard_dir");
    if (d) {
        snprintf(out, PATH_MAX_, "%s", d);
        return;
    }
#ifdef _WIN32
    const wchar_t *w = _wgetenv(L"LOCALAPPDATA");
    char base[PM_SAVE_DIR];
    narrow(base, sizeof base, w ? w : L".");
    snprintf(out, PATH_MAX_, "%s/xsg/mc0", base);
#else
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");   /* as memcard.c */
    if (x && *x)
        snprintf(out, PATH_MAX_, "%s/xsg/mc0", x);
    else
        snprintf(out, PATH_MAX_, "%s/.local/share/xsg/mc0", h ? h : "/tmp");
    xsg_mc_legacy(out, PATH_MAX_);
#endif
}

/* What slot 1 has: memcard.c's folder, or a card image it mounts read-only */
static void import_memcard(Import *im, char *p)
{
    card_dir(p);
    if (fs_is(p, 0))
        import_file(im, p, p, 1);
    else
        import_dir(im, p);
}

static int import_saves(PmReply *r)
{
    Import im = {0, 0, 0, 0, 1, 0};
    char p[PATH_MAX_];
    int rc = 0;

    if (scan() != 0)
        return pm_deny(r, "%s", g_problem);
    places_load();
    if (g_path[0]) {
        const char *slash = strrchr(g_path, '/');
        if (fs_is(g_path, 1))
            rc = import_dir(&im, g_path);
        else if (fs_is(g_path, 0))
            rc = import_file(&im, g_path, slash ? slash + 1 : g_path, 1);
        else
            return pm_deny(r, "There is no such file or folder.");
        if (rc != 0)
            return pm_deny(r, "This is not a PS2 memory card or save file the game can read (.ps2, .psu, .max, .psv, .sps, .xps).");
    } else {
        import_memcard(&im, p);
        path_join(p, g_save_dir, "import");
        import_dir(&im, p);
    }
    scan();
    if (!im.found)
        return pm_deny(r, "No Xenosaga Episode I saves (US version, SLUS-20469) were found there.");
    r->val[0] = im.imported, r->val[1] = im.already, r->val[2] = im.bad, r->val[3] = im.last;
    int n = im.imported == 0 ? 0 : TFN(r->msg, sizeof r->msg, im.imported, "Imported %d save. ", "Imported %d saves. ", im.imported);
    if (im.already)
        n += TFN(r->msg + n, sizeof r->msg - (size_t)n, im.already, "%d was already here. ", "%d were already here. ", im.already);
    if (im.bad)
        n += TFN(r->msg + n, sizeof r->msg - (size_t)n, im.bad, "%d is damaged or could not be copied. ", "%d are damaged or could not be copied. ", im.bad);
    r->msg[n - 1] = 0;
    g_path[0] = 0;
    return r->code = PM_OK;
}

static int set_path(const PmCmd *c, PmReply *r)
{
    const int at = c->arg[0];
    char part[PM_NAME + 1];
    memcpy(part, c->text, PM_NAME);
    part[PM_NAME] = 0;
    if (at < 0 || (at && at > (int)strlen(g_path)))
        return pm_deny(r, "The path is incomplete.");
    if (at + strlen(part) >= sizeof g_path)
        return pm_deny(r, "The path is too long.");
    strcpy(g_path + at, part);
    for (char *p = g_path + at; *p; ++p)
        if (*p == '\\')
            *p = '/';
    r->val[0] = (int)strlen(g_path);
    return r->code = PM_OK;
}

/* ---- PS2 saves: exporting ------------------------------------------------------------------------ */

#define PSU_ICO 71320           /* the icon: 72384 (its end, carddata.new +8) - 1024 (+4) - 40, xgl_mc.c:532 */
#define PSU_SYS 964

static size_t psu_entry(unsigned char *out, int mode, unsigned len, const unsigned char *clock, const char *name)
{
    const unsigned short m = (unsigned short)mode;
    memset(out, 0, MC_ENTRY);
    memcpy(out, &m, 2);
    memcpy(out + 4, &len, 4);
    memcpy(out + 8, clock, 8);          /* created, modified: the game's clock record has the card's layout */
    memcpy(out + 0x18, clock, 8);
    snprintf((char *)out + 0x40, 32, "%s", name);
    return MC_ENTRY;
}

static size_t psu_file(unsigned char *out, const unsigned char *clock, const char *name, const void *data, size_t n)
{
    psu_entry(out, 0x8497, (unsigned)n, clock, name);
    memcpy(out + MC_ENTRY, data, n);
    return MC_ENTRY + ((n + 1023) & ~(size_t)1023);
}

static int export_save(const PmCmd *c, PmReply *r)
{
    const Slot *s = slot_of(c->arg[0]);
    char dir[PATH_MAX_], name[32], stem[40], file[PM_SAVE_FILE], path[PATH_MAX_], tmp[PATH_MAX_];
    PmSaveFile h;
    int state, rc = -1;

    if (!s)
        return pm_bad(r, "export: no such save");
    if (c->arg[1] < 0 || c->arg[1] > 99)
        return pm_bad(r, "export: file number");
    if (xglCdSync() != 0)
        return pm_deny(r, "The disc is busy. Try again in a moment.");
    unsigned char *img = read_save(s->e.file, s->e.flags & PM_SAVEF_BACKUP ? ".bak" : "", &h, &state);
    if (!img)
        return pm_deny(r, "This save cannot be exported. %s", s->e.note);
    const int number = c->arg[1] ? c->arg[1] : h.card_slot >= 1 && h.card_slot <= 99 ? h.card_slot : 1;
    unsigned char *card = calloc(1, 0x12000);           /* file.c FILE_CARD_DATA_BUF_SIZE */
    unsigned char *out = calloc(1, 6 * MC_ENTRY + IMG + PSU_ICO + 4096);
    /* the icon as the game puts it on a card: icon.sys at 0x40 (the file number goes into its title), the
       model at 0x440 */
    if (card && out && xglCdReadFile("data\\carddata.new", card, 0, 1) > 0 && rd32(card + 4) == 1024 &&
        rd32(card + 8) - rd32(card + 4) - 40 == PSU_ICO) {
        const unsigned char *clock = img + SV_CLOCK;
        size_t n = 0;
        xglMcWriteMapName((char *)card + 0x40, number - 1);
        snprintf(name, sizeof name, PS2_NAME "%02d", number - 1);
        n += psu_entry(out + n, 0x8427, 5, clock, name);
        n += psu_entry(out + n, 0x8427, 0, clock, ".");
        n += psu_entry(out + n, 0x8427, 0, clock, "..");
        n += psu_file(out + n, clock, name, img, IMG);
        n += psu_file(out + n, clock, "icon.sys", card + 0x40, PSU_SYS);
        n += psu_file(out + n, clock, "xenosaga.ico", card + 0x440, PSU_ICO);
        path_join(dir, g_save_dir, "export");
        snprintf(stem, sizeof stem, "%s", name);
        if (fs_mkdirs(dir) == 0) {
            unique_name(file, sizeof file, dir, stem, ".psu");
            path_join(path, dir, file);
            rc = fs_write_tmp(path, tmp, out, n) || fs_move(tmp, path) ? -1 : 0;
        }
    }
    free(out);
    free(card);
    free(img);
    if (rc != 0)
        return pm_deny(r, "The save could not be exported.");
    TF(r->msg, sizeof r->msg, "Exported: %s, in the folder export.", file);
    r->val[0] = number;
    return r->code = PM_OK;
}

/* Every save as memory cards: export/saves.ps2, for an emulator, or for a PS2 through a card tool.  Newest first,
   numbered from file 1; what does not fit (about 49 a card) goes on to a second card, and so on. */
static int export_card(PmReply *r)
{
    char dir[PATH_MAX_], file[PM_SAVE_FILE], first[PM_SAVE_FILE] = "", path[PATH_MAX_], tmp[PATH_MAX_];
    int n = 0, cards = 0, rc = 0;

    if (xglCdSync() != 0)
        return pm_deny(r, "The disc is busy. Try again in a moment.");
    if (scan() != 0)
        return pm_deny(r, "%s", g_problem);
    unsigned char *card = calloc(1, 0x12000);           /* file.c FILE_CARD_DATA_BUF_SIZE */
    unsigned char **imgs = calloc((size_t)g_n + 1, sizeof *imgs);
    unsigned char *sys = malloc((size_t)(g_n + 1) * PSU_SYS);
    Ps2CardDir *dirs = calloc((size_t)g_n + 1, sizeof *dirs);
    Ps2CardFile *files = calloc((size_t)(g_n + 1) * 3, sizeof *files);
    unsigned char *out = malloc(PS2_CARD_BYTES);
    path_join(dir, g_save_dir, "export");
    if (!card || !imgs || !sys || !dirs || !files || !out || xglCdReadFile("data\\carddata.new", card, 0, 1) <= 0 ||
        rd32(card + 4) != 1024 || rd32(card + 8) - rd32(card + 4) - 40 != PSU_ICO || fs_mkdirs(dir) != 0)
        rc = -1;
    for (int i = 0; rc == 0 && i < g_n; ++i) {
        PmSaveFile h;
        int state;
        imgs[n] = read_save(g_slots[i].e.file, g_slots[i].e.flags & PM_SAVEF_BACKUP ? ".bak" : "", &h, &state);
        n += imgs[n] != NULL;
    }
    for (int start = 0; rc == 0 && start < n; ++cards) {
        const int m = n - start < 99 ? n - start : 99;
        for (int k = 0; k < m; ++k) {   /* each card numbers its own from 1; icon.sys has the number in its title */
            Ps2CardDir *d = &dirs[start + k];
            Ps2CardFile *f = &files[(start + k) * 3];
            unsigned char *s = sys + (size_t)(start + k) * PSU_SYS;
            snprintf(d->name, sizeof d->name, PS2_NAME "%02d", k);
            memcpy(d->clock, imgs[start + k] + SV_CLOCK, 8);
            memcpy(s, card + 0x40, PSU_SYS);
            xglMcWriteMapName((char *)s, k);
            f[0] = (Ps2CardFile){d->name, imgs[start + k], IMG};
            f[1] = (Ps2CardFile){"icon.sys", s, PSU_SYS};
            f[2] = (Ps2CardFile){"xenosaga.ico", card + 0x440, PSU_ICO};
            d->files = f, d->nfiles = 3;
        }
        const int fit = ps2_card_build(out, dirs + start, m, dirs[start].clock);
        if (fit <= 0) {
            rc = -1;
            break;
        }
        unique_name(file, sizeof file, dir, "saves", ".ps2");
        path_join(path, dir, file);
        rc = fs_write_tmp(path, tmp, out, PS2_CARD_BYTES) || fs_move(tmp, path) ? -1 : 0;
        if (!first[0])
            snprintf(first, sizeof first, "%s", file);
        start += fit;
    }
    for (int i = 0; i < n; ++i)
        free(imgs[i]);
    free(out);
    free(files);
    free(dirs);
    free(sys);
    free(imgs);
    free(card);
    if (rc != 0)
        return pm_deny(r, "The memory card could not be written.");
    if (!n)
        return pm_deny(r, "There are no saves to export.");
    if (cards == 1)
        TFN(r->msg, sizeof r->msg, n, "Exported %d save: %s, in the folder export.", "Exported %d saves: %s, in the folder export.", n, first);
    else
        /* TR: more than 99 saves, so at least two cards */
        TFN(r->msg, sizeof r->msg, n, "Exported %d save onto %d memory cards, from %s on, in the folder export.",
            "Exported %d saves onto %d memory cards, from %s on, in the folder export.", n, cards, first);
    r->val[0] = n, r->val[1] = cards;
    return r->code = PM_OK;
}

/* ---- the page ------------------------------------------------------------------------------------ */

void pm_save_context(int context) { g_ctx = context; }

/* ---- beside the saves (pm_theater.c) ------------------------------------------------------------ */

void pm_save_side_dir(const char *folder, char *out, int size)
{
    dir_name();
    snprintf(out, (size_t)size, "%s/%s", g_save_dir, folder);
}

FILE *pm_save_side_file(const char *folder, const char *file, const char *mode)
{
    char dir[PATH_MAX_], path[PATH_MAX_];

    pm_save_side_dir(folder, dir, PM_SAVE_DIR);
    if (mode[0] != 'r' && (dir_ready(1) != 0 || fs_mkdirs(dir) != 0))
        return NULL;
    path_join(path, dir, file);
    return fs_open(path, mode);
}

void pm_save_story(unsigned char *bits, int size)
{
    if (scan() != 0)
        return;
    for (int i = 0; i < g_n; ++i) {
        PmSaveFile h;
        int state;
        unsigned char *img = read_save(g_slots[i].e.file, g_slots[i].e.flags & PM_SAVEF_BACKUP ? ".bak" : "", &h, &state);
        for (int k = 0; img && k < size * 8; ++k)
            bits[k >> 3] |= (unsigned char)(image_flag(img, k) << (k & 7));
        free(img);
    }
}

void pm_save_place(const char *map_name, int map, char *area, char *place)
{
    char name[16];

    places_load();
    for (int i = 0; map_name && map < 0 && i < 0x71E; ++i) {
        const char *n = MapGetName(i);
        if (n && !strcmp(n, map_name))
            map = i;
    }
    map_text(map, area, place, name);
}

void pm_save_open(void)
{
    static int imported;
    if (g_ctx == PM_SAVE_CTX_TITLE)
        g_last_id = 0;          /* the game before is over */
    places_load();
    if (scan() != 0) {
        xsg_logf("[save] %s\n", g_problem);
        return;
    }
    if (!imported && !g_job.busy) { /* what the memory card folder has and was never imported; with the writer at work, the next time */
        Import im = {0, 0, 0, 0, 0, 0};
        char p[PATH_MAX_];
        imported = 1;
        import_memcard(&im, p);
        if (im.found)
            xsg_logf("[save] %s: %d saves, %d imported, %d known, %d unusable\n", p, im.found, im.imported, im.already, im.bad);
        scan();
    }
}

int pm_save_cmd(const PmCmd *c, PmReply *r)
{
    switch (c->op) {
    case PM_SAVE_WRITE: return write_manual(c, r);
    case PM_SAVE_QUICK: return save_quick(r, NULL);
    case PM_SAVE_LOAD: return load(c, r);
    case PM_SAVE_DELETE: return delete_save(c, r);
    case PM_SAVE_UNDELETE: return undelete_save(c, r);
    case PM_SAVE_RENAME: return rename_save(c, r);
    case PM_SAVE_REFRESH: return scan() == 0 ? (r->code = PM_OK) : pm_deny(r, "%s", g_problem);
    case PM_SAVE_PATH: return set_path(c, r);
    case PM_SAVE_IMPORT: return import_saves(r);
    case PM_SAVE_EXPORT: return export_save(c, r);
    case PM_SAVE_EXPORT_CARD: return export_card(r);
    default: return pm_bad(r, "save: unknown op");
    }
}

static void publish_here(PmSave *out)
{
    int ids[16] = {0};
    char map_name[16];
    GameClock now;

    if (g_ctx == PM_SAVE_CTX_TITLE) {
        out->last_id = 0;       /* no game in progress */
        return;
    }
    xglClockRead(&now);         /* party.c PartyTimeUpDate, without moving the record on */
    out->here_play_seconds = play_seconds(SaveData + SV_PLAY) + (int)(xglClockDayTime2UInt(&now) - xglClockDayTime2UInt(&_CountTime));
    if (out->here_play_seconds > 99 * 3600 + 3599)
        out->here_play_seconds = 99 * 3600 + 3599;
    out->here_clear = MapGetNo() == MAP_CLEAR;
    out->here_scenario = MenuScenarioNoGet();
    out->here_part = part_of(out->here_scenario);
    out->here_money = money_of(moneyBox);
    map_text(MapGetNo(), out->here_area, out->here_place, map_name);
    const int n = PartyAllPartyGet(ids, 0);
    for (int i = 0; i < n && i < 6; ++i) {
        PmSaveMember *m = &out->here_party[out->here_party_n];
        if (ids[i] < 1 || ids[i] > 32)
            continue;
        ++out->here_party_n;
        m->id = ids[i];
        m->level = orgData[(ids[i] - 1) * ORG_STRIDE + ORG_LEVEL];
        member_name(m->name, sizeof m->name, ids[i], out->here_scenario);
    }
}

void pm_save_publish(PmSave *out)
{
    out->context = g_ctx;
    out->can_write = can_write(out->why_write, sizeof out->why_write);
    out->can_quick = g_ctx != PM_SAVE_CTX_BREAK && pm_save_safe(1, out->why_quick, sizeof out->why_quick, &out->quick_exact);
    if (g_ctx == PM_SAVE_CTX_BREAK)
        snprintf(out->why_quick, sizeof out->why_quick, "%s", _("You cannot save during an event."));
    out->gen = g_gen;
    out->total = g_n;
    out->last_id = g_last_id;
    out->deleted_id = g_deleted_id;
    out->pending = pm_save_pending();
    memcpy(out->dir, g_save_dir, sizeof out->dir);
    memcpy(out->import_path, g_path, sizeof out->import_path);
    memcpy(out->problem, g_problem, sizeof out->problem);
    for (int i = 0; i < g_n; ++i) {
        const PmSaveEntry *e = &g_slots[i].e;
        if (out->n < PM_SAVE_MAX)
            out->entries[out->n++] = *e;
        if (!out->newest_id && e->loadable)
            out->newest_id = e->id;
        if (e->kind == PM_SAVE_QUICKSAVE && !out->quick_id)
            out->quick_id = e->id;
        out->damaged += !!(e->flags & PM_SAVEF_DAMAGED);
    }
    publish_here(out);
}
