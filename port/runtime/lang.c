/*
 * The port's own words in other languages: the .po reader, the plural rules, the placeholder check and the printf that
 * lets placeholders change places.  See xsg_lang.h and port/docs/TRANSLATING.md.
 *
 * A .po file comes from a stranger.  Nothing in it is trusted: a file over 16 MB, a text over 64 KB, bytes that are no
 * UTF-8, a line the format does not know, a Plural-Forms that is no expression, all of it is left out (English shows), and
 * a translation goes to printf only after its placeholders have been checked against the English the code passes (TF):
 * Windows' printf knows no %2$s, so each placeholder is printed on its own here, by the English's types.
 */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "xsg_lang.h"
#include "xsg_mods.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PO_MAX_FILE (16u << 20)
#define PO_MAX_TEXT (64u << 10)
#define PO_MAX_ENTRIES 200000
#define PO_FORMS 8      /* plural forms a language may have */
#define PO_ARGS 16      /* placeholders of one text */
#define PO_NODES 200    /* of a Plural-Forms expression */

/* ------------------------------------------------------------- the log */
#ifdef XSG_DEFAULT_GAME_DIR   /* compiled into the game: its log */
#include "xsg_rt.h"
static void log_default(const char *line) { xsg_logf("%s\n", line); }
#else
static void log_default(const char *line) { fprintf(stderr, "%s\n", line); }
#endif
static void (*g_log)(const char *) = log_default;
void xsg_lang_set_log(void (*fn)(const char *line)) { g_log = fn ? fn : log_default; }

