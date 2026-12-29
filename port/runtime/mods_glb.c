/*
 * A glTF model made into the game's .lex and .xtx (xsg_mods_glb.h; port/docs/MODS.md, "Models").
 *
 * This is port/tools/mods/xsg_models.py import_model and write_lex in C, and it writes the same bytes: the tool is
 * where the formats are explained, and a change to one is made to both (.work/tools/models/glbc checks them against
 * each other over every model of the disc).  The arithmetic is the tool's, step for step, in doubles (this file is
 * built with SSE maths: x87's longer registers would round otherwise); where the tool takes the first of equals
 * (min, max, sorted), so does this.
 *
 * Everything the file says is checked before it is used: an offset, a count, an index out of its place, a picture
 * that does not unpack, a loop in the nodes ends the conversion with one line saying why (`fail`), and all that was
 * taken for it is given back.  A conversion takes at most MEM_MAX of memory.
 */
#include "xsg_mods_glb.h"

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <miniz.h>

#define AREA 0x3800u            /* the model's texture area in the GS's memory, in blocks */
#define AREA_BLOCKS 0x800u
#define BONE0 732u
#define MAX_BATCH 33
#define MAX_BATCH_TWO 17
#define MAX_JOINTS 30
#define OTHER_AREA 0xE00u
#define SIGN_TAG 0x7873u
#define SIDE_MAX 4096           /* a picture's side, read from the file */
#define MEM_MAX (640u << 20)
enum { CT32 = 0, CT24 = 1, CT16 = 2, T8 = 19, T4 = 20 };
enum { SKIN = 1, RIGID = 3, BLEND = 5 };

/* ---- failing, memory ------------------------------------------------------------------------------------------- */

typedef struct {
    jmp_buf jb;
    char *why;
    size_t whysize;
    void **mem;
    int nmem, capmem;
    size_t bytes;
    const XsgGlbIn *in;
} C;

static void fail(C *c, const char *fmt, ...) __attribute__((noreturn, format(printf, 2, 3)));
static void fail(C *c, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vsnprintf(c->why, c->whysize, fmt, a);
    va_end(a);
    longjmp(c->jb, 1);
}

static void say(C *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void say(C *c, const char *fmt, ...)
{
    if (!c->in->log)
        return;
    char b[600];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    c->in->log(c->in->log_ctx, b);
}

/* every block is remembered in c->mem; *slot is where, for `regrow` */
static void *get(C *c, size_t n, int *slot)
{
    if (n > MEM_MAX || c->bytes + n > MEM_MAX)
        fail(c, "the model needs more than %u MB to be made: it is too big", MEM_MAX >> 20);
    if (c->nmem == c->capmem) {
        const int cap = c->capmem ? c->capmem * 2 : 256;
        void **m = realloc(c->mem, (size_t)cap * sizeof *m);
        if (!m)
            fail(c, "out of memory");
        c->mem = m;
        c->capmem = cap;
    }
    void *p = calloc(1, n ? n : 1);
    if (!p)
        fail(c, "out of memory");
    c->bytes += n;
    if (slot)
        *slot = c->nmem;
    c->mem[c->nmem++] = p;
    return p;
}
static void *take(C *c, size_t n) { return get(c, n, NULL); }

/* a block of n bytes from `take` given back before the end: a picture unpacked is up to 64 MB, and a model has dozens */
static void give_back(C *c, void *p, size_t n)
{
    for (int k = c->nmem; p && k-- > 0;)
        if (c->mem[k] == p) {
            free(p);
            c->mem[k] = NULL;       /* (the slots stay: a Vec knows its own by number) */
            c->bytes -= n;
            return;
        }
}

typedef struct { void *p; size_t n, cap; int slot; } Vec;     /* n items of `size` bytes */

static void *grow(C *c, Vec *v, size_t size, size_t more)
{
    if (more > ((size_t)-1) / 4 / size - v->n)
        fail(c, "the model is too big");
    if (v->n + more > v->cap) {
        size_t cap = v->cap ? v->cap : 16;
        while (cap < v->n + more)
            cap *= 2;
        if (cap > MEM_MAX / size)
            fail(c, "the model needs more than %u MB to be made: it is too big", MEM_MAX >> 20);
        if (!v->p) {
            v->p = get(c, cap * size, &v->slot);
        } else {
            const size_t add = (cap - v->cap) * size;
            if (c->bytes + add > MEM_MAX)
                fail(c, "the model needs more than %u MB to be made: it is too big", MEM_MAX >> 20);
            void *p = realloc(v->p, cap * size);
            if (!p)
                fail(c, "out of memory");
            c->bytes += add;
            c->mem[v->slot] = v->p = p;
        }
        v->cap = cap;
    }
    void *at = (char *)v->p + v->n * size;
    memset(at, 0, more * size);
    v->n += more;
    return at;
}
#define PUSH(c, v, T) ((T *)grow(c, v, sizeof(T), 1))
#define AT(v, T, i) (((T *)(v).p)[i])

static void put32(C *c, Vec *v, uint32_t w) { *PUSH(c, v, uint32_t) = w; }

/* ---- bytes ----------------------------------------------------------------------------------------------------- */

typedef struct { const uint8_t *p; size_t n; } Bytes;

static uint32_t u32at(C *c, Bytes b, int64_t o)
{
    if (o < 0 || (uint64_t)o + 4 > b.n)
        fail(c, "the disc's file is not as the tool knows it (offset %lld)", (long long)o);
    return (uint32_t)b.p[o] | (uint32_t)b.p[o + 1] << 8 | (uint32_t)b.p[o + 2] << 16 | (uint32_t)b.p[o + 3] << 24;
}
static int32_t i32at(C *c, Bytes b, int64_t o) { return (int32_t)u32at(c, b, o); }
static uint16_t u16at(C *c, Bytes b, int64_t o)
{
    if (o < 0 || (uint64_t)o + 2 > b.n)
        fail(c, "the disc's file is not as the tool knows it (offset %lld)", (long long)o);
    return (uint16_t)(b.p[o] | b.p[o + 1] << 8);
}
static uint64_t u64at(C *c, Bytes b, int64_t o) { return u32at(c, b, o) | (uint64_t)u32at(c, b, o + 4) << 32; }
static double asf(uint32_t u)
{
    float f;
    memcpy(&f, &u, 4);
    return f;
}
static float f32at(C *c, Bytes b, int64_t o) { return (float)asf(u32at(c, b, o)); }
/* Python's slice b[lo:hi] of non-negative bounds */
static Bytes slice(Bytes b, uint64_t lo, uint64_t hi)
{
    if (lo > b.n)
        lo = b.n;
    if (hi > b.n)
        hi = b.n;
    if (hi < lo)
        hi = lo;
    return (Bytes){b.p + lo, (size_t)(hi - lo)};
}
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }
static void wr64(uint8_t *p, uint64_t v) { wr32(p, (uint32_t)v), wr32(p + 4, (uint32_t)(v >> 32)); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return rd32(p) | (uint64_t)rd32(p + 4) << 32; }

