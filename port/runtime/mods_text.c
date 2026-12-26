/*
 * Mods, game side: translations (port/docs/MODS.md, "Texts").  A mod's .po files in text/ (gettext, UTF-8) say
 * for a disc file (msgctxt, its path without "data\") what each of its texts (msgid) becomes (msgstr).
 * When the game opens a file that has some, the file is read from the disc, unpacked, the texts put in, and
 * the result handed to the game instead (mods_game.c); texts may be of any length.
 *
 * The files that hold texts, and how they are put back together:
 *   *.evt               scenes (FL00: Java classes): a String constant gets a new Utf8 entry at the end of
 *                       its class's constant pool; the classes and the names after them move along.
 *   umn\*.txt (<msg>)   the U.M.N.'s talks: what is between <msg> and </msg>.
 *   umn\*.uml           mails and the database: line by line; the pictures after the text move along, by
 *                       64 bytes at a time (as they were placed).
 *   umn\*header.lst     the mails' subject and sender as the lists show them.
 *
 * A text is written as port/tools/mods/xsg_text.py exports it: UTF-8; the game's codes (bytes below 0x20 but
 * the line break, and bytes that are no letter) as {XX}; "{" as {7B}.  A letter the game's own font page or
 * JIS has is written in its code, so the PS2's font shows it too; any other is given a code of its own from
 * 0xD8A1 on, which pm_text (pcmenu/pm_common.c) turns into the letter for the modern interface.
 */
#include "xsg_mods.h"
#include "xsg_mods_game.h"
#include "xsg_rt.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

extern void pm_text(char *dst, int size, const char *game);   /* pcmenu/pm_common.c */
extern unsigned char xglFontGetSPcodeSize(unsigned char code, unsigned char *text);   /* src/main/xgl_font.c */

/* the bytes of the code or letter at s[i] (as pm_umn.c put_text steps over them) */
static size_t step(const unsigned char *s, size_t i, size_t n)
{
    const int c = s[i];
    size_t len = 1;
    if (c < 0x20 && c != '\n') {
        unsigned char arg[2] = {c, i + 1 < n ? s[i + 1] : 0};
        len = 1 + (size_t)xglFontGetSPcodeSize((unsigned char)c, arg) + (c == 0x1e);
    } else if (c >= 0x80) {
        len = 2;
    }
    return len < n - i ? len : n - i;
}

/* ---- the game's letters ---- */

#define EXTRA_HI 0xd8
#define EXTRA_MAX ((0xff - EXTRA_HI) * 94)
static unsigned g_extra[EXTRA_MAX];
static int g_nextra;

unsigned xsg_text_glyph(int hi, int lo)
{
    const int i = (hi - EXTRA_HI) * 94 + (lo - 0xa1);
    return lo >= 0xa1 && lo <= 0xfe && i >= 0 && i < g_nextra ? g_extra[i] : '?';
}

static unsigned utf8_next(const unsigned char **s)
{
    const unsigned char *p = *s;
    unsigned u = *p++;
    int more = u >= 0xf0 ? 3 : u >= 0xe0 ? 2 : u >= 0xc0 ? 1 : 0;
    u &= more == 3 ? 7 : more == 2 ? 15 : more == 1 ? 31 : 127;
    while (more-- > 0 && (*p & 0xc0) == 0x80)
        u = u << 6 | (*p++ & 63);
    *s = p;
    return u;
}

static int put_utf8(char *d, unsigned c)
{
    if (c < 0x80)
        return d[0] = (char)c, 1;
    if (c < 0x800)
        return d[0] = (char)(0xc0 | c >> 6), d[1] = (char)(0x80 | (c & 63)), 2;
    if (c < 0x10000)
        return d[0] = (char)(0xe0 | c >> 12), d[1] = (char)(0x80 | ((c >> 6) & 63)), d[2] = (char)(0x80 | (c & 63)), 3;
    return d[0] = (char)(0xf0 | c >> 18), d[1] = (char)(0x80 | ((c >> 12) & 63)), d[2] = (char)(0x80 | ((c >> 6) & 63)),
           d[3] = (char)(0x80 | (c & 63)), 4;
}