static void say(const char *fmt, ...) XSG_LANG_FMT(1, 2);
static void say(const char *fmt, ...)
{
    char b[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    g_log(b);
}

/* ------------------------------------------------------------- UTF-8 */
/* The next letter, or -1 at a byte that is not where a letter of valid UTF-8 starts (overlong, a surrogate, past U+10FFFF) */
static long utf8_next(const unsigned char **s, const unsigned char *end)
{
    const unsigned char *p = *s;
    unsigned c = *p++;
    int more = 0;
    unsigned least = 0;
    if (c >= 0xf0 && c <= 0xf4) more = 3, c &= 7, least = 0x10000;
    else if (c >= 0xe0 && c <= 0xef) more = 2, c &= 15, least = 0x800;
    else if (c >= 0xc2 && c <= 0xdf) more = 1, c &= 31, least = 0x80;
    else if (c >= 0x80) return -1;
    if (end - p < more)
        return -1;
    for (int i = 0; i < more; i++, p++) {
        if ((*p & 0xc0) != 0x80)
            return -1;
        c = c << 6 | (*p & 63);
    }
    if (c < least || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
        return -1;
    *s = p;
    return (long)c;
}

static int utf8_ok(const char *s)
{
    const unsigned char *p = (const unsigned char *)s, *end = p + strlen(s);
    while (p < end)
        if (utf8_next(&p, end) < 0)
            return 0;
    return 1;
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

/* ------------------------------------------------------------- placeholders */
enum { A_NONE, A_INT, A_LONG, A_LLONG, A_SIZE, A_IMAX, A_PTRDIFF, A_DOUBLE, A_LDOUBLE, A_STR, A_PTR };

typedef struct {
    const char *at;   /* the '%' */
    int len;          /* up to and with the conversion */
    int arg;          /* 1-based */
    int wstar, pstar; /* the arguments of a '*' width or precision, 0: none */
    char conv;
    char flags[6], width[12], prec[12], size[3];   /* as written, without the positions */
} Spec;

typedef struct {
    Spec s[32];
    int n;            /* placeholders */
    int args;         /* the highest argument */
    int type[PO_ARGS + 1];
} Specs;

static int set_type(Specs *o, int arg, int t)
{
    if (arg < 1 || arg > PO_ARGS)
        return 0;
    if (o->type[arg] && o->type[arg] != t)
        return 0;
    o->type[arg] = t;
    if (arg > o->args)
        o->args = arg;
    return 1;
}

/* "N$" after a '%' or a '*': N, and p past it; 0 when there is none */
static int position(const char **p)
{
    const char *q = *p;
    int v = 0;
    while (*q >= '0' && *q <= '9' && v < 1000)
        v = v * 10 + (*q++ - '0');
    if (q == *p || *q != '$')
        return 0;
    *p = q + 1;
    return v;
}

/* The placeholders of s; 0 when s is no format printf could take safely here (an unknown conversion, %n, positions mixed
   with none, more than 16 arguments, one argument of two kinds). */
static int parse_specs(const char *s, Specs *o)
{
    memset(o, 0, sizeof *o);
    int next = 1, positional = -1;
    for (const char *p = s; *p; p++) {
        if (*p != '%')
            continue;
        if (p[1] == '%') {
            p++;
            continue;
        }
        if (o->n == (int)(sizeof o->s / sizeof o->s[0]))
            return 0;
        Spec *sp = &o->s[o->n++];
        memset(sp, 0, sizeof *sp);
        sp->at = p;
        const char *q = p + 1;
        const int pos = position(&q);
        if (positional < 0)
            positional = pos > 0;
        else if (positional != (pos > 0))
            return 0;
        size_t k = 0;
        while (*q && strchr("-+ #0", *q) && k + 1 < sizeof sp->flags)
            sp->flags[k++] = *q++;
        if (strchr("-+ #0", *q))
            return 0;
        k = 0;
        if (*q == '*') {
            q++;
            const int wp = position(&q);
            if ((wp > 0) != (positional == 1))
                return 0;
            sp->wstar = positional == 1 ? wp : next++;
            if (!set_type(o, sp->wstar, A_INT))
                return 0;
        } else {
            while (*q >= '0' && *q <= '9' && k + 1 < sizeof sp->width)
                sp->width[k++] = *q++;
            if (*q >= '0' && *q <= '9')
                return 0;
        }
        if (*q == '.') {
            q++;
            k = 0;
            sp->prec[k++] = '.';
            if (*q == '*') {
                q++;
                const int pp = position(&q);
                if ((pp > 0) != (positional == 1))
                    return 0;
                sp->pstar = positional == 1 ? pp : next++;
                if (!set_type(o, sp->pstar, A_INT))
                    return 0;
            } else {
                while (*q >= '0' && *q <= '9' && k + 1 < sizeof sp->prec)
                    sp->prec[k++] = *q++;
                if (*q >= '0' && *q <= '9')
                    return 0;
            }
        }
        int size = 0;   /* 0, 'H' hh, 'h', 'l', 'q' ll, 'z', 'j', 't', 'L' */
        if (q[0] == 'h' && q[1] == 'h') size = 'H', q += 2;
        else if (q[0] == 'l' && q[1] == 'l') size = 'q', q += 2;
        else if (*q && strchr("hlzjtL", *q)) size = *q++;
        sp->conv = *q;
        if (!*q)
            return 0;
        int t;
        switch (*q) {
        case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': case 'c':
            if (*q == 'c' && size)
                return 0;
            t = !size || size == 'H' || size == 'h' ? A_INT : size == 'l' ? A_LONG : size == 'q' ? A_LLONG
                : size == 'z' ? A_SIZE : size == 'j' ? A_IMAX : size == 't' ? A_PTRDIFF : A_NONE;
            break;
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
            t = !size || size == 'l' ? A_DOUBLE : size == 'L' ? A_LDOUBLE : A_NONE;
            break;
        case 's': t = size ? A_NONE : A_STR; break;
        case 'p': t = size ? A_NONE : A_PTR; break;
        default: t = A_NONE; break;   /* %n among them: it writes */
        }
        if (t == A_NONE)
            return 0;
        k = 0;
        if (size == 'H') sp->size[k++] = 'h', sp->size[k++] = 'h';
        else if (size == 'q') sp->size[k++] = 'l', sp->size[k++] = 'l';
        else if (size) sp->size[k++] = (char)size;
        sp->arg = positional == 1 ? pos : next++;
        if (!set_type(o, sp->arg, t))
            return 0;
        sp->len = (int)(q + 1 - p);
        p = q;
    }
    for (int i = 1; i <= o->args; i++)   /* "%2$s" alone: what would the first be? */
        if (!o->type[i])
            return 0;
    return 1;
}

int xsg_po_fits(const char *english, const char *tr, int plural)
{
    Specs e, t;
    if (!parse_specs(english, &e) || !parse_specs(tr, &t) || t.args > e.args)
        return 0;
    int used[PO_ARGS + 1] = {0};
    for (int i = 1; i <= t.args; i++) {
        if (t.type[i] != e.type[i])
            return 0;
        used[i] = 1;
    }
    for (int i = 0; i < t.n; i++)
        used[t.s[i].arg] = 2;
    for (int i = 1; i <= e.args; i++)
        if (!used[i] && !plural)   /* a plural form may leave the count out ("one item") */
            return 0;
    return 1;
}

typedef union {
    int i;
    long l;
    long long ll;
    size_t z;
    intmax_t j;
    ptrdiff_t t;
    double d;
    long double ld;
    const char *s;
    void *p;
} Val;

/* Appends to buf at *at (what does not fit is counted, not written) */
static void put(char *buf, size_t size, size_t *at, const char *s, size_t n)
{
    if (*at < size) {
        const size_t room = size - 1 - *at;
        memcpy(buf + *at, s, n < room ? n : room);
    }
    *at += n;
}

static int one_spec(char *dst, size_t room, const Spec *sp, const Val *v, int type)
{
    char f[48];
    snprintf(f, sizeof f, "%%%s%s%s%s%c", sp->flags, sp->wstar ? "*" : sp->width,
             sp->pstar ? ".*" : sp->prec, sp->size, sp->conv);
    const int w = sp->wstar ? v[sp->wstar].i : 0, pr = sp->pstar ? v[sp->pstar].i : 0;
    const Val a = v[sp->arg];
#define ONE(x)                                                                                     \
    (sp->wstar && sp->pstar ? snprintf(dst, room, f, w, pr, x)                                     \
     : sp->wstar            ? snprintf(dst, room, f, w, x)                                         \
     : sp->pstar            ? snprintf(dst, room, f, pr, x)                                        \
                            : snprintf(dst, room, f, x))
    switch (type) {
    case A_INT: return ONE(a.i);
    case A_LONG: return ONE(a.l);
    case A_LLONG: return ONE(a.ll);
    case A_SIZE: return ONE(a.z);
    case A_IMAX: return ONE(a.j);
    case A_PTRDIFF: return ONE(a.t);
    case A_DOUBLE: return ONE(a.d);
    case A_LDOUBLE: return ONE(a.ld);
    case A_STR: return ONE(a.s);
    default: return ONE(a.p);
    }
#undef ONE
}

/* printf of tr, a translation that fits english, with english's arguments; '.' of a fraction becomes `dec` */
static int format(char *buf, size_t size, const char *english, const char *tr, char dec, va_list ap)
{
    Specs e, t;
    if (!parse_specs(english, &e) || !parse_specs(tr, &t))
        return vsnprintf(buf, size, english, ap);
    Val v[PO_ARGS + 1];
    memset(v, 0, sizeof v);
    for (int i = 1; i <= e.args; i++)
        switch (e.type[i]) {
        case A_INT: v[i].i = va_arg(ap, int); break;
        case A_LONG: v[i].l = va_arg(ap, long); break;
        case A_LLONG: v[i].ll = va_arg(ap, long long); break;
        case A_SIZE: v[i].z = va_arg(ap, size_t); break;
        case A_IMAX: v[i].j = va_arg(ap, intmax_t); break;
        case A_PTRDIFF: v[i].t = va_arg(ap, ptrdiff_t); break;
        case A_DOUBLE: v[i].d = va_arg(ap, double); break;
        case A_LDOUBLE: v[i].ld = va_arg(ap, long double); break;
        case A_STR: v[i].s = va_arg(ap, const char *); break;
        default: v[i].p = va_arg(ap, void *); break;
        }
    size_t at = 0;
    const char *p = tr;
    for (int k = 0; k <= t.n; k++) {
        const char *stop = k < t.n ? t.s[k].at : p + strlen(p);
        while (p < stop) {   /* the text up to it, "%%" as one */
            const char *pc = memchr(p, '%', (size_t)(stop - p));
            const char *upto = pc ? pc : stop;
            put(buf, size, &at, p, (size_t)(upto - p));
            p = upto;
            if (pc)
                put(buf, size, &at, "%", 1), p = pc + 2;
        }
        if (k == t.n)
            break;
        const Spec *sp = &t.s[k];
        char small[512];
        const int n = one_spec(small, sizeof small, sp, v, e.type[sp->arg]);
        if (n > 0) {
            if ((size_t)n < sizeof small) {
                if (dec != '.' && strchr("fFeEgGaA", sp->conv))
                    for (char *c = small; *c; c++)
                        if (*c == '.')
                            *c = dec;
                put(buf, size, &at, small, (size_t)n);
            } else {   /* a long name: printed where it goes */
                char *big = malloc((size_t)n + 1);
                if (big) {
                    one_spec(big, (size_t)n + 1, sp, v, e.type[sp->arg]);
                    put(buf, size, &at, big, (size_t)n);
                    free(big);
                }
            }
        }
        p = sp->at + sp->len;
    }
    if (size)
        buf[at < size ? at : size - 1] = 0;
    return at > 0x7fffffff ? 0x7fffffff : (int)at;
}

/* ------------------------------------------------------------- Plural-Forms */
typedef struct { char op; short a, b, c; unsigned long v; } Node;
typedef struct { const char *p; Node *n; int count, depth, bad; } Parse;

static void skip(Parse *ps) { while (*ps->p == ' ' || *ps->p == '\t') ps->p++; }
static int node(Parse *ps, char op, int a, int b, int c, unsigned long v)
{
    if (ps->count == PO_NODES) {
        ps->bad = 1;
        return 0;
    }
    ps->n[ps->count] = (Node){op, (short)a, (short)b, (short)c, v};
    return ps->count++;
}
static int eat(Parse *ps, const char *tok)
{
    skip(ps);
    const size_t n = strlen(tok);
    if (strncmp(ps->p, tok, n))
        return 0;
    if (n == 1 && (*tok == '<' || *tok == '>' || *tok == '!' || *tok == '=') && ps->p[1] == '=')
        return 0;
    ps->p += n;
    return 1;
}

static int p_cond(Parse *ps);
static int p_un(Parse *ps)
{
    if (++ps->depth > 50 || ps->bad) {
        ps->bad = 1;
        return 0;
    }
    int r;
    skip(ps);
    if (eat(ps, "!")) r = node(ps, '!', p_un(ps), 0, 0, 0);
    else if (eat(ps, "-")) r = node(ps, 'm', p_un(ps), 0, 0, 0);
    else if (eat(ps, "(")) {
        r = p_cond(ps);
        if (!eat(ps, ")"))
            ps->bad = 1;
    } else if (*ps->p == 'n') ps->p++, r = node(ps, 'n', 0, 0, 0, 0);
    else if (*ps->p >= '0' && *ps->p <= '9') {
        unsigned long v = 0;
        while (*ps->p >= '0' && *ps->p <= '9')
            v = v < 100000000ul ? v * 10 + (unsigned long)(*ps->p++ - '0') : (ps->p++, v);
        r = node(ps, 'k', 0, 0, 0, v);
    } else {
        ps->bad = 1;
        r = 0;
    }
    ps->depth--;
    return r;
}
static int p_bin(Parse *ps, int level)
{
    static const char *const ops[][5] = {{"||"}, {"&&"}, {"==", "!="}, {"<=", ">=", "<", ">"}, {"+", "-"}, {"*", "/", "%"}};
    static const char codes[][5] = {{'o'}, {'a'}, {'e', 'N'}, {'l', 'g', '<', '>'}, {'+', '-'}, {'*', '/', '%'}};
    if (level == 6)
        return p_un(ps);
    int l = p_bin(ps, level + 1);
    for (int guard = 0; !ps->bad && guard < PO_NODES; guard++) {
        int k = -1;
        for (int i = 0; i < 5 && ops[level][i]; i++)
            if (eat(ps, ops[level][i])) {
                k = i;
                break;
            }
        if (k < 0)
            break;
        l = node(ps, codes[level][k], l, p_bin(ps, level + 1), 0, 0);
    }
    return l;
}
static int p_cond(Parse *ps)
{
    if (++ps->depth > 50) {
        ps->bad = 1;
        return 0;
    }
    int c = p_bin(ps, 0);
    if (!ps->bad && eat(ps, "?")) {
        const int a = p_cond(ps);
        if (!eat(ps, ":"))
            ps->bad = 1;
        c = node(ps, '?', c, a, p_cond(ps), 0);
    }
    ps->depth--;
    return c;
}

static unsigned long eval(const Node *n, int i, unsigned long x, int depth)
{
    if (depth > PO_NODES + 60)
        return 0;
    const Node *e = &n[i];
#define E(k) eval(n, e->k, x, depth + 1)
    switch (e->op) {
    case 'n': return x;
    case 'k': return e->v;
    case '!': return !E(a);
    case 'm': return 0ul - E(a);
    case 'o': return E(a) || E(b);
    case 'a': return E(a) && E(b);
    case 'e': return E(a) == E(b);
    case 'N': return E(a) != E(b);
    case 'l': return E(a) <= E(b);
    case 'g': return E(a) >= E(b);
    case '<': return E(a) < E(b);
    case '>': return E(a) > E(b);
    case '+': return E(a) + E(b);
    case '-': return E(a) - E(b);
    case '*': return E(a) * E(b);
    case '/': { const unsigned long d = E(b); return d ? E(a) / d : 0; }
    case '%': { const unsigned long d = E(b); return d ? E(a) % d : 0; }
    case '?': return E(a) ? E(b) : E(c);
    }
#undef E
    return 0;
}

/* ------------------------------------------------------------- the catalog of one file */
typedef struct {
    unsigned hash;
    char *key;                 /* ctx "\004" id, or id */
    char *str[PO_FORMS];
    int forms;                 /* 1, or the plural's msgstr[] count */
    volatile signed char fit[PO_FORMS];   /* placeholders against the English: 0 not checked, 1 fit, -1 not */
} Entry;

struct XsgPo {
    Entry *tab;
    unsigned cap;
    int count;
    int nplurals;              /* 0: Plural-Forms missing or broken, the plurals are English */
    Node plural[PO_NODES];
    int root;
    char name[160];
    char lang_name[64];
};

static unsigned hash_key(const char *ctx, const char *id)
{
    unsigned h = 2166136261u;
    if (ctx) {
        for (const unsigned char *p = (const unsigned char *)ctx; *p; p++)
            h = (h ^ *p) * 16777619u;
        h = (h ^ 4u) * 16777619u;
    }
    for (const unsigned char *p = (const unsigned char *)id; *p; p++)
        h = (h ^ *p) * 16777619u;
    return h;
}

static int key_is(const char *key, const char *ctx, const char *id)
{
    if (ctx) {
        const size_t n = strlen(ctx);
        if (strncmp(key, ctx, n) || key[n] != 4)
            return 0;
        key += n + 1;
    } else if (strchr(key, 4)) {
        return 0;
    }
    return !strcmp(key, id);
}

static Entry *find(const XsgPo *po, const char *ctx, const char *id)
{
    if (!po || !po->cap)
        return NULL;
    const unsigned h = hash_key(ctx, id);
    for (unsigned i = h & (po->cap - 1);; i = (i + 1) & (po->cap - 1)) {
        Entry *e = &po->tab[i];
        if (!e->key)
            return NULL;
        if (e->hash == h && key_is(e->key, ctx, id))
            return e;
    }
}

static int grow(XsgPo *po)
{
    const unsigned cap = po->cap ? po->cap * 2 : 256;
    Entry *t = calloc(cap, sizeof *t);
    if (!t)
        return 0;
    for (unsigned i = 0; i < po->cap; i++) {
        Entry *e = &po->tab[i];
        if (!e->key)
            continue;
        unsigned j = e->hash & (cap - 1);
        while (t[j].key)
            j = (j + 1) & (cap - 1);
        t[j] = *e;
    }
    free(po->tab);
    po->tab = t;
    po->cap = cap;
    return 1;
}

void xsg_po_free(XsgPo *po)
{
    if (!po)
        return;
    for (unsigned i = 0; i < po->cap; i++) {
        free(po->tab[i].key);
        for (int f = 0; f < PO_FORMS; f++)
            free(po->tab[i].str[f]);
    }
    free(po->tab);
    free(po);
}

int xsg_po_count(const XsgPo *po) { return po ? po->count : 0; }

/* ------------------------------------------------------------- reading a file */
typedef struct { char *s; size_t n, cap; int set; } Field;

static int field_add(Field *f, const char *s, size_t n)
{
    if (f->n + n > PO_MAX_TEXT)
        return 0;
    if (f->n + n + 1 > f->cap) {
        size_t cap = f->cap ? f->cap : 64;
        while (cap < f->n + n + 1)
            cap *= 2;
        char *m = realloc(f->s, cap);
        if (!m)
            return 0;
        f->s = m, f->cap = cap;
    }
    memcpy(f->s + f->n, s, n);
    f->n += n;
    f->s[f->n] = 0;
    return 1;
}

typedef struct {
    Field ctx, id, plural, str[PO_FORMS];
    int bad, fuzzy, any, line;
    Field *cur;
} Pending;

static void pending_clear(Pending *e)
{
    Field *all[] = {&e->ctx, &e->id, &e->plural, &e->str[0], &e->str[1], &e->str[2], &e->str[3], &e->str[4], &e->str[5],
                    &e->str[6], &e->str[7]};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        all[i]->n = 0, all[i]->set = 0;
    if (e->ctx.s) e->ctx.s[0] = 0;
    e->bad = e->fuzzy = e->any = 0;
    e->cur = NULL;
}

static void pending_free(Pending *e)
{
    free(e->ctx.s), free(e->id.s), free(e->plural.s);
    for (int i = 0; i < PO_FORMS; i++)
        free(e->str[i].s);
}

/* A header line "Name: value" of the header's text, into out */
static int header(const char *h, const char *name, char *out, size_t size)
{
    const size_t n = strlen(name);
    for (const char *l = h; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        while (*l == ' ')
            l++;
        if (!strncmp(l, name, n) && l[n] == ':') {
            const char *v = l + n + 1, *end = strchr(v, '\n');
            while (*v == ' ')
                v++;
            size_t len = end ? (size_t)(end - v) : strlen(v);
            while (len && (v[len - 1] == ' ' || v[len - 1] == '\r'))
                len--;
            if (len >= size)
                len = size - 1;
            memcpy(out, v, len);
            out[len] = 0;
            return 1;
        }
    }
    return 0;
}

static void read_header(XsgPo *po, const char *h)
{
    char pf[400];
    header(h, "X-Language-Name", po->lang_name, sizeof po->lang_name);
    if (!utf8_ok(po->lang_name))
        po->lang_name[0] = 0;
    if (!header(h, "Plural-Forms", pf, sizeof pf))
        return;
    const char *np = strstr(pf, "nplurals="), *ex = strstr(pf, "plural=");
    if (np && ex == np + 2)   /* "plural=" inside "nplurals=" */
        ex = strstr(np + 9, "plural=");
    int n = np ? atoi(np + 9) : 0;
    if (!np || !ex || n < 1 || n > PO_FORMS) {
        say("[lang] %s: Plural-Forms \"%s\" is not one this reads (1 to %d forms): plurals stay English", po->name, pf, PO_FORMS);
        return;
    }
    char expr[400];
    snprintf(expr, sizeof expr, "%s", ex + 7);
    char *semi = strchr(expr, ';');
    if (semi)
        *semi = 0;
    Parse ps = {expr, po->plural, 0, 0, 0};
    po->root = p_cond(&ps);
    skip(&ps);
    if (ps.bad || *ps.p) {
        say("[lang] %s: Plural-Forms \"%s\" is no expression this reads: plurals stay English", po->name, pf);
        return;
    }
    po->nplurals = n;
}

static void finish(XsgPo *po, Pending *e)
{
    if (!e->any)
        return;
    const int plural = e->plural.set;
    int forms = 0;
    for (int i = 0; i < PO_FORMS; i++)
        if (e->str[i].set)
            forms = i + 1;
    if (e->bad || !e->id.set || !forms || (!plural && forms != 1)) {
        if (!e->fuzzy && (e->bad || e->id.set))
            say("[lang] %s:%d: an entry this cannot read, left out", po->name, e->line);
        pending_clear(e);
        return;
    }
    const char *ctx = e->ctx.set ? (e->ctx.s ? e->ctx.s : "") : NULL, *id = e->id.s ? e->id.s : "";
    if (!*id && !ctx) {   /* the header, read even when marked fuzzy (as msgmerge leaves a new one) */
        if (e->str[0].s && utf8_ok(e->str[0].s))
            read_header(po, e->str[0].s);
        pending_clear(e);
        return;
    }
    if (e->fuzzy) {
        pending_clear(e);
        return;
    }
    int any = 0, ok = utf8_ok(id) && (!ctx || utf8_ok(ctx)) && !strchr(id, 4) && (!ctx || !strchr(ctx, 4)) && *id;
    for (int i = 0; ok && i < forms; i++) {
        ok = !e->str[i].s || utf8_ok(e->str[i].s);
        any |= e->str[i].s && e->str[i].s[0];
    }
    if (!ok) {
        say("[lang] %s:%d: not UTF-8, left out", po->name, e->line);
        pending_clear(e);
        return;
    }
    if (!any || po->count >= PO_MAX_ENTRIES) {   /* not translated yet */
        pending_clear(e);
        return;
    }
    if ((unsigned)(po->count + 1) * 2 > po->cap && !grow(po)) {
        pending_clear(e);
        return;
    }
    Entry *old = find(po, ctx, id);
    if (old) {   /* the later one wins */
        for (int f = 0; f < PO_FORMS; f++)
            free(old->str[f]), old->str[f] = NULL, old->fit[f] = 0;
    } else {
        const unsigned h = hash_key(ctx, id);
        unsigned j = h & (po->cap - 1);
        while (po->tab[j].key)
            j = (j + 1) & (po->cap - 1);
        old = &po->tab[j];
        const size_t cn = ctx ? strlen(ctx) + 1 : 0, in = strlen(id);
        old->key = malloc(cn + in + 1);
        if (!old->key) {
            pending_clear(e);
            return;
        }
        if (ctx)
            memcpy(old->key, ctx, cn - 1), old->key[cn - 1] = 4;
        memcpy(old->key + cn, id, in + 1);
        old->hash = h;
        po->count++;
    }
    old->forms = plural ? forms : 1;
    for (int i = 0; i < forms; i++)
        if (e->str[i].s && e->str[i].s[0])
            old->str[i] = strdup(e->str[i].s);
    pending_clear(e);
}

/* The quoted string at p (a C string's escapes), appended to f; 0 when it is not one */
static int quoted(const char *p, const char *end, Field *f)
{
    while (p < end && (*p == ' ' || *p == '\t'))
        p++;
    if (p == end || *p != '"')
        return 0;
    p++;
    char b[256];
    size_t n = 0;
    while (p < end && *p != '"') {
        char c = *p++;
        if (c == '\\') {
            if (p == end)
                return 0;
            c = *p++;
            switch (c) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'a': c = '\a'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'v': c = '\v'; break;
            case '\\': case '"': case '\'': case '?': break;
            case 'x': {
                int v = 0, k = 0;
                while (k < 2 && p < end && strchr("0123456789abcdefABCDEF", *p) && *p)
                    v = v * 16 + (*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10), p++, k++;
                if (!k)
                    return 0;
                c = (char)v;
                break;
            }
            default:
                if (c >= '0' && c <= '7') {
                    int v = c - '0', k = 1;
                    while (k < 3 && p < end && *p >= '0' && *p <= '7')
                        v = v * 8 + (*p++ - '0'), k++;
                    c = (char)(v & 255);
                    break;
                }
                return 0;
            }
            if (!c)   /* a NUL inside a text */
                return 0;
        }
        b[n++] = c;
        if (n == sizeof b) {
            if (!field_add(f, b, n))
                return 0;
            n = 0;
        }
    }
    if (p == end)
        return 0;
    p++;
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r'))
        p++;
    if (p != end)
        return 0;
    if (!field_add(f, b, n))
        return 0;
    if (!f->s)   /* "" */
        field_add(f, "", 0);
    return 1;
}

XsgPo *xsg_po_read(const char *data, size_t len, const char *name)
{
    XsgPo *po = calloc(1, sizeof *po);
    if (!po)
        return NULL;
    snprintf(po->name, sizeof po->name, "%s", name ? name : "?");
    if (len > PO_MAX_FILE) {
        say("[lang] %s: over %u MB, not read", po->name, PO_MAX_FILE >> 20);
        free(po);
        return NULL;
    }
    Pending e;
    memset(&e, 0, sizeof e);
    const char *p = data, *end = data + len;
    if (len >= 3 && !memcmp(p, "\xef\xbb\xbf", 3))
        p += 3;
    int line = 0;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        const char *le = nl ? nl : end;
        const char *l = p;
        p = nl ? nl + 1 : end;
        line++;
        while (l < le && (*l == ' ' || *l == '\t'))
            l++;
        const char *re = le;
        while (re > l && (re[-1] == '\r' || re[-1] == ' ' || re[-1] == '\t'))
            re--;
        if (l == re)
            continue;
        if (*l == '#') {
            if (re - l > 1 && l[1] == ',') {   /* flags of the next entry */
                if (e.any && e.str[0].set)
                    finish(po, &e);
                for (const char *f = l + 2; f + 5 <= re; f++)
                    if (!memcmp(f, "fuzzy", 5))
                        e.fuzzy = 1;
            }
            continue;
        }
        if (*l == '"') {
            if (!e.cur || !quoted(l, re, e.cur))
                e.bad = 1, e.any = 1;
            continue;
        }
        const char *word = l;
        while (l < re && *l != ' ' && *l != '\t' && *l != '"')
            l++;
        const size_t wn = (size_t)(l - word);
        Field *f = NULL;
        int starts = 0, form = -1, bracket = 0;   /* form: of a msgstr */
        if (wn == 7 && !memcmp(word, "msgctxt", 7)) f = &e.ctx, starts = 1;
        else if (wn == 5 && !memcmp(word, "msgid", 5)) f = &e.id, starts = !e.ctx.set || e.id.set;
        else if (wn == 12 && !memcmp(word, "msgid_plural", 12)) f = &e.plural;
        else if (wn == 6 && !memcmp(word, "msgstr", 6)) f = &e.str[0], form = 0;
        else if (wn == 9 && !memcmp(word, "msgstr[", 7) && word[7] >= '0' && word[7] < '0' + PO_FORMS && word[8] == ']')
            form = word[7] - '0', f = &e.str[form], bracket = 1;
        if (f && starts && (e.str[0].set || e.str[1].set || e.bad))
            finish(po, &e);
        if (!e.any)
            e.line = line;
        e.any = 1;
        if (!f || f->set || (form >= 0 && bracket != e.plural.set) || (f == &e.plural && (e.str[0].set || !e.id.set))) {
            e.bad = 1;
            e.cur = NULL;
            continue;
        }
        f->set = 1;
        e.cur = f;
        if (!quoted(l, re, f))
            e.bad = 1, e.cur = NULL;
    }
    finish(po, &e);
    pending_free(&e);
    return po;
}

static const char *pick(const XsgPo *po, Entry *e, const char *many, long n)
{
    if (!many)
        return e->forms == 1 ? e->str[0] : NULL;
    if (e->forms < 2 && po->nplurals != 1)
        return NULL;
    if (!po->nplurals)
        return NULL;
    const unsigned long k = eval(po->plural, po->root, (unsigned long)(n < 0 ? -n : n), 0);
    return k < (unsigned long)po->nplurals && k < (unsigned long)e->forms ? e->str[k] : NULL;
}

const char *xsg_po_find(const XsgPo *po, const char *ctx, const char *id, const char *many, long n)
{
    Entry *e = find(po, ctx, id);
    return e ? pick(po, e, many, n) : NULL;
}

/* ------------------------------------------------------------- the language in use */
typedef struct {
    char code[16];
    int n;
    XsgPo *layer[XSG_MODS_MAX + 1];   /* the first mod's first, the program's last */
    char dec;
    char group[8];
} Cat;

static Cat *volatile g_cat;      /* never freed: a text it gave stays valid */
static volatile unsigned g_gen = 1;
static char g_base[1024];

static Cat *cur(void) { return __atomic_load_n(&g_cat, __ATOMIC_ACQUIRE); }

/* The translation of (ctx, id), its layer and entry; null: English */
static const char *lookup(const char *ctx, const char *id, const char *many, long n, XsgPo **po, Entry **ent)
{
    Cat *c = cur();
    if (!c || !id)
        return NULL;
    for (int i = 0; i < c->n; i++) {
        Entry *e = find(c->layer[i], ctx, id);
        const char *s = e ? pick(c->layer[i], e, many, n) : NULL;
        if (s) {
            if (po) *po = c->layer[i];
            if (ent) *ent = e;
            return s;
        }
    }
    return NULL;
}

const char *xsg_tr(const char *id)
{
    const char *s = lookup(NULL, id, NULL, 0, NULL, NULL);
    return s ? s : id;
}

const char *xsg_trc(const char *ctx, const char *id)
{
    const char *s = lookup(ctx, id, NULL, 0, NULL, NULL);
    return s ? s : id;
}

const char *xsg_trn(const char *one, const char *many, long n)
{
    const char *s = lookup(NULL, one, many, n, NULL, NULL);
    return s ? s : n == 1 ? one : many;
}

/* A text cut short by its buffer ends on a whole letter, not on half of one */
static int whole(char *buf, size_t size, int r)
{
    if (!buf || !size || r < (int)size - 1 || r < 0)
        return r;
    size_t len = strlen(buf), i = len;
    while (i && ((unsigned char)buf[i - 1] & 0xC0) == 0x80)
        i--;
    if (i && (unsigned char)buf[i - 1] >= 0xC0) {
        const unsigned char lead = (unsigned char)buf[i - 1];
        const size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
        if (len - (i - 1) < need)
            buf[i - 1] = 0;
    }
    return r;
}

int xsg_vtrf(char *buf, size_t size, const char *ctx, const char *one, const char *many, long n, va_list ap)
{
    const char *english = !many || n == 1 ? one : many;
    const char *types = many ? many : one;   /* a plural's arguments are its English plural's (xsg_lang.py checks the pair) */
    XsgPo *po = NULL;
    Entry *e = NULL;
    const char *tr = lookup(ctx, one, many, n, &po, &e);
    if (tr) {
        int form = 0;
        while (form < PO_FORMS - 1 && e->str[form] != tr)
            form++;
        if (!e->fit[form]) {
            e->fit[form] = xsg_po_fits(types, tr, many != NULL) ? 1 : -1;
            if (e->fit[form] < 0)
                say("[lang] %s: \"%s\" is left English: the translation's placeholders (\"%s\") differ from it", po->name,
                    types, tr);
        }
        if (e->fit[form] < 0)
            tr = NULL;
    }
    if (!tr)
        return whole(buf, size, vsnprintf(buf, size, english, ap));
    Cat *c = cur();
    return whole(buf, size, format(buf, size, types, tr, c ? c->dec : '.', ap));
}

int xsg_trf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int r = xsg_vtrf(buf, size, NULL, fmt, NULL, 0, ap);
    va_end(ap);
    return r;
}

