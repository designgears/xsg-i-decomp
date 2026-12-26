/* The Theater, game side.  See pm_theater.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../mpeg2dec.h"
#include "../xsg_rt.h"
#include "pm_common.h"
#include "pm_save.h"
#include "pm_theater.h"

/* the game's */
extern unsigned char GameLoopState[];
extern void xglSleep(void);
extern int xglCdSync(void);
extern int xglCdGetFileSize(const char *name);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern char *char_name_6[];             /* menu_1.c: the party, by id */
extern int xglCdReadFilePart(const char *name, void *buffer, int mode, void *notify, int offset, int length);
#define GL_KIND (*(const unsigned short *)(GameLoopState + 0x0C))
#define GL_SCENE (*(const unsigned *)(GameLoopState + 0x18))
#define EVENT 0x10000000u

/* gpu_client.cpp, pm_core.c, pm_system.c */
extern unsigned xsg_gpu_thumb_ask(int w, int h);
extern int xsg_gpu_thumb_take(unsigned seq, void *rgb, int w, int h);
extern void xsg_pm_run(int screen, int arg);
extern int xsg_pm_title_asked(void);
extern int xsg_in_game;

/* The scenes in the order the scripts lead through them, each with the story flag that says it was seen: its own, or the
   next scene's where it has none (ev1000, 1901, 2000, 2380, 3200). */
static const struct { short ev, flag; } scenes[] = {
    {1000, 1}, {1010, 1}, {1900, 5}, {1020, 2}, {1901, 3}, {1030, 3}, {1031, 4}, {1032, 6}, {1040, 7}, {1050, 8},
    {1060, 9}, {1070, 10}, {1074, 12}, {1071, 13}, {1080, 15}, {1100, 17}, {1110, 18}, {1120, 19}, {1130, 20},
    {1140, 21}, {1141, 22}, {1150, 23}, {1170, 24}, {1180, 25}, {1181, 26}, {1190, 27}, {1200, 28}, {1210, 29},
    {1220, 30}, {1280, 36}, {1310, 39}, {1320, 40}, {1330, 41}, {1350, 43}, {1381, 49}, {1390, 50}, {1902, 51},
    {1391, 52}, {1400, 53}, {1410, 54}, {1420, 55}, {1430, 56}, {1440, 58}, {1441, 59}, {1990, 100}, {2000, 101},
    {2010, 101}, {2011, 102}, {2020, 103}, {2021, 104}, {2040, 105}, {2041, 106}, {2042, 107}, {2043, 108},
    {2050, 109}, {2060, 110}, {2070, 111}, {2071, 112}, {2072, 113}, {2080, 114}, {2090, 115}, {2110, 118},
    {2120, 119}, {2121, 120}, {2130, 122}, {2131, 123}, {2100, 116}, {2101, 117}, {2140, 124}, {2141, 125},
    {2150, 126}, {2160, 127}, {2170, 128}, {2180, 129}, {2290, 142}, {2300, 143}, {2310, 144}, {2320, 145},
    {2330, 146}, {2331, 147}, {2340, 148}, {2370, 151}, {2380, 155}, {2390, 155}, {2400, 156}, {2401, 157},
    {2402, 158}, {2403, 159}, {2404, 160}, {2410, 161}, {2420, 162}, {2430, 163}, {2440, 164}, {2450, 166},
    {2460, 167}, {2470, 168}, {2480, 169}, {2490, 170}, {2500, 171}, {2510, 172}, {2520, 173}, {2530, 174},
    {2540, 175}, {2550, 176}, {2560, 177}, {2561, 178}, {2570, 179}, {2580, 180}, {2611, 194}, {2620, 195},
    {2630, 196}, {2640, 197}, {3000, 301}, {3020, 304}, {3030, 305}, {3033, 308}, {3034, 308}, {3040, 309},
    {3050, 310}, {3060, 311}, {3061, 312}, {3062, 313}, {3070, 314}, {3080, 315}, {3081, 316}, {3090, 317},
    {3091, 318}, {3093, 320}, {3100, 321}, {3110, 322}, {3130, 324}, {3140, 325}, {3150, 326}, {3160, 327},
    {3170, 328}, {3180, 329}, {3190, 330}, {3200, 333}, {3210, 333}, {3220, 334}, {3230, 335}, {3240, 336},
    {3250, 337}, {3260, 338}, {3270, 339}, {3281, 341}, {3290, 343}, {3300, 344}, {3310, 345}, {3311, 346},
    {3320, 347}, {3350, 348}, {3368, 361}, {3370, 362}, {3380, 363}, {3390, 364}, {3400, 365}, {3391, 366},
    {3410, 367}, {3392, 368}, {3420, 369}, {3450, 372}, {3460, 373}, {3461, 374}, {3470, 375}, {3471, 376},
    {3472, 377}, {3473, 378}, {3480, 379}, {3503, 383}, {3504, 384}, {3510, 385}, {3520, 386}, {3543, 390},
    {3550, 391}, {3560, 392}, {3561, 393}, {3562, 394}, {3580, 398}, {3581, 399}, {3583, 401},
};
#define N ((int)(sizeof scenes / sizeof scenes[0]))