/* A two-byte code as the modern interface reads it (pm_text), 0 when it is no letter of its own. */
static unsigned pair_letter(int hi, int lo)
{
    char game[3] = {(char)hi, (char)lo, 0}, u[8];
    pm_text(u, sizeof u, game);
    const unsigned char *p = (const unsigned char *)u;
    const unsigned c = *p ? utf8_next(&p) : 0;
    return *p || c < 0x80 || (c >= 0xe000 && c <= 0xf8ff) ? 0 : c;   /* the pad's buttons stay codes */
}

/* every letter's first code, JIS before the font page (xsg_text.py builds the same) */
typedef struct { unsigned u; unsigned short code; } Letter;
static Letter *g_letter;
static int g_nletter;
static int cmp_letter(const void *a, const void *b)
{
    const Letter *x = a, *y = b;
    return x->u != y->u ? (x->u < y->u ? -1 : 1) : (x->code < y->code ? -1 : x->code > y->code);
}

static void letters(void)
{
    if (g_letter)
        return;
    g_letter = malloc(sizeof *g_letter * 0x31 * 94);
    if (!g_letter)
        return;
    for (int hi = 0xa1; hi <= 0xd1; hi++)
        for (int lo = 0xa1; lo <= 0xfe; lo++) {
            const unsigned u = pair_letter(hi, lo);
            if (u)
                g_letter[g_nletter++] = (Letter){u, (unsigned short)(hi << 8 | lo)};
        }
    qsort(g_letter, (size_t)g_nletter, sizeof *g_letter, cmp_letter);   /* the lowest code of a letter first */
}

static int code_of(unsigned u)
{
    int lo = 0, hi = g_nletter;
    while (lo < hi) {
        const int m = (lo + hi) / 2;
        if (g_letter[m].u < u)
            lo = m + 1;
        else
            hi = m;
    }
    if (lo < g_nletter && g_letter[lo].u == u)
        return g_letter[lo].code;
    for (int i = 0; i < g_nextra; i++)
        if (g_extra[i] == u)
            return (EXTRA_HI + i / 94) << 8 | (0xa1 + i % 94);
    if (g_nextra == EXTRA_MAX || u > 0xffff)   /* pm_text writes three bytes of UTF-8 at most */
        return '?';
    const int i = g_nextra++;
    g_extra[i] = u;
    return (EXTRA_HI + i / 94) << 8 | (0xa1 + i % 94);
}

/* A growing byte buffer. */
typedef struct { unsigned char *p; size_t n, cap; } Buf;
static void put(Buf *b, const void *s, size_t n)
{
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (b->n + n + 1 > cap)
            cap *= 2;
        unsigned char *p = realloc(b->p, cap);
        if (!p)
            return;
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void put1(Buf *b, int c) { unsigned char v = (unsigned char)c; put(b, &v, 1); }

static const char kHex[] = "0123456789ABCDEF";

/* the game's bytes as a text is written (into b, 0-terminated): a code with its arguments as one {...} */
static void decode(Buf *b, const unsigned char *s, size_t n)
{
    char u[8];
    for (size_t i = 0; i < n;) {
        const int c = s[i];
        if (c == '\n' || (c >= 0x20 && c < 0x7f && c != '{')) {
            put1(b, c);
            i++;
            continue;
        }
        if (c >= 0x80 && i + 1 < n) {
            const unsigned l = pair_letter(c, s[i + 1]);
            if (l && code_of(l) == (c << 8 | s[i + 1])) {
                put(b, u, (size_t)put_utf8(u, l));
                i += 2;
                continue;
            }
        }
        const size_t len = c < 0x20 ? step(s, i, n) : 1;
        put1(b, '{');
        for (size_t k = 0; k < len; k++) {
            const char x[2] = {kHex[s[i + k] >> 4], kHex[s[i + k] & 15]};
            put(b, x, 2);
        }
        put1(b, '}');
        i += len;
    }
    put(b, "", 0);
}

static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

/* a written text in the game's bytes */
static void encode(Buf *b, const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        size_t h = 0;
        while (p[0] == '{' && hexval(p[1 + h]) >= 0 && hexval(p[2 + h]) >= 0)
            h += 2;
        if (h && p[1 + h] == '}') {
            for (size_t k = 0; k < h; k += 2)
                put1(b, hexval(p[1 + k]) << 4 | hexval(p[2 + k]));
            p += h + 2;
        } else if (*p < 0x80) {
            if (*p != '\r')
                put1(b, *p);
            p++;
        } else {
            const int code = code_of(utf8_next(&p));
            if (code > 0xff)
                put1(b, code >> 8);
            put1(b, code & 0xff);
        }
    }
}