int xsg_trcf(char *buf, size_t size, const char *ctx, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int r = xsg_vtrf(buf, size, ctx, fmt, NULL, 0, ap);
    va_end(ap);
    return r;
}

int xsg_trnf(char *buf, size_t size, long n, const char *one, const char *many, ...)
{
    va_list ap;
    va_start(ap, many);
    const int r = xsg_vtrf(buf, size, NULL, one, many, n, ap);
    va_end(ap);
    return r;
}

/* ------------------------------------------------------------- files */
static FILE *open_file(const char *path) { return xsg_mods_fopen(path, "rb"); }

static char *read_all(const char *path, size_t *len)
{
    FILE *f = open_file(path);
    if (!f)
        return NULL;
    size_t cap = 1 << 16, n = 0;
    char *b = malloc(cap);
    while (b && n <= PO_MAX_FILE) {   /* past it, the reader says so */
        if (n == cap) {
            char *m = realloc(b, cap * 2);
            if (!m) {
                free(b);
                b = NULL;
                break;
            }
            b = m, cap *= 2;
        }
        const size_t r = fread(b + n, 1, cap - n, f);
        if (!r)
            break;
        n += r;
    }
    fclose(f);
    *len = n;
    return b;
}

static XsgPo *read_po(const char *path, const char *name)
{
    size_t n = 0;
    char *b = read_all(path, &n);
    if (!b)
        return NULL;
    XsgPo *po = xsg_po_read(b, n, name);
    free(b);
    return po;
}

