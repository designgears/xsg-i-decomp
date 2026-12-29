/*
 * Mods' models from glTF, game side (xsg_mods_models.h; port/docs/MODS.md "Models").
 *
 * A mod's models/char/pc/shion4.glb (or files/char/pc/shion4.glb) stands for the disc's char\pc\shion4.lex.  When the
 * mods change, scan finds them and reads on the game's thread, where the disc is read, what each is made from.  A worker
 * thread makes each (mods_glb.c) into the cache folder, named by a hash of all it is made from and of the converter's
 * version, so the next time costs a file read.  The game waits for one only when it loads a file of it, mostly when the
 * worker is long done.
 *
 * A face (char\pc\shion_face) is a model of its own whose pictures are in its body's .xtx, and the game shows it on
 * several bodies (res_get_path.c's tables: shion, shion1, shion4 ...), each with an .xtx of its own.  So that one made
 * face fits them all, its new pictures go where none of these bodies reads anything (face_room), a body's new pictures
 * stay clear of that room, and the .xtx of every one of the bodies is written again with the face's pictures in, also of
 * those no mod replaces: a job of its own, after the face's and the body's.  All of it goes by the disc alone, so a body
 * and a face of different mods agree.  xsg_models.py does the same, byte for byte.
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

/* a file's bytes, shared by the jobs that need them */
typedef struct {
    int refs;
    uint32_t n;
    uint8_t *d;
} Blob;

/* a model to make from a .glb, or a body's .xtx to write with its faces' new pictures in */
typedef struct Job {
    struct Job *next;
    char path[160];             /* the disc's .lex (or .xtx) it stands for, as its index spells it */
    char slug[200];             /* "char_pc_shion4": the cache's files of it begin so */
    char rel[400];              /* "models/char/pc/shion4.glb": what the log and the notes name */
    char glb[PATH_N];
    char mod[64];               /* the mod's id */
    Blob *in;                   /* the pictures as they are now: a mod's files/ or the disc's; NULL: none */
    uint32_t disc_n[2];         /* the disc's .lex and .xtx, as a pack holds them: sizes and hashes */
    uint64_t disc_hash[2];
    uint64_t key;               /* of what the game's thread read */
    int state;                  /* 0 waiting, 1 being made, 2 made */
    int wanted;                 /* the game waits for it: made first */
    int made;                   /* the worker's: 1 made, -1 why says why not */
    int noted;                  /* why is in the notes */
    char out[PATH_N];           /* the .lex made */
    char out_xtx[PATH_N];       /* the .xtx, a face's: its new pictures alone; "" when no picture changed */
    char why[300];
    /* a model's */
    char xtx[160];              /* the disc's .xtx of its own, "" when it has none */
    Blob *lex;                  /* the disc's */
    int face;                   /* its pictures are in its bodies' .xtx */
    int set;                    /* the same number for bodies and faces that are shown together */
    XsgGlbBlocks blocks;        /* a face's: where its new pictures may lie; a body's: what its faces need */
    Blob **bodies;              /* a face's: the pictures of the other bodies it is shown on */
    int nbodies;
    /* a body's .xtx's */
    struct Job *body, **faces;  /* the jobs of the body, NULL when no mod has it, and of its faces */
    int nfaces;
} Job;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_work = PTHREAD_COND_INITIALIZER;
static Job *g_jobs;
static Job *g_dropped;          /* the mods changed while one of these was being made: the worker frees them */
static int g_worker, g_busy;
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

/* the disc's file of that path, by its number in g_disc, or -1 */
static int disc_at(const char *path)
{
    if (!g_disc_read)
        g_disc_read = 1, xsg_disc_list(disc_one, NULL);
    for (int i = 0; i < g_ndisc; i++)
        if (!strcasecmp(g_disc[i], path))
            return i;
    return -1;
}

/* the .xtx beside a .lex, by its number, or -1 */
static int xtx_of(const char *lex)
{
    char p[200];
    snprintf(p, sizeof p, "%.*s.xtx", (int)strlen(lex) - 4, lex);
    return disc_at(p);
}

/* ---- which face goes with which body ---- */

typedef struct { const char *key; const void *in; const char *folder; } Names;     /* res_get_path.c ResourceKeyEntry */
extern const unsigned char model[];                     /* the models by number: groups of folders of names */
void RES_GetMdlFileName(char *name, int id);            /* id | 0x10000: the face the game puts on that body */

#define BLOCKS 2048             /* of the texture area */
#define FACE_ROOM 512           /* the most a face's new pictures get */