/* Where the chapters begin.  Four of them have the names the game gives its own saves at the story's breaks and at the
   end (endou\savemap.bin, maps 1..4 and 10), the others that of the place they lead to.  map: the entry with the name. */
static const struct { short first, map; } chapters[] = {
    {1000, 3}, {1410, 1}, {2000, 1100}, {2080, 4}, {2310, 1600}, {2490, 1700}, {3000, 2}, {3160, 1202}, {3320, 908}, {3550, 10},
};
#define NC ((int)(sizeof chapters / sizeof chapters[0]))
_Static_assert(N <= PM_THEATER_SCENES && NC <= PM_THEATER_CHAPTERS, "the Theater's snapshot is too small");

/* pictures: 16:9 of the game's, 4:3 of a film's */
#define PIC_H 216
#define PIC_W 384
#define FILM_W 288

static struct {
    unsigned char seen;
    unsigned char told;         /* its .txt was read */
    unsigned char lined;        /* its script was looked through for the first words */
    unsigned char pictured;     /* a picture was looked for in its film */
    short pic_w;                /* 0: no picture */
    unsigned cast;
    char map[12], script[12], film[12];
    char area[PM_NAME], place[PM_NAME], line[PM_THEATER_LINE];
} info[N];
static struct { char area[PM_NAME], place[PM_NAME]; } named[NC];
static int all, look, at;

/* What plays */
static struct {
    int on;                     /* a scene of the Theater runs, or is about to */
    int scene;                  /* index */
    int follow;                 /* and the ones after it */
    int begun;                  /* the game has gone into it */
    int back;                   /* the title goes to the list first */
    int left;                   /* the list was left: the title's cursor stays on it */
} play;

static int scene_of(unsigned id)
{
    const int ev = (int)(id & 0xffff);
    for (int i = 0; (id & EVENT) && i < N; i++)
        if (scenes[i].ev == ev)
            return i;
    return -1;
}

static int chapter_of(int scene)
{
    int c = NC - 1;
    while (c > 0 && scene < scene_of(EVENT | (unsigned)chapters[c].first))
        c--;
    return c;
}

static int is_open(int i) { return all || info[i].seen; }
static int is_film(int i) { return info[i].film[0] && !info[i].map[0]; }

/* ---- what is kept ------------------------------------------------------------------------------- */

static FILE *picture_file(int i, const char *mode)
{
    char name[32];
    snprintf(name, sizeof name, "%d.rgb", scenes[i].ev);
    return pm_save_side_file("theater", name, mode);
}

static void note(const char *line)
{
    FILE *f = pm_save_side_file("theater", "seen.txt", "ab");
    if (f) {
        fprintf(f, "%s\n", line);
        fclose(f);
    }
}

static void notes_read(void)
{
    char line[32];
    FILE *f = pm_save_side_file("theater", "seen.txt", "rb");

    all = 0;
    while (f && fgets(line, sizeof line, f)) {
        const int i = scene_of(EVENT | (unsigned)atoi(line));
        if (!strncmp(line, "all", 3))
            all = atoi(line + 3);
        else if (i >= 0)
            info[i].seen = 1;
    }
    if (f)
        fclose(f);
}