static int is_dir(const char *path)
{
#ifdef _WIN32
    wchar_t w[1100];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1100))
        return 0;
    const DWORD a = GetFileAttributesW(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

/* The files' folder: the program's data (share/xsg/lang beside it in the packages, port/assets/lang in a build) */
static const char *lang_dir(void)
{
    static char dir[1200];
    static int done;
    if (done)
        return dir;
    done = 1;
    char exe[1024] = "";
    if (g_base[0]) {
        snprintf(exe, sizeof exe, "%s", g_base);
    } else {
#ifdef _WIN32
        wchar_t w[1024];
        const DWORD n = GetModuleFileNameW(NULL, w, 1024);
        if (n && n < 1024 && WideCharToMultiByte(CP_UTF8, 0, w, -1, exe, (int)sizeof exe, NULL, NULL))
            for (char *s = exe; *s; s++)
                if (*s == '\\')
                    *s = '/';
#else
        const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
        exe[n > 0 ? n : 0] = 0;
#endif
        char *slash = strrchr(exe, '/');
        if (slash)
            *slash = 0;
    }
    const char *app = getenv("APPDIR");
    if (app && *app) {
        snprintf(dir, sizeof dir, "%s/usr/share/xsg/lang", app);
        if (is_dir(dir))
            return dir;
    }
    static const char *const rel[] = {"../share/xsg/lang", "share/xsg/lang", "../Resources/share/xsg/lang", "lang",
                                      "../assets/lang", "../../assets/lang", "../../../assets/lang"};
    for (size_t i = 0; exe[0] && i < sizeof rel / sizeof rel[0]; i++) {
        snprintf(dir, sizeof dir, "%s/%s", exe, rel[i]);
        if (is_dir(dir))
            return dir;
    }
    dir[0] = 0;
    return dir;
}

void xsg_lang_set_base(const char *d)
{
    snprintf(g_base, sizeof g_base, "%s", d ? d : "");
    const size_t n = strlen(g_base);
    if (n && (g_base[n - 1] == '/' || g_base[n - 1] == '\\'))
        g_base[n - 1] = 0;
}

static int code_ok(const char *c)
{
    if (!*c || strlen(c) > 15)
        return 0;
    for (; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-'))
            return 0;
    return 1;
}

/* The files of one language: the mods' ui/<code>.po, the first first, then the program's */
static int load(const char *code, Cat *c)
{
    char rel[64], path[1400];
    snprintf(rel, sizeof rel, "ui/%s.po", code);
    for (int i = 0; i < XSG_MODS_MAX && xsg_mods_find_nth(rel, i, path, sizeof path); i++) {
        XsgPo *po = read_po(path, path);
        if (po)
            c->layer[c->n++] = po;
    }
    const char *d = lang_dir();
    if (*d && strcmp(code, "en")) {
        snprintf(path, sizeof path, "%s/%s.po", d, code);
        XsgPo *po = read_po(path, path);
        if (po)
            c->layer[c->n++] = po;
    }
    return c->n;
}

static int exists(const char *code)
{
    char rel[64], path[1400];
    snprintf(rel, sizeof rel, "ui/%s.po", code);
    if (xsg_mods_find(rel, path, sizeof path))
        return 1;
    const char *d = lang_dir();
    if (!*d)
        return 0;
    snprintf(path, sizeof path, "%s/%s.po", d, code);
    FILE *f = open_file(path);
    if (f)
        fclose(f);
    return f != NULL;
}

#ifdef __APPLE__
/* The first of the user's preferred languages ("de-DE", "pt-BR", "zh-Hans-CN"), from CoreFoundation, opened at
 * run time so that neither program links it (the game is linked by scripts/link_xsg.py, not by CMake). */
#include <dlfcn.h>
static void mac_language(char *out, size_t size)
{
    typedef const void *(*copy_fn)(void);
    typedef long (*count_fn)(const void *);
    typedef const void *(*at_fn)(const void *, long);
    typedef unsigned char (*cstr_fn)(const void *, char *, long, uint32_t);
    typedef void (*release_fn)(const void *);
    void *cf = dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", RTLD_LAZY);
    if (!cf)
        return;
    copy_fn copy = (copy_fn)dlsym(cf, "CFLocaleCopyPreferredLanguages");
    count_fn count = (count_fn)dlsym(cf, "CFArrayGetCount");
    at_fn at = (at_fn)dlsym(cf, "CFArrayGetValueAtIndex");
    cstr_fn cstr = (cstr_fn)dlsym(cf, "CFStringGetCString");
    release_fn release = (release_fn)dlsym(cf, "CFRelease");
    const void *list = copy && count && at && cstr && release ? copy() : NULL;
    if (list) {
        const void *first = count(list) > 0 ? at(list, 0) : NULL;
        if (!first || !cstr(first, out, (long)size, 0x08000100u /* kCFStringEncodingUTF8 */))
            out[0] = 0;
        release(list);
    }
    dlclose(cf);
}
#endif

void xsg_lang_system(char *out, size_t size)
{
    char b[64] = "";
#ifdef _WIN32
    wchar_t w[LOCALE_NAME_MAX_LENGTH];
    if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), w, LOCALE_NAME_MAX_LENGTH, 0))
        WideCharToMultiByte(CP_UTF8, 0, w, -1, b, (int)sizeof b, NULL, NULL);