/* struct.pack("<f"): a number too large for a float is refused, not made infinite */
static uint32_t fbits(C *c, double x)
{
    const float f = (float)x;
    if (isinf(f) && !isinf(x))
        fail(c, "a number of the model is too large to be written (%g)", x);
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

/* Python's min and max of two: the first unless the second is less (greater) */
static double lesser(double a, double b) { return b < a ? b : a; }
static double greater(double a, double b) { return b > a ? b : a; }

/* ---- the GS's memory ------------------------------------------------------------------------------------------- */

static const uint8_t BLOCK32[4][8] = {{0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23}, {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
static const uint8_t BLOCK16[8][4] = {{0, 2, 8, 10}, {1, 3, 9, 11}, {4, 6, 12, 14}, {5, 7, 13, 15}, {16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31}};
static const uint8_t COLUMN32[8][8] = {{0, 1, 4, 5, 8, 9, 12, 13}, {2, 3, 6, 7, 10, 11, 14, 15}, {16, 17, 20, 21, 24, 25, 28, 29}, {18, 19, 22, 23, 26, 27, 30, 31},
    {32, 33, 36, 37, 40, 41, 44, 45}, {34, 35, 38, 39, 42, 43, 46, 47}, {48, 49, 52, 53, 56, 57, 60, 61}, {50, 51, 54, 55, 58, 59, 62, 63}};
static const uint8_t COLUMN16[8][16] = {{0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27}, {4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31},
    {32, 34, 40, 42, 48, 50, 56, 58, 33, 35, 41, 43, 49, 51, 57, 59}, {36, 38, 44, 46, 52, 54, 60, 62, 37, 39, 45, 47, 53, 55, 61, 63},
    {64, 66, 72, 74, 80, 82, 88, 90, 65, 67, 73, 75, 81, 83, 89, 91}, {68, 70, 76, 78, 84, 86, 92, 94, 69, 71, 77, 79, 85, 87, 93, 95},
    {96, 98, 104, 106, 112, 114, 120, 122, 97, 99, 105, 107, 113, 115, 121, 123}, {100, 102, 108, 110, 116, 118, 124, 126, 101, 103, 109, 111, 117, 119, 125, 127}};
static const uint8_t COLUMN8[8][16] = {{0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54}, {8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62},
    {33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23}, {41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31},
    {96, 100, 112, 116, 64, 68, 80, 84, 98, 102, 114, 118, 66, 70, 82, 86}, {104, 108, 120, 124, 72, 76, 88, 92, 106, 110, 122, 126, 74, 78, 90, 94},
    {65, 69, 81, 85, 97, 101, 113, 117, 67, 71, 83, 87, 99, 103, 115, 119}, {73, 77, 89, 93, 105, 109, 121, 125, 75, 79, 91, 95, 107, 111, 123, 127}};
static const uint8_t COLUMN4[8][32] = {
    {0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106, 4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110},
    {16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122, 20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126},
    {65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43, 69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47},
    {81, 89, 113, 121, 17, 25, 49, 57, 83, 91, 115, 123, 19, 27, 51, 59, 85, 93, 117, 125, 21, 29, 53, 61, 87, 95, 119, 127, 23, 31, 55, 63},
    {192, 200, 224, 232, 128, 136, 160, 168, 194, 202, 226, 234, 130, 138, 162, 170, 196, 204, 228, 236, 132, 140, 164, 172, 198, 206, 230, 238, 134, 142, 166, 174},
    {208, 216, 240, 248, 144, 152, 176, 184, 210, 218, 242, 250, 146, 154, 178, 186, 212, 220, 244, 252, 148, 156, 180, 188, 214, 222, 246, 254, 150, 158, 182, 190},
    {129, 137, 161, 169, 193, 201, 225, 233, 131, 139, 163, 171, 195, 203, 227, 235, 133, 141, 165, 173, 197, 205, 229, 237, 135, 143, 167, 175, 199, 207, 231, 239},
    {145, 153, 177, 185, 209, 217, 241, 249, 147, 155, 179, 187, 211, 219, 243, 251, 149, 157, 181, 189, 213, 221, 245, 253, 151, 159, 183, 191, 215, 223, 247, 255}};

static uint64_t page_of(uint64_t bp, uint64_t per_row, uint64_t px, uint64_t py) { return bp + 32 * (py * (per_row ? per_row : 1) + px); }

/* byte address of pixel (x, y), and in *hi whether it is the high nibble; psm one of the five */
static uint32_t address(C *c, uint64_t bp, uint64_t bw, uint64_t x, uint64_t y, int psm, int *hi)
{
    const uint64_t mask = (4u << 20) - 1;
    uint64_t blk, a;
    *hi = 0;
    if (psm == CT32 || psm == CT24) {
        blk = page_of(bp, bw, x / 64, y / 32) + BLOCK32[y % 32 / 8][x % 64 / 8];
        a = blk * 256 + COLUMN32[y % 8][x % 8] * 4u;
    } else if (psm == CT16) {
        blk = page_of(bp, bw, x / 64, y / 64) + BLOCK16[y % 64 / 8][x % 64 / 16];
        a = blk * 256 + COLUMN16[y % 8][x % 16] * 2u;
    } else if (psm == T8) {
        blk = page_of(bp, bw / 2, x / 128, y / 64) + BLOCK32[y % 64 / 16][x % 128 / 16];
        const uint64_t row = y % 16;
        a = blk * 256 + COLUMN8[row % 8][x % 16] + (row >= 8 ? 128 : 0);
    } else if (psm == T4) {
        blk = page_of(bp, bw / 2, x / 128, y / 128) + BLOCK16[y % 128 / 16][x % 128 / 32];
        const uint64_t row = y % 16, index = COLUMN4[row % 8][x % 32] + (row >= 8 ? 256u : 0u);
        a = blk * 256 + index / 2;
        *hi = (int)(index & 1);
    } else {
        fail(c, "picture format %d", psm);
    }
    return (uint32_t)(a & mask);
}

typedef struct {
    uint8_t *mem;               /* 4 MB */
    uint64_t used[16384 / 64];  /* blocks written */
} Vram;

static void vram_init(C *c, Vram *v)
{
    v->mem = take(c, 4u << 20);
    memset(v->used, 0, sizeof v->used);
}

static void upload32(C *c, Vram *v, const uint8_t *data, uint64_t dbp, uint64_t dbw, uint32_t w, uint32_t h)
{
    int hi;
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            const uint32_t a = address(c, dbp, dbw, x, y, CT32, &hi);
            memcpy(v->mem + a, data + 4 * ((size_t)y * w + x), 4);
            v->used[(a >> 8) / 64] |= 1ull << ((a >> 8) % 64);
        }
}

static void rgb16(uint8_t *o, unsigned c)
{
    o[0] = (uint8_t)((c & 31) << 3), o[1] = (uint8_t)((c >> 5 & 31) << 3), o[2] = (uint8_t)((c >> 10 & 31) << 3);
    o[3] = c & 0x8000 ? 0x80 : 0;
}

typedef struct { uint32_t tbp, tbw, psm, tw, th, tcc, cbp, cpsm; } Tex0;
static Tex0 tex0_of(uint64_t v)
{
    Tex0 t = {(uint32_t)(v & 0x3FFF), (uint32_t)(v >> 14 & 63), (uint32_t)(v >> 20 & 63), (uint32_t)(v >> 26 & 15), (uint32_t)(v >> 30 & 15),
              (uint32_t)(v >> 34 & 1), (uint32_t)(v >> 37 & 0x3FFF), (uint32_t)(v >> 51 & 15)};
    return t;
}

/* the part of a TEX0's picture a CLAMP shows (xsg_models.py window) */
typedef struct { uint32_t x, y, w, h; int ru, rv; } Window;
static Window window_of(Tex0 t, uint64_t cl)
{
    const uint32_t wm[2] = {(uint32_t)(cl & 3), (uint32_t)(cl >> 2 & 3)};
    const uint32_t lo[2] = {(uint32_t)(cl >> 4 & 0x3FF), (uint32_t)(cl >> 24 & 0x3FF)};
    const uint32_t hi[2] = {(uint32_t)(cl >> 14 & 0x3FF), (uint32_t)(cl >> 34 & 0x3FF)};
    const uint32_t size[2] = {1u << t.tw, 1u << t.th};
    uint32_t at[2], n[2];
    int rep[2];
    for (int k = 0; k < 2; k++) {
        if (wm[k] == 3 && ((lo[k] + 1) & lo[k]) == 0 && (hi[k] & lo[k]) == 0)
            at[k] = hi[k], n[k] = lo[k] + 1, rep[k] = 1;
        else if (wm[k] == 2 && hi[k] >= lo[k])
            at[k] = lo[k], n[k] = hi[k] - lo[k] + 1, rep[k] = 0;
        else
            at[k] = 0, n[k] = size[k], rep[k] = wm[k] != 1;
    }
    Window w = {at[0], at[1], n[0], n[1], rep[0], rep[1]};
    return w;
}

/* RGBA8 of a window of a TEX0's picture as the GS has it (alpha 0x80 = opaque) */
static uint8_t *vram_picture(C *c, const Vram *v, Tex0 t, Window wi)
{
    uint8_t clut[256][4];
    int hi;
    const uint32_t tbw = t.tbw ? t.tbw : 1;
    if (t.psm == T8 || t.psm == T4) {
        for (int i = 0; i < (t.psm == T8 ? 256 : 16); i++) {
            uint32_t cx, cy;
            if (t.psm == T8) {
                const uint32_t p = (uint32_t)((i & 0xE7) | (i & 0x08) << 1 | (i & 0x10) >> 1);
                cx = p % 16, cy = p / 16;
            } else {
                cx = (uint32_t)i % 8, cy = (uint32_t)i / 8;
            }
            if (t.cpsm == CT16) {
                const uint32_t a = address(c, t.cbp, 1, cx, cy, CT16, &hi);
                rgb16(clut[i], v->mem[a] | v->mem[a + 1] << 8);
            } else {
                const uint32_t a = address(c, t.cbp, 1, cx, cy, CT32, &hi);
                memcpy(clut[i], v->mem + a, 4);
                if (t.cpsm != CT32)
                    clut[i][3] = 0x80;
            }
        }
    }
    uint8_t *out = take(c, 4 * (size_t)wi.w * wi.h);
    for (uint32_t y = 0; y < wi.h; y++)
        for (uint32_t x = 0; x < wi.w; x++) {
            const uint32_t a = address(c, t.tbp, tbw, wi.x + x, wi.y + y, (int)t.psm, &hi);
            uint8_t *o = out + 4 * ((size_t)y * wi.w + x);
            const uint8_t *m = v->mem + a;
            if (t.psm == CT32)
                memcpy(o, m, 4);
            else if (t.psm == CT24)
                memcpy(o, m, 3), o[3] = 0x80;
            else if (t.psm == CT16)
                rgb16(o, m[0] | m[1] << 8);
            else if (t.psm == T8)
                memcpy(o, clut[m[0]], 4);
            else
                memcpy(o, clut[hi ? m[0] >> 4 : m[0] & 15], 4);
        }
    return out;
}

static void set_block(uint64_t *bits, uint32_t b) { bits[b / 64] |= 1ull << (b % 64); }

/* the blocks of the texture area a TEX0 and CLAMP read: the picture's window and its colour table (footprint) */
static void footprint(C *c, uint64_t t0, uint64_t cl, uint64_t *bits)
{
    const Tex0 t = tex0_of(t0);
    const Window w = window_of(t, cl);
    const uint32_t tbw = t.tbw ? t.tbw : 1;
    const uint32_t bx = t.psm == T4 ? 32 : t.psm == T8 || t.psm == CT16 ? 16 : 8, by = t.psm == T8 || t.psm == T4 ? 16 : 8;
    int hi;
    if (t.psm != CT32 && t.psm != CT24 && t.psm != CT16 && t.psm != T8 && t.psm != T4)
        fail(c, "picture format %u", t.psm);
    for (uint32_t y = w.y / by * by; y < w.y + w.h; y += by)
        for (uint32_t x = w.x / bx * bx; x < w.x + w.w; x += bx) {
            const uint32_t b = address(c, t.tbp, tbw, x, y, (int)t.psm, &hi) >> 8;
            if (b < AREA_BLOCKS)
                set_block(bits, b);
        }
    if (t.psm == T8 || t.psm == T4)
        for (uint32_t y = 0; y < (t.psm == T8 ? 16u : 2u); y += 8)
            for (uint32_t x = 0; x < (t.psm == T8 ? 16u : 8u); x += 8) {
                const uint32_t b = address(c, t.cbp, 1, x, y, t.cpsm == CT16 ? CT16 : CT32, &hi) >> 8;
                if (b < AREA_BLOCKS)
                    set_block(bits, b);
            }
}

static double uv_scale1(uint64_t t0, uint64_t cl, int k)
{
    const Tex0 t = tex0_of(t0);
    const Window w = window_of(t, cl);
    return k ? (double)(1u << t.th) / w.h : (double)(1u << t.tw) / w.w;
}

#define KEEP_BITS (0x3FFFull | 63ull << 14 | 63ull << 20 | 15ull << 26 | 15ull << 30 | 1ull << 34 | 0x3FFFull << 37 | 15ull << 51 | 1ull << 55 | 31ull << 56)
#define CLAMP_BITS ((1ull << 44) - 1)

/* ---- the VIF code of a part (vif_batches) ---------------------------------------------------------------------- */

typedef struct {
    int regs;                   /* 1: a register batch (reg, val), else a strip */
    int reg[3];
    uint64_t val[3];
    uint32_t n, keys, fill, reach;
    const uint32_t (*mem)[4];
} Batch;
typedef void (*BatchFn)(C *c, void *ctx, const Batch *b);

static void vif_batches(C *c, Bytes geo, BatchFn fn, void *ctx)
{
    uint32_t(*mem)[4] = take(c, 1024 * 16);
    uint32_t wl = 1, mask = 0, row[4] = {0}, col[4] = {0}, reach = 0;
    const size_t end = geo.n / 4;
    size_t i = 0;
#define WORD(k) ((k) < end ? rd32(geo.p + 4 * (k)) : (fail(c, "a part of the disc's model ends early"), 0u))
    while (i < end) {
        const uint32_t code = WORD(i);
        i++;
        const uint32_t cmd = code >> 24 & 0x7F, imm = code & 0xFFFF, num = (code >> 16 & 0xFF) ? (code >> 16 & 0xFF) : 256;
        if (cmd >= 0x60) {
            const uint32_t vn = cmd >> 2 & 3, vl = cmd & 3, usn = code >> 14 & 1, masked = cmd >> 4 & 1;
            const uint32_t size = vn == 3 && vl == 3 ? 2 : (4u >> vl) * (vn + 1);
            uint32_t at = code & 0x3FF, cycle = 0;
            const size_t base = 4 * i;
            for (uint32_t k = 0; k < num; k++) {
                const size_t q = base + (size_t)k * size;
                uint32_t v[4] = {0, 0, 0, 0};
                for (uint32_t cc = 0; cc < 4; cc++) {
                    if (vn == 3 && vl == 3) {
                        if (q + 2 > geo.n)
                            fail(c, "a part of the disc's model ends early");
                        const uint32_t h = geo.p[q] | geo.p[q + 1] << 8;
                        v[cc] = cc == 3 ? (h >> 15) << 7 : (h >> 5 * cc & 31) << 3;
                        continue;
                    }
                    const uint32_t fr = vn ? cc : 0;
                    if (fr > vn)
                        continue;
                    if (vl == 0) {
                        v[cc] = WORD(q / 4 + fr);
                    } else if (vl == 1) {
                        if (q + 2 * fr + 2 > geo.n)
                            fail(c, "a part of the disc's model ends early");
                        const uint32_t h = geo.p[q + 2 * fr] | geo.p[q + 2 * fr + 1] << 8;
                        v[cc] = usn || h < 0x8000 ? h : (uint32_t)(h - 65536);
                    } else {
                        if (q + fr >= geo.n)
                            fail(c, "a part of the disc's model ends early");
                        const uint32_t h = geo.p[q + fr];
                        v[cc] = usn || h < 0x80 ? h : (uint32_t)(h - 256);
                    }
                }
                uint32_t *o = mem[at & 1023];
                const uint32_t m = cycle < 3 ? cycle : 3;
                for (int cc = 0; cc < 4; cc++) {
                    const uint32_t s = masked ? mask >> (8 * m + 2 * (uint32_t)cc) & 3 : 0;
                    o[cc] = s == 0 ? v[cc] : s == 1 ? row[cc] : s == 2 ? col[m] : o[cc];
                }
                at++;
                cycle = cycle + 1 == wl ? 0 : cycle + 1;
            }
            if (at > reach)
                reach = at;
            i += ((size_t)num * size + 3) / 4;
            continue;
        }
        if (cmd == 0x01) {
            wl = imm >> 8 & 0xFF;
            if (wl < 1)
                wl = 1;
        } else if (cmd == 0x20) {
            mask = WORD(i);
            i++;
        } else if (cmd == 0x30 || cmd == 0x31) {
            for (int k = 0; k < 4; k++)
                (cmd == 0x30 ? row : col)[k] = WORD(i + (size_t)k);
            i += 4;
        } else if (cmd == 0x4A) {
            i += (size_t)num * 2;
        } else if (cmd == 0x50 || cmd == 0x51) {
            i += (size_t)(imm ? imm : 65536) * 4;
        } else if (cmd == 0x14 || cmd == 0x15 || cmd == 0x17) {
            const uint32_t *head = mem[0], got = reach;
            reach = 0;
            Batch b = {0};
            if ((head[1] & 0xFFFF) == 0x4000) {
                b.regs = 1;
                for (int k = 0; k < 3; k++)
                    b.reg[k] = (int)(mem[2 + k][2] & 0xFF), b.val[k] = mem[2 + k][0] | (uint64_t)mem[2 + k][1] << 32;
                fn(c, ctx, &b);
                continue;
            }
            b.n = head[0] & 0x7FFF, b.keys = head[3] & 0xFFFF, b.fill = head[2] & 0xFFFF, b.reach = got, b.mem = (const uint32_t(*)[4])mem;
            if (b.n >= 3 && b.n <= 160)
                fn(c, ctx, &b);
        }
    }
#undef WORD
}

/* ---- a model's files (Model) ----------------------------------------------------------------------------------- */

typedef struct {
    Bytes lex;
    int32_t parts, nblocks, samples, mat_at, comb_at, inv_at, comb0;
    int32_t *blocks;
} Model;

typedef struct {
    int64_t at;
    uint32_t flags, matfl;
    uint16_t ids[32];
    int nids;
    uint64_t tex0, clamp;
    Bytes geo;
    char name[33];
    int colour_keys;            /* its shapes are colours only (byte 0x16F: 2), not places and normals */
} Block;

static int floordiv(int64_t a, int64_t b) { return (int)(a >= 0 ? a / b : -((-a + b - 1) / b)); }

static void model_init(C *c, Model *m, Bytes lex)
{
    m->lex = lex;
    if (u32at(c, lex, 0) != 0x78656C)
        fail(c, "not a .lex model");
    m->parts = i32at(c, lex, 0x40), m->nblocks = i32at(c, lex, 0x44), m->samples = i32at(c, lex, 0x48);
    m->mat_at = i32at(c, lex, 0x50), m->comb_at = i32at(c, lex, 0x58), m->inv_at = i32at(c, lex, 0x5C);
    m->comb0 = floordiv((int64_t)m->comb_at - m->mat_at, 64);
    if (m->nblocks < 0)
        m->nblocks = 0;
    if (m->samples < 0)
        m->samples = 0;
    if ((uint64_t)m->nblocks * 4 > lex.n || (uint64_t)m->samples * 64 > lex.n)
        fail(c, "the disc's model is not as the tool knows it");
    m->blocks = take(c, 4 * (size_t)m->nblocks + 4);
    for (int b = 0; b < m->nblocks; b++)
        m->blocks[b] = i32at(c, lex, 0xB0 + 4 * b);
}

static Block block_of(C *c, const Model *m, int b)
{
    Block k;
    memset(&k, 0, sizeof k);
    if (b < 0 || b >= m->nblocks)
        fail(c, "the disc's model has no part %d", b);
    const int64_t o = m->blocks[b];
    if (o < 0 || (uint64_t)o + 0x190 > m->lex.n)
        fail(c, "the disc's model is not as the tool knows it");
    k.at = o;
    memcpy(k.name, m->lex.p + o, 32);
    k.flags = u32at(c, m->lex, o + 0x20), k.matfl = u32at(c, m->lex, o + 0xC0);
    for (int i = 0; i < 32; i++) {
        const uint16_t id = u16at(c, m->lex, o + 0x30 + 2 * i);
        if (!id)
            break;
        k.ids[k.nids++] = id;
    }
    k.tex0 = u64at(c, m->lex, o + 0x120), k.clamp = u64at(c, m->lex, o + 0x130);
    k.colour_keys = m->lex.p[o + 0x16F] == 2;
    const int32_t go = i32at(c, m->lex, o + 0x24), gs = i32at(c, m->lex, o + 0x28);
    if (o + go < 0 || o + go + (int64_t)gs < 0)
        fail(c, "the disc's model is not as the tool knows it");
    k.geo = slice(m->lex, (uint64_t)(o + go), (uint64_t)(o + go + gs));
    return k;
}

static const double IDENT[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

/* Python's sum() of floats (3.12 on): from the int 0, so the first is added plainly, the rest with Neumaier's
 * compensation, which is added at the end where it is finite.  Plain adding differs in the last bit now and then. */
typedef struct { double hi, lo; int n; } Sum;

static void sum_add(Sum *s, double x)
{
    if (!s->n++) {
        s->hi = 0.0 + x;
        return;
    }
    const double t = s->hi + x;
    if (fabs(s->hi) >= fabs(x))
        s->lo += (s->hi - t) + x;
    else
        s->lo += (x - t) + s->hi;
    s->hi = t;
}

static double sum_of(const Sum *s) { return s->lo != 0 && isfinite(s->lo) ? s->hi + s->lo : s->hi; }

static void part_matrix(C *c, const Model *m, const uint16_t *ids, int nids, double out[16])
{
    if (!nids || !(ids[0] > 0 && ids[0] <= m->comb0)) {
        memcpy(out, IDENT, sizeof IDENT);
        return;
    }
    for (int k = 0; k < 16; k++)
        out[k] = f32at(c, m->lex, m->mat_at + 64 * ((int64_t)ids[0] - 1) + 4 * k);
}

/* 4x4, column-major (matmul) */
static void matmul(const double *a, const double *b, double *out)
{
    double r[16];
    for (int col = 0; col < 4; col++)
        for (int row = 0; row < 4; row++) {
            Sum s = {0};
            for (int k = 0; k < 4; k++)
                sum_add(&s, a[k * 4 + row] * b[col * 4 + k]);
            r[col * 4 + row] = sum_of(&s);
        }
    memcpy(out, r, sizeof r);
}

static void inverse(C *c, const double *m, double *out)
{
    double a[4][8];
    for (int r = 0; r < 4; r++)
        for (int col = 0; col < 4; col++)
            a[r][col] = m[col * 4 + r], a[r][4 + col] = r == col ? 1.0 : 0.0;
    for (int col = 0; col < 4; col++) {
        int p = col;
        for (int r = col + 1; r < 4; r++)
            if (fabs(a[r][col]) > fabs(a[p][col]))
                p = r;
        if (fabs(a[p][col]) < 1e-12)
            fail(c, "a joint's matrix has no inverse");
        double t[8];
        memcpy(t, a[col], sizeof t), memcpy(a[col], a[p], sizeof t), memcpy(a[p], t, sizeof t);
        const double d = a[col][col];
        for (int k = 0; k < 8; k++)
            a[col][k] = a[col][k] / d;
        for (int r = 0; r < 4; r++)
            if (r != col && a[r][col] != 0) {
                const double k = a[r][col];
                for (int x = 0; x < 8; x++)
                    a[r][x] = a[r][x] - k * a[col][x];
            }
    }
    for (int col = 0; col < 4; col++)
        for (int r = 0; r < 4; r++)
            out[col * 4 + r] = a[r][4 + col];
}

static void apply(const double *m, const double *v, double w, double *out)
{
    double r[3];
    for (int k = 0; k < 3; k++)
        r[k] = m[k] * v[0] + m[4 + k] * v[1] + m[8 + k] * v[2] + m[12 + k] * w;
    memcpy(out, r, sizeof r);
}

static int near(const double *a, const double *b, int n, double eps)
{
    for (int k = 0; k < n; k++)
        if (!(fabs(a[k] - b[k]) <= eps))
            return 0;
    return 1;
}

/* how a part without joints has its vertices, from its first batch (plain_layout) */
typedef struct { int found, ints, second, facing, y0, indexed, keys; } Layout;
enum { SECOND_NORMAL, SECOND_INDEX, SECOND_COPY, SECOND_ZERO };

typedef struct { Layout *lay; uint32_t matfl; } LayCtx;
static void layout_one(C *c, void *ctx, const Batch *b)
{
    (void)c;            /* (a batch's callback: this one finds nothing to refuse) */
    LayCtx *x = ctx;
    if (b->regs || x->lay->found)
        return;
    const uint32_t n = b->n;
    const uint32_t(*mem)[4] = b->mem;
    int zero = 1, copy = 1, index = 1, ints = 1, indexed = 1;
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t *s = mem[1 + n + k], *p = mem[1 + k], *col = k < b->fill ? mem[1 + 2 * n] : mem[1 + 2 * n + k];
        zero &= s[0] == 0 && s[1] == 0 && s[2] == 0;
        copy &= s[0] == s[1] && s[1] == s[2] && s[2] == s[3];
        index &= s[0] == s[1] && s[1] == s[2] && s[2] < 114;
        for (int i = 0; i < 4; i++)
            ints &= col[i] <= 0xFFFF;
        indexed &= p[3] > 0 && p[3] < 1024;
    }
    Layout *l = x->lay;
    l->found = 1;
    l->second = zero ? (x->matfl & 0x10000 ? SECOND_INDEX : SECOND_ZERO) : copy ? SECOND_COPY : index ? SECOND_INDEX : SECOND_NORMAL;
    l->ints = ints, l->facing = b->reach >= 1 + 4 * n, l->y0 = (mem[0][1] & 0xFFFF) == 0, l->indexed = indexed, l->keys = b->keys > 0;
}
static Layout plain_layout(C *c, const Block *blk)
{
    Layout l = {0};
    LayCtx x = {&l, blk->matfl};
    vif_batches(c, blk->geo, layout_one, &x);
    return l;
}
static Layout plain_default(uint32_t matfl)
{
    Layout l = {1, (matfl & 0x10) != 0, SECOND_NORMAL, 1, 0, 0, 0};
    return l;
}

/* the disc's strips of a part: their places and uv, the picture each is drawn with, its number of shapes past the
 * first and their places (colours where the part's shapes are colours) per vertex (strips, shapes_of: what same_shape
 * needs of it).  A batch has its shapes after its streams (+1+6n): per vertex keys+1 quadwords of places (xyz, w = S),
 * then as many of normals (w = T, or 0); or, where the part's material says so (colour_keys), of colours only.  The game
 * draws a part between two of them by a weight (VU1 qw 734.w: the part's matrix's [2][3], from a joint the motion moves,
 * act_2.c nmlModelSetShapeId, or the part's own cycle) */
typedef struct { double pos[3], uv[2], col[4]; } SVert;
typedef struct { uint64_t t0, cl; size_t at, n, shp; int keys; } Strip;
typedef struct { Vec v; /* SVert */ Vec s; /* Strip */ Vec shp; /* double[4]: shapes 1 .. keys of each vertex */ uint64_t t0, cl; int colours, ints; } Strips;
/* the picture a register batch changes to, as the .lex's own are written: relative to the area (relative) */
static void regs_picture(const Batch *b, uint64_t *t0, uint64_t *cl)
{
    for (int k = 0; k < 3; k++)
        if (b->reg[k] == 0x08) {
            *cl = b->val[k];
        } else if (b->reg[k] == 0x06 && (b->val[k] & 0x3FFF) >= AREA && (b->val[k] & 0x3FFF) < AREA + AREA_BLOCKS) {
            const uint64_t v = b->val[k], tbp = v & 0x3FFF, cbp = v >> 37 & 0x3FFF;
            *t0 = (v & ~(0x3FFFull | 0x3FFFull << 37)) | (tbp - AREA) | (cbp >= AREA ? cbp - AREA : cbp) << 37;
        }
}

static void strip_one(C *c, void *ctx, const Batch *b)
{
    Strips *s = ctx;
    if (b->regs) {
        regs_picture(b, &s->t0, &s->cl);
        return;
    }
    Strip *st = PUSH(c, &s->s, Strip);
    st->t0 = s->t0, st->cl = s->cl, st->at = s->v.n, st->n = b->n, st->keys = (int)b->keys, st->shp = s->shp.n;
    for (uint32_t k = 0; k < b->n; k++) {
        SVert *v = PUSH(c, &s->v, SVert);
        for (int i = 0; i < 3; i++)
            v->pos[i] = asf(b->mem[1 + k][i]);
        v->uv[0] = asf(b->mem[1 + k][3]), v->uv[1] = asf(b->mem[1 + b->n + k][3]);
        const uint32_t *col = k < b->fill ? b->mem[1 + 2 * b->n] : b->mem[1 + 2 * b->n + k];
        for (int i = 0; i < 4; i++)
            v->col[i] = s->ints ? (double)col[i] : asf(col[i]);
    }
    const uint32_t k1 = b->keys + 1, from = 1 + 6 * b->n;
    for (uint32_t k = 0; b->keys && k < b->n; k++)
        for (uint32_t key = 1; key <= b->keys; key++) {
            double *x = grow(c, &s->shp, sizeof(double[4]), 1);
            const uint32_t *q = b->mem[(from + k * k1 + key) & 1023];
            for (int i = 0; i < 4; i++)
                x[i] = s->colours || i < 3 ? asf(q[i]) : 0.0;
        }
}
static Strips strips_of(C *c, const Block *blk)
{
    Strips s;
    memset(&s, 0, sizeof s);
    s.t0 = blk->tex0, s.cl = blk->clamp, s.colours = blk->colour_keys, s.ints = !(blk->flags & 7) && plain_layout(c, blk).ints;
    vif_batches(c, blk->geo, strip_one, &s);
    return s;
}

/* the blocks of the texture area a model reads (reads): each part's picture and those its register batches change to */
typedef struct { uint64_t t0, cl, *bits; int changed; } Reads;
static void read_one(C *c, void *ctx, const Batch *b)
{
    Reads *r = ctx;
    if (b->regs) {
        regs_picture(b, &r->t0, &r->cl), r->changed = 1;
    } else if (r->changed && r->t0) {
        footprint(c, r->t0, r->cl, r->bits), r->changed = 0;
    }
}
static void model_reads(C *c, const Model *m, uint64_t *bits)
{
    for (int b = 0; b < m->nblocks; b++) {
        const Block k = block_of(c, m, b);
        Reads r = {k.tex0, k.clamp, bits, 0};
        if (k.tex0)
            footprint(c, k.tex0, k.clamp, bits);
        vif_batches(c, k.geo, read_one, &r);
    }
}

/* ---- JSON ------------------------------------------------------------------------------------------------------ */

enum { J_NULL, J_FALSE, J_TRUE, J_NUM, J_STR, J_ARR, J_OBJ };
typedef struct J J;
struct J {
    int t;
    int isint;                  /* a number without a fraction or exponent: Python's int */
    double num;
    int64_t i;                  /* when isint and it fits */
    int big;                    /* isint, and too big for i */
    char *s;                    /* J_STR, NUL-terminated (a NUL inside ends it for the names' tests) */
    size_t slen;
    J **items;
    char **keys;
    int n;
};

typedef struct { C *c; const char *start, *p, *end; int depth; } Js;

static void jspace(Js *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r'))
        j->p++;
}
static void jbad(Js *j) __attribute__((noreturn));
static void jbad(Js *j) { fail(j->c, "the file's JSON is damaged (at byte %ld of it)", (long)(j->p - j->start)); }

static void utf8(Js *j, Vec *out, uint32_t u)
{
    if (u < 0x80) {
        *PUSH(j->c, out, char) = (char)u;
    } else if (u < 0x800) {
        *PUSH(j->c, out, char) = (char)(0xC0 | u >> 6), *PUSH(j->c, out, char) = (char)(0x80 | (u & 63));
    } else if (u < 0x10000) {
        *PUSH(j->c, out, char) = (char)(0xE0 | u >> 12), *PUSH(j->c, out, char) = (char)(0x80 | (u >> 6 & 63));
        *PUSH(j->c, out, char) = (char)(0x80 | (u & 63));
    } else {
        *PUSH(j->c, out, char) = (char)(0xF0 | u >> 18), *PUSH(j->c, out, char) = (char)(0x80 | (u >> 12 & 63));
        *PUSH(j->c, out, char) = (char)(0x80 | (u >> 6 & 63)), *PUSH(j->c, out, char) = (char)(0x80 | (u & 63));
    }
}
static uint32_t hex4(Js *j)
{
    if (j->end - j->p < 4)
        jbad(j);
    uint32_t v = 0;
    for (int k = 0; k < 4; k++) {
        const char ch = *j->p++;
        const int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
        if (d < 0)
            jbad(j);
        v = v << 4 | (uint32_t)d;
    }
    return v;
}
static char *jstring(Js *j, size_t *len)
{
    Vec out = {0};
    j->p++;
    for (;;) {
        if (j->p >= j->end)
            jbad(j);
        const unsigned char ch = (unsigned char)*j->p++;
        if (ch == '"')
            break;
        if (ch < 0x20)
            jbad(j);
        if (ch != '\\') {
            *PUSH(j->c, &out, char) = (char)ch;
            continue;
        }
        if (j->p >= j->end)
            jbad(j);
        const char e = *j->p++;
        switch (e) {
        case '"': case '\\': case '/': *PUSH(j->c, &out, char) = e; break;
        case 'b': *PUSH(j->c, &out, char) = '\b'; break;
        case 'f': *PUSH(j->c, &out, char) = '\f'; break;
        case 'n': *PUSH(j->c, &out, char) = '\n'; break;
        case 'r': *PUSH(j->c, &out, char) = '\r'; break;
        case 't': *PUSH(j->c, &out, char) = '\t'; break;
        case 'u': {
            uint32_t u = hex4(j);
            if (u >= 0xD800 && u < 0xDC00 && j->end - j->p >= 6 && j->p[0] == '\\' && j->p[1] == 'u') {
                const char *back = j->p;
                j->p += 2;
                const uint32_t lo = hex4(j);
                if (lo >= 0xDC00 && lo < 0xE000)
                    u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                else
                    j->p = back;
            }
            utf8(j, &out, u);
            break;
        }
        default: jbad(j);
        }
    }
    *PUSH(j->c, &out, char) = 0;
    *len = out.n - 1;
    return out.p;
}

/* a number as Python's json has it: an int when it has no fraction or exponent, else float()'s, which is exact when it
 * can be (Clinger's quick way) and else strtod's (in the C locale, correctly rounded) */
static double jnumber(Js *j, int *isint, int64_t *iv, int *big)
{
    const char *s = j->p;
    int neg = 0, exp = 0, expneg = 0, sig = 0, dropped = 0, ex = 0;
    uint64_t m = 0;
    if (j->p < j->end && *j->p == '-')
        neg = 1, j->p++;
    if (j->end - j->p >= 8 && !memcmp(j->p, "Infinity", 8)) {
        j->p += 8;
        *isint = 0;
        return neg ? -INFINITY : INFINITY;
    }
    if (j->p >= j->end || *j->p < '0' || *j->p > '9')
        jbad(j);
    if (*j->p == '0' && j->p + 1 < j->end && j->p[1] >= '0' && j->p[1] <= '9')
        jbad(j);
    *isint = 1, *big = 0, *iv = 0;
    for (; j->p < j->end && *j->p >= '0' && *j->p <= '9'; j->p++) {
        const int d = *j->p - '0';
        if (*iv > (INT64_MAX - d) / 10)
            *big = 1;
        else
            *iv = *iv * 10 + d;
        if (sig || d)
            sig++;
        if (sig > 19)
            dropped++, ex++;
        else if (sig)
            m = m * 10 + (uint64_t)d;
    }
    if (j->p < j->end && *j->p == '.') {
        j->p++;
        *isint = 0;
        if (j->p >= j->end || *j->p < '0' || *j->p > '9')
            jbad(j);
        for (; j->p < j->end && *j->p >= '0' && *j->p <= '9'; j->p++) {
            const int d = *j->p - '0';
            if (sig || d)
                sig++;
            if (sig > 19)
                dropped++;
            else
                m = m * 10 + (uint64_t)d, ex--;
        }
    }
    if (j->p < j->end && (*j->p == 'e' || *j->p == 'E')) {
        j->p++;
        *isint = 0;
        if (j->p < j->end && (*j->p == '+' || *j->p == '-'))
            expneg = *j->p == '-', j->p++;
        if (j->p >= j->end || *j->p < '0' || *j->p > '9')
            jbad(j);
        for (; j->p < j->end && *j->p >= '0' && *j->p <= '9'; j->p++)
            if (exp < 100000)
                exp = exp * 10 + (*j->p - '0');
    }
    if (neg)
        *iv = -*iv;
    if (*isint && !*big)
        return (double)*iv;     /* (an int: -0 is 0) */
    static const double p10[23] = {1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16,
                                   1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    const int e10 = ex + (expneg ? -exp : exp);
    if (!dropped && m <= (1ull << 53) && e10 >= -22 && e10 <= 22) {
        const double v = e10 < 0 ? (double)m / p10[-e10] : (double)m * p10[e10];
        return neg ? -v : v;
    }
    const size_t n = (size_t)(j->p - s);
    char *b = take(j->c, n + 1);
    memcpy(b, s, n);
    return strtod(b, NULL);
}

static J *jvalue(Js *j);
static J *jnew(Js *j, int t)
{
    J *v = take(j->c, sizeof *v);
    v->t = t;
    return v;
}
static J *jvalue(Js *j)
{
    jspace(j);
    if (j->p >= j->end)
        jbad(j);
    if (++j->depth > 200)
        fail(j->c, "the file's JSON is nested too deep");
    J *v;
    const char ch = *j->p;
    if (ch == '{' || ch == '[') {
        const int obj = ch == '{';
        v = jnew(j, obj ? J_OBJ : J_ARR);
        Vec items = {0}, keys = {0};
        j->p++;
        jspace(j);
        if (j->p < j->end && *j->p == (obj ? '}' : ']')) {
            j->p++;
        } else {
            for (;;) {
                jspace(j);
                if (obj) {
                    if (j->p >= j->end || *j->p != '"')
                        jbad(j);
                    size_t len;
                    *PUSH(j->c, &keys, char *) = jstring(j, &len);
                    jspace(j);
                    if (j->p >= j->end || *j->p != ':')
                        jbad(j);
                    j->p++;
                }
                *PUSH(j->c, &items, J *) = jvalue(j);
                jspace(j);
                if (j->p < j->end && *j->p == ',') {
                    j->p++;
                    continue;
                }
                if (j->p < j->end && *j->p == (obj ? '}' : ']')) {
                    j->p++;
                    break;
                }
                jbad(j);
            }
        }
        v->items = items.p, v->keys = keys.p, v->n = (int)items.n;
        if (items.n > 0x7fffffff)
            jbad(j);
    } else if (ch == '"') {
        v = jnew(j, J_STR);
        v->s = jstring(j, &v->slen);
    } else if (j->end - j->p >= 4 && !memcmp(j->p, "true", 4)) {
        v = jnew(j, J_TRUE), j->p += 4;
    } else if (j->end - j->p >= 5 && !memcmp(j->p, "false", 5)) {
        v = jnew(j, J_FALSE), j->p += 5;
    } else if (j->end - j->p >= 4 && !memcmp(j->p, "null", 4)) {
        v = jnew(j, J_NULL), j->p += 4;
    } else if (j->end - j->p >= 3 && !memcmp(j->p, "NaN", 3)) {
        v = jnew(j, J_NUM), j->p += 3, v->num = NAN;
    } else {
        v = jnew(j, J_NUM);
        v->num = jnumber(j, &v->isint, &v->i, &v->big);
    }
    j->depth--;
    return v;
}

static J *jparse(C *c, Bytes b)
{
    if (b.n >= 3 && b.p[0] == 0xEF && b.p[1] == 0xBB && b.p[2] == 0xBF)
        b.p += 3, b.n -= 3;     /* (json.loads takes it as UTF-8's mark) */
    Js j = {c, (const char *)b.p, (const char *)b.p, (const char *)b.p + b.n, 0};
    J *v = jvalue(&j);
    jspace(&j);
    if (j.p != j.end)
        jbad(&j);
    return v;
}

/* dict.get: the last of a key, NULL when it has none (or the value is not an object) */
static J *jget(const J *o, const char *key)
{
    if (!o || o->t != J_OBJ)
        return NULL;
    for (int k = o->n - 1; k >= 0; k--)
        if (!strcmp(o->keys[k], key))
            return o->items[k];
    return NULL;
}
static int jhas(const J *o, const char *key) { return jget(o, key) != NULL; }
/* Python's truth of a value */
static int jtrue(const J *v)
{
    if (!v)
        return 0;
    switch (v->t) {
    case J_NULL: case J_FALSE: return 0;
    case J_TRUE: return 1;
    case J_NUM: return v->num != 0 || isnan(v->num);
    case J_STR: return v->slen > 0;
    default: return v->n > 0;
    }
}
static J *jobj(C *c, J *v, const char *what)
{
    if (!v || v->t != J_OBJ)
        fail(c, "the file is damaged or not laid out as glTF says (%s is not an object)", what);
    return v;
}
static J *jarr(C *c, J *v, const char *what)
{
    if (!v || v->t != J_ARR)
        fail(c, "the file is damaged or not laid out as glTF says (%s is not a list)", what);
    return v;
}
static J *jneed(C *c, const J *o, const char *key)
{
    J *v = jget(o, key);
    if (!v)
        fail(c, "the file has no '%s' where glTF puts one", key);
    return v;
}
/* a list's item by a number of the file */
static int jindex(C *c, const J *v, int n, const char *what)
{
    if (!v || v->t != J_NUM || !v->isint || v->big || v->i < 0 || v->i >= n)
        fail(c, "the file names an item (%s) it does not have", what);
    return (int)v->i;
}
static int64_t jint(C *c, const J *v, int64_t dflt, const char *what)
{
    if (!v)
        return dflt;
    if (v->t != J_NUM || !v->isint || v->big)
        fail(c, "the file is damaged or not laid out as glTF says (%s)", what);
    return v->i;
}
static double jnum(C *c, const J *v, const char *what)
{
    if (!v || (v->t != J_NUM && v->t != J_TRUE && v->t != J_FALSE))
        fail(c, "the file is damaged or not laid out as glTF says (%s is not a number)", what);
    return v->t == J_NUM ? v->num : v->t == J_TRUE;
}
static const char *jstr(C *c, const J *v, const char *dflt, const char *what)
{
    if (!v)
        return dflt;
    if (v->t != J_STR)
        fail(c, "the file is damaged or not laid out as glTF says (%s is not text)", what);
    return v->s;
}
static int jlen(const J *v) { return v && (v->t == J_ARR || v->t == J_OBJ) ? v->n : 0; }

/* ---- glTF (Gltf) ----------------------------------------------------------------------------------------------- */

typedef struct {
    J *doc, *nodes, *meshes, *accessors, *views, *materials, *textures, *images, *samplers, *skins;
    Bytes *bins;
    int nbins, nnodes;
    int *parent;                /* -1: none */
    double (*world)[16];
    char *worlded;              /* 0 not yet, 1 being made, 2 made */
} Gl;

static uint8_t *b64(C *c, const char *s, size_t *n)
{
    const size_t len = strlen(s);
    uint8_t *out = take(c, len / 4 * 3 + 3);
    uint32_t acc = 0;
    int bits = 0;
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        const char ch = s[i];
        const int v = ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 26 : ch >= '0' && ch <= '9' ? ch - '0' + 52 :
                      ch == '+' ? 62 : ch == '/' ? 63 : ch == '=' ? -2 : -1;
        if (v == -2)
            break;
        if (v < 0)
            continue;
        acc = acc << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out[o++] = (uint8_t)(acc >> bits);
        }
    }
    *n = o;
    return out;
}

static Bytes uri(C *c, const char *u)
{
    if (!strncmp(u, "data:", 5)) {
        const char *comma = strchr(u, ',');
        if (!comma)
            fail(c, "the file has a data: address without its data");
        size_t n;
        uint8_t *p = b64(c, comma + 1, &n);
        return (Bytes){p, n};
    }
    fail(c, "the file keeps a part of itself in another file (%.60s): export it as glTF Binary (.glb), which holds all of it", u);
}

static void gl_open(C *c, Gl *g, Bytes data)
{
    memset(g, 0, sizeof *g);
    Bytes json = data, bin = {0};
    int have_bin = 0;
    if (data.n >= 4 && !memcmp(data.p, "glTF", 4)) {
        uint64_t p = 12;
        int any = 0;
        while (p + 8 <= data.n) {
            const uint32_t n = rd32(data.p + p), kind = rd32(data.p + p + 4);
            const Bytes body = slice(data, p + 8, p + 8 + n);
            if (!any)
                json = body, any = 1;
            if (kind == 0x004E4942 && !have_bin)
                bin = body, have_bin = 1;
            p += 8 + (uint64_t)n;
        }
        if (!any)
            fail(c, "the file is not a glTF file (.glb, or .gltf with its JSON)");
    }
    g->doc = jparse(c, json);
    if (g->doc->t != J_OBJ)
        fail(c, "the file is not a glTF file (.glb, or .gltf with its JSON)");
    J *buffers = jget(g->doc, "buffers");
    if (buffers)
        jarr(c, buffers, "buffers");
    g->nbins = jlen(buffers);
    g->bins = take(c, sizeof(Bytes) * (size_t)(g->nbins + 1));
    for (int i = 0; i < g->nbins; i++) {
        J *b = jobj(c, buffers->items[i], "a buffer");
        if (jhas(b, "uri"))
            g->bins[i] = uri(c, jstr(c, jget(b, "uri"), "", "a buffer's uri"));
        else
            g->bins[i] = have_bin ? bin : (Bytes){NULL, 0};
    }
    g->nodes = jget(g->doc, "nodes");
    if (g->nodes && g->nodes->t != J_ARR)
        fail(c, "the file is damaged or not laid out as glTF says (nodes)");
    g->nnodes = jlen(g->nodes);
    g->meshes = jget(g->doc, "meshes"), g->accessors = jget(g->doc, "accessors"), g->views = jget(g->doc, "bufferViews");
    g->materials = jget(g->doc, "materials"), g->textures = jget(g->doc, "textures"), g->images = jget(g->doc, "images");
    g->samplers = jget(g->doc, "samplers"), g->skins = jget(g->doc, "skins");
    g->parent = take(c, sizeof(int) * (size_t)(g->nnodes + 1));
    for (int i = 0; i < g->nnodes; i++)
        g->parent[i] = -1;
    for (int i = 0; i < g->nnodes; i++) {
        J *ch = jget(jobj(c, g->nodes->items[i], "a node"), "children");
        for (int k = 0; ch && ch->t == J_ARR && k < ch->n; k++) {
            const J *x = ch->items[k];
            if (x->t == J_NUM && x->isint && !x->big && x->i >= 0 && x->i < g->nnodes)
                g->parent[x->i] = i;
        }
    }
    g->world = take(c, sizeof(double[16]) * (size_t)(g->nnodes + 1));
    g->worlded = take(c, (size_t)g->nnodes + 1);
}

static J *item(C *c, J *list, const J *index, const char *what)
{
    if (!list || list->t != J_ARR)
        fail(c, "the file names an item (%s) it does not have", what);
    return list->items[jindex(c, index, list->n, what)];
}

static Bytes gl_view(C *c, Gl *g, const J *index, int64_t *stride)
{
    J *v = jobj(c, item(c, g->views, index, "bufferView"), "a bufferView");
    const int64_t o = jint(c, jget(v, "byteOffset"), 0, "byteOffset"), len = jint(c, jneed(c, v, "byteLength"), 0, "byteLength");
    const int b = jindex(c, jneed(c, v, "buffer"), g->nbins, "buffer");
    if (o < 0 || len < 0)
        fail(c, "the file is damaged or not laid out as glTF says (a bufferView's offset)");
    *stride = jint(c, jget(v, "byteStride"), 0, "byteStride");
    return slice(g->bins[b], (uint64_t)o, (uint64_t)o + (uint64_t)len);
}

/* an accessor's rows, each `width` doubles (Python's ints and floats alike) */
typedef struct { double *v; int64_t count; int width; int integer; } Acc;

static int comp_size(int64_t ct) { return ct == 5120 || ct == 5121 ? 1 : ct == 5122 || ct == 5123 ? 2 : 4; }

/* `count` rows of `width` numbers of type ct from a bufferView (from byte o), into out; scaled to -1 .. 1 where `scale` */
static void view_rows(C *c, Gl *g, const J *view, int64_t o, int64_t count, int width, int64_t ct, double scale, double *out)
{
    int64_t stride;
    const Bytes data = gl_view(c, g, view, &stride);
    const int size = comp_size(ct);
    const int64_t row = (int64_t)size * width;
    if (!stride)
        stride = row;
    if (o < 0 || count < 0 || stride < 0 ||
        (count && ((uint64_t)o + (uint64_t)row > data.n || (uint64_t)(count - 1) > (data.n - (uint64_t)o - (uint64_t)row) / (uint64_t)stride)))
        fail(c, "the file is damaged or not laid out as glTF says (an accessor reaches past its data)");
    for (int64_t k = 0; k < count; k++) {
        const uint8_t *p = data.p + o + stride * k;
        for (int i = 0; i < width; i++) {
            const uint8_t *q = p + (size_t)size * i;
            double x;
            switch (ct) {
            case 5120: x = (int8_t)q[0]; break;
            case 5121: x = q[0]; break;
            case 5122: x = (int16_t)(q[0] | q[1] << 8); break;
            case 5123: x = (uint16_t)(q[0] | q[1] << 8); break;
            case 5125: x = rd32(q); break;
            default: x = asf(rd32(q)); break;
            }
            if (scale)
                x = greater(-1.0, x / scale);
            if (!isfinite(x))
                fail(c, "the file has a number that is none (NaN or infinite) in its vertices");
            out[k * width + i] = x;
        }
    }
}

static Acc accessor(C *c, Gl *g, const J *index)
{
    J *a = jobj(c, item(c, g->accessors, index, "accessor"), "an accessor");
    const char *type = jstr(c, jneed(c, a, "type"), "", "an accessor's type");
    const int width = !strcmp(type, "SCALAR") ? 1 : !strcmp(type, "VEC2") ? 2 : !strcmp(type, "VEC3") ? 3 : !strcmp(type, "VEC4") ? 4 :
                      !strcmp(type, "MAT4") ? 16 : 0;
    if (!width)
        fail(c, "the file has an accessor of type %.20s, which the tool does not read", type);
    const int64_t ct = jint(c, jneed(c, a, "componentType"), 0, "componentType");
    double scale;
    switch (ct) {
    case 5120: scale = 127.0; break;
    case 5121: scale = 255.0; break;
    case 5122: scale = 32767.0; break;
    case 5123: scale = 65535.0; break;
    case 5125: case 5126: scale = 1.0; break;
    default: fail(c, "the file has no %lld where glTF puts one (a component type)", (long long)ct);
    }
    const int64_t count = jint(c, jneed(c, a, "count"), 0, "count");
    if (count < 0)
        fail(c, "the file is damaged or not laid out as glTF says (an accessor reaches past its data)");
    const int normalized = jtrue(jget(a, "normalized"));
    Acc r = {take(c, sizeof(double) * (size_t)count * (size_t)width + 8), count, width, ct != 5126 && !normalized};
    /* (without a bufferView all zeros; sparse: some rows given apart, as Blender writes shape keys) */
    if (jhas(a, "bufferView"))
        view_rows(c, g, jget(a, "bufferView"), jint(c, jget(a, "byteOffset"), 0, "byteOffset"), count, width, ct, normalized ? scale : 0, r.v);
    else
        memset(r.v, 0, sizeof(double) * (size_t)count * (size_t)width);
    if (jhas(a, "sparse")) {
        J *sp = jobj(c, jget(a, "sparse"), "an accessor's sparse"), *ix = jobj(c, jneed(c, sp, "indices"), "sparse indices"),
          *va = jobj(c, jneed(c, sp, "values"), "sparse values");
        const int64_t n = jint(c, jneed(c, sp, "count"), 0, "count"), ict = jint(c, jneed(c, ix, "componentType"), 0, "componentType");
        if (n < 0 || (ict != 5121 && ict != 5123 && ict != 5125))
            fail(c, "the file is damaged or not laid out as glTF says (an accessor's sparse indices)");
        double *at = take(c, sizeof(double) * (size_t)n + 8), *vals = take(c, sizeof(double) * (size_t)n * (size_t)width + 8);
        view_rows(c, g, jneed(c, ix, "bufferView"), jint(c, jget(ix, "byteOffset"), 0, "byteOffset"), n, 1, ict, 0, at);
        view_rows(c, g, jneed(c, va, "bufferView"), jint(c, jget(va, "byteOffset"), 0, "byteOffset"), n, width, ct, normalized ? scale : 0, vals);
        for (int64_t k = 0; k < n; k++) {
            if (!(at[k] >= 0 && at[k] < (double)count))
                fail(c, "the file names an item (a sparse accessor's row %.0f) it does not have", at[k]);
            memcpy(r.v + (int64_t)at[k] * width, vals + k * width, sizeof(double) * (size_t)width);
        }
    }
    return r;
}

static void local(C *c, Gl *g, int i, double out[16])
{
    J *n = jobj(c, g->nodes->items[i], "a node");
    J *mx = jget(n, "matrix");
    if (mx) {
        jarr(c, mx, "a node's matrix");
        if (mx->n != 16)
            fail(c, "the file is damaged or not laid out as glTF says (a matrix of %d numbers)", mx->n);
        for (int k = 0; k < 16; k++)
            out[k] = jnum(c, mx->items[k], "a matrix");
        return;
    }
    double r4[4] = {0, 0, 0, 1}, s3[3] = {1, 1, 1}, t3[3] = {0, 0, 0};
    struct { const char *key; double *v; int n; } parts[3] = {{"rotation", r4, 4}, {"scale", s3, 3}, {"translation", t3, 3}};
    for (int p = 0; p < 3; p++) {
        J *v = jget(n, parts[p].key);
        if (!v)
            continue;
        jarr(c, v, parts[p].key);
        if (v->n != parts[p].n)
            fail(c, "the file is damaged or not laid out as glTF says (a node's %s)", parts[p].key);
        for (int k = 0; k < v->n; k++)
            parts[p].v[k] = jnum(c, v->items[k], parts[p].key);
    }
    const double x = r4[0], y = r4[1], z = r4[2], w = r4[3];
    const double r[12] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0,
                          2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
                          2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0};
    const double m[16] = {r[0] * s3[0], r[1] * s3[0], r[2] * s3[0], 0, r[4] * s3[1], r[5] * s3[1], r[6] * s3[1], 0,
                          r[8] * s3[2], r[9] * s3[2], r[10] * s3[2], 0, t3[0], t3[1], t3[2], 1};
    memcpy(out, m, sizeof m);
}