/* A scene is over, in the story or here */
static void saw(int i)
{
    static int read;
    char line[16];

    if (!read++)
        notes_read();
    if (info[i].seen)
        return;
    info[i].seen = 1;
    snprintf(line, sizeof line, "%d", scenes[i].ev);
    note(line);
}

/* Is there something to see?  By the brightness of every other pixel: not black, not all the same. */
static int worth_seeing(const unsigned char *rgb, int n)
{
    long long sum = 0, off = 0;
    int mean;

    for (int i = 0; i < n; i += 2)
        sum += rgb[i * 3] + 2 * rgb[i * 3 + 1] + rgb[i * 3 + 2];
    mean = (int)(sum / (n / 2) / 4);
    for (int i = 0; i < n; i += 2)
        off += abs((rgb[i * 3] + 2 * rgb[i * 3 + 1] + rgb[i * 3 + 2]) / 4 - mean);
    return mean >= 14 && off / (n / 2) >= 10;
}

/* A film inside a scene has black at both sides of a wide picture: the scene itself comes later */
static int has_bars(const unsigned char *rgb)
{
    int most = 0;
    for (int y = 0; y < PIC_H; y++)
        for (int x = 0; x < 24; x++)
            for (int q = 0; q < 6; q++) {
                const int v = rgb[(y * PIC_W + (q < 3 ? x : PIC_W - 1 - x)) * 3 + q % 3];
                most = v > most ? v : most;
            }
    return most < 8;
}

static int keep_picture(int i, const unsigned char *rgb, int w)
{
    const size_t size = (size_t)w * PIC_H * 3;
    FILE *f = picture_file(i, "wb");
    int ok = f && fwrite(rgb, 1, size, f) == size;

    if (f && fclose(f) != 0)
        ok = 0;
    if (ok)
        info[i].pic_w = (short)w;
    return ok;
}

/* The file's size tells a film's from the game's own; 0: there is none, or half of one */
static int picture_kept(int i)
{
    FILE *f = picture_file(i, "rb");
    long size = 0;

    if (f && fseek(f, 0, SEEK_END) == 0)
        size = ftell(f);
    if (f)
        fclose(f);
    return size == PIC_W * PIC_H * 3 ? PIC_W : size == FILM_W * PIC_H * 3 ? FILM_W : 0;
}

/* ---- off the disc -------------------------------------------------------------------------------- */

static unsigned char *disc_file(const char *name, int *size)
{
    const int n = xglCdGetFileSize(name);
    unsigned char *b = n > 0 && n < 8 << 20 ? malloc((size_t)n + 4096) : NULL;  /* whole sectors are read */

    if (b && xglCdReadFile(name, b, 0, 1) <= 0) {
        free(b);
        b = NULL;
    }
    if (b)
        b[n] = 0;
    *size = b ? n : 0;
    return b;
}

static unsigned member_of(const char *cid)
{
    static const struct { const char *is; int id; } who[] = {
        {"SHION", 3}, {"KOSMOS", 2}, {"CHAOS", 1}, {"ZIGGY", 5}, {"MOMO", 6}, {"JR", 7}};
    for (unsigned k = 0; k < sizeof who / sizeof who[0]; k++)
        if (!strncmp(cid, who[k].is, strlen(who[k].is)))
            return 1u << who[k].id;
    return 0;
}

static void word(char *out, size_t size, const char *s)
{
    size_t n = strcspn(s, " \t\r\n");
    if (n >= size)
        n = size - 1;
    memcpy(out, s, n);
    out[n] = 0;
}