#else
    /* What was set on purpose first; on the Mac then the system's languages (a program started from the Finder
     * has no LANG, and Terminal's LANG follows the region more than the language), LANG last. */
    static const char *const vars[] = {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"};
    for (size_t i = 0; i < sizeof vars / sizeof vars[0] && !b[0]; i++) {
        const char *v = getenv(vars[i]);
#ifdef __APPLE__
        if (i == 3)
            mac_language(b, sizeof b);
        if (b[0])
            break;
#endif
        if (v && *v && strcmp(v, "C") && strcmp(v, "POSIX") && strncmp(v, "C.", 2))
            snprintf(b, sizeof b, "%s", v);
    }
#endif
    b[strcspn(b, ":.@")] = 0;   /* "de_DE.UTF-8", "de:en" */
    for (char *s = b; *s; s++)
        if (*s == '-')
            *s = '_';
    snprintf(out, size, "%s", code_ok(b) ? b : "");
}

/* auto: the system's, when there is a file for it ("pt_BR", then "pt") */
static void resolve(const char *want, char *out, size_t size)
{
    char sys[64];
    if (want && *want && strcmp(want, "auto")) {
        snprintf(out, size, "%s", code_ok(want) ? want : "en");
        return;
    }
    xsg_lang_system(sys, sizeof sys);
    if (sys[0] && exists(sys)) {
        snprintf(out, size, "%.15s", sys);
        return;
    }
    sys[strcspn(sys, "_")] = 0;
    snprintf(out, size, "%.15s", sys[0] && exists(sys) ? sys : "en");
}