static const double *world(C *c, Gl *g, int i)
{
    if (i < 0 || i >= g->nnodes)
        fail(c, "the file names an item (node) it does not have");
    if (g->worlded[i] == 2)
        return g->world[i];
    /* the chain up to a node made already, then down again: no recursion a deep file could exhaust */
    int depth = 0;
    for (int k = i; k >= 0 && g->worlded[k] != 2; k = g->parent[k]) {
        if (g->worlded[k] == 1 || ++depth > g->nnodes)
            fail(c, "the file's nodes are their own parents");
        g->worlded[k] = 1;
    }
    int *chain = take(c, sizeof(int) * (size_t)depth);
    int n = 0;
    for (int k = i; k >= 0 && g->worlded[k] != 2; k = g->parent[k])
        chain[n++] = k;
    for (int t = n - 1; t >= 0; t--) {
        const int k = chain[t];
        double m[16];
        local(c, g, k, m);
        if (g->parent[k] >= 0)
            matmul(g->world[g->parent[k]], m, g->world[k]);
        else
            memcpy(g->world[k], m, sizeof m);
        g->worlded[k] = 2;
    }
    return g->world[i];
}

/* ---- PNG (png_read) -------------------------------------------------------------------------------------------- */

typedef struct { int w, h; uint8_t *rgba; } Pic;