/* ---- the .po files ---- */

typedef struct { char *ctx, *id, *str; int order; } Po;
static Po *g_po;
static int g_npo, g_cap, g_loaded, g_order;

static int cmp_po(const void *a, const void *b)
{
    const Po *x = a, *y = b;
    int c = strcmp(x->ctx, y->ctx);
    if (!c)
        c = strcmp(x->id, y->id);
    return c ? c : x->order - y->order;
}

static char *dup_buf(Buf *b)
{
    char *s = (char *)(b->p ? b->p : (unsigned char *)calloc(1, 1));
    b->p = NULL;
    b->n = b->cap = 0;
    return s;
}

/* a disc path as msgctxt names it: lower case, '\' */
static void ctx_norm(char *s)
{
    for (; *s; s++)
        *s = *s == '/' ? '\\' : (char)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
}

static void add_po(Buf *ctx, Buf *id, Buf *str, int fuzzy)
{
    if (!id->n || !str->n || fuzzy || !ctx->n) {
        free(ctx->p), free(id->p), free(str->p);
        memset(ctx, 0, sizeof *ctx), memset(id, 0, sizeof *id), memset(str, 0, sizeof *str);
        return;
    }
    if (g_npo == g_cap) {
        int cap = g_cap ? g_cap * 2 : 1024;
        Po *p = realloc(g_po, (size_t)cap * sizeof *p);
        if (!p)
            return;
        g_po = p;
        g_cap = cap;
    }
    Po *e = &g_po[g_npo++];
    e->ctx = dup_buf(ctx);
    ctx_norm(e->ctx);
    e->id = dup_buf(id);
    e->str = dup_buf(str);
    e->order = g_order++;
}

/* "..." with C escapes, onto b */
static void po_string(Buf *b, const char *s)
{
    while (*s && *s != '"')
        s++;
    if (*s++ != '"')
        return;
    for (; *s && *s != '"'; s++) {
        if (*s != '\\' || !s[1]) {
            put1(b, *s);
            continue;
        }
        switch (*++s) {
        case 'n': put1(b, '\n'); break;
        case 't': put1(b, '\t'); break;
        case 'r': break;
        default: put1(b, *s); break;
        }
    }
}

static void load_po(void *unused, const char *rel, const char *path)
{
    (void)unused;
    const size_t n = strlen(rel);
    if (n < 3 || strcasecmp(rel + n - 3, ".po"))
        return;
    FILE *f = xsg_mods_fopen(path, "rb");
    if (!f) {
        xsg_logf("[mods] %s cannot be read\n", path);
        return;
    }
    /* An entry starts at its msgctxt, or at a msgid without one; a "#, fuzzy" before it is its. */
    Buf ctx = {0}, id = {0}, str = {0}, *into = NULL;
    int open = 0, skip = 0, flagged = 0, before = g_npo;
    char line[8192];
    while (fgets(line, sizeof line, f)) {
        char *l = line;
        while (*l == ' ' || *l == '\t')
            l++;
        if (*l == '#') {
            if (l[1] == ',' && strstr(l, "fuzzy"))
                flagged = 1;
            continue;
        }
        const int is_ctx = !strncmp(l, "msgctxt", 7), is_id = !strncmp(l, "msgid", 5) && strncmp(l, "msgid_plural", 12);
        if (is_ctx || (is_id && into != &ctx)) {
            if (open)
                add_po(&ctx, &id, &str, skip);
            open = 1, skip = flagged, flagged = 0;
        }
        if (is_ctx)
            into = &ctx;
        else if (is_id)
            into = &id;
        else if (!strncmp(l, "msgid_plural", 12))
            into = NULL, skip = 1;          /* plural forms: the game has none */
        else if (!strncmp(l, "msgstr", 6))
            into = &str;
        else if (*l != '"')
            continue;
        if (into)
            po_string(into, l);
    }
    if (open)
        add_po(&ctx, &id, &str, skip);
    free(ctx.p), free(id.p), free(str.p);
    fclose(f);
    xsg_logf("[mods] %s: %d texts\n", path, g_npo - before);
}

/* The names in the program (msgctxt "name: item" and so on, xsg_text.py names.po): the original's bytes, what a mod
   makes of them, and which kind of name it is.  Asked for as the port shows them (xsg_text_name), so a name may
   grow past the game's fixed fields. */