/* evNNNN.txt: "0  loadmap  MC_VOK01", "3  loadact  CID_SHION_H", "mpeg2  prologue", "script  SCE01002" */
static void scene_read(int i)
{
    char name[48], *b, *end;
    int n;

    info[i].told = 1;
    snprintf(name, sizeof name, "data\\scene\\ev%04d.txt", scenes[i].ev);
    b = (char *)disc_file(name, &n);
    if (!b)
        return;
    if ((end = strstr(b, "#end")) != NULL)
        *end = 0;
    for (char *p = b; p && *p; p = strchr(p, '\n')) {
        p += strspn(p, " \t\r\n");
        if (*p >= '0' && *p <= '9') {
            p += strcspn(p, " \t\r\n");
            p += strspn(p, " \t");
        }
        const char *arg = p + strcspn(p, " \t\r\n");
        arg += strspn(arg, " \t");
        if (!strncmp(p, "loadmap", 7)) {
            /* the first one that is a place: the MC_EVE are stages for effects */
            if (!info[i].map[0] || !strncmp(info[i].map, "MC_EVE", 6))
                word(info[i].map, sizeof info[i].map, arg);
        } else if (!strncmp(p, "loadact", 7) && !strncmp(arg, "CID_", 4)) {
            info[i].cast |= member_of(arg + 4);
        } else if (!strncmp(p, "mpeg2", 5)) {
            word(info[i].film, sizeof info[i].film, arg);
        } else if (!strncmp(p, "script", 6)) {
            word(info[i].script, sizeof info[i].script, arg);
        }
    }
    free(b);
    if (info[i].map[0])
        pm_save_place(info[i].map, -1, info[i].area, info[i].place);
    if (!info[i].area[0] && !is_film(i))        /* nowhere the game has a name for: who is there */
        for (int id = 1, len = 0; id < PM_CHARS && len < PM_NAME - 16; id++)
            if (info[i].cast >> id & 1) {
                char who[16];
                pm_text(who, sizeof who, char_name_6[id]);
                len += snprintf(info[i].place + len, (size_t)(PM_NAME - len), "%s%s", len ? xsg_lang_sep() : "", who);
            }
}

/* ---- the first words of a scene ------------------------------------------------------------------
   Its script is Java classes; the texts are constants that its "play" methods load, in the order they are said in. */

static unsigned be16(const unsigned char *p) { return (unsigned)(p[0] << 8 | p[1]); }
static unsigned be32(const unsigned char *p) { return be16(p) << 16 | be16(p + 2); }

/* A sentence, and not one of the few English words of the developers' own menus, which are in Japanese otherwise */
static int is_said(const char *s, int n)
{
    int lower = 0, spaces = 0, len = 0, skip = 0;

    for (int i = 0; i < n && s[i]; i++) {
        if ((unsigned char)s[i] >= 0x7f || s[i] == '#')
            return 0;
        if (s[i] == '[')        /* [waitkey(64)] */
            skip = 1;
        if (!skip) {
            len++;
            lower += s[i] >= 'a' && s[i] <= 'z';
            spaces += s[i] == ' ';
        }
        if (s[i] == ']')
            skip = 0;
    }
    return len >= 6 && spaces && lower * 2 > len && strncmp(s, "Event Out", 9) && strncmp(s, "Keyboard", 8) &&
           strncmp(s, "Alpha Max", 9);
}

#define CLASS_MAX 4096
typedef struct {
    unsigned n;
    const unsigned char *utf[CLASS_MAX];    /* its length (2 bytes), then the bytes */
    unsigned short str[CLASS_MAX];          /* a string's utf */
} Constants;

static int op_size(const unsigned char *code, unsigned i, unsigned n)
{
    const unsigned op = code[i], q = (i + 4) & ~3u;

    if (op == 170)
        return q + 12 <= n ? (int)(q + 16 + 4 * (be32(code + q + 8) - be32(code + q + 4)) - i) : 0;
    if (op == 171)
        return q + 8 <= n ? (int)(q + 8 + 8 * be32(code + q + 4) - i) : 0;
    if (op == 196)
        return i + 1 < n && code[i + 1] == 132 ? 6 : 4;
    if (op == 16 || op == 18 || (op >= 21 && op <= 25) || (op >= 54 && op <= 58) || op == 169 || op == 188)
        return 2;
    if (op == 17 || op == 19 || op == 20 || op == 132 || (op >= 153 && op <= 168) || (op >= 178 && op <= 184) || op == 187 ||
        op == 189 || op == 192 || op == 193 || op == 198 || op == 199)
        return 3;
    if (op == 197)
        return 4;
    return op == 185 || op == 200 || op == 201 ? 5 : 1;
}