static Pic png_read(C *c, Bytes d)
{
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (d.n < 8 || memcmp(d.p, sig, 8))
        fail(c, "not a PNG picture");
    uint64_t p = 8;
    Vec idat = {0};
    Bytes plte = {0}, trns = {0};
    int have = 0;
    uint32_t w = 0, h = 0, depth = 0, ctype = 0, lace = 0;
    while (p < d.n) {
        if (p + 4 > d.n)
            fail(c, "the PNG picture is damaged");
        const uint32_t n = (uint32_t)d.p[p] << 24 | (uint32_t)d.p[p + 1] << 16 | (uint32_t)d.p[p + 2] << 8 | d.p[p + 3];
        const Bytes kind = slice(d, p + 4, p + 8), body = slice(d, p + 8, p + 8 + n);
        p += 12 + (uint64_t)n;
        if (kind.n == 4 && !memcmp(kind.p, "IHDR", 4)) {
            if (body.n != 13)
                fail(c, "the PNG picture is damaged");
            w = rd32(body.p), h = rd32(body.p + 4);
            w = (w >> 24 | (w >> 8 & 0xFF00) | (w << 8 & 0xFF0000) | w << 24), h = (h >> 24 | (h >> 8 & 0xFF00) | (h << 8 & 0xFF0000) | h << 24);
            depth = body.p[8], ctype = body.p[9], lace = body.p[12], have = 1;
        } else if (kind.n == 4 && !memcmp(kind.p, "IDAT", 4)) {
            memcpy(grow(c, &idat, 1, body.n), body.p, body.n);
        } else if (kind.n == 4 && !memcmp(kind.p, "PLTE", 4)) {
            plte = body;
        } else if (kind.n == 4 && !memcmp(kind.p, "tRNS", 4)) {
            trns = body;
        }
    }
    if (!have)
        fail(c, "the PNG picture is damaged (it has no header)");
    if (depth != 8 || lace)
        fail(c, "PNG pictures are read with 8 bits per channel and not interlaced (this one has %u bits%s)", depth, lace ? ", interlaced" : "");
    const int bpp = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
    if (!bpp)
        fail(c, "the PNG picture is of a kind the tool does not read (colour type %u)", ctype);
    if (!w || !h || w > SIDE_MAX || h > SIDE_MAX)
        fail(c, "pictures are read up to %d x %d pixels; this one is %u x %u", SIDE_MAX, SIDE_MAX, w, h);
    const size_t stride = (size_t)w * bpp, want = (stride + 1) * h;
    uint8_t *raw = take(c, want + 1);
    size_t in_n = idat.n, out_n = want;
    tinfl_decompressor inf;
    tinfl_init(&inf);
    const tinfl_status st = tinfl_decompress(&inf, idat.p ? idat.p : (const uint8_t *)"", &in_n, raw, raw, &out_n,
                                             TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_COMPUTE_ADLER32 | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    if (st < 0 || out_n < want || (st != TINFL_STATUS_DONE && st != TINFL_STATUS_HAS_MORE_OUTPUT))
        fail(c, "the PNG picture is damaged (its pixels do not unpack)");
    uint8_t *prev = take(c, stride), *line = take(c, stride);
    Pic out = {(int)w, (int)h, take(c, 4 * (size_t)w * h)};
    size_t at = 0;
    for (uint32_t y = 0; y < h; y++) {
        const int f = raw[at];
        memcpy(line, raw + at + 1, stride);
        at += 1 + stride;
        for (size_t i = 0; i < stride; i++) {
            const int a = i >= (size_t)bpp ? line[i - bpp] : 0, b = prev[i], cc = i >= (size_t)bpp ? prev[i - bpp] : 0;
            if (f == 1)
                line[i] = (uint8_t)(line[i] + a);
            else if (f == 2)
                line[i] = (uint8_t)(line[i] + b);
            else if (f == 3)
                line[i] = (uint8_t)(line[i] + ((a + b) >> 1));
            else if (f == 4) {
                const int pa = abs(b - cc), pb = abs(a - cc), pc = abs(a + b - 2 * cc);
                line[i] = (uint8_t)(line[i] + (pa <= pb && pa <= pc ? a : pb <= pc ? b : cc));
            }
        }
        memcpy(prev, line, stride);
        for (uint32_t x = 0; x < w; x++) {
            uint8_t *o = out.rgba + 4 * ((size_t)y * w + x);
            if (ctype == 6) {
                memcpy(o, line + 4 * x, 4);
            } else if (ctype == 2) {
                memcpy(o, line + 3 * x, 3), o[3] = 255;
            } else if (ctype == 0) {
                o[0] = o[1] = o[2] = line[x], o[3] = 255;
            } else if (ctype == 4) {
                o[0] = o[1] = o[2] = line[2 * x], o[3] = line[2 * x + 1];
            } else {
                const unsigned k = line[x];
                if (3 * k + 3 > plte.n)
                    fail(c, "the PNG picture is damaged (a colour beyond its palette)");
                memcpy(o, plte.p + 3 * k, 3), o[3] = k < trns.n ? trns.p[k] : 255;
            }
        }
    }
    give_back(c, raw, want + 1), give_back(c, prev, stride), give_back(c, line, stride);
    give_back(c, idat.p, idat.cap);
    return out;
}

static void pic_free(C *c, Pic *p)
{
    give_back(c, p->rgba, 4 * (size_t)p->w * p->h);
    p->rgba = NULL;
}

static Bytes gl_image_bytes(C *c, Gl *g, const J *index)
{
    J *im = jobj(c, item(c, g->images, index, "image"), "an image");
    if (jhas(im, "bufferView")) {
        int64_t stride;
        return gl_view(c, g, jget(im, "bufferView"), &stride);
    }
    return uri(c, jstr(c, jneed(c, im, "uri"), "", "an image's uri"));
}

/* ---- strips and the VIF code of a part --------------------------------------------------------------------------- */

typedef struct { int v[3]; } Tri;

/* triangle strips (lists of vertex numbers) covering the triangles, each turning as the game's do (stripify) */
typedef struct { uint64_t key; int head, tail; } Edge;

static void stripify(C *c, const Tri *tris, int nt, Vec *out_all, Vec *out_spans)
{
    /* the edges: (a, b) -> the triangles that have it, in their order */
    size_t cap = 16;
    while (cap < (size_t)nt * 6 + 16)
        cap *= 2;
    Edge *map = take(c, sizeof(Edge) * cap);
    int *next = take(c, sizeof(int) * (size_t)nt * 3 + 1), *tri_of = take(c, sizeof(int) * (size_t)nt * 3 + 1);
    for (size_t k = 0; k < cap; k++)
        map[k].head = -1;
    int nlinks = 0;
    for (int t = 0; t < nt; t++) {
        const int a = tris[t].v[0], b = tris[t].v[1], cc = tris[t].v[2];
        const int e[3][2] = {{a, b}, {b, cc}, {cc, a}};
        for (int k = 0; k < 3; k++) {
            const uint64_t key = (uint64_t)(uint32_t)e[k][0] << 32 | (uint32_t)e[k][1];
            size_t h = (size_t)((key * 0x9E3779B97F4A7C15ull) >> 20) & (cap - 1);
            while (map[h].head >= 0 && map[h].key != key)
                h = (h + 1) & (cap - 1);
            const int l = nlinks++;
            tri_of[l] = t, next[l] = -1;
            if (map[h].head < 0)
                map[h].key = key, map[h].head = map[h].tail = l;
            else
                next[map[h].tail] = l, map[h].tail = l;
        }
    }
    char *used = take(c, (size_t)nt + 1);
    int *mark = take(c, sizeof(int) * (size_t)nt + 1), epoch = 0;
    Vec tries[3] = {{0}, {0}, {0}}, taken[3] = {{0}, {0}, {0}};
    for (int start = 0; start < nt; start++) {
        if (used[start])
            continue;
        used[start] = 1;
        const int a = tris[start].v[0], b = tris[start].v[1], cc = tris[start].v[2];
        const int rot[3][3] = {{a, b, cc}, {b, cc, a}, {cc, a, b}};
        int best = 0;
        for (int r = 0; r < 3; r++) {
            Vec *s = &tries[r], *tk = &taken[r];
            s->n = 0, tk->n = 0;
            ++epoch;
            for (int k = 0; k < 3; k++)
                *PUSH(c, s, int) = rot[r][k];
            for (;;) {
                const int *sv = s->p;
                const size_t n = s->n;
                const int e0 = n % 2 == 0 ? sv[n - 2] : sv[n - 1], e1 = n % 2 == 0 ? sv[n - 1] : sv[n - 2];
                const uint64_t key = (uint64_t)(uint32_t)e0 << 32 | (uint32_t)e1;
                size_t h = (size_t)((key * 0x9E3779B97F4A7C15ull) >> 20) & (cap - 1);
                while (map[h].head >= 0 && map[h].key != key)
                    h = (h + 1) & (cap - 1);
                int nxt = -1;
                for (int l = map[h].head; l >= 0; l = next[l])
                    if (!used[tri_of[l]] && mark[tri_of[l]] != epoch) {
                        nxt = tri_of[l];
                        break;
                    }
                if (nxt < 0)
                    break;
                mark[nxt] = epoch;
                *PUSH(c, tk, int) = nxt;
                int add = tris[nxt].v[0];
                for (int k = 0; k < 3; k++)
                    if (tris[nxt].v[k] != e0 && tris[nxt].v[k] != e1) {
                        add = tris[nxt].v[k];
                        break;
                    }
                *PUSH(c, s, int) = add;
            }
            if (s->n > tries[best].n)
                best = r;
        }
        for (size_t k = 0; k < taken[best].n; k++)
            used[AT(taken[best], int, k)] = 1;
        int *span = grow(c, out_spans, sizeof(int), 2);
        span[0] = (int)out_all->n, span[1] = (int)tries[best].n;
        memcpy(grow(c, out_all, sizeof(int), tries[best].n), tries[best].p, tries[best].n * sizeof(int));
    }
}

/* the strips as batches of at most `most` vertices (batches) */
static void batches(C *c, const Vec *all, const Vec *spans, int most, Vec *out_all, Vec *out_spans)
{
    for (size_t k = 0; k < spans->n / 2; k++) {
        const int *s = (const int *)all->p + AT(*spans, int, 2 * k);
        const int len = AT(*spans, int, 2 * k + 1);
        int pos = 0;
        while (pos < len) {
            int cur[3], ncur = 0;
            if (pos != 0) {
                if (pos % 2 == 0)
                    cur[0] = s[pos - 2], cur[1] = s[pos - 1], ncur = 2;
                else
                    cur[0] = s[pos - 2], cur[1] = s[pos - 2], cur[2] = s[pos - 1], ncur = 3;
            }
            int take_n = most - ncur;
            if (take_n > len - pos)
                take_n = len - pos;
            if (take_n < 0)
                take_n = 0;
            int *span = grow(c, out_spans, sizeof(int), 2);
            span[0] = (int)out_all->n, span[1] = ncur + take_n;
            int *o = grow(c, out_all, sizeof(int), (size_t)(ncur + take_n));
            memcpy(o, cur, sizeof(int) * (size_t)ncur);
            memcpy(o + ncur, s + pos, sizeof(int) * (size_t)take_n);
            pos += take_n;
            if (!take_n)
                break;
        }
    }
}

static int two_strips(uint32_t matfl) { return (matfl & 0x1000) || (matfl & 0x808) == 8; }

/* a vertex's shape: its place, normal and colour */
typedef struct { double pos[3], nrm[3], col[4]; } Shape;

/* a vertex of a part as write_lex keeps it: the joints' slots (-1 for Python's None) and weights, nslot of them (3 for a
 * vertex on no joint, as the tool pads its tuples); its shapes past the first (none where the part moves by none) */
typedef struct { double pos[3], nrm[3], uv[2], col[4]; int nj, j[4]; int nslot, slot[4]; double w[4]; int nshp; const Shape *shp; } PV;

/* a vertex's shape `key` (0 the first, its own place, normal and colour; past the file's last: that one) */
static void shape_of(const PV *v, int key, const double **pos, const double **nrm, const double **col)
{
    if (!key || !v->nshp) {
        *pos = v->pos, *nrm = v->nrm, *col = v->col;
        return;
    }
    const Shape *s = &v->shp[(key < v->nshp ? key : v->nshp) - 1];
    *pos = s->pos, *nrm = s->nrm, *col = s->col;
}

/* a batch's quadwords, its shapes with it: no more than the disc's largest batches take (KEYS_ROOM) */
#define KEYS_ROOM (1 + 6 * MAX_BATCH)

/* the most vertices of a batch with `keys` shapes past the first (keys_most) */
static int keys_most(C *c, int most, int keys, int colours)
{
    if (!keys)
        return most;
    const int room = (KEYS_ROOM - 1) / (6 + (keys + 1) * (colours ? 1 : 2));
    if (room < 4)
        fail(c, "a part moves by too many shapes to be written (%d)", keys);
    return most < room ? most : room;
}

/* a batch's shapes, unpacked after its streams (encode_keys): per vertex keys+1 places with S, then as many normals
 * with T (or 0, `zero`, where the strip's second stream holds no normals); or the colours */
static void encode_keys(C *c, Vec *w, const PV *verts, const int *seq, int n, int keys, int colours, int zero)
{
    const int rows = colours ? n * (keys + 1) : 2 * n * (keys + 1);
    put32(c, w, 0x6C008000u | (uint32_t)(rows & 0xFF) << 16 | (uint32_t)(1 + 6 * n));
    const double *p, *nr, *cl;
    for (int k = 0; k < n; k++)
        for (int key = 0; key <= keys; key++) {
            const PV *v = &verts[seq[k]];
            shape_of(v, key, &p, &nr, &cl);
            if (colours)
                for (int i = 0; i < 4; i++)
                    put32(c, w, fbits(c, cl[i]));
            else
                put32(c, w, fbits(c, p[0])), put32(c, w, fbits(c, p[1])), put32(c, w, fbits(c, p[2])), put32(c, w, fbits(c, v->uv[0]));
        }
    for (int k = 0; !colours && k < n; k++)
        for (int key = 0; key <= keys; key++) {
            const PV *v = &verts[seq[k]];
            shape_of(v, key, &p, &nr, &cl);
            put32(c, w, fbits(c, nr[0])), put32(c, w, fbits(c, nr[1])), put32(c, w, fbits(c, nr[2])), put32(c, w, fbits(c, zero ? 0.0 : v->uv[1]));
        }
}

static int kind_for(C *c, const PV *verts, size_t n, int was)
{
    if (!n)
        fail(c, "a part with nothing in it");
    int most = 0;
    for (size_t k = 0; k < n; k++) {
        int m = 0;
        for (int i = 0; i < 4; i++)
            m += verts[k].slot[i] >= 0;
        if (m > most)
            most = m;
    }
    const int need = most == 1 ? RIGID : most == 2 ? BLEND : SKIN;
    return (was == SKIN && need == BLEND) || (was == SKIN && need == RIGID) || (was == BLEND && need == RIGID) || was == need ? was : need;
}

static void encode(C *c, Vec *w, const PV *verts, const int *seq, int n, int kind, int keys, int colours)
{
    put32(c, w, 0x01000101), put32(c, w, 0x6C008000u | (uint32_t)(1 + 2 * n) << 16), put32(c, w, (uint32_t)n | 0x8000);
    put32(c, w, (uint32_t)(n / 4 + 1)), put32(c, w, 0), put32(c, w, (uint32_t)keys);
    for (int k = 0; k < n; k++) {
        const PV *v = &verts[seq[k]];
        put32(c, w, fbits(c, v->pos[0])), put32(c, w, fbits(c, v->pos[1])), put32(c, w, fbits(c, v->pos[2])), put32(c, w, fbits(c, v->uv[0]));
    }
    for (int k = 0; k < n; k++) {
        const PV *v = &verts[seq[k]];
        put32(c, w, fbits(c, v->nrm[0])), put32(c, w, fbits(c, v->nrm[1])), put32(c, w, fbits(c, v->nrm[2])), put32(c, w, fbits(c, v->uv[1]));
    }
    put32(c, w, 0x6C008000u | (uint32_t)n << 16 | (uint32_t)(1 + 2 * n));
    for (int k = 0; k < n; k++)
        for (int i = 0; i < 4; i++)
            put32(c, w, fbits(c, verts[seq[k]].col[i]));
    if (kind == RIGID) {
        put32(c, w, 0x6C008000u | (uint32_t)n << 16 | (uint32_t)(1 + 4 * n));
        for (int k = 0; k < n; k++) {
            const PV *v = &verts[seq[k]];
            if (v->slot[0] < 0)
                fail(c, "a vertex of a part on one joint names none");
            put32(c, w, BONE0 + 4u * (uint32_t)v->slot[0]), put32(c, w, 0), put32(c, w, 0), put32(c, w, 0);
        }
    } else if (kind == BLEND) {
        put32(c, w, 0x6C008000u | (uint32_t)n << 16 | (uint32_t)(1 + 4 * n));
        for (int k = 0; k < n; k++) {
            const PV *v = &verts[seq[k]];
            if (v->slot[0] < 0)
                fail(c, "a vertex of a part on two joints names none");
            put32(c, w, BONE0 + 4u * (uint32_t)v->slot[0]), put32(c, w, BONE0 + 4u * (uint32_t)(v->slot[1] >= 0 ? v->slot[1] : v->slot[0]));
            put32(c, w, fbits(c, v->w[0])), put32(c, w, fbits(c, v->w[1]));
        }
    } else {
        put32(c, w, 0x6C008000u | (uint32_t)(2 * n) << 16 | (uint32_t)(1 + 4 * n));
        for (int k = 0; k < n; k++)
            for (int i = 0; i < verts[seq[k]].nslot; i++)
                put32(c, w, verts[seq[k]].slot[i] >= 0 ? BONE0 + 4u * (uint32_t)verts[seq[k]].slot[i] : 0);
        for (int k = 0; k < n; k++)
            for (int i = 0; i < verts[seq[k]].nslot; i++)
                put32(c, w, fbits(c, verts[seq[k]].w[i]));
    }
    if (keys)
        encode_keys(c, w, verts, seq, n, keys, colours, 0);
    put32(c, w, 0x17000000);
}

/* each VIF code of a part and where its data starts (vif_codes): the constants of its first register batch */
static int first_consts(Bytes geo, uint32_t consts[16])
{
    size_t i = 0;
    const size_t end = geo.n / 4;
    while (i < end) {
        const uint32_t code = rd32(geo.p + 4 * i);
        i++;
        const uint32_t cmd = code >> 24 & 0x7F, num = (code >> 16 & 0xFF) ? (code >> 16 & 0xFF) : 256;
        const size_t at = 4 * i;
        if (cmd == 0x6C && (code >> 16 & 0xFF) == 9) {
            if (at + 8 > geo.n || (rd32(geo.p + at + 4) == 0x4000 && at + 12 > geo.n))
                return -1;
            if (rd32(geo.p + at + 4) == 0x4000 && rd32(geo.p + at + 8) == 0x4000) {
                if (at + 16 * 5 + 64 > geo.n)
                    return -1;
                for (int k = 0; k < 16; k++)
                    consts[k] = rd32(geo.p + at + 16 * 5 + 4 * k);
                return 1;
            }
        }
        if (cmd >= 0x60) {
            const uint32_t vn = cmd >> 2 & 3, vl = cmd & 3;
            i += ((size_t)num * (vn == 3 && vl == 3 ? 2 : (4u >> vl) * (vn + 1)) + 3) / 4;
        } else if (cmd == 0x20) {
            i += 1;
        } else if (cmd == 0x30 || cmd == 0x31) {
            i += 4;
        } else if (cmd == 0x4A) {
            i += (size_t)num * 2;
        } else if (cmd == 0x50 || cmd == 0x51) {
            i += (size_t)((code & 0xFFFF) ? (code & 0xFFFF) : 65536) * 4;
        }
    }
    return 0;
}

static uint64_t area_of(uint64_t v, uint64_t base)
{
    const int pal = (v >> 20 & 63) == T8 || (v >> 20 & 63) == T4;
    return (v & ~(0x3FFFull | 0x3FFFull << 37)) | ((v & 0x3FFF) + base) | (pal ? (v >> 37 & 0x3FFF) + base : v >> 37 & 0x3FFF) << 37;
}

static void register_batch(C *c, Vec *w, uint64_t t0, uint64_t cl, Bytes disc_geo)
{
    uint32_t consts[16];
    const int have = first_consts(disc_geo, consts);
    if (have < 0)
        fail(c, "a part of the disc's model ends early");
    const uint64_t a = area_of(t0, AREA), b = area_of(t0, AREA - OTHER_AREA);
    const uint32_t head[22] = {0x01000101, 0x6C008000u | (have ? 9u : 5u) << 16, 0x8003, 0x4000, have ? 0x4000u : 0u, 0,
                               0x8002, 0x10000000, 0xE, 0, (uint32_t)cl, (uint32_t)(cl >> 32), 0x08, 0, (uint32_t)a, (uint32_t)(a >> 32), 0x06, 0,
                               (uint32_t)b, (uint32_t)(b >> 32), 0x06, 0};
    for (int k = 0; k < 22; k++)
        put32(c, w, head[k]);
    for (int k = 0; have && k < 16; k++)
        put32(c, w, consts[k]);
    put32(c, w, 0x17000000);
}

/* the normal of the triangle each vertex of a strip ends, turned as the strip turns (face_normals) */
static void face_normals(C *c, const double (*pos)[3], int n, double (*out)[3])
{
    double (*tmp)[3] = take(c, sizeof(double[3]) * (size_t)(n > 2 ? n : 1));
    int *has = take(c, sizeof(int) * (size_t)(n > 2 ? n : 1)), have_last = 0;
    double last[3] = {0, 0, 0};
    for (int k = 2; k < n; k++) {
        const double *a = pos[k - 2], *b = pos[k - 1], *cc = pos[k];
        const double e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {cc[0] - a[0], cc[1] - a[1], cc[2] - a[2]};
        double x[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        if (k % 2 == 0)
            x[0] = -x[0], x[1] = -x[1], x[2] = -x[2];
        if (x[0] != 0 || x[1] != 0 || x[2] != 0 || isnan(x[0]) || isnan(x[1]) || isnan(x[2]))
            memcpy(last, x, sizeof x), have_last = 1;
        has[k - 2] = have_last;
        memcpy(tmp[k - 2], last, sizeof last);
    }
    /* `x or first`: a list is true when it is there (None only before the first triangle with an area) */
    double first[3] = {0, 0, 0};
    for (int k = 0; k < n - 2; k++)
        if (has[k]) {
            memcpy(first, tmp[k], sizeof first);
            break;
        }
    for (int k = 0; k < n - 2; k++)
        if (!has[k])
            memcpy(tmp[k], first, sizeof first);
    const int lead = n < 2 ? n : 2;
    for (int k = 0; k < lead; k++)
        memcpy(out[k], n > 2 ? tmp[0] : first, sizeof first);
    for (int k = 0; k < n - 2; k++)
        memcpy(out[lead + k], tmp[k], sizeof first);
}

static int nearest_normal(C *c, const double nrm[3])
{
    const XsgGlbIn *in = c->in;
    if (!in->normals || in->nnormals <= 0)
        fail(c, "the program's table of normals is needed for this map's parts");
    int best = 0;
    double top = 0;
    for (int k = 0; k < in->nnormals; k++) {
        Sum d = {0};
        for (int i = 0; i < 3; i++)
            sum_add(&d, (double)in->normals[k][i] * nrm[i]);
        const double s = sum_of(&d);
        if (k == 0 || s > top)
            top = s, best = k;
    }
    return best;
}

static void encode0(C *c, Vec *w, const PV *verts, const int *seq, int n, const Layout *lay, int keys, int colours)
{
    put32(c, w, 0x01000101), put32(c, w, 0x6C008000u | (uint32_t)(1 + n) << 16), put32(c, w, (uint32_t)n | 0x8000);
    put32(c, w, lay->y0 ? 0 : (uint32_t)(n / 4 + 1)), put32(c, w, 0), put32(c, w, (uint32_t)keys);
    for (int k = 0; k < n; k++) {
        const PV *v = &verts[seq[k]];
        put32(c, w, fbits(c, v->pos[0])), put32(c, w, fbits(c, v->pos[1])), put32(c, w, fbits(c, v->pos[2])), put32(c, w, fbits(c, v->uv[0]));
    }
    if (lay->second == SECOND_COPY || lay->second == SECOND_INDEX) {
        put32(c, w, 0x60008000u | (uint32_t)n << 16 | (uint32_t)(1 + n));
        for (int k = 0; k < n; k++)
            put32(c, w, fbits(c, verts[seq[k]].uv[1]));
        if (lay->second == SECOND_INDEX) {
            put32(c, w, 0x20000000), put32(c, w, 0xC0C0C0C0), put32(c, w, 0x72008000u | (uint32_t)n << 16 | (uint32_t)(1 + n));
            uint8_t *nums = take(c, (size_t)n + 4);
            for (int k = 0; k < n; k++)
                nums[k] = (uint8_t)nearest_normal(c, verts[seq[k]].nrm);
            for (int k = 0; k < (n + 3) / 4; k++)
                put32(c, w, rd32(nums + 4 * k));
        }
    } else {
        put32(c, w, 0x6C008000u | (uint32_t)n << 16 | (uint32_t)(1 + n));
        for (int k = 0; k < n; k++) {
            const PV *v = &verts[seq[k]];
            const double zero[3] = {0, 0, 0}, *nrm = lay->second == SECOND_NORMAL ? v->nrm : zero;
            put32(c, w, fbits(c, nrm[0])), put32(c, w, fbits(c, nrm[1])), put32(c, w, fbits(c, nrm[2])), put32(c, w, fbits(c, v->uv[1]));
        }
    }
    if (lay->ints) {
        put32(c, w, 0x6E00C000u | (uint32_t)n << 16 | (uint32_t)(1 + 2 * n));
        for (int k = 0; k < n; k++) {
            uint32_t u = 0;
            for (int i = 0; i < 4; i++) {
                const double r = nearbyint(verts[seq[k]].col[i]);     /* (round(): halves to the even) */
                if (!isfinite(r))
                    fail(c, "a colour of the model is not a number");
                u |= (uint32_t)(r > 255 ? 255 : r < 0 ? 0 : r) << 8 * i;
            }
            put32(c, w, u);
        }
    } else {
        put32(c, w, 0x6C008000u | (uint32_t)n << 16 | (uint32_t)(1 + 2 * n));
        for (int k = 0; k < n; k++)
            for (int i = 0; i < 4; i++)
                put32(c, w, fbits(c, verts[seq[k]].col[i]));
    }
    if (lay->facing) {
        put32(c, w, 0x68008000u | (uint32_t)n << 16 | (uint32_t)(1 + 3 * n));
        double (*pos)[3] = take(c, sizeof(double[3]) * (size_t)n), (*fn)[3] = take(c, sizeof(double[3]) * (size_t)n);
        for (int k = 0; k < n; k++)
            memcpy(pos[k], verts[seq[k]].pos, sizeof pos[k]);
        face_normals(c, (const double(*)[3])pos, n, fn);
        for (int k = 0; k < n; k++)
            for (int i = 0; i < 3; i++)
                put32(c, w, fbits(c, fn[k][i]));
    }
    if (keys)
        encode_keys(c, w, verts, seq, n, keys, colours, 1);
    put32(c, w, 0x17000000);
}

/* ---- the .xtx's pictures (Uploads) ----------------------------------------------------------------------------- */

typedef struct {
    uint32_t wd, h, dbp;
    const uint8_t *data;
    size_t size;
    int tag;                    /* -1: none (Python's None) */
    uint64_t blocks[AREA_BLOCKS / 64];  /* those of the area it writes */
} Up;

typedef struct {
    Vec e;                      /* Up */
    uint64_t free[AREA_BLOCKS / 64];    /* the area's blocks new pictures may take */
    Vram vram;
} Uploads;

static uint32_t crc32_of(const char *s)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (; *s; s++) {
        crc ^= (uint8_t)(*s >= 'a' && *s <= 'z' ? *s - 32 : *s);
        for (int k = 0; k < 8; k++)
            crc = crc & 1 ? crc >> 1 ^ 0xEDB88320u : crc >> 1;
    }
    return ~crc;
}
static int name_tag(const char *name) { return (int)(crc32_of(name) & 0xFFFF); }

/* the .xtx's uploads, without those this tool put in for the models named */
static void uploads_read(C *c, Uploads *u, Bytes xtx, const char *const *models, int n)
{
    if (xtx.n < 3 || memcmp(xtx.p, "XTX", 3))
        return;
    const uint32_t count = u32at(c, xtx, 8), table = u32at(c, xtx, 12);
    if ((uint64_t)table + 20ull * count > xtx.n)
        fail(c, "the model's pictures (.xtx) are damaged");
    for (uint32_t k = 0; k < count; k++) {
        const uint8_t *r = xtx.p + table + 20 * k;
        const uint32_t wd = rd32(r), h = (uint32_t)(r[4] | r[5] << 8), dbp = rd32(r + 8), qw = rd32(r + 12), at = rd32(r + 16);
        const Bytes data = slice(xtx, at, (uint64_t)at + (uint64_t)qw * 16);
        int tag = -1, again = 0;
        if (u32at(c, data, 0) == SIGN_TAG)
            tag = (int)u32at(c, data, 4);
        for (int i = 0; i < n; i++)
            again |= tag == name_tag(models[i]);
        if (again)
            continue;
        Up *e = PUSH(c, &u->e, Up);
        e->wd = wd, e->h = h, e->dbp = dbp, e->data = data.p, e->size = data.n, e->tag = tag;
    }
}

static void uploads_init(C *c, Uploads *u, Bytes xtx, const char *model)
{
    memset(u, 0, sizeof *u);
    vram_init(c, &u->vram);
    uploads_read(c, u, xtx, &model, 1);
    for (size_t k = 0; k < u->e.n; k++) {
        Up *e = &AT(u->e, Up, k);
        const uint32_t w = e->wd & 0xFFFF, bw = e->wd == w ? (w + 63) >> 6 : e->wd >> 16;
        if (e->size < 32 || (e->size - 32) / 4 / (w ? w : 1) < e->h)
            fail(c, "the model's pictures (.xtx) are damaged");
        upload32(c, &u->vram, e->data + 32, e->dbp >> 6, bw, w, e->h);
        int hi;
        for (uint32_t y = 0; y < e->h; y += 8)
            for (uint32_t x = 0; x < w; x += 8) {
                const uint32_t b = address(c, e->dbp >> 6, bw, x, y, CT32, &hi) >> 8;
                if (b < AREA_BLOCKS)
                    set_block(e->blocks, b);
            }
    }
}

static int count_bits(const uint64_t *v)
{
    int n = 0;
    for (uint32_t b = 0; b < AREA_BLOCKS; b++)
        n += v[b / 64] >> (b % 64) & 1;
    return n;
}

/* room where no picture still in use lies (needed): the tool's uploads come after the disc's, so they overwrite what the
 * disc's put there; a disc upload left with nothing read is taken out.  Another model's pictures this tool put in stay */
static void uploads_release(C *c, Uploads *u, const uint64_t *needed)
{
    uint64_t fr[AREA_BLOCKS / 64], more[AREA_BLOCKS / 64];
    int any = 0;
    for (uint32_t i = 0; i < AREA_BLOCKS / 64; i++) {
        fr[i] = ~needed[i];
        for (size_t k = 0; k < u->e.n; k++)
            if (AT(u->e, Up, k).tag >= 0)
                fr[i] &= ~AT(u->e, Up, k).blocks[i];
        more[i] = fr[i] & ~u->free[i];
        any |= more[i] != 0;
    }
    if (!any)
        return;
    size_t kept = 0;
    for (size_t k = 0; k < u->e.n; k++) {
        const Up *e = &AT(u->e, Up, k);
        int reads = 0;
        for (uint32_t i = 0; i < AREA_BLOCKS / 64; i++)
            reads |= (e->blocks[i] & needed[i]) != 0;
        if (e->tag >= 0 || reads)
            AT(u->e, Up, kept++) = *e;
    }
    char left[80] = "";
    if (kept != u->e.n)
        snprintf(left, sizeof left, "; %d of the disc's uploads are left out", (int)(u->e.n - kept));
    say(c, "%d KB of the texture area that neither this model nor its faces read any more are used for new pictures%s", count_bits(more) / 4, left);
    u->e.n = kept;
    memcpy(u->free, fr, sizeof fr);
}

/* the first block a w x h CT32 picture fits at, or -1 */
static int place(uint64_t *free, uint32_t w, uint32_t h)
{
    const uint32_t bw = (w + 63) / 64;
    uint16_t at[AREA_BLOCKS];   /* its blocks, from its first */
    uint32_t n = 0, last = 0;
    if (w * h / 64 > AREA_BLOCKS)
        return -1;
    for (uint32_t y = 0; y < h; y += 8)
        for (uint32_t x = 0; x < w; x += 8) {
            const uint32_t b = 32 * (y / 32 * bw + x / 64) + BLOCK32[y % 32 / 8][x % 64 / 8];
            at[n++] = (uint16_t)b;
            if (b > last)
                last = b;
        }
    for (uint32_t p = 0; p + last < AREA_BLOCKS; p++) {
        uint32_t k = 0;
        while (k < n && free[(p + at[k]) / 64] >> ((p + at[k]) % 64) & 1)
            k++;
        if (k < n)
            continue;
        for (k = 0; k < n; k++)
            free[(p + at[k]) / 64] &= ~(1ull << ((p + at[k]) % 64));
        return (int)p;
    }
    return -1;
}

static void uploads_add(C *c, Uploads *u, const char *model, int dbp, uint32_t w, uint32_t h, const uint8_t *rgba)
{
    const uint32_t qw = w * h / 4;
    const size_t n = 32 + 4 * (size_t)w * h;
    uint8_t *d = take(c, n);
    wr32(d, SIGN_TAG), wr32(d + 4, (uint32_t)name_tag(model)), wr32(d + 8, 0), wr32(d + 12, 0x50000000u | (qw + 1));
    wr64(d + 16, (uint64_t)qw | 1ull << 15 | 2ull << 58), wr64(d + 24, 0);
    memcpy(d + 32, rgba, 4 * (size_t)w * h);
    const uint32_t bw = (w + 63) / 64 ? (w + 63) / 64 : 1;
    Up *e = PUSH(c, &u->e, Up);
    e->wd = w | bw << 16, e->h = h, e->dbp = (uint32_t)dbp << 6, e->data = d, e->size = n, e->tag = name_tag(model);
}

/* the .xtx (Uploads.write), as Split.file() has it: the disc's uploads, then each model's, by the models' tags */
static void uploads_write(C *c, Uploads *u, size_t room, uint8_t **out, size_t *out_n)
{
    for (size_t k = 1; k < u->e.n; k++)
        for (size_t i = k; i > 0 && AT(u->e, Up, i).tag < AT(u->e, Up, i - 1).tag; i--) {
            const Up t = AT(u->e, Up, i);
            AT(u->e, Up, i) = AT(u->e, Up, i - 1), AT(u->e, Up, i - 1) = t;
        }
    const size_t table = 16, ne = u->e.n, at = (table + 20 * ne + 15) & ~(size_t)15;
    size_t body = 0;
    for (size_t k = 0; k < ne; k++) {
        const Up *e = &AT(u->e, Up, k);
        if (e->h > 0xFFFF)
            fail(c, "a picture too tall for the .xtx");
        body += (e->size + 15) & ~(size_t)15;
    }
    const int one = at + body <= room;
    const size_t total = at + body + (one ? 0 : 4 * ne + 16);
    uint8_t *o = malloc(total ? total : 1);
    if (!o)
        fail(c, "out of memory");
    memset(o, 0, total);
    size_t b = 0;
    for (size_t k = 0; k < ne; k++) {
        const Up *e = &AT(u->e, Up, k);
        uint8_t *r = o + table + 20 * k;
        wr32(r, e->wd), r[4] = (uint8_t)e->h, r[5] = (uint8_t)(e->h >> 8), r[6] = r[7] = 0;
        wr32(r + 8, e->dbp), wr32(r + 12, (uint32_t)(e->size / 16)), wr32(r + 16, (uint32_t)(at + b));
        memcpy(o + at + b, e->data, e->size);
        b += (e->size + 15) & ~(size_t)15;
    }
    wr32(o, 0x585458), wr32(o + 4, (uint32_t)(one ? at + body : at)), wr32(o + 8, (uint32_t)ne), wr32(o + 12, (uint32_t)table);
    if (!one) {
        uint8_t *f = o + at + body;
        for (size_t k = 0; k < ne; k++)
            wr32(f + 4 * k, (uint32_t)(table + 20 * k + 16));
        wr32(f + 4 * ne, (uint32_t)at), wr32(f + 4 * ne + 4, (uint32_t)ne);
        memcpy(f + 4 * ne + 8, "XSGRELOC", 8);
    }
    *out = o, *out_n = total;
}

static int pow2(int x, int most)
{
    const double l = log2(x > 1 ? x : 1);
    const double r = nearbyint(l);
    int v = 1 << (int)(r > 30 ? 30 : r);
    if (v < 8)
        v = 8;
    return v > most ? most : v;
}

/* a picture at another size: the average of the pixels each new one covers (or the nearest, larger) */
static uint8_t *resize(C *c, int w, int h, const uint8_t *rgba, int nw, int nh, int keep)
{
    uint8_t *out = keep ? malloc(4 * (size_t)nw * nh) : take(c, 4 * (size_t)nw * nh);
    if (!out)
        fail(c, "out of memory");
    if (nw == w && nh == h) {
        memcpy(out, rgba, 4 * (size_t)w * h);
        return out;
    }
    for (int y = 0; y < nh; y++) {
        const int y0 = (int)((int64_t)y * h / nh), y1a = (int)((int64_t)(y + 1) * h / nh), y1 = y1a > y0 + 1 ? y1a : y0 + 1;
        for (int x = 0; x < nw; x++) {
            const int x0 = (int)((int64_t)x * w / nw), x1a = (int)((int64_t)(x + 1) * w / nw), x1 = x1a > x0 + 1 ? x1a : x0 + 1;
            uint64_t s[4] = {0, 0, 0, 0};
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++)
                    for (int k = 0; k < 4; k++)
                        s[k] += rgba[4 * ((size_t)yy * w + xx) + k];
            const uint64_t n = (uint64_t)(y1 - y0) * (uint64_t)(x1 - x0);
            for (int k = 0; k < 4; k++)
                out[4 * ((size_t)y * nw + x) + k] = (uint8_t)((s[k] + n / 2) / n);
        }
    }
    return out;
}

