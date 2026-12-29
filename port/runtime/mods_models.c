/*
 * Mods' models from glTF, game side (xsg_mods_models.h; port/docs/MODS.md "Models").
 *
 * A mod's models/char/pc/shion4.glb (or files/char/pc/shion4.glb) stands for the disc's char\pc\shion4.lex.  When the
 * mods change, scan finds them and reads on the game's thread, where the disc is read, what each is made from: the
 * disc's .lex, the .xtx its pictures are in (a face's are in its body's) and the pictures the other models sharing
 * that .xtx read.  The models of one .xtx are a group, made in turn as xsg_models.py import would be run on them, the
 * body first, each on the .xtx the one before left.  A worker thread makes them (mods_glb.c) into the cache folder,
 * named by a hash of all that and of the converter's version, so the next time costs a file read.  The game waits
 * for a group only when it loads one of its files, mostly when the worker is long done.
 *
 * A failed conversion leaves the disc's model: the log says why, and so does the Mods page (notes.txt,
 * xsg_mods_notes_stamp).  The pictures the new engine draws at their own size go to the cache's textures/, which
 * xsg-gpu reads as a texture pack (eg_surface_pack.cpp).  A fight's packs of characters (yamamoto\pc\*.bin) are
 * written again with the made files in, as xsg_models.py write_packs does.
 */
#include "xsg_lang.h"
#include "xsg_mods.h"
#include "xsg_mods_game.h"
#include "xsg_mods_glb.h"
#include "xsg_mods_models.h"
#include "xsg_rt.h"

#include <miniz.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

extern const unsigned char s_aNormalTbl[];      /* src/main/nml_packet_add.c: 114 normals, a qword each */
void xsg_pm_notice(const char *text);           /* pcmenu/pm_core.c */
void xsg_gpu_tick(unsigned frame);              /* gpu_client.cpp */

#define GLB_MOST (512u << 20)   /* the largest .glb read */
#define NOTES_MAX 64
#define PATH_N 1600     /* a path in the cache or a mod's folder */

typedef struct {
    int member;                 /* a model of the group made before this one (its made .lex is read), or -1 */
    uint64_t (*pairs)[2];       /* the pictures it reads as the disc or a mod's files/ have it */
    int n;
} Other;

typedef struct {
    char lex[160];              /* the disc's path as its index spells it */
    char rel[400];              /* "models/char/pc/shion4.glb": what the log and the notes name */
    char glb[PATH_N];
    char mod[64];               /* the mod's id */
    uint8_t *disc;              /* the disc's .lex */
    uint32_t disc_n;
    Other *other;
    int nother;
    int made;                   /* the worker's: 1 out is the file, -1 why says why not */
    int noted;                  /* why is in the notes */
    char out[PATH_N];
    char why[300];
} Member;

typedef struct Group {
    struct Group *next;
    char slug[200];             /* "char_pc_shion4": the cache's files of it begin so */
    char xtx[160];              /* the disc's .xtx the members' pictures are in, "" when none */
    uint8_t *xtx_in;            /* the pictures as they are now: a mod's files/ or the disc's */
    uint32_t xtx_in_n;
    uint8_t *xtx_disc;          /* the disc's, as a pack holds them */
    uint32_t xtx_disc_n;
    Member *m;
    int n;
    uint64_t key;               /* of what the game's thread read */
    int state;                  /* 0 waiting, 1 being made, 2 made */
    int wanted;                 /* the game waits for it: made first */
    int dropped;                /* the mods changed while it was being made: the worker frees it */
    char out_xtx[PATH_N];       /* "" when no picture changed */
} Group;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_work = PTHREAD_COND_INITIALIZER;
static Group *g_groups;
static int g_worker;
static struct { char mod[64], line[400]; } g_note[NOTES_MAX];
static int g_nnote;
#define PACKED_MAX 64
static struct { char name[160], file[PATH_N]; } g_packed[PACKED_MAX];    /* the packs looked at: file "" when none */
static int g_npacked;

/* ---- small things ---- */

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + t.tv_nsec * 1e-9;
}

static uint64_t hash(uint64_t h, const void *data, size_t n)
{
    const uint8_t *p = data;
    const uint64_t K = 0x9e3779b97f4a7c15ull;
    for (; n >= 8; n -= 8, p += 8) {
        uint64_t v;
        memcpy(&v, p, 8);
        h = (h ^ v) * K;
        h ^= h >> 29;
    }
    for (; n; n--)
        h = (h ^ *p++) * K;
    return h ^ h >> 32;
}

static uint64_t hash_str(uint64_t h, const char *s) { return hash(h, s, strlen(s) + 1); }

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }

static int ends_with(const char *s, const char *end)
{
    const size_t n = strlen(s), k = strlen(end);
    return n >= k && !strcasecmp(s + n - k, end);
}

static uint8_t *slurp(const char *path, size_t *n, size_t most)
{
    *n = 0;
    FILE *f = xsg_mods_fopen(path, "rb");
    if (!f)
        return NULL;
    long size = -1;
    if (!fseek(f, 0, SEEK_END))
        size = ftell(f);
    uint8_t *d = NULL;
    if (size >= 0 && (unsigned long)size <= most && !fseek(f, 0, SEEK_SET) && (d = malloc((size_t)size + 1)) &&
        fread(d, 1, (size_t)size, f) != (size_t)size) {
        free(d);
        d = NULL;
    }
    fclose(f);
    if (d)
        *n = (size_t)size;
    return d;
}