/* The first sentence; one that does not end there goes on in the next texts.  0: nothing is said. */
static int first_said(const Constants *c, const unsigned char *code, unsigned n, char *out, int size)
{
    int len = 0;

    for (unsigned i = 0; i < n;) {
        const unsigned op = code[i], k = op == 18 && i + 1 < n ? code[i + 1] : op == 19 && i + 2 < n ? be16(code + i + 1) : 0;
        const unsigned u = k < c->n ? c->str[k] : 0;
        const int step = op_size(code, i, n);

        if (u && u < c->n && c->utf[u] && is_said((const char *)c->utf[u] + 2, (int)be16(c->utf[u]))) {
            const int more = (int)strnlen((const char *)c->utf[u] + 2, be16(c->utf[u]));
            if (len + 1 + more >= size)
                break;
            len += snprintf(out + len, (size_t)(size - len), "%s%.*s", len ? " " : "", more, (const char *)c->utf[u] + 2);
            while (len && (out[len - 1] == ' ' || out[len - 1] == '\n'))
                out[--len] = 0;
            if (strchr(".!?\"", out[len - 1]))
                break;
        }
        if (step <= 0)
            break;
        i += (unsigned)step;
    }
    return len;
}

/* One class at b.  best: the first by name of the methods that say something (play, playSCENE0, ...) */
static void class_read(const unsigned char *b, const unsigned char *end, char best[24], char words[PM_THEATER_LINE])
{
    static Constants c;
    const unsigned char *p = b + 10;

#define NEED(k) if (end - p < (long)(k)) return
    memset(&c, 0, sizeof c);
    if ((c.n = be16(b + 8)) > CLASS_MAX)
        return;
    for (unsigned k = 1; k < c.n; k++) {
        NEED(9);
        switch (*p) {
        case 1:
            NEED(3 + be16(p + 1));
            c.utf[k] = p + 1;
            p += 3 + be16(p + 1);
            break;
        case 3: case 4: case 9: case 10: case 11: case 12: p += 5; break;
        case 5: case 6: p += 9; k++; break;
        case 7: p += 3; break;
        case 8: c.str[k] = (unsigned short)be16(p + 1); p += 3; break;
        default: return;
        }
    }
    NEED(10);
    p += 8 + 2 * be16(p + 6);
    for (int methods = 0; methods < 2; methods++) {     /* the fields first */
        NEED(2);
        unsigned m = be16(p);
        for (p += 2; m; m--) {
            NEED(8);
            const unsigned u = be16(p + 2);
            const unsigned char *name = u < c.n ? c.utf[u] : NULL;
            const int plays = methods && name && be16(name) >= 4 && !memcmp(name + 2, "play", 4);
            unsigned attrs = be16(p + 6);
            for (p += 8; attrs; attrs--) {
                NEED(6);
                const unsigned what = be16(p), size = be32(p + 2);
                NEED(6 + (long long)size);
                if (plays && size >= 12 && what < c.n && c.utf[what] && !memcmp(c.utf[what] + 2, "Code", 4) &&
                    be32(p + 10) <= size - 12 && (!best[0] || strncmp((const char *)name + 2, best, 23) < 0)) {
                    char said[PM_THEATER_LINE];
                    if (first_said(&c, p + 14, be32(p + 10), said, sizeof said)) {
                        snprintf(best, 24, "%.*s", (int)be16(name), (const char *)name + 2);
                        memcpy(words, said, sizeof said);
                    }
                }
                p += 6 + size;
            }
        }
    }
#undef NEED
}

static void find_words(int i)
{
    char name[48], best[24] = "", words[PM_THEATER_LINE] = "";
    int n;

    info[i].lined = 1;
    snprintf(name, sizeof name, "data\\scene\\%s.evt", info[i].script);
    unsigned char *b = disc_file(name, &n);
    for (int k = 0; k + 24 < n; k++)
        if (b[k] == 0xca && !memcmp(b + k, "\xca\xfe\xba\xbe", 4))
            class_read(b + k, b + n, best, words);
    pm_text(info[i].line, sizeof info[i].line, words);
    for (char *p = info[i].line; *p; p++)
        if (*p == '\n')
            *p = ' ';
    free(b);
}