uint64_t xsg_glb_texture_key(const uint8_t *rgba, int w, int h)
{
    const uint64_t K = 0x9e3779b97f4a7c15ull;
    uint64_t x = ((uint64_t)(uint32_t)w << 32 | (uint32_t)h) ^ K;
    const size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; i < n; i += 2) {
        const uint64_t v = rd32(rgba + 4 * i) | (i + 1 < n ? (uint64_t)rd32(rgba + 4 * (i + 1)) << 32 : 0);
        x = (x ^ v) * K, x ^= x >> 32;
    }
    return x;
}

/* ---- the import (import_model) --------------------------------------------------------------------------------- */

/* a vertex of the file as the import makes it: up to four joints of the game and their weights; its shape keys (the
 * file's morph targets, Shape): the place, normal and colour each makes of it */
typedef struct { double pos[3], nrm[3], uv[2], col[4]; int nj, j[4]; double w[4]; int nshp; const Shape *shp; } V;

enum { KEEP = 1, NEW = 2 };
typedef struct {
    int kind;
    uint64_t t0, cl;
    int w, h, ru, rv, nw, nh, spot;     /* a new one's: the file's size, whether it repeats, the size and place it gets */
    uint8_t *rgba;
    Bytes png;
    const char *name;
    J *mat;                     /* its material, for the normals and metal and roughness beside it */
    int64_t from[3];            /* the file's picture, normals, metal and roughness it is made of; -1: none */
    const uint8_t *px;          /* a new one's small copy */
} Picture;

typedef struct { int tb, mi; const char *label; Vec tris; /* Tri, of all the file's vertices */ } Group;
typedef struct { const Picture *pic; const Tri *tris; size_t n; } Section;
typedef struct { int base; Section *sec; int nsec; int *js; int njs; } Part;

static char *copy_str(C *c, const char *s)
{
    const size_t n = strlen(s);
    char *o = take(c, n + 1);
    memcpy(o, s, n + 1);
    return o;
}
static char *print_str(C *c, const char *fmt, long long v)
{
    char *o = take(c, 48);
    snprintf(o, 48, fmt, v);
    return o;
}

/* Python's re.match(r"PREFIX(\d+)SUFFIX", s), with `$` after it when whole: the number, -1 when it does not match,
 * -2 when it is too big to be a part's or joint's */
static long long match_num(const char *s, const char *prefix, const char *suffix, int whole)
{
    const size_t np = strlen(prefix), ns = strlen(suffix);
    if (strncmp(s, prefix, np))
        return -1;
    s += np;
    long long v = 0;
    int digits = 0, big = 0;
    for (; *s >= '0' && *s <= '9'; s++, digits++)
        if (!big && (v = v * 10 + (*s - '0')) > 100000000)
            big = 1;
    if (!digits || strncmp(s, suffix, ns))
        return -1;
    if (whole && s[ns] && !(s[ns] == '\n' && !s[ns + 1]))
        return -1;
    return big ? -2 : v;
}

/* a material's name without Blender's ".001" (re.sub(r"\.\d+$", "", name)) */
static char *base_name(C *c, const char *s)
{
    char *o = copy_str(c, s), *dot = strrchr(o, '.');
    if (dot && dot[1]) {
        const char *p = dot + 1;
        while (*p >= '0' && *p <= '9')
            p++;
        if (!*p)
            *dot = 0;
    }
    return o;
}
static int hexn(const char *s, int n, uint64_t *v)
{
    *v = 0;
    for (int k = 0; k < n; k++) {
        const char ch = s[k];
        const int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
        if (d < 0)
            return 0;
        *v = *v << 4 | (uint64_t)d;
    }
    return 1;
}
/* "t<TEX0: 16 hex>_<CLAMP: 11 hex>", what the export names a material after (texture_key) */
static int texture_name(const char *s, uint64_t *t0, uint64_t *cl)
{
    const size_t n = strlen(s);
    if (s[0] != 't' || !(n == 29 || (n == 30 && s[29] == '\n')) || s[17] != '_')
        return 0;
    return hexn(s + 1, 16, t0) && hexn(s + 18, 11, cl);
}
static int same_key(uint64_t t0a, uint64_t cla, uint64_t t0b, uint64_t clb)
{
    return (t0a & KEEP_BITS) == (t0b & KEEP_BITS) && (cla & CLAMP_BITS) == (clb & CLAMP_BITS);
}

/* the nearest of the model's joints at or above node i: -1 for none */
static int game_joint(C *c, const Gl *g, const int *joint_of, int i)
{
    for (int steps = 0; i >= 0 && joint_of[i] < 0; steps++) {
        if (steps > g->nnodes)
            fail(c, "the file's nodes are their own parents");
        i = g->parent[i];
    }
    return i >= 0 ? joint_of[i] : -1;
}