static struct { int body, face; } *g_pair;              /* .lex files by their numbers in g_disc */
static int g_npair, g_pairs_read;
static uint64_t (**g_reads)[32], (**g_rooms)[32];       /* by such a number, NULL until asked for */

/* where a name's last "_face" begins, case aside; NULL when it has none */
static const char *last_face(const char *s)
{
    const char *at = NULL;
    for (; *s; s++)
        if (!strncasecmp(s, "_face", 5))
            at = s;
    return at;
}

/* the .lex of a model's number among the n files of `among` (NULL: all of the disc's), or -1 */
static int lex_of(int id, const int *among, int n)
{
    char name[300];
    RES_GetMdlFileName(name, id);
    strcat(name, ".lex");
    for (int k = 0; among && k < n; k++) {
        const char *p = g_disc[among[k]];
        if (!strcasecmp(p, name) || (!strncasecmp(name, "data\\", 5) && !strcasecmp(p, name + 5)))
            return among[k];
    }
    const int i = among ? -1 : disc_at(name);
    return i < 0 && !among && !strncasecmp(name, "data\\", 5) ? disc_at(name + 5) : i;
}

/* the game's own table, walked as res_get_path.c search_key does */
static void read_pairs(void)
{
    if (g_pairs_read)
        return;
    g_pairs_read = 1;
    disc_at("");                /* (the disc's names are read) */
    int *faces = malloc(sizeof *faces * ((size_t)g_ndisc + 1)), nfaces = 0;
    g_reads = calloc((size_t)g_ndisc + 1, sizeof *g_reads);
    g_rooms = calloc((size_t)g_ndisc + 1, sizeof *g_rooms);
    for (int i = 0; faces && i < g_ndisc; i++)
        if (ends_with(g_disc[i], "_face.lex"))
            faces[nfaces++] = i;
    const Names *top = (const Names *)(const void *)model;
    for (int t = 0; faces && top[t].key; t++) {
        const Names *in = top[t].in;
        for (int k = 0; in[k].key; k++)
            for (int n = 1; ((const char *const *)in[k].in)[n - 1]; n++) {
                const int id = t << 12 | k << 8 | n, face = lex_of(id | 0x10000, faces, nfaces);
                const int body = face >= 0 ? lex_of(id, NULL, 0) : -1;
                int had = body < 0;
                for (int i = 0; i < g_npair && !had; i++)
                    had = g_pair[i].body == body && g_pair[i].face == face;
                void *p = had ? NULL : realloc(g_pair, sizeof *g_pair * ((size_t)g_npair + 1));
                if (p)
                    g_pair = p, g_pair[g_npair].body = body, g_pair[g_npair++].face = face;
            }
    }
    free(faces);
}

/* the bodies a face is shown on, the one it is named after first (that one alone when the table has no such face): how
 * many, at most `most` */
static int bodies_of(int face, int *out, int most)
{
    char own[200];
    const char *f = last_face(g_disc[face]);
    int n = 0;
    snprintf(own, sizeof own, "%.*s.lex", f ? (int)(f - g_disc[face]) : 0, g_disc[face]);
    const int named = disc_at(own);
    read_pairs();
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < g_npair && n < most; i++)
            if (g_pair[i].face == face && (g_pair[i].body == named) != pass)
                out[n++] = g_pair[i].body;
    if (!n && named >= 0)
        out[n++] = named;
    return n;
}

/* the blocks of the texture area a .lex of the disc reads; all of them when it cannot be read */
static const uint64_t *reads_of(int lex)
{
    static const uint64_t all[32] = {[0 ... 31] = ~0ull};
    if (!g_reads[lex]) {
        uint32_t n = 0;
        uint8_t *d = xsg_disc_file(g_disc[lex], &n);
        g_reads[lex] = calloc(1, sizeof *g_reads[lex]);
        if (g_reads[lex] && (!d || xsg_glb_lex_reads(d, n, *g_reads[lex])))
            memset(*g_reads[lex], 0xFF, sizeof *g_reads[lex]);
        free(d);
    }
    return g_reads[lex] ? *g_reads[lex] : all;
}

/* the blocks for a face's new pictures (xsg_models.py Faces.room): from the top of the texture area down, those that none
 * of its bodies and no other face shown on these reads, shared with these faces */