static unsigned g_mods_seen = ~0u;
static char g_want[64] = "\x01";

const char *xsg_lang_sep(void)
{
    /* TR: what stands between the items of a list ("Med Kit, Revive, Cure-All"): a comma and a space, or your language's own mark */
    return C_("list separator", ", ");
}

int xsg_lang_poll(void)
{
    const char *w = xsg_mods_cfg("display.language");
    const unsigned mg = xsg_mods_gen();
    if (!w)
        w = "auto";
    if (mg == g_mods_seen && !strcmp(w, g_want))
        return 0;
    snprintf(g_want, sizeof g_want, "%s", w);
    g_mods_seen = mg;
    char code[16];
    resolve(w, code, sizeof code);
    Cat *old = cur();
    Cat *c = calloc(1, sizeof *c);
    if (!c)
        return 0;
    snprintf(c->code, sizeof c->code, "%s", code);
    load(code, c);
    if (strcmp(code, "en") && !c->n)
        say("[lang] %s: no file of this language (%s/%s.po, or a mod's ui/%s.po): English", code, lang_dir(), code, code);
    if (!old && !c->n && !strcmp(code, "en")) {   /* as before: no catalog at all */
        free(c);
        return 0;
    }
    if (old && !old->n && !c->n && !strcmp(old->code, c->code)) {
        free(c);
        return 0;
    }
    const char *d = NULL, *g = NULL;
#if 0   /* for xsg_lang.py, which collects these marks: the number format is two texts of the language */
    /* TR: the decimal mark, one character: 1.5 / 1,5 */
    C_("decimal mark", ".");
    /* TR: what groups the thousands: 1,234,567 / 1.234.567 (a space, or nothing, also works) */
    C_("thousands mark", ",");
#endif
    for (int i = 0; i < c->n && !d; i++)
        d = xsg_po_find(c->layer[i], "decimal mark", ".", NULL, 0);
    for (int i = 0; i < c->n && !g; i++)
        g = xsg_po_find(c->layer[i], "thousands mark", ",", NULL, 0);
    c->dec = d && strlen(d) == 1 ? d[0] : '.';
    snprintf(c->group, sizeof c->group, "%s", g && strlen(g) < sizeof c->group ? g : ",");
    __atomic_store_n(&g_cat, c, __ATOMIC_RELEASE);
    __atomic_add_fetch(&g_gen, 1, __ATOMIC_RELEASE);
    int texts = 0;
    for (int i = 0; i < c->n; i++)
        texts += c->layer[i]->count;
    say("[lang] %s: %d texts from %d file%s", code, texts, c->n, c->n == 1 ? "" : "s");
    return 1;
}