/* ---- a picture out of a film ---------------------------------------------------------------------- */

#define FILM_HEAD (128 << 10)
#define FILM_PART (3 << 20)
#define FILM_MAX_W 720
#define FILM_MAX_H 576

/* The video in the first n bytes of b, a piece of a .pss, put together at out */
static size_t film_video(unsigned char *out, const unsigned char *b, size_t n)
{
    size_t i = 0, got = 0;

    while (i + 14 < n && memcmp(b + i, "\0\0\1\xba", 4))
        i++;
    while (i + 14 < n) {
        const unsigned char *p = b + i;
        if (p[0] || p[1] || p[2] != 1 || p[3] < 0xba) {
            i++;
        } else if (p[3] == 0xba) {
            i += (p[4] & 0xc0) == 0x40 ? 14 + (p[13] & 7) : 12;
        } else {
            const size_t size = 6 + be16(p + 4), head = 9 + p[8];
            if (i + size > n)
                break;
            if (p[3] == 0xe0 && head < size) {
                memcpy(out + got, p + head, size - head);
                got += size - head;
            }
            i += size;
        }
    }
    return got;
}

static size_t group_at(const unsigned char *es, size_t n)   /* the first group of pictures */
{
    size_t k = 0;
    while (k + 4 < n && memcmp(es + k, "\0\0\1\xb8", 4))
        k++;
    return k + 4 < n ? k : n;
}

static void shrink(unsigned char *rgb, const unsigned char *rgba, int w, int h)
{
    for (int y = 0; y < PIC_H; y++)
        for (int x = 0; x < FILM_W; x++) {
            const int x0 = x * w / FILM_W, x1 = (x + 1) * w / FILM_W, y0 = y * h / PIC_H, y1 = (y + 1) * h / PIC_H;
            unsigned c[3] = {0, 0, 0}, of = 0;
            for (int v = y0; v < y1 || v == y0; v++)
                for (int u = x0; u < x1 || u == x0; u++, of++)
                    for (int q = 0; q < 3; q++)
                        c[q] += rgba[(v * w + u) * 4 + q];
            for (int q = 0; q < 3; q++)
                rgb[(y * FILM_W + x) * 3 + q] = (unsigned char)(c[q] / of);
        }
}

/* The first thing worth seeing from there on.  The size of the pictures is said only at the film's head, so the decoder
   gets that first, and then goes on from a group of pictures, which needs nothing before it. */
static int film_frame(const char *name, int size, int percent, unsigned char *rgb)
{
    const int from = (int)((long long)size * percent / 100) & ~2047, part = size - from < FILM_PART ? size - from : FILM_PART;
    unsigned char *b = malloc(FILM_PART + 4096), *es = malloc(FILM_PART + 4096), *pic = malloc(FILM_MAX_W * FILM_MAX_H * 4);
    mpeg2dec *d = mpeg2dec_new();
    int found = 0, type;

    if (b && es && pic && d && part > FILM_HEAD && xglCdReadFilePart(name, b, 0, 0, 0, FILM_HEAD) > 0) {
        size_t n = film_video(es, b, FILM_HEAD);
        mpeg2dec_push(d, es, group_at(es, n));
        if (xglCdReadFilePart(name, b, 0, 0, from, part) > 0) {
            n = film_video(es, b, (size_t)part);
            const size_t k = group_at(es, n);
            mpeg2dec_push(d, es + k, n - k);
        }
        mpeg2dec_end(d);
        for (int shown = 0; !found && shown < 90 && mpeg2dec_picture(d, pic, &type) == 1; shown++) {
            const int w = mpeg2dec_width(d), h = mpeg2dec_height(d);
            if (w < 16 || h < 16 || w > FILM_MAX_W || h > FILM_MAX_H)
                break;
            if (type != 1)      /* the others may lean on what came before */
                continue;
            shrink(rgb, pic, w, h);
            found = worth_seeing(rgb, FILM_W * PIC_H);
        }
    }
    mpeg2dec_free(d);
    free(b);
    free(es);
    free(pic);
    return found;
}