typedef struct { char *key, *str; const char *kind; } Name;
static Name *g_name;
static int g_nname;
#define NAME_CTX "name: "

static int cmp_name(const void *a, const void *b)
{
    const Name *x = a, *y = b;
    const int c = strcmp(x->key, y->key);
    return c ? c : strcmp(x->kind, y->kind);
}

static void names(void)
{
    const size_t pre = strlen(NAME_CTX);
    for (int i = 0; i < g_npo; i++) {
        if (strncmp(g_po[i].ctx, NAME_CTX, pre))
            continue;
        Name *p = realloc(g_name, (size_t)(g_nname + 1) * sizeof *p);
        if (!p)
            return;
        g_name = p;
        Buf k = {0}, v = {0};
        encode(&k, g_po[i].id);
        encode(&v, g_po[i].str);
        g_name[g_nname].key = dup_buf(&k);
        g_name[g_nname].str = dup_buf(&v);
        g_name[g_nname++].kind = g_po[i].ctx + pre;
    }
    qsort(g_name, (size_t)g_nname, sizeof *g_name, cmp_name);
}

static void load(void)
{
    if (g_loaded)
        return;
    g_loaded = 1;
    if (!xsg_mods_active())
        return;
    xsg_mods_each(XSG_MOD_TEXT, load_po, NULL);
    if (!g_npo)
        return;
    letters();
    qsort(g_po, (size_t)g_npo, sizeof *g_po, cmp_po);
    int k = 0;   /* the same text in two mods: the first mod's */
    for (int i = 0; i < g_npo; i++) {
        if (k && !strcmp(g_po[k - 1].ctx, g_po[i].ctx) && !strcmp(g_po[k - 1].id, g_po[i].id)) {
            free(g_po[i].ctx), free(g_po[i].id), free(g_po[i].str);
            continue;
        }
        g_po[k++] = g_po[i];
    }
    g_npo = k;
    names();
}

void xsg_text_reset(void)
{
    for (int i = 0; i < g_nname; i++)
        free(g_name[i].key), free(g_name[i].str);
    free(g_name);
    g_name = NULL;
    g_nname = 0;
    for (int i = 0; i < g_npo; i++)
        free(g_po[i].ctx), free(g_po[i].id), free(g_po[i].str);
    free(g_po);
    g_po = NULL;
    g_npo = g_cap = g_loaded = 0;
}

static int first_of(const char *ctx)
{
    int lo = 0, hi = g_npo;
    while (lo < hi) {
        const int m = (lo + hi) / 2;
        if (strcmp(g_po[m].ctx, ctx) < 0)
            lo = m + 1;
        else
            hi = m;
    }
    return lo < g_npo && !strcmp(g_po[lo].ctx, ctx) ? lo : -1;
}

typedef struct {
    const char *ctx;
    int from;       /* its first entry */
    int used, seen;
} Job;

/* the game's bytes s[0..n) as written in the job's file: its translation, encoded onto out; 0 when it has none */
static int translate(Job *j, const unsigned char *s, size_t n, Buf *out)
{
    Buf t = {0};
    decode(&t, s, n);
    j->seen++;
    const char *text = t.p ? (const char *)t.p : "";
    int lo = j->from, hi = g_npo, found = -1;
    while (lo < hi) {
        const int m = (lo + hi) / 2;
        const int c = strcmp(g_po[m].ctx, j->ctx);
        if (c < 0 || (!c && strcmp(g_po[m].id, text) < 0))
            lo = m + 1;
        else
            hi = m;
    }
    if (lo < g_npo && !strcmp(g_po[lo].ctx, j->ctx) && !strcmp(g_po[lo].id, text))
        found = lo;
    free(t.p);
    if (found < 0)
        return 0;
    encode(out, g_po[found].str);
    j->used++;
    return 1;
}

/* ---- the disc's archives ---- */

typedef struct { uint32_t lsn, size; char name[16]; unsigned char date[8]; } CdFile;
extern int sceCdLayerSearchFile(CdFile *fp, const char *name, int layer);   /* disc.c */

/* The game's archive indexes, in the order it looks in them (xgl_cd.c xglCdArcInit); a layer 0 search goes on to
 * layer 1 (disc.c). */
#define INDEXES 3
static unsigned char *g_index[INDEXES];
static uint32_t g_index_lsn[INDEXES], g_index_len[INDEXES];