unsigned xsg_lang_gen(void) { return __atomic_load_n(&g_gen, __ATOMIC_ACQUIRE); }

const char *xsg_lang_code(void)
{
    Cat *c = cur();
    return c ? c->code : "en";
}

void xsg_lang_each(void (*fn)(void *ctx, const char *text), void *ctx)
{
    Cat *c = cur();
    for (int i = 0; c && i < c->n; i++)
        for (unsigned k = 0; k < c->layer[i]->cap; k++)
            for (int f = 0; f < PO_FORMS; f++)
                if (c->layer[i]->tab[k].str[f])
                    fn(ctx, c->layer[i]->tab[k].str[f]);
}

/* ------------------------------------------------------------- the list */
typedef struct { XsgLang *l; int n, max; } ListCtx;

static void list_add(ListCtx *lc, const char *code, const char *path)
{
    if (!code_ok(code))
        return;
    int i = 0;
    while (i < lc->n && strcmp(lc->l[i].code, code))
        i++;
    if (i == lc->n) {
        if (lc->n == lc->max)
            return;
        memset(&lc->l[i], 0, sizeof lc->l[i]);
        snprintf(lc->l[i].code, sizeof lc->l[i].code, "%.15s", code);
        lc->n++;
    }
    XsgPo *po = read_po(path, path);
    if (!po)
        return;
    lc->l[i].texts += po->count;
    if (!lc->l[i].name[0] && po->lang_name[0])
        snprintf(lc->l[i].name, sizeof lc->l[i].name, "%s", po->lang_name);
    xsg_po_free(po);
}