static const uint64_t *face_room(int face)
{
    static const uint64_t none[32];
    if (g_rooms[face])
        return *g_rooms[face];
    int body[64], other[64], n = bodies_of(face, body, 64), nother = 0, count = 0;
    uint64_t fr[32];
    memset(fr, 0xFF, sizeof fr);
    for (int i = 0; i < n; i++) {
        for (int w = 0; w < 32; w++)
            fr[w] &= ~reads_of(body[i])[w];
        for (int k = 0; k < g_npair; k++) {
            int had = g_pair[k].body != body[i] || g_pair[k].face == face || nother == 64;
            for (int o = 0; o < nother && !had; o++)
                had = other[o] == g_pair[k].face;
            if (!had)
                other[nother++] = g_pair[k].face;
        }
    }
    for (int o = 0; o < nother; o++)
        for (int w = 0; w < 32; w++)
            fr[w] &= ~reads_of(other[o])[w];
    for (int b = 0; b < BLOCKS; b++)
        count += fr[b / 64] >> (b % 64) & 1;
    int most = count / (1 + nother) < FACE_ROOM ? count / (1 + nother) : FACE_ROOM;
    for (int o = 0; o < nother; o++)
        if (strcasecmp(g_disc[other[o]], g_disc[face]) < 0) {
            const uint64_t *r = face_room(other[o]);
            for (int w = 0; w < 32; w++)
                fr[w] &= ~r[w];
        }
    uint64_t(*out)[32] = calloc(1, sizeof *out);
    if (!out)
        return none;
    for (int b = BLOCKS; b-- > 0 && most;)
        if (fr[b / 64] >> (b % 64) & 1)
            (*out)[b / 64] |= 1ull << (b % 64), most--;
    g_rooms[face] = out;
    return *out;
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

static void note_job(Job *j)
{
    if (!j->noted)
        j->noted = 1, note(j->mod, "%s: %s. The disc's model is used.", j->rel, j->why);
}

/* ---- jobs ---- */

static void let_go(Blob **b)
{
    if (*b && !--(*b)->refs) {
        free((*b)->d);
        free(*b);
    }
    *b = NULL;
}

/* what a job is made from, needed no more */
static void empty_job(Job *j)
{
    let_go(&j->in);
    let_go(&j->lex);
    for (int i = 0; i < j->nbodies; i++)
        let_go(&j->bodies[i]);
    j->nbodies = 0;
}

static void free_jobs(Job *j)
{
    for (Job *next; j; j = next) {
        next = j->next;
        empty_job(j);
        free(j->bodies);
        free(j->faces);
        free(j);
    }
}

static Blob *blob(uint8_t *d, size_t n)
{
    Blob *b = d ? malloc(sizeof *b) : NULL;
    if (b)
        b->refs = 1, b->n = (uint32_t)n, b->d = d;
    else
        free(d);
    return b;
}

static Blob *share(Blob *b)
{
    b->refs++;
    return b;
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

/* a mod's files/ copy of a file of the disc, or NULL */
static uint8_t *replaced(const char *path, size_t *n)
{
    char rel[200], file[1800];
    snprintf(rel, sizeof rel, "files/%s", path);
    uint8_t *d = xsg_mods_find(rel, file, sizeof file) ? slurp(file, n, 1u << 28) : NULL;
    if (d)
        *n = split_end(d, *n);
    return d;
}

static Job *failed(Job *j, const char *why, const char *what)
{
    j->made = -1, j->state = 2;
    snprintf(j->why, sizeof j->why, why, what);
    note_job(j);
    return j;
}

/* the disc's .xtx of a job: its size and hash, and the pictures as they are now */
static void read_xtx(Job *j, const char *xtx)
{
    size_t n = 0;
    uint8_t *disc = xsg_disc_file(xtx, &j->disc_n[1]), *mine = replaced(xtx, &n);
    if (disc)
        j->disc_hash[1] = hash(0, disc, j->disc_n[1]);
    j->in = disc && mine ? blob(mine, n) : blob(disc, j->disc_n[1]);
    if (mine)
        free(disc);
}

/* a body's faces: what they read of its .xtx, on the disc and in a mod's files/, and the room for their new pictures.  A
 * body leaves them alone though no mod has the face: it stays as made when one does */
static void keep_for_faces(Job *j, int body)
{
    read_pairs();
    for (int i = 0; i < g_npair; i++) {
        if (g_pair[i].body != body)
            continue;
        const int f = g_pair[i].face;
        const uint64_t *r = reads_of(f), *room = face_room(f);
        for (int w = 0; w < 32; w++)
            j->blocks[w] |= r[w] | room[w];
        size_t n = 0;
        uint8_t *mine = replaced(g_disc[f], &n);
        if (mine && xsg_glb_lex_reads(mine, n, j->blocks))
            xsg_logf("[mods] files/%s, a face of %s, cannot be read\n", g_disc[f], j->path);
        free(mine);
    }
}

static Job *pictures_job(Job *list, const char *xtx)
{
    for (; list; list = list->next)
        if (!list->rel[0] && !strcasecmp(list->path, xtx))
            return list;
    return NULL;
}

/* a face's bodies: the job of each one's .xtx, made when there is none yet, and the pictures in them */
static void find_bodies(Job *j, Job *list)
{
    int body[64];
    const int n = bodies_of(disc_at(j->path), body, 64);
    j->bodies = calloc((size_t)n + 1, sizeof *j->bodies);
    for (int i = 0; i < n && j->bodies; i++) {
        const int x = xtx_of(g_disc[body[i]]);
        if (x < 0)
            continue;
        Job *p = pictures_job(list, g_disc[x]);
        if (!p) {
            Job *last = list;
            while (last->next)
                last = last->next;
            if (!(p = calloc(1, sizeof *p)))
                return;
            snprintf(p->path, sizeof p->path, "%s", g_disc[x]);
            read_xtx(p, p->path);
            if (!p->in) {
                free(p);
                continue;
            }
            for (Job *b = list; b; b = b->next)
                if (b->xtx[0] && !strcasecmp(b->xtx, p->path))
                    p->body = b;
            last->next = p;
        }
        Job **f = realloc(p->faces, sizeof *f * ((size_t)p->nfaces + 1));
        if (!f)
            return;
        p->faces = f;
        f[p->nfaces++] = j;
        if (!j->in)
            j->in = share(p->in);
        else
            j->bodies[j->nbodies++] = share(p->in);
    }
}

/* what a model is made from */
static void gather(Job *j, Job *list)
{
    const int at = disc_at(j->path);
    j->lex = blob(xsg_disc_file(j->path, &j->disc_n[0]), j->disc_n[0]);
    if (!j->lex) {
        failed(j, "the disc's %s cannot be read", j->path);
        return;
    }
    j->disc_hash[0] = hash(0, j->lex->d, j->lex->n);
    if (j->face) {
        memcpy(j->blocks, face_room(at), sizeof j->blocks);
    } else if (j->xtx[0]) {
        const Job *p = pictures_job(list, j->xtx);
        if (p)
            j->in = share(p->in), j->disc_n[1] = p->disc_n[1], j->disc_hash[1] = p->disc_hash[1];
        else
            read_xtx(j, j->xtx);
        keep_for_faces(j, at);
    }
    if ((j->face || j->xtx[0]) && !j->in) {
        failed(j, "the disc's pictures of %s cannot be read", j->path);
        return;
    }
    uint64_t key = hash(hash_str(hash_str(0, XSG_GLB_VERSION), j->path), &j->disc_hash[0], 8);
    if (j->in)
        key = hash(hash(hash(key, j->in->d, j->in->n), &j->disc_n[1], 4), j->blocks, sizeof j->blocks);
    for (int i = 0; i < j->nbodies; i++)
        key = hash(key, j->bodies[i]->d, j->bodies[i]->n);
    j->key = key;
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

/* what ends the name of a texture pack's file of normals, of metal and roughness, of the kind of surface (port/gpu/engine/eg_surface_pack.cpp KeyOf) */
static const char *const map_end[4] = {".png", ".normal.png", ".metalrough.png", ".surface.txt"};

/* textures/: the pictures the new engine draws at their own size, and their maps, named by the key of the small one */
static void write_picture(const XsgGlbPicture *p, const char *slug, const char *dir)
{
    char path[PATH_N];
    snprintf(path, sizeof path, "%s/%016llx-%s%s", dir, (unsigned long long)p->key, slug, map_end[p->map]);
    if (p->map == 3 || p->png) {
        spit(path, p->map == 3 ? (const void *)p->surface : p->png, p->map == 3 ? strlen(p->surface) : p->png_size);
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
        (strcmp(name + 17 + k, map_end[0]) && strcmp(name + 17 + k, map_end[1]) && strcmp(name + 17 + k, map_end[2]) && strcmp(name + 17 + k, map_end[3])))
        return;
    char key[18];
    snprintf(key, sizeof key, "%.16s-", name);
    if (strstr(p->keep, key))
        return;
    char path[PATH_N];
    snprintf(path, sizeof path, "%s/%s", p->dir, name);
    xsg_mods_remove(path);
}

/* the model made before of the same things: <base>.done says what became of it */
static int made_before(Job *j, const char *base, const char *tex, char *keep)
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
        char key[20];
        if (!strcmp(l, "ok")) {
            j->made = 1;
            snprintf(j->out, sizeof j->out, "%s.lex", base);
            whole &= exists(j->out);
        } else if (!strncmp(l, "no ", 3)) {
            j->made = -1;
            snprintf(j->why, sizeof j->why, "%s", l + 3);
        } else if (!strcmp(l, "xtx")) {
            snprintf(j->out_xtx, sizeof j->out_xtx, "%s.xtx", base);
            whole &= exists(j->out_xtx);
        } else if (sscanf(l, "picture %16s", key) == 1 && strlen(keep) < 64 * 17) {
            int any = 0;        /* (a disc's picture kept has its maps alone) */
            for (int m = 0; m < 4 && !any; m++)
                snprintf(path, sizeof path, "%s/%s-%s%s", tex, key, j->slug, map_end[m]), any = exists(path);
            whole &= any;
            strcat(keep, key), strcat(keep, "-");
        }
        l = e;
    }
    free(done);
    if (whole && j->made)
        return 1;
    j->made = 0, j->out[0] = 0, j->out_xtx[0] = 0, j->why[0] = 0, keep[0] = 0;      /* a file of it was taken away: all again */
    return 0;
}

/* the cache's files of a job made of something else before */
static void prune(const char *dir, const char *slug, const char *key, const char *end)
{
    char begin[220], mine[40];
    snprintf(begin, sizeof begin, "%s-", slug);
    snprintf(mine, sizeof mine, "-%s.", key);
    Prune p = {dir, begin, mine, end};
    xsg_mods_list(dir, prune_one, &p);
}

static void convert(Job *j, const uint8_t *glb, size_t glb_n, const char *base, const char *tex, char *keep)
{
    char name[160];
    snprintf(name, sizeof name, "%.*s", (int)strlen(j->path) - 4, j->path);
    XsgGlbXtx *bodies = calloc((size_t)j->nbodies + 1, sizeof *bodies);
    for (int i = 0; bodies && i < j->nbodies; i++)
        bodies[i].xtx = j->bodies[i]->d, bodies[i].size = j->bodies[i]->n;
    Log *lg = calloc(1, sizeof *lg);
    const XsgGlbIn in = {.glb = glb, .glb_size = glb_n, .lex = j->lex->d, .lex_size = j->lex->n,
                         .xtx = j->in ? j->in->d : NULL, .xtx_size = j->in ? j->in->n : 0,
                         .room = j->face ? SIZE_MAX : j->disc_n[1], .name = name,       /* (a face's pictures: read back in one) */
                         .others = j->xtx[0] ? j->blocks : NULL, .room_only = j->face ? j->blocks : NULL,
                         .bodies = bodies, .nbodies = bodies ? j->nbodies : 0,
                         .normals = (const float(*)[4])s_aNormalTbl, .nnormals = 114, .log = lg ? log_line : NULL, .log_ctx = lg};
    XsgGlbOut out;
    const double t0 = now_s();
    const int r = xsg_glb_convert(&in, &out);
    free(bodies);
    xsg_logf("[mods] %s <- %s: %s in %.1f s\n", j->path, j->rel, r ? "not made" : "made", now_s() - t0);
    for (int k = 0; lg && k < lg->n; k++)
        xsg_logf("[mods]   %s\n", lg->line[k]);
    free(lg);
    if (r) {
        j->made = -1;
        snprintf(j->why, sizeof j->why, "%s", out.why);
        xsg_logf("[mods]   not made: %s; the disc's model is used\n", out.why);
        return;
    }
    snprintf(j->out, sizeof j->out, "%s.lex", base);
    if (out.xtx)
        snprintf(j->out_xtx, sizeof j->out_xtx, "%s.xtx", base);
    j->made = spit(j->out, out.lex, out.lex_size) || (out.xtx && spit(j->out_xtx, out.xtx, out.xtx_size)) ? -1 : 1;
    if (j->made < 0) {
        j->out[0] = j->out_xtx[0] = 0;
        snprintf(j->why, sizeof j->why, "the cache folder cannot be written");
    }
    for (int k = 0; j->made > 0 && k < out.npictures; k++) {
        write_picture(&out.pictures[k], j->slug, tex);
        char one[18];
        snprintf(one, sizeof one, "%016llx-", (unsigned long long)out.pictures[k].key);
        if (strlen(keep) < 64 * 17 && !strstr(keep, one))      /* (a picture and its maps share the key) */
            strcat(keep, one);
    }
    xsg_glb_free(&out);
}

static void make_model(Job *j)
{
    char dir[1100], tex[1100], base[PATH_N - 40], path[PATH_N], k16[20];
    char *keep = calloc(1, 64 * 17 + 18);           /* the pictures made, "<key>-" each */
    char *list = calloc(1, 320 + 64 * 26);          /* <base>.done */
    size_t glb_n = 0;
    uint8_t *glb = slurp(j->glb, &glb_n, GLB_MOST);
    if (!glb) {
        j->made = -1;
        snprintf(j->why, sizeof j->why, "it cannot be read, or is larger than %u MB", GLB_MOST >> 20);
    } else if (!keep || !list || !cache(dir, sizeof dir, "models") || !cache(tex, sizeof tex, "textures")) {
        j->made = -1;
        snprintf(j->why, sizeof j->why, "the cache folder cannot be made");
    } else {
        snprintf(k16, sizeof k16, "%016llx", (unsigned long long)hash(hash_str(j->key, j->rel), glb, glb_n));
        snprintf(base, sizeof base, "%s/%s-%s", dir, j->slug, k16);
        if (made_before(j, base, tex, keep)) {
            xsg_logf("[mods] %s: made before, from the cache (%s)\n", j->slug, base);
        } else {
            PrunePictures all = {tex, j->slug, ""};     /* (a map or kind the file has no more would go on standing beside its picture) */
            xsg_mods_list(tex, prune_picture, &all);
            convert(j, glb, glb_n, base, tex, keep);
            size_t n = (size_t)(j->made > 0 ? sprintf(list, "ok\n") : sprintf(list, "no %.299s\n", j->why));
            if (j->out_xtx[0])
                n += (size_t)sprintf(list + n, "xtx\n");
            for (const char *k = keep; *k; k += 17)
                n += (size_t)sprintf(list + n, "picture %.16s\n", k);
            snprintf(path, sizeof path, "%s.done", base);
            spit(path, list, n);
        }
        prune(dir, j->slug, k16, NULL);
        PrunePictures pp = {tex, j->slug, keep};
        xsg_mods_list(tex, prune_picture, &pp);
    }
    free(glb), free(keep), free(list);
}

/* a body's .xtx, its own made one or as it was, with the new pictures of its faces in */
static void make_pictures(Job *j)
{
    char dir[1100], k16[20];
    const char *own = j->body && j->body->made > 0 && j->body->out_xtx[0] ? j->body->out_xtx : NULL;
    XsgGlbXtx *add = calloc((size_t)j->nfaces, sizeof *add);
    uint8_t **held = calloc((size_t)j->nfaces + 1, sizeof *held), *out = NULL;
    char (*names)[160] = calloc((size_t)j->nfaces, sizeof *names);
    int n = 0, r = -1;
    j->made = 1;
    uint64_t key = hash(hash(hash_str(hash_str(0, XSG_GLB_VERSION), j->path), j->in->d, j->in->n), &j->disc_n[1], 4);
    if (own)
        key = hash_str(key, strrchr(own, '/'));     /* (the made files' names hold the keys of what they are made of) */
    for (int i = 0; add && held && names && i < j->nfaces; i++) {
        const Job *f = j->faces[i];
        if (f->made <= 0 || !f->out_xtx[0] || !(held[n] = slurp(f->out_xtx, &add[n].size, 1u << 28)))
            continue;
        key = hash_str(key, strrchr(f->out_xtx, '/'));
        snprintf(names[n], sizeof names[n], "%.*s", (int)strlen(f->path) - 4, f->path);
        add[n].xtx = held[n], add[n].name = names[n], n++;
    }
    if (own)
        snprintf(j->out_xtx, sizeof j->out_xtx, "%s", own);
    if (n && cache(dir, sizeof dir, "models")) {
        char file[PATH_N];
        snprintf(k16, sizeof k16, "%016llx", (unsigned long long)key);
        snprintf(file, sizeof file, "%s/%s-%s.xtx", dir, j->slug, k16);
        r = exists(file) ? 0 : -1;
        if (r) {
            size_t size = 0;
            uint8_t *mine = own ? slurp(own, &size, 1u << 28) : NULL;
            const XsgGlbXtx base = {mine ? mine : j->in->d, mine ? split_end(mine, size) : j->in->n, NULL};
            r = xsg_glb_join(&base, j->disc_n[1], add, n, &out, &size) || spit(file, out, size) ? -1 : 0;
            free(out), free(mine);
            xsg_logf("[mods] %s: the pictures of %d replaced face%s %s\n", j->path, n, n > 1 ? "s" : "", r ? "cannot be written" : "put in");
        }
        if (!r)
            snprintf(j->out_xtx, sizeof j->out_xtx, "%s", file);
        prune(dir, j->slug, k16, NULL);
    }
    for (int i = 0; held && i < n; i++)
        free(held[i]);
    free(held), free(add), free(names);
}

/* a body's .xtx comes after the models whose pictures it holds */
static int ready(const Job *j)
{
    int yes = !j->body || j->body->state == 2;
    for (int i = 0; i < j->nfaces; i++)
        yes &= j->faces[i]->state == 2;
    return yes;
}

static void *worker(void *unused)
{
    (void)unused;
    pthread_mutex_lock(&g_lock);
    for (;;) {
        Job *j = NULL;
        for (Job *h = g_jobs; h; h = h->next)
            if (!h->state && ready(h) && (!j || (h->wanted && !j->wanted)))
                j = h;
        if (!j) {
            pthread_cond_wait(&g_work, &g_lock);
            continue;
        }
        j->state = 1, g_busy = 1;
        pthread_mutex_unlock(&g_lock);
        if (j->nfaces)
            make_pictures(j);
        else
            make_model(j);
        pthread_mutex_lock(&g_lock);
        j->state = 2, g_busy = 0;
        if (g_dropped) {        /* (this one among them) */
            free_jobs(g_dropped);
            g_dropped = NULL;
            continue;
        }
        empty_job(j);
        if (j->made < 0)
            note_job(j);
        write_notes();
    }
    return NULL;
}

/* ---- the game's side ---- */

/* until the worker made j; the renderer is ticked meanwhile, and after a second the player is told */
static void wait_made(Job *j)
{
    pthread_mutex_lock(&g_lock);
    if (j->state == 2) {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    j->wanted = 1;
    if (j->body)
        j->body->wanted = 1;
    for (int i = 0; i < j->nfaces; i++)
        j->faces[i]->wanted = 1;
    pthread_cond_signal(&g_work);
    const double t0 = now_s();
    int told = 0;
    while (j->state != 2) {
        pthread_mutex_unlock(&g_lock);
        if (!told && now_s() - t0 > 1) {
            char b[480];
            TF(b, sizeof b, "Making a mod's model: %s", j->nfaces ? j->faces[0]->rel : j->rel);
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
        xsg_logf("[mods] %s: made in %.1f s while the game waited\n", j->path, now_s() - t0);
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

void xsg_mods_models_scan(void)
{
    const double t0 = now_s();
    pthread_mutex_lock(&g_lock);
    if (g_busy) {               /* one of them is being made, or was dropped before and still is: the worker frees them */
        Job **end = &g_dropped;
        while (*end)
            end = &(*end)->next;
        *end = g_jobs;
    } else {
        free_jobs(g_jobs);
    }
    g_jobs = NULL;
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
    Job *list = NULL, **end = &list;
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
        const int at = disc_at(lex);
        if (at < 0) {
            note(f->id, "%s: the disc has no %s.", f->rel, lex);
            continue;
        }
        const char *disc = g_disc[at];
        const Job *won = list;
        while (won && strcasecmp(won->path, disc))
            won = won->next;
        char rel[210], own[1800];
        snprintf(rel, sizeof rel, "files/%s", disc);
        if (won || (xsg_mods_find(rel, own, sizeof own) && rank_of(own, NULL, 0) < f->rank)) {
            xsg_logf("[mods] %s is not used: %s of a mod before it is\n", f->rel, won ? won->rel : own);
            continue;
        }
        Job *j = calloc(1, sizeof *j);
        if (!j)
            break;
        *end = j, end = &j->next;
        snprintf(j->path, sizeof j->path, "%s", disc);
        snprintf(j->rel, sizeof j->rel, "%s", f->rel);
        snprintf(j->glb, sizeof j->glb, "%s", f->path);
        snprintf(j->mod, sizeof j->mod, "%s", f->id);
        slug_of(j->slug, sizeof j->slug, disc);
        const int x = xtx_of(disc);
        if (x >= 0)
            snprintf(j->xtx, sizeof j->xtx, "%s", g_disc[x]);
        j->face = x < 0 && last_face(disc);
        count++;
    }
    free(s.f);
    for (Job *j = list; j; j = j->next)
        if (j->face)
            find_bodies(j, list);
    for (Job *j = list; j; j = j->next)
        if (j->rel[0]) {
            gather(j, list);
        } else {
            char slug[180];
            slug_of(slug, sizeof slug, j->path);
            snprintf(j->slug, sizeof j->slug, "%s_with_faces", slug);
        }
    int sets = 0;
    for (Job *j = list; j; j = j->next)
        j->set = ++sets;
    for (Job *p = list; p; p = p->next)
        for (int i = -1; i < p->nfaces; i++) {
            const Job *with = i < 0 ? p->body : p->faces[i];
            const int old = with ? with->set : p->set;
            for (Job *j = list; j && old != p->set; j = j->next)
                if (j != p && j->set == old)
                    j->set = p->set;
        }
    g_jobs = list;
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
        for (Job *j = g_worker ? NULL : list; j; j = j->next)       /* nobody to wait for: the disc's models */
            j->state = 2;
    }
    pthread_cond_signal(&g_work);
    pthread_mutex_unlock(&g_lock);
    if (count)
        xsg_logf("[mods] %d models from .glb, %s (%.0f ms to see what they are made from)\n", count,
                 g_worker ? "made as the mods are read" : "not made: no thread for it", 1e3 * (now_s() - t0));
}

/* the job of one of the disc's files, by its name or (a part of a pack) by its bytes: a body's .xtx with faces' pictures in
 * before the body's own; *xtx: which of the job's two files it is */
static Job *job_of(const char *name, const uint8_t *d, uint32_t n, int *xtx)
{
    const uint64_t h = d ? hash(0, d, n) : 0;
    for (int faces = 1; faces >= 0; faces--)
        for (Job *j = g_jobs; j; j = j->next)
            for (int k = 0; k < 2; k++) {
                const char *own = k && j->rel[0] ? j->xtx : k || j->rel[0] ? j->path : "";
                if ((j->nfaces > 0) == faces && own[0] && (d ? j->disc_n[k] == n && j->disc_hash[k] == h : !strcasecmp(own, name))) {
                    *xtx = k;
                    return j;
                }
            }
    return NULL;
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
    /* which parts are a file of a job as the disc has it */
    uint8_t *made[16] = {0};
    uint32_t made_n[16] = {0};
    int any = 0;
    for (uint32_t k = 0; ok && k < parts; k++) {
        int xtx;
        Job *j = job_of(NULL, data + off[k], off[k + 1] - off[k], &xtx);
        if (!j)
            continue;
        wait_made(j);
        const char *out = xtx ? j->out_xtx : j->out;
        size_t sz = 0;
        if (out[0] && (made[k] = slurp(out, &sz, 1u << 28)))
            made_n[k] = (uint32_t)sz, any = 1;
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
            char dir[1100], slug[200], k16[20];
            slug_of(slug, sizeof slug, name);
            if (cache(dir, sizeof dir, "packs")) {
                snprintf(k16, sizeof k16, "%016llx", (unsigned long long)hash(0, b, total));
                snprintf(file, size, "%s/%s-%s.bin", dir, slug, k16);
                if (exists(file) || !spit(file, b, total)) {
                    snprintf(from, from_size, "the disc's pack with the mods' models in");
                    r = 1;
                }
                prune(dir, slug, k16, ".bin");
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
    if (!g_jobs)
        return 0;
    int xtx;
    Job *j = job_of(name, NULL, 0, &xtx);
    if (!j)
        return pack_file(name, file, size, from, from_size);
    wait_made(j);
    const char *out = xtx ? j->out_xtx : j->out;
    if (!out[0])
        return 0;
    snprintf(file, size, "%s", out);
    snprintf(from, from_size, "%s", j->nfaces ? j->faces[0]->glb : j->glb);
    return 1;
}

int xsg_mods_models_with(const char *name, int k, char *file, size_t size)
{
    int xtx;
    char from[PATH_N];
    const Job *own = job_of(name, NULL, 0, &xtx);
    for (Job *j = own ? g_jobs : NULL; j; j = j->next)
        for (int i = 0; i < 2 && j->set == own->set; i++) {
            const char *f = i ? j->xtx : j->path;
            if (!f[0] || (i && job_of(f, NULL, 0, &xtx) != j) || k--)     /* (a body's .xtx with its faces' pictures has a job) */
                continue;
            if (!xsg_mods_models_file(f, file, size, from, sizeof from))
                file[0] = 0;
            return 1;
        }
    return 0;
}