static void film_picture(int i)
{
    static const unsigned char where[] = {40, 60, 25};
    static unsigned char rgb[FILM_W * PIC_H * 3];
    char name[64];
    int size;

    info[i].pictured = 1;
    snprintf(name, sizeof name, "data\\movie\\mpeg2\\%s.pss", info[i].film);
    size = xglCdGetFileSize(name);
    for (unsigned k = 0; size > 0 && k < sizeof where; k++)
        if (film_frame(name, size, where[k], rgb)) {
            keep_picture(i, rgb, FILM_W);
            return;
        }
    xsg_logf("[theater] no picture in %s (%d bytes)\n", name, size);
}

/* ---- the page ------------------------------------------------------------------------------------ */

void pm_theater_open(void)
{
    static unsigned char flags[64];

    memset(flags, 0, sizeof flags);
    pm_save_story(flags, sizeof flags);
    notes_read();
    for (int i = 0; i < N; i++) {
        info[i].seen |= flags[scenes[i].flag >> 3] >> (scenes[i].flag & 7) & 1;
        info[i].pic_w = (short)picture_kept(i);
        info[i].pictured = 0;
    }
    for (int c = 0; c < NC; c++)
        if (!named[c].area[0])
            pm_save_place(NULL, chapters[c].map, named[c].area, named[c].place);
    if (!play.back) {           /* from the title: the last one seen */
        at = 0;
        for (int i = 0; i < N; i++)
            if (info[i].seen)
                at = i;
    }
    look = chapter_of(at);
}

/* A little at a time, so that the page never waits: some scenes' text files, a script (0.1 MB), or the middle of a film (3
   MB); the chapter looked at first */
int pm_theater_work(void)
{
    if (xglCdSync())
        return 0;
    for (int others = 0; others < 2; others++) {
        int read = 0;
        for (int i = 0; i < N && read < 8; i++)
            if (!info[i].told && is_open(i) && (others || chapter_of(i) == look))
                scene_read(i), read++;
        if (read)
            return 1;
        for (int i = 0; i < N; i++) {
            if (!is_open(i) || (!others && chapter_of(i) != look))
                continue;
            if (!info[i].lined && !is_film(i)) {
                find_words(i);
                return 1;
            }
            if (!info[i].pictured && !info[i].pic_w && is_film(i)) {
                film_picture(i);
                return 1;
            }
        }
    }
    return 0;
}

void pm_theater_publish(PmTheater *out)
{
    out->n = N;
    out->n_chapters = NC;
    out->all = all;
    out->at = at;
    pm_save_side_dir("theater", out->dir, sizeof out->dir);
    for (int i = 0; i < N; i++) {
        PmTheaterScene *s = &out->scenes[i];
        PmTheaterChapter *c = &out->chapters[chapter_of(i)];
        s->chapter = chapter_of(i);
        s->ev = scenes[i].ev;
        s->open = is_open(i);
        s->seen = info[i].seen;
        c->n++;
        c->seen += info[i].seen;
        out->n_seen += info[i].seen;
        if (!s->open)
            continue;
        memcpy(c->area, named[s->chapter].area, sizeof c->area);
        memcpy(c->place, named[s->chapter].place, sizeof c->place);
        s->film = is_film(i);
        s->cast = info[i].cast;
        s->pic_w = info[i].pic_w;
        s->pic_h = info[i].pic_w ? PIC_H : 0;
        memcpy(s->area, info[i].area, sizeof s->area);
        memcpy(s->place, info[i].place, sizeof s->place);
        memcpy(s->line, info[i].line, sizeof s->line);
    }
}