static void list_mod(void *ctx, const char *rel, const char *path)
{
    char code[32];
    const size_t n = strlen(rel);
    if (n < 4 || n > 30 || strcmp(rel + n - 3, ".po") || strchr(rel, '/'))
        return;
    memcpy(code, rel, n - 3);
    code[n - 3] = 0;
    list_add(ctx, code, path);
}

static void list_dir(ListCtx *lc, const char *dir)
{
    char path[1400], code[32];
#ifdef _WIN32
    wchar_t w[1100];
    snprintf(path, sizeof path, "%s/*.po", dir);
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1100))
        return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(w, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        char name[300];
        if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, (int)sizeof name, NULL, NULL))
            continue;
#else
    DIR *d = opendir(dir);
    struct dirent *de;
    while (d && (de = readdir(d))) {
        const char *name = de->d_name;
#endif
        const size_t n = strlen(name);
        if (n < 4 || n > 30 || strcmp(name + n - 3, ".po"))
            continue;
        memcpy(code, name, n - 3);
        code[n - 3] = 0;
        snprintf(path, sizeof path, "%s/%s", dir, name);
        list_add(lc, code, path);
#ifdef _WIN32
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    }
    if (d)
        closedir(d);
#endif
}

static int by_code(const void *a, const void *b) { return strcmp(((const XsgLang *)a)->code, ((const XsgLang *)b)->code); }

int xsg_lang_list(XsgLang *out, int max)
{
    static XsgLang l[64];
    static int n = -1;
    static unsigned seen;
    if (n < 0 || seen != xsg_mods_gen()) {
        seen = xsg_mods_gen();
        ListCtx lc = {l, 1, 64};
        memset(&l[0], 0, sizeof l[0]);
        snprintf(l[0].code, sizeof l[0].code, "en");
        snprintf(l[0].name, sizeof l[0].name, "English");
        xsg_mods_each(XSG_MOD_UI, list_mod, &lc);
        if (*lang_dir())
            list_dir(&lc, lang_dir());
        for (int i = 1; i < lc.n; i++)
            if (!l[i].name[0])
                memcpy(l[i].name, l[i].code, sizeof l[i].code);
        qsort(l + 1, (size_t)(lc.n - 1), sizeof l[0], by_code);
        n = lc.n;
    }
    for (int i = 0; i < n && i < max; i++)
        out[i] = l[i];
    return n;
}

/* ------------------------------------------------------------- by language */
const char *xsg_lang_decimal(void)
{
    Cat *c = cur();
    return c && c->dec == ',' ? "," : ".";
}

void xsg_lang_group(char *out, size_t size, long long v)
{
    char d[32];
    snprintf(d, sizeof d, "%llu", v < 0 ? 0ull - (unsigned long long)v : (unsigned long long)v);
    Cat *c = cur();
    const char *mark = c ? c->group : ",";
    size_t at = 0;
    if (v < 0)
        put(out, size, &at, "-", 1);
    const size_t n = strlen(d);
    for (size_t i = 0; i < n; i++) {
        if (i && (n - i) % 3 == 0)
            put(out, size, &at, mark, strlen(mark));
        put(out, size, &at, d + i, 1);
    }
    if (size)
        out[at < size ? at : size - 1] = 0;
}

static unsigned upper_of(unsigned c)
{
    if (c >= 'a' && c <= 'z') return c - 32;
    if (c < 0xe0) return c;
    if (c <= 0xfe && c != 0xf7) return c - 32;
    if (c == 0xff) return 0x178;
    if (c >= 0x100 && c <= 0x137) return c & ~1u;
    if (c == 0x131) return 'I';
    if (c >= 0x139 && c <= 0x148) return c & 1 ? c : c - 1;
    if (c >= 0x14a && c <= 0x177) return c & ~1u;
    if (c >= 0x179 && c <= 0x17e) return c & 1 ? c : c - 1;
    if (c == 0x17f) return 'S';
    if (c == 0x3c2) return 0x3a3;
    if (c >= 0x3b1 && c <= 0x3c9) return c - 32;
    if (c >= 0x430 && c <= 0x44f) return c - 32;
    if (c >= 0x450 && c <= 0x45f) return c - 80;
    return c;
}

void xsg_lang_upper(char *out, size_t size, const char *s)
{
    size_t at = 0;
    const unsigned char *p = (const unsigned char *)s, *end = p + strlen(s);
    while (p < end) {
        const unsigned char *q = p;
        const long c = utf8_next(&q, end);
        if (c < 0) {   /* not UTF-8: the byte as it is */
            put(out, size, &at, (const char *)p, 1);
            p++;
            continue;
        }
        p = q;
        char b[8];
        if (c == 0xdf)
            put(out, size, &at, "SS", 2);
        else
            put(out, size, &at, b, (size_t)put_utf8(b, upper_of((unsigned)c)));
    }
    if (size)
        out[at < size ? at : size - 1] = 0;
}