static void load_index(int i)
{
    static const char *const name[INDEXES] = {"\\XENOSAGA.00;1", "\\XENOSAGA.10;1", "\\XENOSAGA.20;1"};
    CdFile f;
    unsigned char head[2048];
    static char tried[INDEXES];
    if (tried[i])
        return;
    tried[i] = 1;
    if (!sceCdLayerSearchFile(&f, name[i], 0) || xsg_disc_read(f.lsn, 1, head))
        return;
    const uint32_t sectors = head[0] ? head[0] : 1;
    unsigned char *p = malloc(sectors * 2048);
    if (!p || xsg_disc_read(f.lsn, sectors, p)) {
        free(p);
        return;
    }
    g_index[i] = p;
    g_index_lsn[i] = f.lsn;
    g_index_len[i] = sectors * 2048;
}

/* each file of index i as xglCdGetFilePosSub walks it ("umn\\0001.uml"), to fn until it returns 1; 1 then */
typedef int (*IndexFn)(void *ctx, const char *path, uint32_t lsn, uint32_t size);
static int walk_index(int i, IndexFn fn, void *ctx)
{
    const unsigned char *d = g_index[i];
    const uint32_t len = g_index_len[i];
    char cur[512];
    int lens[64], depth = 0;
    lens[0] = 0;
    for (uint32_t p = 1; d && p + 1 < len && d[p];) {
        const int b = d[p], n = b & 0x3f;
        if (n < 2 || p + (uint32_t)n + 10 > len)
            return 0;
        if (b & 0x80) {
            depth -= d[p + 1];
            if (depth < 0 || depth >= 63 || lens[depth] + n > (int)sizeof cur - 1)
                return 0;
            memcpy(cur + lens[depth], d + p + 2, (size_t)n - 2);
            cur[lens[depth] + n - 2] = '\\';
            lens[depth + 1] = lens[depth] + n - 1;
            depth++;
            p += (uint32_t)n;
        } else {
            const int at = lens[depth];
            if (at + n > (int)sizeof cur)
                return 0;
            memcpy(cur + at, d + p + 1, (size_t)n - 1);
            cur[at + n - 1] = 0;
            p += (uint32_t)n;
            if (fn(ctx, cur, g_index_lsn[i] + (d[p] | d[p + 1] << 8 | (uint32_t)d[p + 2] << 16),
                   d[p + 3] | d[p + 4] << 8 | (uint32_t)d[p + 5] << 16 | (uint32_t)d[p + 6] << 24))
                return 1;
            p += 7 + ((b & 0x40) ? 3 : 0);
        }
    }
    return 0;
}

typedef struct { const char *path; uint32_t lsn, size; } Find;
static int find_one(void *ctx, const char *path, uint32_t lsn, uint32_t size)
{
    Find *f = ctx;
    if (strcasecmp(path, f->path))
        return 0;
    f->lsn = lsn, f->size = size;
    return 1;
}

/* where path ("umn\\0001.uml") is; 1 when found */
static int find_in_index(int i, const char *path, uint32_t *lsn, uint32_t *size)
{
    Find f = {path, 0, 0};
    if (!walk_index(i, find_one, &f))
        return 0;
    *lsn = f.lsn, *size = f.size;
    return 1;
}

typedef struct { void (*fn)(void *ctx, const char *path); void *ctx; } Each;
static int each_one(void *ctx, const char *path, uint32_t lsn, uint32_t size)
{
    (void)lsn, (void)size;
    const Each *e = ctx;
    e->fn(e->ctx, path);
    return 0;
}

void xsg_disc_list(void (*fn)(void *ctx, const char *path), void *ctx)
{
    Each e = {fn, ctx};
    for (int i = 0; i < INDEXES; i++)
        load_index(i), walk_index(i, each_one, &e);
}

static uint32_t le32(const unsigned char *p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void set32(unsigned char *p, uint32_t v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8), p[2] = (unsigned char)(v >> 16), p[3] = (unsigned char)(v >> 24); }