/* the picture a TEX0 and CLAMP show as the export writes it (picture): alpha 0..255 */
static uint8_t *disc_picture(C *c, const Vram *v, uint64_t t0, uint64_t cl, int *w, int *h)
{
    const Tex0 t = tex0_of(t0);
    const Window wi = window_of(t, cl);
    uint8_t *px = vram_picture(c, v, t, wi);
    for (size_t i = 3; i < 4 * (size_t)wi.w * wi.h; i += 4)
        px[i] = t.tcc ? (uint8_t)(px[i] * 2 > 255 ? 255 : px[i] * 2) : 255;
    *w = (int)wi.w, *h = (int)wi.h;
    return px;
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static int cmp_int(const void *a, const void *b) { return *(const int *)a < *(const int *)b ? -1 : *(const int *)a > *(const int *)b; }

typedef struct { int mi, area; } Order;
static int cmp_order(const void *a, const void *b)
{
    const Order *x = a, *y = b;
    return x->area != y->area ? (x->area > y->area ? -1 : 1) : (x->mi > y->mi) - (x->mi < y->mi);
}

/* a row of an accessor */
static const double *row(C *c, const Acc *a, int64_t k, const char *what)
{
    if (k < 0 || k >= a->count)
        fail(c, "the file names an item (%s of vertex %lld) it does not have", what, (long long)k);
    return a->v + k * a->width;
}

/* each triangle of a primitive's indices (triangles) */
static Vec triangles(C *c, int64_t mode, const int64_t *idx, int64_t n)
{
    Vec t = {0};
    if (mode == 4)
        for (int64_t k = 0; k + 2 < n; k += 3) {
            Tri *x = PUSH(c, &t, Tri);
            x->v[0] = (int)idx[k], x->v[1] = (int)idx[k + 1], x->v[2] = (int)idx[k + 2];
        }
    else if (mode == 5)
        for (int64_t k = 0; k + 2 < n; k++) {
            Tri *x = PUSH(c, &t, Tri);
            x->v[0] = (int)idx[k % 2 ? k + 1 : k], x->v[1] = (int)idx[k % 2 ? k : k + 1], x->v[2] = (int)idx[k + 2];
        }
    else if (mode == 6)
        for (int64_t k = 1; k + 1 < n; k++) {
            Tri *x = PUSH(c, &t, Tri);
            x->v[0] = (int)idx[0], x->v[1] = (int)idx[k], x->v[2] = (int)idx[k + 1];
        }
    return t;
}

typedef struct {
    const XsgGlbIn *in;
    XsgGlbOut *out;
    Model m;
    Gl g;
    Uploads up;
    Vec verts;                  /* V: all the file's vertices that are used */
    Vec groups;                 /* Group */
    Part **first;               /* the part written in each of the disc's places, NULL: none */
    Vec extra;                  /* Part *: the parts after them */
    int tri_total;
    int news;
} Imp;

static XsgGlbPicture *out_picture(C *c, Imp *im)
{
    XsgGlbOut *o = im->out;
    XsgGlbPicture *all = realloc(o->pictures, sizeof *all * (size_t)(o->npictures + 1));
    if (!all)
        fail(c, "out of memory");
    o->pictures = all;
    XsgGlbPicture *q = &all[o->npictures++];
    memset(q, 0, sizeof *q);
    return q;
}

/* the picture a texture reference (`ref`: normalTexture ...) names */
static Bytes texture_png(C *c, Gl *g, J *ref, const char *what, int *image)
{
    J *t = jobj(c, item(c, g->textures, jneed(c, jobj(c, ref, what), "index"), "texture"), "a texture");
    if (image)
        *image = (int)jint(c, jget(t, "source"), -1, "a texture's source");
    return gl_image_bytes(c, g, jneed(c, t, "source"));
}

/* The kind of surface the material says it is (its custom property xsg_surface): 0 none of them */
enum { S_PLAIN, S_HAIR, S_SKIN, S_CLOTH, S_EYE };
static const char *const surface_names[] = {"plain", "hair", "skin", "cloth", "eye"};
static int surface_kind(C *c, J *mat, const char *name)
{
    const J *ex = jget(mat, "extras"), *v = ex && ex->t == J_OBJ ? jget(ex, "xsg_surface") : NULL;
    if (!v)
        return S_PLAIN;
    const char *s = jstr(c, v, "", "xsg_surface");
    for (int k = S_HAIR; k <= S_EYE; k++)
        if (!strcmp(s, surface_names[k]))
            return k;
    say(c, "%s: xsg_surface \"%.20s\" is none of hair, skin, cloth, eye: drawn as metal and roughness say", name, s);
    return S_PLAIN;
}

/* What the engine has to know of the material beyond its maps: its kind, whether the map's red is occlusion, a cloth's sheen
 * (KHR_materials_sheen; of a sheen picture the mean), and roughness and metal where no map says them */
static void surface_out(C *c, Imp *im, J *mat, int kind, int occluded, int mapped, uint64_t key, const char *name)
{
    if (kind == S_PLAIN && !occluded)
        return;
    XsgGlbPicture *q = out_picture(c, im);
    q->key = key, q->map = 3;
    snprintf(q->name, sizeof q->name, "%s", name);
    size_t n = (size_t)snprintf(q->surface, sizeof q->surface, "kind %s\nocclusion %d\n", surface_names[kind], occluded);
    J *const pbr = jget(mat, "pbrMetallicRoughness"), *const rf = pbr ? jget(pbr, "roughnessFactor") : NULL;
    if (!mapped && rf)
        n += (size_t)snprintf(q->surface + n, sizeof q->surface - n, "roughness %.3f\n", jnum(c, rf, "roughnessFactor"));
    J *const ext = jget(mat, "extensions"), *const sheen = ext && ext->t == J_OBJ ? jget(ext, "KHR_materials_sheen") : NULL;
    if (kind != S_CLOTH || !sheen)
        return;
    jobj(c, sheen, "KHR_materials_sheen");
    double rgb[3] = {0, 0, 0};
    J *const f = jget(sheen, "sheenColorFactor"), *const tex = jget(sheen, "sheenColorTexture"), *const r = jget(sheen, "sheenRoughnessFactor");
    if (f && jarr(c, f, "sheenColorFactor")->n >= 3)
        for (int e = 0; e < 3; e++)
            rgb[e] = jnum(c, f->items[e], "sheenColorFactor");
    if (jtrue(tex)) {
        Pic pic = png_read(c, texture_png(c, &im->g, tex, "sheenColorTexture", NULL));
        const size_t all = (size_t)pic.w * (size_t)pic.h;
        double sum[3] = {0, 0, 0};
        for (size_t i = 0; i < all; i++)
            for (int e = 0; e < 3; e++)
                sum[e] += pow(pic.rgba[4 * i + e] / 255.0, 2.2);        /* (sRGB; the factor is linear) */
        for (int e = 0; e < 3 && all; e++)
            rgb[e] *= sum[e] / (double)all;
        pic_free(c, &pic);
    }
    snprintf(q->surface + n, sizeof q->surface - n, "sheen %.3f %.3f %.3f %.3f\n", rgb[0], rgb[1], rgb[2], r ? jnum(c, r, "sheenRoughnessFactor") : 0.0);
}

/* The material's normals and metal and roughness, for the new engine beside the picture of w x h whose key they take: each
 * at its own size in the shape of that picture (up to SIDE_MAX), with the material's factors laid in, so that the engine reads
 * the file alone.  Only the new engine draws them; the .xtx has no place for them.  An occlusion picture of its own goes into
 * the red of metal and roughness; what is no plain surface has occlusion there anyway, and in blue no metal but its own
 * value (NEXTGEN's contract: MODS.md "hair, skin, cloth and eyes"), which metallicFactor does not touch. */
static void maps_out(C *c, Imp *im, J *mat, uint64_t key, int w, int h, const char *name)
{
    Gl *g = &im->g;
    J *pbr = jget(mat, "pbrMetallicRoughness");
    if (pbr)
        jobj(c, pbr, "pbrMetallicRoughness");
    J *const of[2] = {jget(mat, "normalTexture"), pbr ? jget(pbr, "metallicRoughnessTexture") : NULL};
    J *const occ = jtrue(jget(mat, "occlusionTexture")) ? jget(mat, "occlusionTexture") : NULL;
    const int kind = surface_kind(c, mat, name), mapped = jtrue(of[1]);
    const J *const st = occ ? jget(occ, "strength") : NULL;
    const double strength = st ? jnum(c, st, "an occlusion texture's strength") : 1.0;
    surface_out(c, im, mat, kind, occ || (kind && mapped), mapped, key, name);
    for (int m = 0; m < 2; m++) {
        if (!jtrue(of[m]) && !(m && occ))
            continue;
        const int alone = !jtrue(of[m]);        /* occlusion without metal and roughness: matte, or what the factors say */
        int img = -1, occ_img = -1;
        const Bytes occ_png = m && occ ? texture_png(c, g, occ, "occlusionTexture", &occ_img) : (Bytes){0};
        const Bytes png = alone ? occ_png : texture_png(c, g, of[m], m ? "metallicRoughnessTexture" : "normalTexture", &img);
        Pic pic = png_read(c, png);
        int k = 0;
        while ((w << k) < pic.w && (w << (k + 1)) <= SIDE_MAX && (h << (k + 1)) <= SIDE_MAX)
            k++;
        XsgGlbPicture *q = out_picture(c, im);
        q->key = key, q->map = m + 1, q->w = w << k, q->h = h << k;
        snprintf(q->name, sizeof q->name, "%s", name);
        const J *sc = m ? NULL : jget(of[m], "scale"), *rf = m ? jget(pbr, "roughnessFactor") : NULL, *mf = m ? jget(pbr, "metallicFactor") : NULL;
        const double scale = sc ? jnum(c, sc, "a normal texture's scale") : 1.0;
        const double kr = rf ? jnum(c, rf, "roughnessFactor") : 1.0, km = mf && (kind == S_PLAIN || kind == S_CLOTH) ? jnum(c, mf, "metallicFactor") : 1.0;
        const int red = m && occ && (alone || img != occ_img || strength != 1.0);
        if (q->w == pic.w && q->h == pic.h && scale == 1.0 && kr == 1.0 && km == 1.0 && !red) {
            q->png = png.p, q->png_size = png.n;        /* nothing to change: the file's own */
            pic_free(c, &pic);
            continue;
        }
        q->rgba = resize(c, pic.w, pic.h, pic.rgba, q->w, q->h, 1);
        pic_free(c, &pic);
        const size_t n = (size_t)q->w * q->h;
        if (m == 0) {
            for (size_t i = 0; scale != 1.0 && i < n; i++) {
                uint8_t *v = q->rgba + 4 * i;
                const double x = (v[0] / 255.0 * 2 - 1) * scale, y = (v[1] / 255.0 * 2 - 1) * scale, z = v[2] / 255.0 * 2 - 1;
                const double l = sqrt(x * x + y * y + z * z);
                if (l > 1e-9)
                    for (int e = 0; e < 3; e++)
                        v[e] = (uint8_t)lrint(((e == 0 ? x : e == 1 ? y : z) / l * 0.5 + 0.5) * 255.0);
            }
        } else {
            for (size_t i = 0; (kr != 1.0 || km != 1.0) && i < n; i++) {
                uint8_t *v = q->rgba + 4 * i;
                const double r = v[1] * kr, mm = v[2] * km;
                v[1] = (uint8_t)(r > 255 ? 255 : r < 0 ? 0 : lrint(r)), v[2] = (uint8_t)(mm > 255 ? 255 : mm < 0 ? 0 : lrint(mm));
            }
            if (red) {
                Pic op = png_read(c, occ_png);
                uint8_t *o = resize(c, op.w, op.h, op.rgba, q->w, q->h, 1);
                pic_free(c, &op);
                const double rough = kind && rf ? jnum(c, rf, "roughnessFactor") * 255 : 255;
                for (size_t i = 0; i < n; i++) {
                    uint8_t *v = q->rgba + 4 * i;
                    const double r = 255 + strength * (o[4 * i] - 255.0);
                    v[0] = (uint8_t)(r > 255 ? 255 : r < 0 ? 0 : lrint(r));
                    if (alone)
                        v[1] = (uint8_t)(rough > 255 ? 255 : rough < 0 ? 0 : lrint(rough)), v[2] = 0;
                }
                free(o);
            }
        }
    }
}

static void picture_out(C *c, Imp *im, const Picture *p, const uint8_t *px)
{
    const uint64_t key = xsg_glb_texture_key(px, p->nw, p->nh);
    maps_out(c, im, p->mat, key, p->nw, p->nh, p->name);
    /* the new engine's picture: the file's own at its size, as large as the small one's shape allows up to SIDE_MAX */
    int k = 0;
    const int W = pow2(p->w, SIDE_MAX), H = pow2(p->h, SIDE_MAX);
    while ((p->nw << k) < W || (p->nh << k) < H)
        k++;
    while (k > 0 && ((p->nw << k) > SIDE_MAX || (p->nh << k) > SIDE_MAX))
        k--;
    if (!k)
        return;
    XsgGlbPicture *q = out_picture(c, im);
    q->key = key;
    q->w = p->nw << k, q->h = p->nh << k;
    snprintf(q->name, sizeof q->name, "%s", p->name);
    if (q->w == p->w && q->h == p->h)
        q->png = p->png.p, q->png_size = p->png.n;
    else
        q->rgba = resize(c, p->w, p->h, p->rgba, q->w, q->h, 1);
}

/* the normals, metal and roughness of the disc's pictures a face keeps, by their keys on the other bodies it is shown on:
 * a body's .xtx may hold the same picture a little different */
static void maps_on_bodies(C *c, Imp *im, Picture **pictures, int nmat)
{
    for (int b = 0; b < im->in->nbodies; b++) {
        Uploads u;
        u.vram.mem = NULL;
        for (int mi = 0; mi < nmat; mi++) {
            const Picture *p = pictures[mi];
            if (!p || p->kind != KEEP || !p->mat || (p->from[1] < 0 && p->from[2] < 0))
                continue;
            if (!u.vram.mem)
                uploads_init(c, &u, (Bytes){im->in->bodies[b].xtx, im->in->bodies[b].size}, im->in->name);
            const Tex0 t = tex0_of(p->t0);
            const Window wi = window_of(t, p->cl);
            uint8_t *px = vram_picture(c, &u.vram, t, wi);
            const uint64_t key = xsg_glb_texture_key(px, (int)wi.w, (int)wi.h);
            give_back(c, px, 4 * (size_t)wi.w * wi.h);
            int had = 0;
            for (int k = 0; k < im->out->npictures && !had; k++)
                had = im->out->pictures[k].key == key && im->out->pictures[k].map;
            if (!had)
                maps_out(c, im, p->mat, key, (int)wi.w, (int)wi.h, p->name);
        }
        if (u.vram.mem)
            give_back(c, u.vram.mem, 4u << 20);
    }
}

/* 1 when an earlier new picture of the model has the same small copy but is another picture, or has other normals */
static int taken_copy(Picture *const *pictures, int mi, const uint8_t *px)
{
    const Picture *p = pictures[mi];
    for (int k = 0; k < mi; k++) {
        const Picture *q = pictures[k];
        if (q && q->px && q->nw == p->nw && q->nh == p->nh && memcmp(q->from, p->from, sizeof p->from) &&
            !memcmp(q->px, px, 4 * (size_t)p->nw * p->nh))
            return 1;
    }
    return 0;
}

/* the pictures of the materials: kept where one is the disc's own, else new ones in free room of the texture area */
static Picture **import_pictures(C *c, Imp *im)
{
    const XsgGlbIn *in = im->in;
    Gl *g = &im->g;
    J *mats = jget(g->doc, "materials");
    if (mats)
        jarr(c, mats, "materials");
    const int nmat = jlen(mats);
    char *used = take(c, (size_t)nmat + 1);
    for (int ni = 0; ni < g->nnodes; ni++) {
        J *nd = g->nodes->items[ni];
        if (!jhas(nd, "mesh"))
            continue;
        J *mesh = jobj(c, item(c, g->meshes, jget(nd, "mesh"), "mesh"), "a mesh");
        J *prims = jarr(c, jneed(c, mesh, "primitives"), "a mesh's primitives");
        for (int k = 0; k < prims->n; k++) {
            const J *mt = jget(jobj(c, prims->items[k], "a primitive"), "material");
            if (mt && mt->t == J_NUM && mt->isint && !mt->big && mt->i >= 0 && mt->i < nmat)
                used[mt->i] = 1;
        }
    }
    Picture **pictures = take(c, sizeof *pictures * ((size_t)nmat + 1));
    uint64_t own_reads[AREA_BLOCKS / 64] = {0};
    if (in->room_only)
        model_reads(c, &im->m, own_reads);
    for (int mi = 0; mi < nmat; mi++) {
        J *mat = jobj(c, mats->items[mi], "a material");
        J *pbr = jget(mat, "pbrMetallicRoughness");
        J *tex = pbr ? jget(jobj(c, pbr, "pbrMetallicRoughness"), "baseColorTexture") : NULL;
        const char *key = base_name(c, jstr(c, jget(mat, "name"), "", "a material's name"));
        uint64_t t0, cl;
        if (!used[mi] || !jtrue(tex)) {
            if (texture_name(key, &t0, &cl) && !t0 && !jtrue(tex)) {
                Picture *p = take(c, sizeof *p);
                p->kind = KEEP, p->cl = cl;
                pictures[mi] = p;
            }
            continue;
        }
        J *t = jobj(c, item(c, g->textures, jneed(c, jobj(c, tex, "baseColorTexture"), "index"), "texture"), "a texture");
        const Bytes png = gl_image_bytes(c, g, jneed(c, t, "source"));
        Pic pic = png_read(c, png);
        Picture *p = take(c, sizeof *p);
        pictures[mi] = p;
        p->mat = mat;
        J *const map[2] = {jget(mat, "normalTexture"), jget(pbr, "metallicRoughnessTexture")};
        p->from[0] = jneed(c, t, "source")->i, p->from[1] = p->from[2] = -1;
        for (int k = 0; k < 2; k++)
            if (jtrue(map[k]))
                p->from[1 + k] = jneed(c, jobj(c, map[k], "a material's map"), "index")->i;
        uint64_t reads[AREA_BLOCKS / 64] = {0};
        int ours = texture_name(key, &t0, &cl);
        if (ours && in->room_only) {    /* a face's own are on every body it is shown on, no others */
            footprint(c, t0, cl, reads);
            for (uint32_t k = 0; k < AREA_BLOCKS / 64; k++)
                ours &= !(reads[k] & ~own_reads[k]);
        }
        if (ours) {
            int ow, oh;
            const uint8_t *own = disc_picture(c, &im->up.vram, t0, cl, &ow, &oh);
            if (ow == pic.w && oh == pic.h && !memcmp(own, pic.rgba, 4 * (size_t)ow * oh)) {
                p->kind = KEEP, p->t0 = t0, p->cl = cl, p->name = key;
                pic_free(c, &pic);
                /* the disc's picture, by the key the engine gives its texels (vram_picture: alpha 0x80 = 1.0) */
                const Tex0 t = tex0_of(t0);
                const Window wi = window_of(t, cl);
                maps_out(c, im, mat, xsg_glb_texture_key(vram_picture(c, &im->up.vram, t, wi), (int)wi.w, (int)wi.h), (int)wi.w, (int)wi.h, key);
                continue;
            }
        }
        J *smp = NULL;
        if (jhas(t, "sampler"))
            smp = jobj(c, item(c, g->samplers, jget(t, "sampler"), "sampler"), "a sampler");
        const J *ws = jget(smp, "wrapS"), *wt = jget(smp, "wrapT");
        p->kind = NEW, p->w = pic.w, p->h = pic.h, p->png = png;
        pic_free(c, &pic);      /* (unpacked again when its turn comes, below) */
        p->ru = !(ws && ws->t == J_NUM && ws->num == 33071), p->rv = !(wt && wt->t == J_NUM && wt->num == 33071);
        p->name = jhas(mat, "name") ? jstr(c, jget(mat, "name"), "", "a material's name") : print_str(c, "material %lld", (long long)mi);
    }
    maps_on_bodies(c, im, pictures, nmat);

    Order *order = take(c, sizeof *order * ((size_t)nmat + 1));
    int nnew = 0;
    for (int mi = 0; mi < nmat; mi++)
        if (pictures[mi] && pictures[mi]->kind == NEW)
            pictures[mi]->nw = pow2(pictures[mi]->w, 512), pictures[mi]->nh = pow2(pictures[mi]->h, 512), nnew++;
    im->news = nnew;
    if (!nnew)
        return pictures;
    if (!in->others && !in->room_only)
        fail(c, "the game loads no pictures with this model, so its materials can have none");
    /* the blocks still read: the disc's pictures this model keeps, and what the others need (a body: its faces) */
    uint64_t needed[AREA_BLOCKS / 64] = {0};
    for (int mi = 0; mi < nmat; mi++)
        if (pictures[mi] && pictures[mi]->kind == KEEP && pictures[mi]->t0)
            footprint(c, pictures[mi]->t0, pictures[mi]->cl, needed);
    for (uint32_t k = 0; k < AREA_BLOCKS / 64; k++) {
        needed[k] |= in->room_only ? 0 : in->others[k];
        im->up.free[k] = (in->room_only ? in->room_only[k] : ~im->up.vram.used[k]) & ~needed[k];
    }
    if (in->room_only)          /* (a face's go into the .xtx of each body it is shown on: xsg_glb_join) */
        im->up.e.n = 0;
    int may_release = !in->room_only;
    uint64_t trial[AREA_BLOCKS / 64];
    for (;;) {
        memcpy(trial, im->up.free, sizeof trial);
        int n = 0, ok = 1;
        for (int mi = 0; mi < nmat; mi++)
            if (pictures[mi] && pictures[mi]->kind == NEW)
                order[n].mi = mi, order[n].area = pictures[mi]->nw * pictures[mi]->nh, n++;
        qsort(order, (size_t)n, sizeof *order, cmp_order);
        for (int k = 0; k < n && ok; k++) {
            Picture *p = pictures[order[k].mi];
            p->spot = place(trial, (uint32_t)p->nw, (uint32_t)p->nh);
            ok = p->spot >= 0;
        }
        if (ok)
            break;
        if (may_release) {      /* once, before any picture is made smaller: the disc's no longer read */
            uploads_release(c, &im->up, needed);
            may_release = 0;
            continue;
        }
        Picture *big = NULL;
        for (int mi = 0; mi < nmat; mi++)
            if (pictures[mi] && pictures[mi]->kind == NEW && (!big || pictures[mi]->nw * pictures[mi]->nh > big->nw * big->nh))
                big = pictures[mi];
        if (big->nw == 8 && big->nh == 8)
            fail(c, "no room for the pictures in the model's texture area");
        if (big->nw == big->nh)
            big->nw = big->nw / 2 > 8 ? big->nw / 2 : 8, big->nh = big->nh / 2 > 8 ? big->nh / 2 : 8;
        else if (big->nw > big->nh)
            big->nw = big->nw / 2 > 8 ? big->nw / 2 : 8;
        else
            big->nh = big->nh / 2 > 8 ? big->nh / 2 : 8;
    }
    for (int mi = 0; mi < nmat; mi++) {
        Picture *p = pictures[mi];
        if (!p || p->kind != NEW)
            continue;
        if (p->nw != p->w || p->nh != p->h)
            say(c, "picture of %s: %dx%d is drawn at %dx%d (%s)", p->name, p->w, p->h, p->nw, p->nh,
                p->nw >= (p->w < 512 ? p->w : 512) && p->nh >= (p->h < 512 ? p->h : 512) ? "sides of 2, 4 ... 512 pixels" : "the texture area is full");
        Pic pic = png_read(c, p->png);
        p->rgba = pic.rgba;
        uint8_t *px = resize(c, p->w, p->h, p->rgba, p->nw, p->nh, 0);
        for (size_t i = 3; i < 4 * (size_t)p->nw * p->nh; i += 4)
            px[i] = (uint8_t)((px[i] + 1) / 2);
        /* the new engine tells pictures by their small copies: one the same as another picture's gets a texel changed a little */
        for (int k = 0; k < p->nw * p->nh && taken_copy(pictures, mi, px); k++)
            px[4 * k] ^= 1;
        p->px = px;
        uploads_add(c, &im->up, in->name, p->spot, (uint32_t)p->nw, (uint32_t)p->nh, px);
        int tw = 0, th = 0;
        while ((1 << (tw + 1)) <= p->nw)
            tw++;
        while ((1 << (th + 1)) <= p->nh)
            th++;
        p->t0 = (uint64_t)p->spot | (uint64_t)(p->nw / 64 > 1 ? p->nw / 64 : 1) << 14 | (uint64_t)tw << 26 | (uint64_t)th << 30 | 1ull << 34;
        p->cl = (uint64_t)(p->ru ? 0 : 1) | (uint64_t)(p->rv ? 0 : 1) << 2;
        picture_out(c, im, p, px);
        p->rgba = NULL;
        pic_free(c, &pic);
    }
    return pictures;
}

/* a joint's weight on a vertex, as the import sums them (in the order they come) */
typedef struct { int j; double w; } JW;

static void import_meshes(C *c, Imp *im, const int *joint_of, Vec *errors, Vec *strangers)
{
    Gl *g = &im->g;
    const Model *m = &im->m;
    J *mats = jget(g->doc, "materials");
    for (int ni = 0; ni < g->nnodes; ni++) {
        J *nd = g->nodes->items[ni];
        if (!jhas(nd, "mesh"))
            continue;
        const J *mesh_at = jget(nd, "mesh");
        J *mesh = jobj(c, item(c, g->meshes, mesh_at, "mesh"), "a mesh");
        const char *label = jtrue(jget(nd, "name")) ? jstr(c, jget(nd, "name"), "", "a node's name") :
                            jtrue(jget(mesh, "name")) ? jstr(c, jget(mesh, "name"), "", "a mesh's name") :
                            print_str(c, "mesh %lld", (long long)jint(c, mesh_at, 0, "a node's mesh"));
        long long bm = match_num(label, "b", "_", 0);
        if (bm == -1)
            bm = match_num(jstr(c, jget(mesh, "name"), "", "a mesh's name"), "b", "_", 0);
        const int tb = bm >= 0 && bm < m->nblocks ? (int)bm : -1;
        J *skin = NULL;
        if (jhas(nd, "skin") && m->samples) {
            skin = jobj(c, item(c, g->skins, jget(nd, "skin"), "skin"), "a skin");
            if (!jtrue(skin))
                fail(c, "%s has a skin that names no joints", label);
        }
        if (jhas(nd, "skin") && !m->samples)
            say(c, "%s: the model has no joints; its skin is not used, the part stands where its object is", label);
        int rigid = -1;
        if (!skin && m->samples) {
            rigid = game_joint(c, g, joint_of, ni);
            if (rigid < 0) {
                char *e = take(c, strlen(label) + 120);
                sprintf(e, "%s has no skin and hangs on no joint: give it the skeleton's vertex groups, or parent it to a joint (bone)", label);
                *PUSH(c, errors, char *) = e;
                continue;
            }
        }
        J *sj = NULL;
        double (*binds)[16] = NULL;
        const double *wm = NULL;
        if (skin) {
            sj = jarr(c, jneed(c, skin, "joints"), "a skin's joints");
            Acc ibm = {0};
            const int have_ibm = jhas(skin, "inverseBindMatrices");
            if (have_ibm) {
                ibm = accessor(c, g, jget(skin, "inverseBindMatrices"));
                if (ibm.width != 16)
                    fail(c, "the file is damaged or not laid out as glTF says (inverse bind matrices that are not 4x4)");
            }
            binds = take(c, sizeof *binds * ((size_t)sj->n + 1));
            int all_ident = 1;
            for (int k = 0; k < sj->n; k++) {
                const double *wj = world(c, g, jindex(c, sj->items[k], g->nnodes, "a skin's joint"));
                matmul(wj, have_ibm ? row(c, &ibm, k, "an inverse bind matrix") : IDENT, binds[k]);
                all_ident &= near(binds[k], IDENT, 16, 1e-4);
            }
            if (all_ident)
                binds = NULL;
        } else {
            wm = world(c, g, ni);
        }
        J *prims = jarr(c, jneed(c, mesh, "primitives"), "a mesh's primitives");
        for (int pi = 0; pi < prims->n; pi++) {
            J *pr = prims->items[pi];
            J *at = jobj(c, jneed(c, pr, "attributes"), "a primitive's attributes");
            if (!jhas(at, "POSITION"))
                continue;
            const Acc P = accessor(c, g, jget(at, "POSITION"));
            if (P.width != 3)
                fail(c, "the file's positions are not three numbers each");
            Acc N = {0}, T = {0}, Cc = {0}, B = {0};
            const int have_n = jhas(at, "NORMAL");
            if (have_n && (N = accessor(c, g, jget(at, "NORMAL"))).width != 3)
                fail(c, "the file's normals are not three numbers each");
            const int have_t = jhas(at, "TEXCOORD_0");
            if (have_t && (T = accessor(c, g, jget(at, "TEXCOORD_0"))).width < 2)
                fail(c, "the file's texture places (TEXCOORD_0) are not two numbers each");
            if (jhas(at, "COLOR_0"))
                Cc = accessor(c, g, jget(at, "COLOR_0"));
            int64_t ncol = Cc.count;
            int *pick = NULL;      /* the colour each vertex takes: 0 COLOR_0, 1 _XSG_COLOR */
            if (ncol && jhas(at, "_XSG_COLOR")) {
                B = accessor(c, g, jget(at, "_XSG_COLOR"));
                ncol = ncol < B.count ? ncol : B.count;
                pick = take(c, sizeof(int) * (size_t)ncol + 1);
                const int wd = Cc.width < B.width ? Cc.width : B.width;
                for (int64_t v = 0; v < ncol; v++) {
                    int same = 1;
                    for (int k = 0; k < wd; k++)
                        same &= fabs(lesser(1.0, B.v[v * B.width + k]) - Cc.v[v * Cc.width + k]) < 0.003;
                    pick[v] = same;
                }
            }
            const J *mt = jget(pr, "material");
            const int mi = mt && mt->t != J_NULL ? jindex(c, mt, jlen(mats), "material") : -1;
            if (mi >= 0)
                jarr(c, mats, "materials");
            J *mat = mi >= 0 ? jobj(c, mats->items[mi], "a material") : NULL;
            J *pbr = jget(mat, "pbrMetallicRoughness");
            double factor[4] = {1, 1, 1, 1};
            J *fj = pbr ? jget(jobj(c, pbr, "pbrMetallicRoughness"), "baseColorFactor") : NULL;
            if (fj) {
                jarr(c, fj, "baseColorFactor");
                if (fj->n < 4)
                    fail(c, "the file names an item (baseColorFactor) it does not have");
                for (int k = 0; k < 4; k++)
                    factor[k] = jnum(c, fj->items[k], "baseColorFactor");
            }
            Acc Js[4], Ws[4];
            int nsets = 0;
            for (int s = 0; s < 4; s++) {
                char jn[16], wn[16];
                snprintf(jn, sizeof jn, "JOINTS_%d", s), snprintf(wn, sizeof wn, "WEIGHTS_%d", s);
                if (jhas(at, jn) && jhas(at, wn))
                    Js[nsets] = accessor(c, g, jget(at, jn)), Ws[nsets] = accessor(c, g, jget(at, wn)), nsets++;
            }
            if (skin && !nsets) {
                char *e = take(c, strlen(label) + 60);
                sprintf(e, "%s has a skin but no joints on its vertices", label);
                *PUSH(c, errors, char *) = e;
                continue;
            }
            /* the shape keys (morph targets): what each adds to the places, normals and colours */
            J *tj = jget(pr, "targets");
            const int ntg = tj ? jlen(jarr(c, tj, "a primitive's targets")) : 0;
            Acc(*tg)[3] = take(c, sizeof *tg * (size_t)ntg + 8);
            for (int t = 0; t < ntg; t++) {
                J *to = jobj(c, tj->items[t], "a morph target");
                static const char *const names[3] = {"POSITION", "NORMAL", "COLOR_0"};
                for (int a = 0; a < 3; a++) {
                    memset(&tg[t][a], 0, sizeof tg[t][a]);
                    if (jhas(to, names[a]) && (tg[t][a] = accessor(c, g, jget(to, names[a]))).width < (a == 2 ? 1 : 3))
                        fail(c, "the file's shape keys (morph targets) are not as glTF has them");
                }
            }
            int64_t nidx;
            int64_t *idx;
            if (jhas(pr, "indices")) {
                const Acc I = accessor(c, g, jget(pr, "indices"));
                if (!I.integer)
                    fail(c, "the file's indices are not whole numbers");
                nidx = I.count;
                idx = take(c, sizeof *idx * (size_t)nidx + 8);
                for (int64_t k = 0; k < nidx; k++) {
                    const double x = I.v[k * I.width];
                    idx[k] = x;
                }
            } else {
                nidx = P.count;
                idx = take(c, sizeof *idx * (size_t)nidx + 8);
                for (int64_t k = 0; k < nidx; k++)
                    idx[k] = k;
            }
            const J *mode_j = jget(pr, "mode");
            const double mode = mode_j ? jnum(c, mode_j, "a primitive's mode") : 4;
            Vec tris = triangles(c, mode == 4 ? 4 : mode == 5 ? 5 : mode == 6 ? 6 : 0, idx, nidx);
            if (!tris.n)
                continue;
            double (*nrm_made)[3] = NULL;
            if (!have_n) {
                nrm_made = take(c, sizeof *nrm_made * (size_t)P.count + 8);
                for (size_t k = 0; k < tris.n; k++) {
                    const Tri *t = &AT(tris, Tri, k);
                    const double *a = row(c, &P, t->v[0], "a position"), *b = row(c, &P, t->v[1], "a position"),
                                 *cc = row(c, &P, t->v[2], "a position");
                    const double e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {cc[0] - a[0], cc[1] - a[1], cc[2] - a[2]};
                    const double fn[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                    for (int i = 0; i < 3; i++)
                        for (int k3 = 0; k3 < 3; k3++)
                            nrm_made[t->v[i]][k3] += fn[k3];
                }
            }
            const size_t base = im->verts.n;
            V *vs = grow(c, &im->verts, sizeof(V), (size_t)P.count);
            int many = 0;
            for (int64_t v = 0; v < P.count; v++) {
                JW wts[64];
                int nw = 0;
                const double *bm_ = NULL;
                double bsum[16];
                if (skin) {
                    for (int s = 0; s < nsets; s++) {
                        const double *jr = row(c, &Js[s], v, "a vertex's joints"), *wr = row(c, &Ws[s], v, "a vertex's weights");
                        const int wd = Js[s].width < Ws[s].width ? Js[s].width : Ws[s].width;
                        for (int k = 0; k < wd; k++) {
                            if (wr[k] <= 0)
                                continue;
                            const double jk = trunc(jr[k]);
                            if (!(jk >= 0 && jk < sj->n))
                                fail(c, "the file names an item (a vertex's joint) it does not have");
                            const int node = jindex(c, sj->items[(int)jk], g->nnodes, "a skin's joint");
                            int gj = game_joint(c, g, joint_of, node);
                            if (joint_of[node] < 0) {
                                const J *nn = jget(g->nodes->items[node], "name");
                                *PUSH(c, strangers, char *) = nn ? copy_str(c, jstr(c, nn, "", "a node's name")) : print_str(c, "node %lld", (long long)node);
                            }
                            if (gj < 0)
                                gj = 0;
                            int e = 0;
                            while (e < nw && wts[e].j != gj)
                                e++;
                            if (e == nw)
                                wts[nw].j = gj, wts[nw].w = 0.0, nw++;
                            wts[e].w = wts[e].w + wr[k];
                        }
                    }
                    if (binds) {
                        double tot[16] = {0};
                        for (int s = 0; s < nsets; s++) {
                            const double *jr = row(c, &Js[s], v, "a vertex's joints"), *wr = row(c, &Ws[s], v, "a vertex's weights");
                            const int wd = Js[s].width < Ws[s].width ? Js[s].width : Ws[s].width;
                            for (int k = 0; k < wd; k++)
                                if (wr[k] > 0) {
                                    const double *b = binds[(int)trunc(jr[k])];
                                    for (int i = 0; i < 16; i++)
                                        tot[i] = tot[i] + wr[k] * b[i];
                                }
                        }
                        Sum all = {0};
                        for (int set = 0; set < nsets; set++) {
                            const double *wr = row(c, &Ws[set], v, "a vertex's weights");
                            Sum one = {0};
                            for (int k = 0; k < Ws[set].width; k++)
                                sum_add(&one, wr[k]);
                            sum_add(&all, sum_of(&one));
                        }
                        double s = sum_of(&all);
                        if (s == 0)
                            s = 1.0;
                        for (int i = 0; i < 16; i++)
                            bsum[i] = tot[i] / s;
                        bm_ = bsum;
                    }
                } else if (m->samples) {
                    wts[0].j = rigid, wts[0].w = 1.0, nw = 1;
                    bm_ = wm;
                } else {
                    bm_ = wm;
                }
                if (!nw && m->samples)
                    wts[0].j = 0, wts[0].w = 1.0, nw = 1;
                for (int i = 1; i < nw; i++) {     /* (sorted, the strongest first: a stable sort) */
                    const JW x = wts[i];
                    int k = i;
                    for (; k > 0 && wts[k - 1].w < x.w; k--)
                        wts[k] = wts[k - 1];
                    wts[k] = x;
                }
                int nt = nw ? 1 : 0;
                for (int i = 1; i < nw; i++)        /* (a joint of less than 1% moves nothing one sees) */
                    if (wts[i].w >= 0.01)
                        wts[nt++] = wts[i];
                if (nt > 4)
                    many++, nt = 4;
                Sum ws = {0};
                for (int i = 0; i < nt; i++)
                    sum_add(&ws, wts[i].w);
                double s = sum_of(&ws);
                if (s == 0)
                    s = 1.0;
                V *o = &vs[v];
                const double *pr3 = row(c, &P, v, "a position");
                double nrm[3];
                if (have_n)
                    memcpy(nrm, row(c, &N, v, "a normal"), sizeof nrm);
                else
                    memcpy(nrm, nrm_made[v], sizeof nrm);
                memcpy(o->pos, pr3, sizeof o->pos);
                if (bm_)
                    apply(bm_, o->pos, 1.0, o->pos), apply(bm_, nrm, 0.0, nrm);
                Sum sq = {0};
                for (int k = 0; k < 3; k++)
                    sum_add(&sq, nrm[k] * nrm[k]);
                double ln = sqrt(sum_of(&sq));
                if (ln == 0)
                    ln = 1.0;
                for (int k = 0; k < 3; k++)
                    o->nrm[k] = nrm[k] / ln;
                if (have_t) {
                    const double *tr = row(c, &T, v, "a texture place");
                    o->uv[0] = tr[0], o->uv[1] = tr[1];
                }
                for (int k = 0; k < 4; k++) {
                    double x = 1.0;
                    if (ncol) {
                        if (v >= ncol)
                            fail(c, "the file names an item (the colour of vertex %lld) it does not have", (long long)v);
                        const Acc *src = pick && pick[v] ? &B : &Cc;
                        if (k < src->width)
                            x = src->v[v * src->width + k];
                    }
                    o->col[k] = lesser(2.0, greater(0.0, x * factor[k])) * 128.0;
                }
                o->nj = nt;
                for (int i = 0; i < nt; i++)
                    o->j[i] = wts[i].j, o->w[i] = wts[i].w / s;
                o->nshp = ntg, o->shp = NULL;
                if (ntg) {
                    Shape *sh = take(c, sizeof(Shape) * (size_t)ntg);
                    double n0[3];
                    if (have_n)
                        memcpy(n0, row(c, &N, v, "a normal"), sizeof n0);
                    else
                        memcpy(n0, nrm_made[v], sizeof n0);
                    for (int t = 0; t < ntg; t++) {
                        const Acc *tp = &tg[t][0], *tn = &tg[t][1], *tc = &tg[t][2];
                        const double *dp = tp->count ? row(c, tp, v, "a shape key's place") : NULL,
                                     *dn = tn->count && have_n ? row(c, tn, v, "a shape key's normal") : NULL,
                                     *dc = tc->count ? row(c, tc, v, "a shape key's colour") : NULL;
                        double sp[3], sn[3];
                        for (int k = 0; k < 3; k++)
                            sp[k] = pr3[k] + (dp ? dp[k] : 0.0), sn[k] = n0[k] + (dn ? dn[k] : 0.0);
                        if (bm_)
                            apply(bm_, sp, 1.0, sp), apply(bm_, sn, 0.0, sn);
                        Sum sl = {0};
                        for (int k = 0; k < 3; k++)
                            sum_add(&sl, sn[k] * sn[k]);
                        double l = sqrt(sum_of(&sl));
                        if (l == 0)
                            l = 1.0;
                        for (int k = 0; k < 3; k++)
                            sh[t].pos[k] = sp[k], sh[t].nrm[k] = sn[k] / l;
                        for (int k = 0; k < 4; k++) {
                            double x = 1.0;
                            if (ncol) {
                                const Acc *src = pick && pick[v] ? &B : &Cc;
                                if (k < src->width)
                                    x = src->v[v * src->width + k];
                            }
                            sh[t].col[k] = lesser(2.0, greater(0.0, (x + (dc && k < tc->width ? dc[k] : 0.0)) * factor[k])) * 128.0;
                        }
                    }
                    o->shp = sh;
                }
            }
            if (many)
                say(c, "%s: %d vertices hang on more than four joints; the four strongest are kept", label, many);
            Group *gr = NULL;
            for (size_t k = 0; k < im->groups.n && !gr; k++)
                if (AT(im->groups, Group, k).tb == tb && AT(im->groups, Group, k).mi == mi)
                    gr = &AT(im->groups, Group, k);
            if (!gr) {
                gr = PUSH(c, &im->groups, Group);
                gr->tb = tb, gr->mi = mi, gr->label = label;
            }
            for (size_t k = 0; k < tris.n; k++) {
                const Tri *t = &AT(tris, Tri, k);
                if (t->v[0] == t->v[1] || t->v[1] == t->v[2] || t->v[0] == t->v[2])
                    continue;
                Tri *o = PUSH(c, &gr->tris, Tri);
                for (int i = 0; i < 3; i++) {
                    if (t->v[i] < 0 || t->v[i] >= P.count)
                        fail(c, "the file names an item (vertex %d) it does not have", t->v[i]);
                    o->v[i] = (int)base + t->v[i];
                }
            }
        }
    }
}

static Part *new_part(C *c, int base, int nsec)
{
    Part *p = take(c, sizeof *p);
    p->base = base, p->nsec = nsec, p->sec = take(c, sizeof(Section) * (size_t)nsec);
    return p;
}
static void put_part(C *c, Imp *im, int b, Part *p)
{
    if (b >= 0 && !im->first[b])
        im->first[b] = p;
    else
        *PUSH(c, &im->extra, Part *) = p;
}

/* the parts: each group cut where it would name more than MAX_JOINTS joints; a part without joints keeps all its
 * pictures, one after another */
static void import_parts(C *c, Imp *im, Picture **pictures)
{
    const Model *m = &im->m;
    const V *verts = im->verts.p;
    im->first = take(c, sizeof(Part *) * ((size_t)m->nblocks + 1));
    Vec *plain = take(c, sizeof(Vec) * ((size_t)m->nblocks + 1));
    int *plain_order = take(c, sizeof(int) * ((size_t)m->nblocks + 1)), nplain = 0;
    char *in_cj = take(c, (size_t)m->samples + 1);
    int *count = take(c, sizeof(int) * ((size_t)m->samples + 1)), *seen = take(c, sizeof(int) * ((size_t)m->samples + 1));
    int cj[MAX_JOINTS + 16];
    for (size_t gi = 0; gi < im->groups.n; gi++) {
        const Group *gr = &AT(im->groups, Group, gi);
        const Picture *pic = gr->mi >= 0 ? pictures[gr->mi] : NULL;
        const Tri *tris = gr->tris.p;
        const size_t n = gr->tris.n;
        int base = gr->tb;
        if (base < 0) {
            int nseen = 0;
            for (size_t k = 0; k < n; k++)
                for (int i = 0; i < 3; i++) {
                    const V *v = &verts[tris[k].v[i]];
                    if (!v->nj)
                        continue;
                    if (!count[v->j[0]]++)
                        seen[nseen++] = v->j[0];
                }
            int found = -1, any = 0, main_j = nseen ? seen[0] : 0;
            for (int k = 1; k < nseen; k++)
                if (count[seen[k]] > count[main_j])
                    main_j = seen[k];
            for (int b = 0; b < m->nblocks; b++) {
                const Block bb = block_of(c, m, b);
                int cand;
                if (nseen) {
                    cand = 0;
                    for (int k = 0; k < bb.nids && !cand; k++)
                        cand = bb.ids[k] == (int64_t)m->comb0 + 1 + main_j;
                } else {
                    cand = ((bb.matfl & 1) != 0) == (pic != NULL);
                }
                if (cand && !any)
                    any = 1, base = b;
                if (cand && (bb.matfl & 1) && found < 0)
                    found = b;
            }
            for (int k = 0; k < nseen; k++)
                count[seen[k]] = 0;
            if (found >= 0)
                base = found;
            else if (!any)
                base = 0;
            say(c, "%s is a new part; it is drawn as part %d (%s) is", gr->label, base, block_of(c, m, base).name);
        }
        if (!(block_of(c, m, base).flags & 7)) {
            if (!plain[base].cap && !plain[base].n)
                plain_order[nplain++] = base;
            Section *s = PUSH(c, &plain[base], Section);
            s->pic = pic, s->tris = tris, s->n = n;
            im->tri_total += (int)n;
            continue;
        }
        size_t start = 0;
        int ncj = 0;
        for (size_t k = 0; k <= n; k++) {
            int tj[12], ntj = 0, add = 0;
            if (k < n)
                for (int i = 0; i < 3; i++) {
                    const V *v = &verts[tris[k].v[i]];
                    for (int q = 0; q < v->nj; q++) {
                        int dup = 0;
                        for (int x = 0; x < ntj; x++)
                            dup |= tj[x] == v->j[q];
                        if (!dup)
                            tj[ntj++] = v->j[q], add += !in_cj[v->j[q]];
                    }
                }
            if ((k == n && start < n) || (k < n && ncj + add > MAX_JOINTS)) {
                Part *p = new_part(c, base, 1);
                p->sec[0].pic = pic, p->sec[0].tris = tris + start, p->sec[0].n = k - start;
                p->js = take(c, sizeof(int) * ((size_t)ncj + 1)), p->njs = ncj;
                memcpy(p->js, cj, sizeof(int) * (size_t)ncj);
                qsort(p->js, (size_t)ncj, sizeof(int), cmp_int);
                im->tri_total += (int)(k - start);
                put_part(c, im, gr->tb, p);
                for (int x = 0; x < ncj; x++)
                    in_cj[cj[x]] = 0;
                ncj = 0, start = k;
            }
            for (int x = 0; x < ntj; x++)
                if (!in_cj[tj[x]])
                    in_cj[tj[x]] = 1, cj[ncj++] = tj[x];
        }
    }
    for (int k = 0; k < nplain; k++) {
        const int b = plain_order[k];
        const Block bb = block_of(c, m, b);
        const Section *sec = plain[b].p;
        const int ns = (int)plain[b].n;
        int nt = 0, nbare = 0;
        for (int i = 0; i < ns; i++)
            if (sec[i].pic)
                nt++;
            else
                nbare += (int)sec[i].n;
        if (nt) {
            Part *p = new_part(c, b, nt);
            int o = 0;
            for (int pass = 0; pass < 2; pass++)     /* (the record's own picture first) */
                for (int i = 0; i < ns; i++)
                    if (sec[i].pic && same_key(sec[i].pic->t0, sec[i].pic->cl, bb.tex0, bb.clamp) == !pass)
                        p->sec[o++] = sec[i];
            put_part(c, im, b, p);
        }
        if (nbare) {
            Tri *all = take(c, sizeof(Tri) * (size_t)nbare);
            int o = 0;
            for (int i = 0; i < ns; i++)
                if (!sec[i].pic)
                    memcpy(all + o, sec[i].tris, sizeof(Tri) * sec[i].n), o += (int)sec[i].n;
            Part *p = new_part(c, b, 1);
            p->sec[0].tris = all, p->sec[0].n = (size_t)nbare;
            put_part(c, im, b, p);
        }
    }
}

/* ---- the .lex (write_lex) -------------------------------------------------------------------------------------- */

/* the key of a vertex of a part (Python's tuple equality: 0.0 is -0.0) */
static uint64_t mix_d(uint64_t h, double d)
{
    if (d == 0)
        d = 0;
    uint64_t u;
    memcpy(&u, &d, 8);
    return (h ^ u) * 0x100000001B3ull ^ (h >> 29);
}
static uint64_t pv_hash(const PV *v)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (int k = 0; k < 3; k++)
        h = mix_d(mix_d(h, v->pos[k]), v->nrm[k]);
    h = mix_d(mix_d(h, v->uv[0]), v->uv[1]);
    for (int k = 0; k < 4; k++)
        h = mix_d(h, v->col[k]);
    for (int k = 0; k < v->nj; k++)
        h = mix_d((h ^ (uint64_t)(v->j[k] + 1)) * 0x100000001B3ull, v->w[k]);
    for (int s = 0; s < v->nshp; s++)
        for (int k = 0; k < 3; k++)
            h = mix_d(mix_d(h, v->shp[s].pos[k]), v->shp[s].nrm[k]);
    return h ^ (uint64_t)v->nj ^ (uint64_t)v->nshp << 8;
}
static int pv_same(const PV *a, const PV *b)
{
    if (a->nj != b->nj)
        return 0;
    for (int k = 0; k < 3; k++)
        if (a->pos[k] != b->pos[k] || a->nrm[k] != b->nrm[k])
            return 0;
    if (a->uv[0] != b->uv[0] || a->uv[1] != b->uv[1])
        return 0;
    for (int k = 0; k < 4; k++)
        if (a->col[k] != b->col[k])
            return 0;
    for (int k = 0; k < a->nj; k++)
        if (a->j[k] != b->j[k] || a->w[k] != b->w[k])
            return 0;
    if (a->nshp != b->nshp)
        return 0;
    for (int s = 0; s < a->nshp; s++)
        for (int k = 0; k < 4; k++)
            if ((k < 3 && (a->shp[s].pos[k] != b->shp[s].pos[k] || a->shp[s].nrm[k] != b->shp[s].nrm[k])) || a->shp[s].col[k] != b->shp[s].col[k])
                return 0;
    return 1;
}

/* same_shape's keys: rows of `w` numbers, sorted and each once (a set, as the tool has them) */
static int rows_cmp(const double *x, const double *y, int w)
{
    for (int k = 0; k < w; k++)
        if (x[k] != y[k])
            return x[k] < y[k] ? -1 : 1;
    return 0;
}
static size_t rows_unique(C *c, double *rows, size_t n, int w)
{
    /* (a merge sort of the rows' places: qsort has no room for their width) */
    size_t *ix = take(c, sizeof(size_t) * (n + 1)), *tmp = take(c, sizeof(size_t) * (n + 1));
    for (size_t k = 0; k < n; k++)
        ix[k] = k;
    for (size_t run = 1; run < n; run *= 2) {
        for (size_t lo = 0; lo < n; lo += 2 * run) {
            const size_t mid = lo + run < n ? lo + run : n, hi = lo + 2 * run < n ? lo + 2 * run : n;
            size_t i = lo, j = mid, o = lo;
            while (i < mid && j < hi)
                tmp[o++] = rows_cmp(rows + ix[j] * w, rows + ix[i] * w, w) < 0 ? ix[j++] : ix[i++];
            while (i < mid)
                tmp[o++] = ix[i++];
            while (j < hi)
                tmp[o++] = ix[j++];
        }
        size_t *t = ix;
        ix = tmp, tmp = t;
    }
    double *out = take(c, sizeof(double) * (n * (size_t)w + 1));
    size_t o = 0;
    for (size_t k = 0; k < n; k++)
        if (!o || rows_cmp(out + (o - 1) * w, rows + ix[k] * w, w))
            memcpy(out + o++ * w, rows + ix[k] * w, sizeof(double) * (size_t)w);
    memcpy(rows, out, sizeof(double) * o * (size_t)w);
    return o;
}
/* same_shape's key: to a thousandth (math.floor(x * 1000 + 0.5)) */
static double q3(C *c, double x)
{
    const double r = floor(x * 1000 + 0.5);
    if (!isfinite(r))
        fail(c, "a vertex of the model lies too far away to be drawn");
    return r;
}

/* the file's part is the disc's first shape of it, unchanged (its places and uv; and its shapes 1 .. keys, where the
 * file has shape keys): the disc's part is kept as it is, with the shapes it moves by (same_shape) */
static int same_shape(C *c, const Imp *im, const Block *blk, const Strips *st, const Part *part, const double back[16], int keys)
{
    const int textured = blk->matfl & 1, colours = blk->colour_keys, each = colours ? 4 : 3, w = 5 + keys * each;
    const SVert *sv = st->v.p;
    const double (*shp)[4] = st->shp.p;
    Vec disc = {0}, ours = {0};
    int none_in = 0;
    for (size_t k = 0; k < st->s.n; k++) {
        const Strip *s = &AT(st->s, Strip, k);
        const int with = textured && s->t0;
        const double su = with ? uv_scale1(s->t0, s->cl, 0) : 1.0, svv = with ? uv_scale1(s->t0, s->cl, 1) : 1.0;
        none_in |= !with;
        for (size_t i = s->at; i < s->at + s->n; i++) {
            double *key = grow(c, &disc, sizeof(double) * (size_t)w, 1);
            for (int x = 0; x < 3; x++)
                key[x] = q3(c, sv[i].pos[x]);
            key[3] = q3(c, sv[i].uv[0] * su), key[4] = q3(c, sv[i].uv[1] * svv);
            for (int sh = 1; sh <= keys; sh++) {
                const double *val = s->keys ? shp[s->shp + (i - s->at) * (size_t)s->keys + (size_t)((sh < s->keys ? sh : s->keys) - 1)] :
                                    colours ? sv[i].col : sv[i].pos;
                for (int x = 0; x < each; x++)
                    key[5 + (sh - 1) * each + x] = q3(c, val[x]);
            }
        }
    }
    for (int si = 0; si < part->nsec; si++) {
        const Picture *pic = part->sec[si].pic;
        if (pic && pic->kind == NEW)
            return 0;
        if (!pic || !pic->t0) {
            if (!none_in)
                return 0;
            continue;
        }
        int found = 0;
        for (size_t k = 0; k < st->s.n && !found; k++) {
            const Strip *s = &AT(st->s, Strip, k);
            found = textured && s->t0 && same_key(pic->t0, pic->cl, s->t0, s->cl);
        }
        if (!found)
            return 0;
    }
    const V *verts = im->verts.p;
    for (int si = 0; si < part->nsec; si++)
        for (size_t t = 0; t < part->sec[si].n; t++)
            for (int i = 0; i < 3; i++) {
                const V *v = &verts[part->sec[si].tris[t].v[i]];
                double p[3];
                apply(back, v->pos, 1.0, p);
                double *key = grow(c, &ours, sizeof(double) * (size_t)w, 1);
                for (int x = 0; x < 3; x++)
                    key[x] = q3(c, p[x]);
                key[3] = q3(c, v->uv[0]), key[4] = q3(c, v->uv[1]);
                for (int sh = 1; sh <= keys; sh++) {
                    const Shape *one = v->nshp ? &v->shp[(sh < v->nshp ? sh : v->nshp) - 1] : NULL;
                    double val[4];
                    if (colours)
                        memcpy(val, one ? one->col : v->col, sizeof val);
                    else
                        apply(back, one ? one->pos : v->pos, 1.0, val);
                    for (int x = 0; x < each; x++)
                        key[5 + (sh - 1) * each + x] = q3(c, val[x]);
                }
            }
    const size_t nd = rows_unique(c, disc.p, disc.n, w), no = rows_unique(c, ours.p, ours.n, w);
    return nd == no && (!nd || !memcmp(disc.p, ours.p, nd * (size_t)w * sizeof(double)));
}

static void bounds(C *c, uint8_t *at, const double hi[3], double hw, const double lo[3], double lw)
{
    double ctr[3];
    Sum sq = {0};
    for (int k = 0; k < 3; k++) {
        ctr[k] = (lo[k] + hi[k]) / 2;
        const double d = ctr[k] - hi[k];
        sum_add(&sq, d * d);
    }
    const double r = sqrt(sum_of(&sq));
    const double all[12] = {hi[0], hi[1], hi[2], hw, lo[0], lo[1], lo[2], lw, ctr[0], ctr[1], ctr[2], r};
    for (int k = 0; k < 12; k++)
        wr32(at + 4 * k, fbits(c, all[k]));
}

static void fold(double lo[3], double hi[3], const double p[3])
{
    for (int k = 0; k < 3; k++)
        lo[k] = lesser(lo[k], p[k]), hi[k] = greater(hi[k], p[k]);
}

static void put_bytes(C *c, Vec *v, const void *p, size_t n)
{
    if (n)
        memcpy(grow(c, v, 1, n), p, n);
}
static void pad16(C *c, Vec *v) { grow(c, v, 1, (16 - v->n % 16) % 16); }
static void put_i32(C *c, uint8_t *at, int64_t v)
{
    if (v < INT32_MIN || v > INT32_MAX)
        fail(c, "the model is too big to be written");
    wr32(at, (uint32_t)(int32_t)v);
}

typedef struct { uint8_t rec[0x190]; Vec geo; } OutPart;

/* a part's vertices, triangles and VIF code for one of its pictures */
static void write_section(C *c, const Imp *im, const Section *sec, const double back[16], int plain, const int *slot_of,
                          double su, double sv, int most, const Layout *lay, int was, int keys, int colours, int *kind, Vec *words)
{
    const V *verts = im->verts.p;
    size_t cap = 16;
    while (cap < sec->n * 6 + 16)
        cap *= 2;
    int *table = take(c, sizeof(int) * cap);
    for (size_t k = 0; k < cap; k++)
        table[k] = -1;
    Vec pv = {0}, tri_idx = {0};
    for (size_t t = 0; t < sec->n; t++) {
        int tri[3];
        for (int i = 0; i < 3; i++) {
            const V *v = &verts[sec->tris[t].v[i]];
            PV key;
            memset(&key, 0, sizeof key);
            if (plain) {
                apply(back, v->pos, 1.0, key.pos), apply(back, v->nrm, 0.0, key.nrm);
            } else {
                memcpy(key.pos, v->pos, sizeof key.pos), memcpy(key.nrm, v->nrm, sizeof key.nrm);
                key.nj = v->nj;
                memcpy(key.j, v->j, sizeof key.j), memcpy(key.w, v->w, sizeof key.w);
            }
            key.uv[0] = v->uv[0] / su, key.uv[1] = v->uv[1] / sv;
            memcpy(key.col, v->col, sizeof key.col);
            if (keys && v->nshp) {          /* (its shapes: in the part's own space where it has no joints) */
                key.nshp = v->nshp, key.shp = v->shp;
                if (plain) {
                    Shape *o = take(c, sizeof(Shape) * (size_t)v->nshp);
                    for (int k = 0; k < v->nshp; k++) {
                        apply(back, v->shp[k].pos, 1.0, o[k].pos), apply(back, v->shp[k].nrm, 0.0, o[k].nrm);
                        memcpy(o[k].col, v->shp[k].col, sizeof o[k].col);
                    }
                    key.shp = o;
                }
            }
            for (int k = 0; k < 3; k++)
                if (!isfinite(key.pos[k]) || !isfinite(key.nrm[k]))
                    fail(c, "a vertex of the model lies too far away to be drawn");
            size_t h = (size_t)pv_hash(&key) & (cap - 1);
            while (table[h] >= 0 && !pv_same(&AT(pv, PV, table[h]), &key))
                h = (h + 1) & (cap - 1);
            if (table[h] < 0) {
                key.nslot = key.nj ? 4 : 3;
                for (int k = 0; k < 4; k++)
                    key.slot[k] = k < key.nj ? slot_of[key.j[k]] : -1, key.w[k] = k < key.nj ? key.w[k] : 0.0;
                table[h] = (int)pv.n;
                *PUSH(c, &pv, PV) = key;
            }
            tri[i] = table[h];
        }
        if (tri[0] != tri[1] && tri[1] != tri[2] && tri[0] != tri[2]) {
            Tri *o = PUSH(c, &tri_idx, Tri);
            memcpy(o->v, tri, sizeof tri);
        }
    }
    Vec all = {0}, spans = {0}, ball = {0}, bspans = {0};
    stripify(c, tri_idx.p, (int)tri_idx.n, &all, &spans);
    batches(c, &all, &spans, most, &ball, &bspans);
    if (!plain)
        *kind = kind_for(c, pv.p, pv.n, was);
    else
        *kind = 0;
    for (size_t k = 0; k < bspans.n / 2; k++) {
        const int *seq = (const int *)ball.p + AT(bspans, int, 2 * k);
        const int n = AT(bspans, int, 2 * k + 1);
        if (plain)
            encode0(c, words, pv.p, seq, n, lay, keys, colours);
        else
            encode(c, words, pv.p, seq, n, *kind, keys, colours);
    }
}

static void write_part(C *c, const Imp *im, int b, const Part *part, OutPart *o, double lo_all[3], double hi_all[3])
{
    const Model *m = &im->m;
    const V *verts = im->verts.p;
    const Block blk = block_of(c, m, b);
    memcpy(o->rec, m->lex.p + blk.at, 0x190);
    if (!part)
        return;
    uint8_t *rec = o->rec;
    int ids[33], nids = blk.nids;
    for (int k = 0; k < nids; k++)
        ids[k] = blk.ids[k];
    const int plain = !(rd32(rec + 0x20) & 7);
    double back[16];
    memcpy(back, IDENT, sizeof back);
    Layout lay = {0};
    if (plain) {
        double pm[16];
        part_matrix(c, m, blk.ids, blk.nids, pm);
        inverse(c, pm, back);
        lay = plain_layout(c, &blk);
        if (!lay.found)
            lay = plain_default(rd32(rec + 0xC0));
        if (lay.indexed)
            fail(c, "part %d (%s) takes its positions from a table (VU1 program 0418); the tool cannot write those", b, blk.name);
    }
    const Strips st = strips_of(c, &blk);
    int keys = 0, shaped = 0;           /* the shapes the game moves the part by, past the first; the file's shape keys */
    const int colours = blk.colour_keys;
    for (size_t k = 0; k < st.s.n; k++)
        if (AT(st.s, Strip, k).keys > keys)
            keys = AT(st.s, Strip, k).keys;
    for (int si = 0; si < part->nsec; si++)
        for (size_t t = 0; t < part->sec[si].n; t++)
            for (int i = 0; i < 3; i++)
                if (verts[part->sec[si].tris[t].v[i]].nshp > shaped)
                    shaped = verts[part->sec[si].tris[t].v[i]].nshp;
    if (keys) {
        if (same_shape(c, im, &blk, &st, part, back, shaped ? keys : 0)) {    /* its shapes kept: the disc's part as it is */
            put_bytes(c, &o->geo, blk.geo.p, blk.geo.n);
            pad16(c, &o->geo);
            for (int si = 0; si < part->nsec; si++)
                for (size_t t = 0; t < part->sec[si].n; t++)
                    for (int i = 0; i < 3; i++)
                        fold(lo_all, hi_all, verts[part->sec[si].tris[t].v[i]].pos);
            return;
        }
        if (!shaped) {
            say(c, "part %d (%s) moves by shapes on the disc (an eye, a room's moving part); changed and without shape keys, "
                "it keeps its first shape", b, blk.name);
            keys = 0;
        } else if (shaped > keys) {
            say(c, "part %d (%s): the game moves it by %d shape key%s; the file's first %s written", b, blk.name, keys,
                keys > 1 ? "s" : "", keys > 1 ? "are" : "is");
        }
    } else if (shaped) {
        say(c, "part %d (%s) does not move by shapes in the game; its shape keys are left out", b, blk.name);
    }
    const int njs = plain ? 0 : part->njs;
    int subset = 1;
    for (int k = 0; k < njs && subset; k++) {
        int in = 0;
        for (int i = 1; i < nids && !in; i++)
            in = ids[i] == (int64_t)m->comb0 + 1 + part->js[k];
        subset = in;
    }
    if (!subset) {
        if (!nids)
            fail(c, "part %d (%s) of the disc's model names no matrix", b, blk.name);
        for (int k = 0; k < njs; k++) {
            const int64_t id = (int64_t)m->comb0 + 1 + part->js[k];
            if (id < 0 || id > 0xFFFF)
                fail(c, "the disc's model is not as the tool knows it (joint %d)", part->js[k]);
            ids[1 + k] = (int)id;
        }
        nids = 1 + njs;
    }
    int *slot_of = take(c, sizeof(int) * ((size_t)m->samples + 1));
    for (int k = 0; k < njs; k++)
        for (int i = 1; i < nids; i++)
            if (ids[i] == (int64_t)m->comb0 + 1 + part->js[k]) {
                slot_of[part->js[k]] = i;
                break;
            }
    const int most = keys_most(c, two_strips(rd32(rec + 0xC0)) ? MAX_BATCH_TWO : MAX_BATCH, keys, colours);
    Vec words = {0}, pts = {0};
    int kind = 0;
    for (int si = 0; si < part->nsec; si++) {
        const Section *sec = &part->sec[si];
        const Picture *pic = sec->pic;
        uint64_t t0 = 0, cl = 0;
        double su = 1.0, sv = 1.0;
        if (!pic) {
            wr32(rec + 0xC0, rd32(rec + 0xC0) & ~1u);
        } else {
            t0 = pic->t0, cl = pic->cl;
            if (pic->kind != NEW)
                su = uv_scale1(t0, cl, 0), sv = uv_scale1(t0, cl, 1);
            t0 = (t0 & ~(7ull << 61)) | 1ull << 61;     /* CLD 1 (palette loaded with it), as the disc's records have it */
            wr32(rec + 0xC0, rd32(rec + 0xC0) | 1);
            if (!rd64(rec + 0x128))
                wr64(rec + 0x128, 0x60);
        }
        if (si == 0)
            wr64(rec + 0x120, t0), wr64(rec + 0x130, cl);
        else
            register_batch(c, &words, t0, cl, blk.geo);
        for (size_t t = 0; t < sec->n; t++)
            for (int i = 0; i < 3; i++)
                memcpy(grow(c, &pts, sizeof(double[3]), 1), verts[sec->tris[t].v[i]].pos, sizeof(double[3]));
        if (keys && !colours)           /* (the bounds hold every shape) */
            for (size_t t = 0; t < sec->n; t++)
                for (int i = 0; i < 3; i++) {
                    const V *v = &verts[sec->tris[t].v[i]];
                    for (int k = 1; k <= keys; k++)
                        memcpy(grow(c, &pts, sizeof(double[3]), 1), v->nshp ? v->shp[(k < v->nshp ? k : v->nshp) - 1].pos : v->pos,
                               sizeof(double[3]));
                }
        write_section(c, im, sec, back, plain, slot_of, su, sv, most, &lay, (int)(rd32(rec + 0x20) & 7), keys, colours, &kind, &words);
    }
    double (*p)[3] = pts.p;
    for (size_t k = 0; k < pts.n; k++)
        fold(lo_all, hi_all, p[k]);
    if (plain)
        for (size_t k = 0; k < pts.n; k++)
            apply(back, p[k], 1.0, p[k]);
    if (!pts.n)
        fail(c, "part %d (%s) of the file has nothing in it", b, blk.name);
    double lo[3], hi[3];
    memcpy(lo, p[0], sizeof lo), memcpy(hi, p[0], sizeof hi);
    for (size_t k = 1; k < pts.n; k++)
        fold(lo, hi, p[k]);
    bounds(c, rec + 0x70, hi, 1.0, lo, 1.0);
    wr32(rec + 0x20, (rd32(rec + 0x20) & ~7u) | (uint32_t)kind);
    for (int k = 0; k < 32; k++) {
        const int id = k < nids ? ids[k] : 0;
        rec[0x30 + 2 * k] = (uint8_t)id, rec[0x31 + 2 * k] = (uint8_t)(id >> 8);
    }
    grow(c, &words, 4, (4 - words.n % 4) % 4);
    put_bytes(c, &o->geo, words.p, 4 * words.n);
}

/* the .lex, as Split.file() has it */
static void write_lex(C *c, Imp *im, uint8_t **out, size_t *out_n)
{
    const Model *m = &im->m;
    const Bytes lex = m->lex;
    if (m->nblocks <= 0)
        fail(c, "the disc's model has no parts");
    int first = m->blocks[0], last = 0;
    for (int b = 1; b < m->nblocks; b++) {
        if (m->blocks[b] < first)
            first = m->blocks[b];
        if (m->blocks[b] > m->blocks[last])
            last = b;
    }
    const Block lo_blk = block_of(c, m, last);
    const int64_t tail_at = lo_blk.at + i32at(c, lex, lo_blk.at + 0x24) + i32at(c, lex, lo_blk.at + 0x28);
    const int32_t rows = i32at(c, lex, 0xA0);
    if (rows && rows != tail_at)
        fail(c, "this model has a table of its parts where the tool does not expect it; it is not written");
    const int64_t tail_from = tail_at + (rows ? 16 * (int64_t)m->nblocks : 0);
    if (tail_from < 0)
        fail(c, "the disc's model is not as the tool knows it");
    const Bytes tail = slice(lex, (uint64_t)tail_from, lex.n);
    if (i32at(c, lex, 0x6C))
        fail(c, "this model keeps its own pictures inside the .lex; the tool does not write such a model yet");
    const int nb = m->nblocks + (int)im->extra.n;
    Vec table = {0};
    for (int k = 0; rows && k < nb; k++) {
        const int b = k < m->nblocks ? k : AT(im->extra, Part *, k - m->nblocks)->base;
        const Bytes r = slice(lex, (uint64_t)(uint32_t)rows + 16 * (uint64_t)b, (uint64_t)(uint32_t)rows + 16 * (uint64_t)b + 16);
        put_bytes(c, &table, r.p, r.n);
    }
    int64_t mid_at = -1;
    for (int o = 0x50; o < 0x70; o += 4) {
        const int32_t v = i32at(c, lex, o);
        if (v >= 0xB0 && v <= first && (mid_at < 0 || v < mid_at))
            mid_at = v;
    }
    if (mid_at < 0)
        fail(c, "the disc's model is not as the tool knows it (its tables)");
    const int64_t need = ((0xB0 + 4 * (int64_t)nb + 15) & ~(int64_t)15) - mid_at, shift = need > 0 ? need : 0;
    Vec body = {0};
    put_bytes(c, &body, lex.p, 0xB0);
    for (int o = 0x50; o < 0x70; o += 4) {
        const int32_t v = i32at(c, lex, o);
        if (v >= mid_at && v <= first)
            put_i32(c, (uint8_t *)body.p + o, v + shift);
    }
    put_i32(c, (uint8_t *)body.p + 0x44, nb);
    put_i32(c, (uint8_t *)body.p + 0x4C, im->tri_total);
    grow(c, &body, 1, (size_t)(mid_at + shift - 0xB0));
    const Bytes mid = slice(lex, (uint64_t)mid_at, (uint64_t)(uint32_t)first);
    put_bytes(c, &body, mid.p, mid.n);
    pad16(c, &body);
    double lo_all[3] = {1e30, 1e30, 1e30}, hi_all[3] = {-1e30, -1e30, -1e30};
    OutPart *parts = take(c, sizeof(OutPart) * (size_t)nb);
    for (int k = 0; k < nb; k++) {
        const int b = k < m->nblocks ? k : AT(im->extra, Part *, k - m->nblocks)->base;
        const Part *p = k < m->nblocks ? im->first[k] : AT(im->extra, Part *, k - m->nblocks);
        write_part(c, im, b, p, &parts[k], lo_all, hi_all);
    }
    bounds(c, (uint8_t *)body.p + 0x70, hi_all, 0.0, lo_all, 0.0);
    uint64_t size = body.n + tail.n;
    for (int k = 0; k < nb; k++)
        size += 0x190 + parts[k].geo.n;
    uint8_t *o;
    size_t n;
    if (size <= lex.n) {        /* as the disc's: each part's record with its geometry after it */
        for (int k = 0; k < nb; k++) {
            put_i32(c, (uint8_t *)body.p + 0xB0 + 4 * k, (int64_t)body.n);
            put_i32(c, parts[k].rec + 0x24, 0x190), put_i32(c, parts[k].rec + 0x28, (int64_t)parts[k].geo.n);
            put_bytes(c, &body, parts[k].rec, 0x190);
            put_bytes(c, &body, parts[k].geo.p, parts[k].geo.n);
        }
        if (table.n)
            put_i32(c, (uint8_t *)body.p + 0xA0, (int64_t)body.n);
        put_bytes(c, &body, table.p, table.n);
        put_bytes(c, &body, tail.p, tail.n);
        say(c, "%d parts, %d triangles, %d bytes (the disc's: %d)", nb, im->tri_total, (int)body.n, (int)lex.n);
        n = body.n;
        o = malloc(n ? n : 1);
        if (!o)
            fail(c, "out of memory");
        memcpy(o, body.p, n);
    } else {                    /* more than the room the game keeps for it: the records here, the geometry in the rest */
        const uint64_t at = body.n + 0x190 * (uint64_t)nb;
        Vec rest = {0}, fix = {0};
        for (int k = 0; k < nb; k++) {
            put_i32(c, (uint8_t *)body.p + 0xB0 + 4 * k, (int64_t)body.n);
            put_i32(c, parts[k].rec + 0x24, (int64_t)(at + rest.n - body.n)), put_i32(c, parts[k].rec + 0x28, (int64_t)parts[k].geo.n);
            put32(c, &fix, (uint32_t)(body.n + 0x24));
            put_bytes(c, &body, parts[k].rec, 0x190);
            put_bytes(c, &rest, parts[k].geo.p, parts[k].geo.n);
        }
        if (table.n) {
            put_i32(c, (uint8_t *)body.p + 0xA0, (int64_t)(at + rest.n));
            put32(c, &fix, 0xA0);
        }
        put_bytes(c, &rest, table.p, table.n);
        put_bytes(c, &rest, tail.p, tail.n);
        say(c, "%d parts, %d triangles, %d bytes, of them %d in the game's room (the disc's file: %d)", nb, im->tri_total,
            (int)(body.n + rest.n), (int)body.n, (int)lex.n);
        if (!rest.n) {
            n = body.n;
            o = malloc(n ? n : 1);
            if (!o)
                fail(c, "out of memory");
            memcpy(o, body.p, n);
        } else {
            n = body.n + rest.n + 4 * fix.n + 16;
            o = malloc(n);
            if (!o)
                fail(c, "out of memory");
            memcpy(o, body.p, body.n), memcpy(o + body.n, rest.p, rest.n);
            uint8_t *f = o + body.n + rest.n;
            for (size_t k = 0; k < fix.n; k++)
                wr32(f + 4 * k, AT(fix, uint32_t, k));
            wr32(f + 4 * fix.n, (uint32_t)body.n), wr32(f + 4 * fix.n + 4, (uint32_t)fix.n);
            memcpy(f + 4 * fix.n + 8, "XSGRELOC", 8);
        }
    }
    *out = o, *out_n = n;
}

/* ---- the whole of it ------------------------------------------------------------------------------------------- */

static void log_strangers(C *c, Vec *strangers)
{
    if (!strangers->n)
        return;
    char **s = strangers->p;
    qsort(s, strangers->n, sizeof *s, cmp_str);
    Vec line = {0};
    for (size_t k = 0; k < strangers->n; k++) {
        if (k && !strcmp(s[k - 1], s[k]))
            continue;
        if (line.n)
            put_bytes(c, &line, ", ", 2);
        put_bytes(c, &line, s[k], strlen(s[k]));
    }
    *PUSH(c, &line, char) = 0;
    say(c, "joints the game does not have (%s): their vertices go to the nearest of the model's joints above them; the game moves only "
        "its own", (char *)line.p);
}

static void convert(C *c, XsgGlbOut *out)
{
    const XsgGlbIn *in = c->in;
    Imp *im = take(c, sizeof *im);
    im->in = in, im->out = out;
    if (!in->glb || !in->lex || !in->name)
        fail(c, "nothing to convert");
    model_init(c, &im->m, (Bytes){in->lex, in->lex_size});
    gl_open(c, &im->g, (Bytes){in->glb, in->glb_size});
    const Model *m = &im->m;
    Gl *g = &im->g;
    double (*gworld)[16] = take(c, sizeof(double[16]) * ((size_t)m->samples + 1));
    for (int j = 0; j < m->samples; j++) {
        double inv[16];
        for (int k = 0; k < 16; k++)
            inv[k] = f32at(c, m->lex, (int64_t)m->inv_at + 64 * (int64_t)j + 4 * k);
        inverse(c, inv, gworld[j]);
    }

    /* which of the file's nodes are the model's joints: by name (j00, j01 ...) or, for a skin of as many joints, in order */
    int *joint_of = take(c, sizeof(int) * ((size_t)g->nnodes + 1)), any = 0;
    for (int i = 0; i < g->nnodes; i++) {
        const long long k = match_num(jstr(c, jget(g->nodes->items[i], "name"), "", "a node's name"), "j", "", 1);
        joint_of[i] = k >= 0 && k < m->samples ? (int)k : -1;
        any |= joint_of[i] >= 0;
    }
    if (!any && g->skins) {
        jarr(c, g->skins, "skins");
        for (int s = 0; s < g->skins->n; s++) {
            J *sj = jarr(c, jneed(c, jobj(c, g->skins->items[s], "a skin"), "joints"), "a skin's joints");
            if (sj->n != m->samples)
                continue;
            for (int k = 0; k < sj->n; k++)
                joint_of[jindex(c, sj->items[k], g->nnodes, "a skin's joint")] = k;
            say(c, "the skeleton's joints have other names; they are taken in order");
            break;
        }
    }
    int *moved = take(c, sizeof(int) * ((size_t)g->nnodes + 1)), nmoved = 0;
    for (int i = 0; i < g->nnodes; i++)
        if (joint_of[i] >= 0 && !near(world(c, g, i) + 12, gworld[joint_of[i]] + 12, 3, 0.01))
            moved[nmoved++] = joint_of[i];
    if (nmoved) {
        qsort(moved, (size_t)nmoved, sizeof(int), cmp_int);
        char line[400] = "";
        for (int k = 0; k < nmoved && strlen(line) < sizeof line - 16; k++)
            snprintf(line + strlen(line), sizeof line - strlen(line), "%sj%02d", k ? ", " : "", moved[k]);
        say(c, "joints %s are not where the model's are (more than 1 cm off); the game moves its own joints, so what hangs on them is "
            "drawn as far off", line);
    }

    uploads_init(c, &im->up, (Bytes){in->xtx, in->xtx ? in->xtx_size : 0}, in->name);
    Picture **pictures = import_pictures(c, im);
    Vec errors = {0}, strangers = {0};
    import_meshes(c, im, joint_of, &errors, &strangers);
    log_strangers(c, &strangers);
    for (size_t k = 0; k < errors.n; k++)
        say(c, "%s", AT(errors, char *, k));
    if (!im->groups.n) {
        if (errors.n)
            fail(c, "nothing to draw: %s", AT(errors, char *, 0));
        fail(c, "nothing to draw: no mesh of the file could be used");
    }
    import_parts(c, im, pictures);
    write_lex(c, im, &out->lex, &out->lex_size);
    if (im->news)
        uploads_write(c, &im->up, in->room, &out->xtx, &out->xtx_size);
}

void xsg_glb_free(XsgGlbOut *out)
{
    free(out->lex);
    free(out->xtx);
    for (int k = 0; k < out->npictures; k++)
        free(out->pictures[k].rgba);
    free(out->pictures);
    out->lex = out->xtx = NULL, out->pictures = NULL, out->npictures = 0, out->lex_size = out->xtx_size = 0;
}

/* body(c, ctx) with failures caught: 0, or -1 and why */
static int guarded(const XsgGlbIn *in, void (*body)(C *c, void *ctx), void *ctx, char *why, size_t whysize)
{
    C *c = calloc(1, sizeof *c);
    if (!c) {
        snprintf(why, whysize, "out of memory");
        return -1;
    }
    c->why = why, c->whysize = whysize, c->in = in;
    volatile int ok = 0;    /* (set between setjmp and a longjmp) */
    if (!setjmp(c->jb)) {
        body(c, ctx);
        ok = 1;
    }
    for (int k = 0; k < c->nmem; k++)
        free(c->mem[k]);
    free(c->mem);
    free(c);
    return ok ? 0 : -1;
}

static void convert_body(C *c, void *ctx) { convert(c, ctx); }

int xsg_glb_convert(const XsgGlbIn *in, XsgGlbOut *out)
{
    memset(out, 0, sizeof *out);
    if (!guarded(in, convert_body, out, out->why, sizeof out->why))
        return 0;
    xsg_glb_free(out);          /* (why stays) */
    return -1;
}

typedef struct { const uint8_t *lex; size_t size; uint64_t *bits; } LexReads;
static void reads_body(C *c, void *ctx)
{
    const LexReads *r = ctx;
    Model m;
    model_init(c, &m, (Bytes){r->lex, r->size});
    model_reads(c, &m, r->bits);
}

int xsg_glb_lex_reads(const uint8_t *lex, size_t size, XsgGlbBlocks blocks)
{
    char why[300];
    const XsgGlbIn in = {0};
    LexReads r = {lex, size, blocks};
    return guarded(&in, reads_body, &r, why, sizeof why);
}

typedef struct { const XsgGlbXtx *base, *add; size_t room; int n; uint8_t *out; size_t size; } Join;
static void join_body(C *c, void *ctx)
{
    Join *j = ctx;
    Uploads u;
    memset(&u, 0, sizeof u);
    const char **names = take(c, sizeof *names * ((size_t)j->n + 1));
    for (int k = 0; k < j->n; k++)
        names[k] = j->add[k].name;
    uploads_read(c, &u, (Bytes){j->base->xtx, j->base->size}, names, j->n);
    for (int k = 0; k < j->n; k++)
        uploads_read(c, &u, (Bytes){j->add[k].xtx, j->add[k].size}, NULL, 0);
    uploads_write(c, &u, j->room, &j->out, &j->size);
}

int xsg_glb_join(const XsgGlbXtx *base, size_t room, const XsgGlbXtx *add, int n, uint8_t **out, size_t *size)
{
    char why[300];
    const XsgGlbIn in = {0};
    Join j = {base, add, room, n, NULL, 0};
    const int r = guarded(&in, join_body, &j, why, sizeof why);
    *out = j.out, *size = j.size;
    return r;
}