int pm_theater_cmd(const PmCmd *c, PmReply *r)
{
    const int i = c->arg[0];

    switch (c->op) {
    case PM_THEATER_PLAY:
        if (i < 0 || i >= N)
            return pm_bad(r, "theater: no such scene");
        if (!is_open(i))
            return pm_deny(r, "You have not seen this scene yet.");
        play.on = 1;
        play.scene = at = i;
        play.follow = c->arg[1];
        play.begun = 0;
        return PM_OK;
    case PM_THEATER_ALL:
        all = i != 0;
        note(all ? "all 1" : "all 0");
        return PM_OK;
    case PM_THEATER_LOOK:
        if (i < 0 || i >= NC)
            return pm_bad(r, "theater: no such chapter");
        look = i;
        return PM_OK;
    }
    return pm_bad(r, "theater op");
}

int pm_theater_seen(int ev)
{
    const int i = scene_of(EVENT | (unsigned)ev);
    return i >= 0 && info[i].seen;
}

/* ---- playing -------------------------------------------------------------------------------------- */

int xsg_theater_on(void) { return play.on; }

/* The top of Title(): was that a scene of the Theater?  Whatever ended it, it is over. */
int xsg_theater_back(void)
{
    play.on = 0;
    return play.back;
}

/* Title(): once after the list was left */
int xsg_theater_left(void)
{
    const int left = play.left;
    play.left = 0;
    return left;
}

/* Title() (src/ov02/title.c), the game's state just cleared: the list, until a scene is chosen, which Game() is to begin
   with, or it is left (0) */
int xsg_theater(void)
{
    xsg_in_game = 0;
    for (int i = 0; i < 60 && xsg_pm_title_asked(); i++)    /* how the last scene was left */
        xglSleep();
    play.on = 0;
    xsg_pm_run(PM_SCREEN_THEATER, 0);
    play.back = play.on;
    if (!play.on) {
        play.left = 1;
        return 0;
    }
    xsg_logf("[theater] ev%04d%s\n", scenes[play.scene].ev, play.follow ? " and on from there" : "");
    return (int)(EVENT | (unsigned)scenes[play.scene].ev);
}

/* Every scene change (runtime.c jump_sub), before anything of it is done.  In the Theater a scene that is over goes on
   with the next one, *destination, or ends the game (1): never into a room or a fight. */
int xsg_theater_jump(int *destination)
{
    const int to = scene_of((unsigned)*destination & 0xfff0ffffu);
    int next;

    if (!play.on) {
        const int from = GL_KIND == 3 ? scene_of(GL_SCENE) : -1;
        if (from >= 0 && from != to)
            saw(from);
        return 0;
    }
    if (!play.begun && to == play.scene) {
        play.begun = 1;
        return 0;
    }
    saw(play.scene);
    for (next = play.scene + 1; next < N && !is_open(next); next++) {}
    if (!play.follow || next >= N) {
        xsg_logf("[theater] ev%04d is over\n", scenes[play.scene].ev);
        return 1;
    }
    at = play.scene = next;
    xsg_logf("[theater] on to ev%04d\n", scenes[next].ev);
    *destination = (int)(EVENT | (unsigned)scenes[next].ev);
    return 0;
}

/* Every frame of the game loop: a picture of an acted scene, once.  Ten seconds in, or a little later when there is
   nothing to see yet. */
void pm_theater_tick(void)
{
    static int scene = -1, tries;
    static unsigned next, asked, asked_at;
    static unsigned char rgb[PIC_W * PIC_H * 3];
    const int i = GL_KIND == 3 ? scene_of(GL_SCENE) : -1;

    if (i != scene) {
        scene = i;
        tries = i >= 0 && !picture_kept(i) ? 8 : 0;
        next = xsg_frame + 600;
        asked = 0;
    }
    if (!tries || (int)(xsg_frame - next) < 0)
        return;
    if (!asked) {
        asked = xsg_gpu_thumb_ask(PIC_W, PIC_H);
        asked_at = xsg_frame;
        if (!asked)
            tries = 0;
    } else if (xsg_frame - asked_at >= 12) {    /* it is there by now: take() does not have to wait */
        const int got = xsg_gpu_thumb_take(asked, rgb, PIC_W, PIC_H);
        asked = 0;
        next = xsg_frame + 240;
        --tries;
        if (got && worth_seeing(rgb, PIC_W * PIC_H) && (!tries || !has_bars(rgb)) && keep_picture(i, rgb, PIC_W))
            tries = 0;
    }
}