/* xglArxExtract (src/main/xgl_timer0.c): "ARX", size, packed size, 0, a table of 30 words, the bit stream */
static unsigned char *unpack(unsigned char *src, uint32_t n, uint32_t *size)
{
    if (n < 0x88 || le32(src) != 0x585241 || le32(src + 12))
        return *size = n, src;
    const uint32_t want = le32(src + 4) / 4, words = (n - 0x88) / 4;
    uint32_t table[30], *out = malloc((size_t)want * 4 + 4), pos = 0, value = 0, count = 0;
    if (!out)
        return free(src), NULL;
    for (int i = 0; i < 30; i++)
        table[i] = le32(src + 16 + i * 4);
    for (uint32_t o = 0; o < want; o++) {
        uint32_t bit, v;
        if (!count)
            value = pos < words ? le32(src + 0x88 + pos++ * 4) : 0, count = 32;
        bit = value >> 31, value <<= 1, count--;
        if (!bit) {
            v = pos < words ? le32(src + 0x88 + pos++ * 4) : 0;
        } else {
            uint32_t nb = 1, k = 0, r = 0;
            for (;;) {
                if (!count)
                    value = pos < words ? le32(src + 0x88 + pos++ * 4) : 0, count = 32;
                bit = value >> 31, value <<= 1, count--;
                if (!bit)
                    break;
                k += 1u << nb;
                nb++;
            }
            for (uint32_t i = 0; i < nb; i++) {
                if (!count)
                    value = pos < words ? le32(src + 0x88 + pos++ * 4) : 0, count = 32;
                r = r << 1 | value >> 31, value <<= 1, count--;
            }
            v = k + r < 30 ? table[k + r] : 0;
        }
        out[o] = v;
    }
    *size = le32(src + 4);
    free(src);
    return (unsigned char *)out;
}

unsigned char *xsg_disc_file(const char *path, uint32_t *size)
{
    uint32_t lsn, n;
    int found = 0;
    for (int i = 0; i < INDEXES && !found; i++)
        load_index(i), found = find_in_index(i, path, &lsn, &n);
    if (!found)
        return NULL;
    unsigned char *b = malloc((size_t)n + 2048);
    if (!b || xsg_disc_read(lsn, (n + 2047) / 2048, b)) {
        free(b);
        return NULL;
    }
    return unpack(b, n, size);
}

/* ---- putting texts in ---- */

static const unsigned char *find(const unsigned char *p, const unsigned char *end, const char *what)
{
    const size_t n = strlen(what);
    for (; p + n <= end; p++)
        if (!memcmp(p, what, n))
            return p;
    return NULL;
}

static uint16_t be16(const unsigned char *p) { return (uint16_t)(p[0] << 8 | p[1]); }

/* One class: each String constant with a translation points to a new Utf8 entry at the end of the pool. */
static void patch_class(Job *j, const unsigned char *c, uint32_t n, Buf *out)
{
    if (n < 10 || be16(c) != 0xcafe || be16(c + 2) != 0xbabe) {
        put(out, c, n);
        return;
    }
    const int count = be16(c + 8);
    uint32_t *at = calloc((size_t)count + 1, sizeof *at);   /* where entry i starts */
    uint32_t p = 10;
    for (int i = 1; i < count && at; i++) {
        at[i] = p;
        if (p >= n)
            break;
        switch (c[p]) {
        case 1: p += 3 + (p + 2 < n ? be16(c + p + 1) : 0); break;
        case 3: case 4: case 9: case 10: case 11: case 12: p += 5; break;
        case 5: case 6: p += 9, i++; break;
        case 7: case 8: p += 3; break;
        default: p = n + 1; break;   /* not a class this knows: left as it is */
        }
    }
    if (!at || p > n) {
        free(at);
        put(out, c, n);
        return;
    }
    const uint32_t pool_end = p;
    Buf pool = {0}, extra = {0};
    put(&pool, c, pool_end);
    int added = 0;
    for (int i = 1; i < count; i++) {
        if (c[at[i]] != 8)
            continue;
        const int u = be16(c + at[i] + 1);
        if (u <= 0 || u >= count || c[at[u]] != 1)
            continue;
        const unsigned char *s = c + at[u] + 3;
        uint32_t len = be16(c + at[u] + 1);
        const int nul = len && !s[len - 1];
        Buf t = {0};
        if (!translate(j, s, len - (uint32_t)nul, &t) || count + added >= 0xffff || t.n + (size_t)nul > 0xffff) {
            free(t.p);
            continue;
        }
        if (nul)
            put1(&t, 0);
        const unsigned char head[3] = {1, (unsigned char)(t.n >> 8), (unsigned char)t.n};
        put(&extra, head, 3);
        put(&extra, t.p, t.n);
        free(t.p);
        const int idx = count + added++;
        pool.p[at[i] + 1] = (unsigned char)(idx >> 8);
        pool.p[at[i] + 2] = (unsigned char)idx;
    }
    if (pool.p) {
        pool.p[8] = (unsigned char)((count + added) >> 8);
        pool.p[9] = (unsigned char)(count + added);
        put(out, pool.p, pool.n);
    }
    put(out, extra.p, extra.n);
    put(out, c + pool_end, n - pool_end);
    free(pool.p);
    free(extra.p);
    free(at);
}