/* a file written whole or not at all: beside it first, then put in its place */
static int spit(const char *path, const void *data, size_t n)
{
    char tmp[PATH_N + 8];
    snprintf(tmp, sizeof tmp, "%s.part", path);
    FILE *f = xsg_mods_fopen(tmp, "wb");
    if (!f)
        return -1;
    const int ok = fwrite(data, 1, n, f) == n;
    if (fclose(f) || !ok || xsg_mods_rename(tmp, path)) {
        xsg_mods_remove(tmp);
        return -1;
    }
    return 0;
}

static int exists(const char *path)
{
    FILE *f = xsg_mods_fopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

/* a file without the offsets of one in two (xsg_models.py Split.read): what is read as one model */
static size_t split_end(const uint8_t *d, size_t n)
{
    if (n < 16 || memcmp(d + n - 8, "XSGRELOC", 8))
        return n;
    const uint32_t head = rd32(d + n - 16), fixes = rd32(d + n - 12);
    if (fixes > n / 4 || 16 + 4ull * fixes > n || n - 16 - 4ull * fixes < head)
        return n;
    return n - 16 - 4 * (size_t)fixes;
}

static int cache(char *out, size_t size, const char *sub)
{
    char d[1000];
    if (!xsg_mods_cache_dir(d, sizeof d))
        return 0;
    snprintf(out, size, "%s/%s", d, sub);
    xsg_mods_mkdir(out);
    return 1;
}

/* ---- the disc's names ---- */

static char **g_disc;
static int g_ndisc, g_disc_cap, g_disc_read;

static void disc_one(void *ctx, const char *path)
{
    (void)ctx;
    if (g_ndisc == g_disc_cap) {
        const int cap = g_disc_cap ? 2 * g_disc_cap : 4096;
        char **p = realloc(g_disc, sizeof *p * (size_t)cap);
        if (!p)
            return;
        g_disc = p, g_disc_cap = cap;
    }
    char *s = malloc(strlen(path) + 1);
    if (s)
        strcpy(s, path), g_disc[g_ndisc++] = s;
}

/* the disc's spelling of path, or NULL when the disc has no such file */
static const char *on_disc(const char *path)
{
    if (!g_disc_read)
        g_disc_read = 1, xsg_disc_list(disc_one, NULL);
    for (int i = 0; i < g_ndisc; i++)
        if (!strcasecmp(g_disc[i], path))
            return g_disc[i];
    return NULL;
}

/* ---- notes for the Mods page ---- */

static void write_notes(void)
{
    char path[1100];
    if (!cache(path, sizeof path - 16, "."))
        return;
    strcat(path, "/notes.txt");
    char *b = malloc(NOTES_MAX * 480 + 1);
    if (!b)
        return;
    size_t n = 0;
    for (int i = 0; i < g_nnote; i++)
        n += (size_t)sprintf(b + n, "%s\t%s\n", g_note[i].mod, g_note[i].line);
    spit(path, b, n);
    free(b);
}

static void note(const char *mod, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void note(const char *mod, const char *fmt, ...)
{
    if (g_nnote == NOTES_MAX)
        return;
    va_list a;
    va_start(a, fmt);
    snprintf(g_note[g_nnote].mod, sizeof g_note[0].mod, "%s", mod);
    vsnprintf(g_note[g_nnote].line, sizeof g_note[0].line, fmt, a);
    va_end(a);
    for (char *c = g_note[g_nnote].line; *c; c++)
        if (*c == '\n' || *c == '\t')
            *c = ' ';
    g_nnote++;
}

static void note_member(Member *m)
{
    if (!m->noted)
        m->noted = 1, note(m->mod, "%s: %s. The disc's model is used.", m->rel, m->why);
}

/* ---- groups ---- */

static void free_group(Group *g)
{
    for (int i = 0; i < g->n; i++) {
        free(g->m[i].disc);
        for (int k = 0; k < g->m[i].nother; k++)
            free(g->m[i].other[k].pairs);
        free(g->m[i].other);
    }
    free(g->m);
    free(g->xtx_in);
    free(g->xtx_disc);
    free(g);
}

typedef struct {
    char rel[400], path[PATH_N], id[64];
    int kind;                   /* 0 models/, 1 files/, -1 not a model */
    int rank;                   /* its mod's place in the order */
} Found;

typedef struct {
    Found *f;
    int n, cap;
    const char *kind;
} Finds;

static void found_one(void *ctx, const char *rel, const char *path)
{
    Finds *s = ctx;
    const int glb = ends_with(rel, ".glb") || ends_with(rel, ".gltf");
    if (!glb && strcmp(s->kind, "models"))
        return;
    if (s->n == s->cap) {
        const int cap = s->cap ? 2 * s->cap : 32;
        Found *f = realloc(s->f, sizeof *f * (size_t)cap);
        if (!f)
            return;
        s->f = f, s->cap = cap;
    }
    Found *f = &s->f[s->n++];
    snprintf(f->rel, sizeof f->rel, "%s/%s", s->kind, rel);
    snprintf(f->path, sizeof f->path, "%s", path);
    f->kind = glb ? strcmp(s->kind, "models") != 0 : -1;
}

/* the place in the order of the mod whose file path is, and its id */
static int rank_of(const char *path, char *id, size_t size)
{
    XsgMod m;
    for (int i = 0, rank = 0; xsg_mods_get(i, &m); i++) {
        if (!m.on)
            continue;
        const size_t n = strlen(m.dir);
        if (!strncmp(path, m.dir, n) && path[n] == '/') {
            if (id)
                snprintf(id, size, "%s", m.id);
            return rank;
        }
        rank++;
    }
    if (id)
        snprintf(id, size, "?");
    return 1 << 20;
}

/* the pictures a model reads: a mod's files/ copy of it, else the disc's */
static int pictures_of(const char *path, uint64_t (**pairs)[2], int *n)
{
    char rel[200], file[1800];
    snprintf(rel, sizeof rel, "files/%s", path);
    size_t size = 0;
    uint8_t *d = NULL;
    if (xsg_mods_find(rel, file, sizeof file))
        d = slurp(file, &size, 1u << 28);
    else {
        uint32_t n32 = 0;
        d = xsg_disc_file(path, &n32);
        size = n32;
    }
    const int r = d ? xsg_glb_lex_pictures(d, split_end(d, size), pairs, n) : -1;
    free(d);
    return r;
}

/* the members' disc files, and what the others sharing the .xtx read (xsg_models.py shared_pictures) */
static int gather(Group *g)
{
    uint64_t key = hash_str(0, XSG_GLB_VERSION);
    if (g->xtx[0]) {
        char rel[200], file[1800];
        snprintf(rel, sizeof rel, "files/%s", g->xtx);
        g->xtx_disc = xsg_disc_file(g->xtx, &g->xtx_disc_n);
        if (!g->xtx_disc)
            return -1;
        size_t n = 0;
        if (xsg_mods_find(rel, file, sizeof file) && (g->xtx_in = slurp(file, &n, 1u << 28)))
            g->xtx_in_n = (uint32_t)split_end(g->xtx_in, n);
        key = hash(hash_str(key, g->xtx), g->xtx_in ? g->xtx_in : g->xtx_disc, g->xtx_in ? g->xtx_in_n : g->xtx_disc_n);
        key = hash(key, &g->xtx_disc_n, 4);
    }
    for (int i = 0; i < g->n; i++) {
        Member *m = &g->m[i];
        m->disc = xsg_disc_file(m->lex, &m->disc_n);
        if (!m->disc) {
            snprintf(m->why, sizeof m->why, "the disc's %s cannot be read", m->lex);
            m->made = -1;
            continue;
        }
        key = hash(hash_str(key, m->lex), m->disc, m->disc_n);
        if (!g->xtx[0])
            continue;
        /* the faces in its folder named as its character, the .xtx's own body */
        const char *cut = strrchr(m->lex, '\\');
        const size_t folder = cut ? (size_t)(cut - m->lex) : 0;
        const char *base = cut ? cut + 1 : m->lex;
        size_t who = 0;
        while ((base[who] >= 'a' && base[who] <= 'z') || (base[who] >= 'A' && base[who] <= 'Z'))
            who++;
        char owner[170];
        snprintf(owner, sizeof owner, "%.*s.LEX", (int)strlen(g->xtx) - 4, g->xtx);
        for (int q = 0; q < g_ndisc; q++) {
            const char *p = g_disc[q], *pc = strrchr(p, '\\');
            const char *pn = pc ? pc + 1 : p;
            const size_t pf = pc ? (size_t)(pc - p) : 0;
            if (!strcasecmp(p, m->lex))
                continue;
            if (strcasecmp(p, owner) && !(who && pf == folder && !strncasecmp(p, m->lex, folder) &&
                                          !strncasecmp(pn, base, who) && ends_with(pn, "_FACE.LEX")))
                continue;
            Other *o = realloc(m->other, sizeof *o * ((size_t)m->nother + 1));
            if (!o)
                return -1;
            m->other = o;
            o = &o[m->nother++];
            o->member = -1, o->pairs = NULL, o->n = 0;
            for (int j = 0; j < i; j++)
                if (!strcasecmp(g->m[j].lex, p))
                    o->member = j;
            if (pictures_of(p, &o->pairs, &o->n)) {
                snprintf(m->why, sizeof m->why, "%s, which shares its pictures, cannot be read", p);
                m->made = -1;
            }
            key = hash(hash_str(key, p), o->pairs, sizeof *o->pairs * (size_t)o->n);
        }
    }
    g->key = key;
    return 0;
}

/* ---- making them (the worker) ---- */

typedef struct {
    char line[64][240];
    int n;
} Log;

static void log_line(void *ctx, const char *line)
{
    Log *l = ctx;
    if (l->n < 64)
        snprintf(l->line[l->n++], sizeof l->line[0], "%s", line);
}

/* what ends the name of a texture pack's file of normals, of metal and roughness (port/gpu/engine/eg_surface_pack.cpp KeyOf) */
static const char *const map_end[3] = {".png", ".normal.png", ".metalrough.png"};

/* textures/: the pictures the new engine draws at their own size, and their maps, named by the key of the small one */
static void write_picture(const XsgGlbPicture *p, const char *slug, const char *dir)
{
    char path[PATH_N];
    snprintf(path, sizeof path, "%s/%016llx-%s%s", dir, (unsigned long long)p->key, slug, map_end[p->map]);
    if (p->png) {
        spit(path, p->png, p->png_size);
        return;
    }
    size_t n = 0;
    void *png = tdefl_write_image_to_png_file_in_memory_ex(p->rgba, p->w, p->h, 4, &n, 3, MZ_FALSE);
    if (png)
        spit(path, png, n);
    mz_free(png);
}

typedef struct {
    const char *dir, *begin, *keep;
    const char *end;            /* the ending a file must have to be looked at, NULL: any */
} Prune;

/* the cache's files of a group (or pack) made of something else before */
static void prune_one(void *ctx, const char *name, int dir)
{
    const Prune *p = ctx;
    const size_t n = strlen(p->begin);
    if (dir || strncmp(name, p->begin, n) || strstr(name, p->keep) || (p->end && !ends_with(name, p->end)))
        return;
    char path[PATH_N];
    snprintf(path, sizeof path, "%s/%s", p->dir, name);
    xsg_mods_remove(path);
}

/* the texture files of a slug ("<key>-<slug>.png") no longer among keep (a list of "<key>-" names) */
typedef struct {
    const char *dir, *slug, *keep;
} PrunePictures;

static void prune_picture(void *ctx, const char *name, int dir)
{
    const PrunePictures *p = ctx;
    const size_t n = strlen(name), k = strlen(p->slug);
    if (dir || n < 17 + k + 4 || name[16] != '-' || strncmp(name + 17, p->slug, k) ||
        (strcmp(name + 17 + k, map_end[0]) && strcmp(name + 17 + k, map_end[1]) && strcmp(name + 17 + k, map_end[2])))
        return;
    char key[18];
    snprintf(key, sizeof key, "%.16s-", name);
    if (strstr(p->keep, key))
        return;
    char path[PATH_N];
    snprintf(path, sizeof path, "%s/%s", p->dir, name);
    xsg_mods_remove(path);
}

/* a list of (TEX0, CLAMP) that grows */
typedef struct {
    uint64_t (*p)[2];
    int n, cap;
} Pairs;

static void add_pairs(Pairs *l, const uint64_t (*p)[2], int n)
{
    if (l->n + n > l->cap) {
        const int cap = 2 * (l->n + n) + 16;
        uint64_t (*q)[2] = realloc(l->p, sizeof *q * (size_t)cap);
        if (!q)
            return;
        l->p = q, l->cap = cap;
    }
    memcpy(l->p + l->n, p, sizeof *p * (size_t)n);
    l->n += n;
}

/* what an earlier one of the group was made into, or else what the disc or a mod has, is what the others read */
static void others_of(const Group *g, const Member *m, Pairs *out)
{
    for (int k = 0; k < m->nother; k++) {
        const Other *o = &m->other[k];
        size_t sz;
        uint8_t *d = o->member >= 0 && g->m[o->member].made > 0 ? slurp(g->m[o->member].out, &sz, 1u << 28) : NULL;
        uint64_t (*mine)[2];
        int n;
        if (d && !xsg_glb_lex_pictures(d, split_end(d, sz), &mine, &n)) {
            add_pairs(out, (const uint64_t(*)[2])mine, n);
            free(mine);
        } else
            add_pairs(out, (const uint64_t(*)[2])o->pairs, o->n);
        free(d);
    }
}

/* the group made before of the same things: <base>.done says what became of each model */
static int made_before(Group *g, const char *base, const char *tex, char *keep, const int *pre)
{
    char path[PATH_N];
    snprintf(path, sizeof path, "%s.done", base);
    size_t n = 0;
    char *done = (char *)slurp(path, &n, 1u << 16);
    if (!done)
        return 0;
    done[n] = 0;
    int whole = 1;
    for (char *l = done; l && *l;) {
        char *e = strchr(l, '\n');
        if (e)
            *e++ = 0;
        int i;
        char key[20];
        if (sscanf(l, "ok %d", &i) == 1 && i >= 0 && i < g->n && !pre[i]) {
            g->m[i].made = 1;
            snprintf(g->m[i].out, sizeof g->m[i].out, "%s.%d.lex", base, i);
            whole &= exists(g->m[i].out);
        } else if (sscanf(l, "no %d", &i) == 1 && i >= 0 && i < g->n && !pre[i]) {
            const char *why = strchr(l + 3, ' ');
            g->m[i].made = -1;
            snprintf(g->m[i].why, sizeof g->m[i].why, "%s", why ? why + 1 : "");
        } else if (!strcmp(l, "xtx")) {
            snprintf(g->out_xtx, sizeof g->out_xtx, "%s.xtx", base);
            whole &= exists(g->out_xtx);
        } else if (sscanf(l, "picture %16s", key) == 1 && strlen(keep) < 64 * 17) {
            int any = 0;        /* (a disc's picture kept has its maps alone) */
            for (int e = 0; e < 3 && !any; e++)
                snprintf(path, sizeof path, "%s/%s-%s%s", tex, key, g->slug, map_end[e]), any = exists(path);
            whole &= any;
            strcat(keep, key), strcat(keep, "-");
        }
        l = e;
    }
    free(done);
    for (int i = 0; i < g->n; i++)
        whole &= pre[i] || g->m[i].made != 0;
    if (whole)
        return 1;
    for (int i = 0; i < g->n; i++)      /* a file of it was taken away: all again */
        if (!pre[i])
            g->m[i].made = 0, g->m[i].out[0] = 0, g->m[i].why[0] = 0;
    g->out_xtx[0] = 0, keep[0] = 0;
    return 0;
}

static void make(Group *g)
{
    char dir[1100], tex[1100], base[PATH_N - 40], path[PATH_N];
    int *pre = calloc((size_t)g->n, sizeof *pre);           /* what gather already found wrong */
    uint8_t **glb = calloc((size_t)g->n, sizeof *glb);
    size_t *glb_n = calloc((size_t)g->n, sizeof *glb_n);
    char *keep = calloc(1, 64 * 17 + 18);                   /* the pictures made, "<key>-" each */
    char *list = calloc(1, (size_t)g->n * 320 + 64 * 26 + 16); /* <base>.done */
    if (!pre || !glb || !glb_n || !keep || !list || !cache(dir, sizeof dir, "models") || !cache(tex, sizeof tex, "textures")) {
        for (int i = 0; i < g->n; i++)
            if (!g->m[i].made)
                g->m[i].made = -1, snprintf(g->m[i].why, sizeof g->m[i].why, "the cache folder cannot be made");
        goto out;
    }
    uint64_t key = g->key;
    for (int i = 0; i < g->n; i++) {
        if ((pre[i] = g->m[i].made))
            continue;
        glb[i] = slurp(g->m[i].glb, &glb_n[i], GLB_MOST);
        if (!glb[i]) {
            pre[i] = g->m[i].made = -1;
            snprintf(g->m[i].why, sizeof g->m[i].why, "it cannot be read, or is larger than %u MB", GLB_MOST >> 20);
            continue;
        }
        key = hash(hash_str(key, g->m[i].rel), glb[i], glb_n[i]);
    }
    char k16[20];
    snprintf(k16, sizeof k16, "%016llx", (unsigned long long)key);
    snprintf(base, sizeof base, "%s/%s-%s", dir, g->slug, k16);
    if (made_before(g, base, tex, keep, pre)) {
        xsg_logf("[mods] %s: made before, from the cache (%s)\n", g->slug, base);
    } else {
        const uint8_t *xtx = g->xtx_in ? g->xtx_in : g->xtx_disc;
        size_t xtx_n = g->xtx_in ? g->xtx_in_n : g->xtx_disc_n;
        uint8_t *made_xtx = NULL;
        for (int i = 0; i < g->n; i++) {
            Member *m = &g->m[i];
            if (m->made)
                continue;
            Pairs others = {0};
            others_of(g, m, &others);
            char name[160];
            snprintf(name, sizeof name, "%.*s", (int)strlen(m->lex) - 4, m->lex);
            Log *lg = calloc(1, sizeof *lg);
            const XsgGlbIn in = {.glb = glb[i], .glb_size = glb_n[i], .lex = m->disc, .lex_size = m->disc_n,
                                 .xtx = xtx, .xtx_size = xtx ? xtx_n : 0, .room = g->xtx_disc_n, .name = name,
                                 .others = (const uint64_t(*)[2])others.p, .nothers = others.n, .may_release = g->xtx[0] != 0,
                                 .normals = (const float(*)[4])s_aNormalTbl, .nnormals = 114,
                                 .log = lg ? log_line : NULL, .log_ctx = lg};
            XsgGlbOut out;
            const double t0 = now_s();
            const int r = xsg_glb_convert(&in, &out);
            free(others.p);
            xsg_logf("[mods] %s <- %s: %s in %.1f s\n", m->lex, m->rel, r ? "not made" : "made", now_s() - t0);
            for (int k = 0; lg && k < lg->n; k++)
                xsg_logf("[mods]   %s\n", lg->line[k]);
            free(lg);
            if (r) {
                m->made = -1;
                snprintf(m->why, sizeof m->why, "%s", out.why);
                xsg_logf("[mods]   not made: %s; the disc's model is used\n", out.why);
                continue;
            }
            snprintf(m->out, sizeof m->out, "%s.%d.lex", base, i);
            m->made = spit(m->out, out.lex, out.lex_size) ? -1 : 1;
            if (m->made < 0) {
                m->out[0] = 0;
                snprintf(m->why, sizeof m->why, "the cache folder cannot be written");
            }
            if (m->made > 0 && out.xtx) {       /* the next of the group is made on these pictures */
                snprintf(g->out_xtx, sizeof g->out_xtx, "%s.xtx", base);
                if (spit(g->out_xtx, out.xtx, out.xtx_size))
                    g->out_xtx[0] = 0;
                free(made_xtx);
                made_xtx = out.xtx, out.xtx = NULL;
                xtx = made_xtx, xtx_n = split_end(made_xtx, out.xtx_size);
            }
            for (int k = 0; m->made > 0 && k < out.npictures; k++) {
                write_picture(&out.pictures[k], g->slug, tex);
                char one[18];
                snprintf(one, sizeof one, "%016llx-", (unsigned long long)out.pictures[k].key);
                if (strlen(keep) < 64 * 17 && !strstr(keep, one))      /* (a picture and its maps share the key) */
                    strcat(keep, one);
            }
            xsg_glb_free(&out);
        }
        free(made_xtx);
        size_t ln = 0;
        for (int i = 0; i < g->n; i++)
            ln += (size_t)(g->m[i].made > 0 ? sprintf(list + ln, "ok %d\n", i) : sprintf(list + ln, "no %d %.299s\n", i, g->m[i].why));
        if (g->out_xtx[0])
            ln += (size_t)sprintf(list + ln, "xtx\n");
        for (const char *k = keep; *k; k += 17)
            ln += (size_t)sprintf(list + ln, "picture %.16s\n", k);
        snprintf(path, sizeof path, "%s.done", base);
        spit(path, list, ln);
    }
    /* what this group was made of before */
    char begin[220], mine[40];
    snprintf(begin, sizeof begin, "%s-", g->slug);
    snprintf(mine, sizeof mine, "-%s.", k16);
    Prune p = {dir, begin, mine, NULL};
    xsg_mods_list(dir, prune_one, &p);
    PrunePictures pp = {tex, g->slug, keep};
    xsg_mods_list(tex, prune_picture, &pp);
out:
    for (int i = 0; glb && i < g->n; i++)
        free(glb[i]);
    free(glb), free(glb_n), free(pre), free(keep), free(list);
}

static void *worker(void *unused)
{
    (void)unused;
    pthread_mutex_lock(&g_lock);
    for (;;) {
        Group *g = NULL;
        for (Group *h = g_groups; h; h = h->next)
            if (!h->state && (!g || (h->wanted && !g->wanted)))
                g = h;
        if (!g) {
            pthread_cond_wait(&g_work, &g_lock);
            continue;
        }
        g->state = 1;
        pthread_mutex_unlock(&g_lock);
        make(g);
        pthread_mutex_lock(&g_lock);
        g->state = 2;
        if (g->dropped) {
            free_group(g);
            continue;
        }
        for (int i = 0; i < g->n; i++)
            if (g->m[i].made < 0)
                note_member(&g->m[i]);
        write_notes();
    }
    return NULL;
}

/* ---- the game's side ---- */

/* until the worker made g; the renderer is ticked meanwhile, and after a second the player is told */
static void wait_made(Group *g)
{
    pthread_mutex_lock(&g_lock);
    if (g->state == 2) {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    g->wanted = 1;
    pthread_cond_signal(&g_work);
    const double t0 = now_s();
    int told = 0;
    while (g->state != 2) {
        pthread_mutex_unlock(&g_lock);
        if (!told && now_s() - t0 > 1) {
            char b[480];
            TF(b, sizeof b, "Making a mod's model: %s", g->m[0].rel);
            xsg_pm_notice(b);
            told = 1;
        }
        xsg_gpu_tick(xsg_frame);
        const struct timespec step = {0, 16666667};
        clock_nanosleep(CLOCK_MONOTONIC, 0, &step, NULL);
        pthread_mutex_lock(&g_lock);
    }
    pthread_mutex_unlock(&g_lock);
    if (told)
        xsg_logf("[mods] %s: made in %.1f s while the game waited\n", g->slug, now_s() - t0);
}

static void slug_of(char *out, size_t size, const char *lex)
{
    size_t n = 0;
    for (const char *c = lex; *c && n + 1 < size; c++)
        out[n++] = *c == '\\' || *c == '/' ? '_' : *c >= 'A' && *c <= 'Z' ? (char)(*c - 'A' + 'a') : *c;
    out[n] = 0;
    if (n > 4 && (!strcmp(out + n - 4, ".lex") || !strcmp(out + n - 4, ".xtx") || !strcmp(out + n - 4, ".bin")))
        out[n - 4] = 0;
}

static int cmp_found(const void *a, const void *b)
{
    const Found *x = a, *y = b;
    return x->rank != y->rank ? x->rank - y->rank : x->kind != y->kind ? x->kind - y->kind : strcasecmp(x->rel, y->rel);
}

/* where a name's last "_face" begins, case aside (xsg_models.py model_files); NULL when it has none */
static const char *last_face(const char *s)
{
    const char *at = NULL;
    for (; *s; s++)
        if (!strncasecmp(s, "_face", 5))
            at = s;
    return at;
}

/* a body, the model its .xtx is named as, is made before its faces, as xsg_models.py import is run on them */
static int body_of(const Group *g, const Member *m)
{
    const size_t n = strlen(g->xtx);
    return n > 4 && strlen(m->lex) == n && !strncasecmp(m->lex, g->xtx, n - 4);
}

static int before(const Group *g, const Member *a, const Member *b)
{
    const int x = body_of(g, a), y = body_of(g, b);
    return x != y ? x > y : strcasecmp(a->lex, b->lex) < 0;
}

static Member *claimed(Group *list, const char *lex)
{
    for (Group *g = list; g; g = g->next)
        for (int k = 0; k < g->n; k++)
            if (!strcasecmp(g->m[k].lex, lex))
                return &g->m[k];
    return NULL;
}

void xsg_mods_models_scan(void)
{
    pthread_mutex_lock(&g_lock);
    for (Group *g = g_groups, *next; g; g = next) {
        next = g->next;
        if (g->state == 1)
            g->dropped = 1;
        else
            free_group(g);
    }
    g_groups = NULL;
    g_nnote = 0;
    g_npacked = 0;

    Finds s = {NULL, 0, 0, "models"};
    xsg_mods_each(XSG_MOD_MODELS, found_one, &s);
    s.kind = "files";
    xsg_mods_each(XSG_MOD_FILES, found_one, &s);
    for (int i = 0; i < s.n; i++)
        s.f[i].rank = rank_of(s.f[i].path, s.f[i].id, sizeof s.f[i].id);
    /* the first mod in the order wins; in one mod, models/ before files/ */
    qsort(s.f, (size_t)s.n, sizeof *s.f, cmp_found);
    Group *list = NULL;
    int count = 0;
    for (int i = 0; i < s.n; i++) {
        const Found *f = &s.f[i];
        if (f->kind < 0) {
            note(f->id, "%s: not a model (models/ takes .glb, or .gltf with all inside).", f->rel);
            continue;
        }
        /* the .lex it stands for: its path under models/ or files/ */
        char lex[200];
        const char *sub = strchr(f->rel, '/') + 1;
        snprintf(lex, sizeof lex, "%.*s.lex", (int)(strrchr(sub, '.') - sub), sub);
        for (char *c = lex; *c; c++)
            if (*c == '/')
                *c = '\\';
        const char *disc = on_disc(lex);
        if (!disc) {
            note(f->id, "%s: the disc has no %s.", f->rel, lex);
            continue;
        }
        const Member *won = claimed(list, disc);
        char rel[210], own[1800];
        snprintf(rel, sizeof rel, "files/%s", disc);
        if (won || (xsg_mods_find(rel, own, sizeof own) && rank_of(own, NULL, 0) < f->rank)) {
            xsg_logf("[mods] %s is not used: %s of a mod before it is\n", f->rel, won ? won->rel : own);
            continue;
        }
        /* its pictures' .xtx: its own, or for a face its body's */
        char xtx[200];
        snprintf(xtx, sizeof xtx, "%.*s.xtx", (int)strlen(disc) - 4, disc);
        const char *x = on_disc(xtx), *face = last_face(disc);
        if (!x && face) {
            snprintf(xtx, sizeof xtx, "%.*s.xtx", (int)(face - disc), disc);
            x = on_disc(xtx);
        }
        Group *h = list;
        while (h && !(x && !strcasecmp(h->xtx, x)))
            h = h->next;
        if (!h) {
            h = calloc(1, sizeof *h);
            if (!h)
                break;
            snprintf(h->xtx, sizeof h->xtx, "%s", x ? x : "");
            h->next = list, list = h;
        }
        Member *m = realloc(h->m, sizeof *m * ((size_t)h->n + 1));
        if (!m)
            break;
        h->m = m;
        m = &m[h->n++];
        memset(m, 0, sizeof *m);
        snprintf(m->lex, sizeof m->lex, "%s", disc);
        snprintf(m->rel, sizeof m->rel, "%s", f->rel);
        snprintf(m->glb, sizeof m->glb, "%s", f->path);
        snprintf(m->mod, sizeof m->mod, "%s", f->id);
        count++;
    }
    free(s.f);
    for (Group *g = list; g; g = g->next) {
        for (int i = 1; i < g->n; i++)
            for (int k = i; k > 0 && before(g, &g->m[k], &g->m[k - 1]); k--) {
                const Member t = g->m[k];
                g->m[k] = g->m[k - 1], g->m[k - 1] = t;
            }
        slug_of(g->slug, sizeof g->slug, g->xtx[0] ? g->xtx : g->m[0].lex);
        if (gather(g))
            for (int i = 0; i < g->n; i++)
                if (!g->m[i].made)
                    g->m[i].made = -1, snprintf(g->m[i].why, sizeof g->m[i].why, "the disc's %s cannot be read", g->xtx);
        for (int i = 0; i < g->n; i++)
            if (g->m[i].made < 0)
                note_member(&g->m[i]);
    }
    g_groups = list;
    write_notes();
    if (list && !g_worker) {
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 4u << 20);
        g_worker = pthread_create(&t, &a, worker, NULL) == 0;
        pthread_attr_destroy(&a);
        if (g_worker)
            pthread_detach(t);
        for (Group *g = g_worker ? NULL : list; g; g = g->next)     /* nobody to wait for: the disc's models */
            g->state = 2;
    }
    pthread_cond_signal(&g_work);
    pthread_mutex_unlock(&g_lock);
    if (count)
        xsg_logf("[mods] %d models from .glb, %s\n", count, g_worker ? "made as the mods are read" : "not made: no thread for it");
}

/* ---- a fight's packs (xsg_models.py write_packs) ---- */

typedef struct {
    const uint8_t *first, *rest;
    uint32_t nfirst, nrest, nfix;
    const uint8_t *fix;
} Part;

/* a file as xsg_models.py Split.read(..., True) takes it */
static Part part_of(const uint8_t *d, uint32_t n)
{
    Part p = {d, NULL, n, 0, 0, NULL};
    const size_t end = split_end(d, n);
    if (end != n) {
        const uint32_t head = rd32(d + n - 16);
        p.nfirst = head, p.rest = d + head, p.nrest = (uint32_t)end - head;
        p.nfix = rd32(d + n - 12), p.fix = d + end;
    }
    return p;
}

static int pack_file(const char *name, char *file, size_t size, char *from, size_t from_size)
{
    char rel[200], own[1800];
    snprintf(rel, sizeof rel, "files/%s", name);
    if (strncasecmp(name, "yamamoto\\pc\\", 12) || !ends_with(name, ".bin") || xsg_mods_find(rel, own, sizeof own))
        return 0;
    for (int i = 0; i < g_npacked; i++)     /* once a pack, not at each of the game's looks at it */
        if (!strcasecmp(g_packed[i].name, name)) {
            snprintf(file, size, "%s", g_packed[i].file);
            snprintf(from, from_size, "the disc's pack with the mods' models in");
            return file[0] != 0;
        }
    uint32_t n = 0;
    uint8_t *data = xsg_disc_file(name, &n);
    if (!data)
        return 0;
    const uint32_t parts = n >= 8 ? rd32(data) : 0;
    uint32_t off[17];
    int ok = parts > 0 && parts < 16 && 8 + 4 * parts <= n;
    for (uint32_t k = 0; ok && k < parts; k++)
        off[k] = rd32(data + 8 + 4 * k), ok = off[k] <= n && (!k || off[k] >= off[k - 1]);
    off[parts] = n;
    /* which parts are a member's .lex or a group's .xtx as the disc has them */
    uint8_t *made[16] = {0};
    uint32_t made_n[16] = {0};
    int any = 0;
    for (uint32_t k = 0; ok && k < parts; k++) {
        const uint8_t *p = data + off[k];
        const uint32_t pn = off[k + 1] - off[k];
        for (Group *g = g_groups; g && !made[k]; g = g->next) {
            const char *out = NULL;
            int hit = g->xtx_disc && g->xtx_disc_n == pn && !memcmp(g->xtx_disc, p, pn);
            for (int i = 0; i < g->n && !hit; i++)
                hit = g->m[i].disc && g->m[i].disc_n == pn && !memcmp(g->m[i].disc, p, pn) ? i + 2 : 0;
            if (!hit)
                continue;
            wait_made(g);
            out = hit == 1 ? (g->out_xtx[0] ? g->out_xtx : NULL) : g->m[hit - 2].made > 0 ? g->m[hit - 2].out : NULL;
            size_t sz = 0;
            if (out && (made[k] = slurp(out, &sz, 1u << 28)))
                made_n[k] = (uint32_t)sz, any = 1;
        }
    }
    int r = 0;
    if (any) {
        /* the parts' first halves after the header, each on 16 bytes; then their rests, the offsets moved to them */
        size_t head = (8 + 4 * parts + 15) & ~15u, first = head, rest = 0, fixes = 0;
        Part pt[16];
        for (uint32_t k = 0; k < parts; k++) {
            pt[k] = made[k] ? part_of(made[k], made_n[k]) : (Part){data + off[k], NULL, off[k + 1] - off[k], 0, 0, NULL};
            first += (pt[k].nfirst + 15) & ~15u, rest += (pt[k].nrest + 15) & ~15u, fixes += pt[k].nfix;
        }
        uint8_t *b = calloc(1, first + rest + 4 * fixes + 16);
        if (b) {
            size_t at = head, rat = first, fat = first + rest;
            for (uint32_t k = 0; k < parts; k++) {
                wr32(b + 8 + 4 * k, (uint32_t)at);
                memcpy(b + at, pt[k].first, pt[k].nfirst);
                const uint32_t move = (uint32_t)(rat - (at + pt[k].nfirst));
                for (uint32_t f = 0; f < pt[k].nfix; f++) {
                    const uint32_t o = rd32(pt[k].fix + 4 * f);
                    if (o + 4 <= pt[k].nfirst)
                        wr32(b + at + o, rd32(b + at + o) + move);
                    wr32(b + fat, (uint32_t)at + o), fat += 4;
                }
                if (pt[k].nrest)
                    memcpy(b + rat, pt[k].rest, pt[k].nrest);
                at += (pt[k].nfirst + 15) & ~15u, rat += (pt[k].nrest + 15) & ~15u;
            }
            wr32(b, parts), wr32(b + 4, (uint32_t)(first + (fixes ? 0 : rest)));
            size_t total = first + rest;
            if (fixes) {
                total = fat;
                wr32(b + total, (uint32_t)first), wr32(b + total + 4, (uint32_t)fixes), memcpy(b + total + 8, "XSGRELOC", 8);
                total += 16;
            }
            char dir[1100], slug[200], begin[220], mine[40];
            slug_of(slug, sizeof slug, name);
            if (cache(dir, sizeof dir, "packs")) {
                const unsigned long long key = hash(0, b, total);
                snprintf(file, size, "%s/%s-%016llx.bin", dir, slug, key);
                if (exists(file) || !spit(file, b, total)) {
                    snprintf(from, from_size, "the disc's pack with the mods' models in");
                    r = 1;
                }
                snprintf(begin, sizeof begin, "%s-", slug);
                snprintf(mine, sizeof mine, "-%016llx.", key);
                Prune p = {dir, begin, mine, ".bin"};
                xsg_mods_list(dir, prune_one, &p);
            }
            free(b);
        }
    }
    for (uint32_t k = 0; k < 16; k++)
        free(made[k]);
    free(data);
    if (g_npacked < PACKED_MAX) {
        snprintf(g_packed[g_npacked].name, sizeof g_packed[0].name, "%s", name);
        snprintf(g_packed[g_npacked++].file, sizeof g_packed[0].file, "%s", r ? file : "");
    }
    return r;
}

int xsg_mods_models_file(const char *name, char *file, size_t size, char *from, size_t from_size)
{
    if (!g_groups)
        return 0;
    for (Group *g = g_groups; g; g = g->next) {
        const int xtx = g->xtx[0] && !strcasecmp(name, g->xtx);
        int at = -1;
        for (int i = 0; i < g->n && at < 0 && !xtx; i++)
            if (!strcasecmp(name, g->m[i].lex))
                at = i;
        if (!xtx && at < 0)
            continue;
        wait_made(g);
        if (xtx && g->out_xtx[0]) {
            snprintf(file, size, "%s", g->out_xtx);
            snprintf(from, from_size, "%s", g->m[0].glb);
            return 1;
        }
        if (at >= 0 && g->m[at].made > 0) {
            snprintf(file, size, "%s", g->m[at].out);
            snprintf(from, from_size, "%s", g->m[at].glb);
            return 1;
        }
        return 0;
    }
    return pack_file(name, file, size, from, from_size);
}