/* FL00: "FL00", 0, 1, size, the names' offset, ?, count; then {name, its length, data, its length} per class;
   the classes 4-byte aligned; the names at the end */
static int patch_fl00(Job *j, const unsigned char *d, uint32_t n, Buf *out)
{
    if (n < 0x14 || memcmp(d, "FL00", 4))
        return 0;
    const uint32_t count = d[0x12] | d[0x13] << 8, names = le32(d + 0x0c), head = 0x14 + count * 16;
    if (head > n || names > n || names < head)
        return 0;
    put(out, d, head);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t off = le32(d + 0x14 + i * 16 + 8), len = le32(d + 0x14 + i * 16 + 12);
        if (off > n || len > n - off)
            return 0;
        while (out->n & 3)
            put1(out, 0);
        const uint32_t at = (uint32_t)out->n;
        patch_class(j, d + off, len, out);
        set32(out->p + 0x14 + i * 16 + 8, at);
        set32(out->p + 0x14 + i * 16 + 12, (uint32_t)out->n - at);
    }
    while (out->n & 3)
        put1(out, 0);
    const uint32_t moved = (uint32_t)out->n - names;
    put(out, d + names, n - names);
    for (uint32_t i = 0; i < count; i++)
        set32(out->p + 0x14 + i * 16, le32(out->p + 0x14 + i * 16) + moved);
    set32(out->p + 0x08, (uint32_t)out->n);
    set32(out->p + 0x0c, names + moved);
    return 1;
}

/* the U.M.N.'s talks: <msg> (a line break) the text (a line break) </msg> */
static int patch_msgs(Job *j, const unsigned char *d, uint32_t n, Buf *out)
{
    const unsigned char *p = d, *end = d + n;
    int any = 0;
    while (p < end) {
        const unsigned char *m = find(p, end, "<msg>");
        const unsigned char *e = m ? find(m, end, "</msg>") : NULL;
        if (!m || !e)
            break;
        const unsigned char *s = m + 5;
        s += s < e && *s == '\r';
        s += s < e && *s == '\n';
        const unsigned char *t = e;
        t -= t > s && t[-1] == '\n';
        t -= t > s && t[-1] == '\r';
        put(out, p, (size_t)(s - p));
        Buf tr = {0};
        if (translate(j, s, (size_t)(t - s), &tr))
            put(out, tr.p, tr.n);
        else
            put(out, s, (size_t)(t - s));
        free(tr.p);
        p = t;
        any = 1;
    }
    put(out, p, (size_t)(end - p));
    return any;
}

/* lines of a text, each translated where it can be */
static void patch_lines(Job *j, const unsigned char *s, size_t n, Buf *out)
{
    for (size_t i = 0; i <= n;) {
        size_t e = i;
        while (e < n && s[e] != '\n')
            e += step(s, e, n);
        Buf tr = {0};
        if (translate(j, s + i, e - i, &tr))
            put(out, tr.p, tr.n);
        else
            put(out, s + i, e - i);
        free(tr.p);
        if (e < n)
            put1(out, '\n');
        i = e + 1;
    }
}

/* a mail or a database page: "UML", 0, ..., eight {offset, x, y} of its pictures at 0x20, the text at 0x60 */
static int patch_uml(Job *j, const unsigned char *d, uint32_t n, Buf *out)
{
    if (n < 0x60 || memcmp(d, "UML", 4))
        return 0;
    uint32_t region = n;
    for (int i = 0; i < 8; i++) {
        const uint32_t at = le32(d + 0x20 + i * 8);
        if (at >= 0x60 && at < region)
            region = at;
    }
    const unsigned char *t = d + 0x60;
    size_t tn = 0;   /* to its 0: a code's argument may be 0 too */
    while (tn < region - 0x60 && t[tn])
        tn += step(t, tn, region - 0x60);
    put(out, d, 0x60);
    patch_lines(j, t, tn, out);
    put1(out, 0);
    while (out->n < region || (out->n - region) % 64)   /* the pictures keep their alignment */
        put1(out, 0);
    const uint32_t moved = (uint32_t)out->n - region;
    put(out, d + region, n - region);
    for (int i = 0; i < 8; i++) {
        const uint32_t at = le32(out->p + 0x20 + i * 8);
        if (at >= region)
            set32(out->p + 0x20 + i * 8, at + moved);
    }
    return 1;
}

/* header.lst, dbheader.lst: {size, id, a .uml's first 0x60 bytes, its two first lines, each ending in 0}... */
static int patch_lst(Job *j, const unsigned char *d, uint32_t n, Buf *out)
{
    uint32_t p = 0;
    while (p + 4 <= n) {
        const uint32_t size = le32(d + p);
        if (!size || size > n - p - 4 || size < 4 + 0x60) {
            break;
        }
        const size_t rec = out->n;
        put(out, d + p, 4 + 4 + 0x60);
        const unsigned char *s = d + p + 4 + 4 + 0x60, *e = d + p + 4 + size;
        for (int line = 0; line < 2 && s < e; line++) {
            const unsigned char *z = memchr(s, 0, (size_t)(e - s));
            const size_t len = z ? (size_t)(z - s) : (size_t)(e - s);
            Buf tr = {0};
            if (translate(j, s, len, &tr))
                put(out, tr.p, tr.n);
            else
                put(out, s, len);
            free(tr.p);
            put1(out, 0);
            s += len + 1;
        }
        while ((out->n - rec) & 3)
            put1(out, 0);
        set32(out->p + rec, (uint32_t)(out->n - rec - 4));
        p += size + 4;
    }
    put(out, d + p, n - p);
    return 1;
}

int xsg_text_file(const char *path, unsigned char **data, uint32_t *size)
{
    load();
    if (!g_npo)
        return 0;
    char ctx[400];
    snprintf(ctx, sizeof ctx, "%s", path);
    ctx_norm(ctx);
    Job j = {ctx, first_of(ctx), 0, 0};
    if (j.from < 0)
        return 0;
    uint32_t n;
    unsigned char *d = xsg_disc_file(path, &n);
    if (!d) {
        xsg_logf("[mods] %s has texts in a mod, but it is not in the disc's archives\n", path);
        return 0;
    }
    const size_t len = strlen(ctx);
    Buf out = {0};
    int ok;
    if (len > 4 && !strcmp(ctx + len - 4, ".evt"))
        ok = patch_fl00(&j, d, n, &out);
    else if (len > 4 && !strcmp(ctx + len - 4, ".uml"))
        ok = patch_uml(&j, d, n, &out);
    else if (len > 4 && !strcmp(ctx + len - 4, ".lst"))
        ok = patch_lst(&j, d, n, &out);
    else if (len > 4 && !strcmp(ctx + len - 4, ".txt"))
        ok = patch_msgs(&j, d, n, &out);
    else
        ok = 0;
    free(d);
    if (!ok || !j.used) {
        xsg_logf("[mods] %s: %s\n", path, ok ? "none of its texts is in the mods' .po files" : "not a file whose texts a mod can change");
        free(out.p);
        return 0;
    }
    xsg_logf("[mods] %s: %d of %d texts from mods (%u -> %u bytes)\n", path, j.used, j.seen, n, (unsigned)out.n);
    *data = out.p;
    *size = (uint32_t)out.n;
    return 1;
}

int xsg_text_name(const char *game, const char *kind, char *out, int size)
{
    xsg_mod_refresh();
    load();
    if (!g_nname || !game || !*game || size <= 0)
        return 0;
    int lo = 0, hi = g_nname;
    while (lo < hi) {
        const int m = (lo + hi) / 2;
        if (strcmp(g_name[m].key, game) < 0)
            lo = m + 1;
        else
            hi = m;
    }
    if (lo == g_nname || strcmp(g_name[lo].key, game))
        return 0;
    int pick = lo;   /* the kind asked for, else the first kind that has it */
    for (int k = lo; kind && k < g_nname && !strcmp(g_name[k].key, game); k++)
        if (!strcmp(g_name[k].kind, kind)) {
            pick = k;
            break;
        }
    snprintf(out, (size_t)size, "%s", g_name[pick].str);
    return 1;
}
