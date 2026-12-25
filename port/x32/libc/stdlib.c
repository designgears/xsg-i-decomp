/* stdlib.c: <stdlib.h>, errno, assert and the compiler's helpers for the
 * x32 world (port/docs/X32.md). */
#include "x32libc.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- errno and the process ------------------------------------------------------------- */
int *__errno_location(void) { return (int *)x32h_errno_location(); }

void *__dso_handle = &__dso_handle;
char __libc_single_threaded = 0;
char **environ;

__attribute__((constructor(101))) static void env_init(void) { if (!environ) environ = (char **)x32h_environ(); }

char *getenv(const char *name)
{
    env_init();
    size_t n = strlen(name);
    for (char **e = environ; e && *e; e++)
        if (!strncmp(*e, name, n) && (*e)[n] == '=') return *e + n + 1;
    return NULL;
}

int setenv(const char *name, const char *value, int overwrite)
{
    env_init();
    size_t n = strlen(name), k = 0;
    if (!n || strchr(name, '=')) { errno = EINVAL; return -1; }
    for (; environ[k]; k++)
        if (!strncmp(environ[k], name, n) && environ[k][n] == '=') {
            if (!overwrite) return 0;
            break;
        }
    char *s = malloc(n + strlen(value) + 2);
    if (!s) return -1;
    strcpy(s, name);
    s[n] = '=';
    strcpy(s + n + 1, value);
    if (!environ[k]) {
        char **ne = malloc((k + 2) * sizeof *ne);
        if (!ne) { free(s); return -1; }
        memcpy(ne, environ, k * sizeof *ne);
        ne[k + 1] = NULL;
        environ = ne;
    }
    environ[k] = s;
    return 0;
}

int unsetenv(const char *name)
{
    env_init();
    size_t n = strlen(name);
    char **w = environ;
    for (char **e = environ; *e; e++)
        if (strncmp(*e, name, n) || (*e)[n] != '=') *w++ = *e;
    *w = NULL;
    return 0;
}

/* atexit and __cxa_atexit share one list, run backwards by exit, as in glibc */
static struct { void (*fn)(void *); void *arg; } exits[256];
static int nexits;

int __cxa_atexit(void (*fn)(void *), void *arg, void *dso)
{
    (void)dso;
    if (nexits == 256) return -1;
    exits[nexits].fn = fn;
    exits[nexits].arg = arg;
    nexits++;
    return 0;
}

static void call_void(void *f) { ((void (*)(void))f)(); }
int atexit(void (*fn)(void)) { return __cxa_atexit(call_void, (void *)fn, NULL); }

void exit(int code)
{
    while (nexits > 0) {
        nexits--;
        exits[nexits].fn(exits[nexits].arg);
    }
    x32_stdio_flush_all();
    x32h_exit(code);
}

void _exit(int code) { x32h_exit(code); }
void _Exit(int code) { x32h_exit(code); }
void abort(void) { x32h_abort(); }

void __assert_fail(const char *a, const char *file, unsigned line, const char *fn)
{
    fprintf(stderr, "%s:%u: %s: Assertion `%s' failed.\n", file, line, fn ? fn : "?", a);
    fflush(stderr);
    abort();
}

/* ---- memory ------------------------------------------------------------------------------ */
void *malloc(size_t n) { return x32h_malloc(n); }
void *calloc(size_t n, size_t s) { return x32h_calloc(n, s); }
void *realloc(void *p, size_t n) { return x32h_realloc(p, n); }
void free(void *p) { x32h_free(p); }
void *memalign(size_t a, size_t n) { return x32h_memalign(a, n); }
void *aligned_alloc(size_t a, size_t n) { return x32h_memalign(a, n); }
void *valloc(size_t n) { return x32h_memalign(4096, n); }

int posix_memalign(void **p, size_t a, size_t n)
{
    if (a < sizeof(void *) || (a & (a - 1))) return EINVAL;
    void *r = x32h_memalign(a, n);
    if (!r) return ENOMEM;
    *p = r;
    return 0;
}

/* ---- numbers from text ----------------------------------------------------------------------- */
static int digit(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return 99;
}

static int space(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

/* the magnitude, the sign and whether it overflowed max (for the unsigned
 * forms, max is the type's maximum and a minus sign negates the result) */
static unsigned long long strtox(const char *s, char **end, int base, int c23, int *neg, int *ovf,
                                 unsigned long long max)
{
    const char *p = s;
    *neg = 0;
    *ovf = 0;
    while (space((unsigned char)*p)) p++;
    if (*p == '+' || *p == '-') *neg = *p++ == '-';
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] | 32) == 'x' && digit((unsigned char)p[2]) < 16) {
        p += 2;
        base = 16;
    } else if (c23 && (base == 0 || base == 2) && p[0] == '0' && (p[1] | 32) == 'b' &&
               digit((unsigned char)p[2]) < 2) {
        p += 2;
        base = 2;
    } else if (base == 0)
        base = p[0] == '0' ? 8 : 10;
    if (base < 2 || base > 36) {
        if (end) *end = (char *)s;
        errno = EINVAL;
        return 0;
    }
    const char *d0 = p;
    unsigned long long v = 0;
    for (int d; (d = digit((unsigned char)*p)) < base; p++) {
        if (v > (max - (unsigned)d) / (unsigned)base) *ovf = 1;
        else v = v * (unsigned)base + (unsigned)d;
    }
    if (end) *end = (char *)(p == d0 ? s : p);
    return v;
}

static long long strtos(const char *s, char **end, int base, int c23, long long min, long long max)
{
    int neg, ovf;
    unsigned long long v = strtox(s, end, base, c23, &neg, &ovf, (unsigned long long)max + 1);
    if (!neg && v > (unsigned long long)max) ovf = 1;
    if (ovf) { errno = ERANGE; return neg ? min : max; }
    return neg ? (long long)(0 - v) : (long long)v;
}

static unsigned long long strtou(const char *s, char **end, int base, int c23, unsigned long long max)
{
    int neg, ovf;
    unsigned long long v = strtox(s, end, base, c23, &neg, &ovf, max);
    if (ovf) { errno = ERANGE; return max; }
    return neg ? (0 - v) & max : v;
}

/* glibc's headers name the C23 forms (which also take 0b) strtol and so
 * on; the old names stay for code compiled without them */
long strtol(const char *s, char **e, int b) { return (long)strtos(s, e, b, 1, LONG_MIN, LONG_MAX); }
unsigned long strtoul(const char *s, char **e, int b) { return (unsigned long)strtou(s, e, b, 1, ULONG_MAX); }
long long strtoll(const char *s, char **e, int b) { return strtos(s, e, b, 1, LLONG_MIN, LLONG_MAX); }
unsigned long long strtoull(const char *s, char **e, int b) { return strtou(s, e, b, 1, ULLONG_MAX); }
long old_strtol(const char *s, char **e, int b) __asm__("strtol");
unsigned long old_strtoul(const char *s, char **e, int b) __asm__("strtoul");
long long old_strtoll(const char *s, char **e, int b) __asm__("strtoll");
unsigned long long old_strtoull(const char *s, char **e, int b) __asm__("strtoull");
long old_strtol(const char *s, char **e, int b) { return (long)strtos(s, e, b, 0, LONG_MIN, LONG_MAX); }
unsigned long old_strtoul(const char *s, char **e, int b) { return (unsigned long)strtou(s, e, b, 0, ULONG_MAX); }
long long old_strtoll(const char *s, char **e, int b) { return strtos(s, e, b, 0, LLONG_MIN, LLONG_MAX); }
unsigned long long old_strtoull(const char *s, char **e, int b) { return strtou(s, e, b, 0, ULLONG_MAX); }
int atoi(const char *s) { return (int)strtol(s, NULL, 10); }
long atol(const char *s) { return strtol(s, NULL, 10); }
long long atoll(const char *s) { return strtoll(s, NULL, 10); }

double strtod(const char *s, char **end)
{
    double r = x32h_strtod((void *)s, (void *)end);
    return r;
}

float strtof(const char *s, char **end)
{
    double d = strtod(s, end);   /* rounded twice; the port parses only short decimals */
    return (float)d;
}

double atof(const char *s) { return strtod(s, NULL); }

/* ---- sorting ----------------------------------------------------------------------------------- */
/* a stable merge sort, as glibc's qsort when it can allocate (so equal
 * elements keep the order they have in the original port) */
static void msort(char *b, size_t n, size_t s, int (*cmp)(const void *, const void *), char *t)
{
    if (n <= 1) return;
    size_t n1 = n / 2, n2 = n - n1;
    char *b1 = b, *b2 = b + n1 * s;
    msort(b1, n1, s, cmp, t);
    msort(b2, n2, s, cmp, t);
    char *o = t;
    while (n1 && n2) {
        if (cmp(b1, b2) <= 0) { memcpy(o, b1, s); b1 += s; n1--; }
        else { memcpy(o, b2, s); b2 += s; n2--; }
        o += s;
    }
    if (n1) memcpy(o, b1, n1 * s);
    memcpy(b, t, (n - n2) * s);
}

void qsort(void *base, size_t n, size_t s, int (*cmp)(const void *, const void *))
{
    if (n <= 1 || !s) return;
    char tmp[1024];
    char *t = n * s <= sizeof tmp ? tmp : malloc(n * s);
    if (t) {
        msort(base, n, s, cmp, t);
        if (t != tmp) free(t);
        return;
    }
    /* no memory: insertion sort, also stable */
    char *b = base, one[256];
    for (size_t i = 1; i < n; i++)
        for (size_t j = i; j > 0 && cmp(b + (j - 1) * s, b + j * s) > 0; j--)
            for (size_t k = 0; k < s; k += sizeof one) {
                size_t m = s - k < sizeof one ? s - k : sizeof one;
                memcpy(one, b + j * s + k, m);
                memcpy(b + j * s + k, b + (j - 1) * s + k, m);
                memcpy(b + (j - 1) * s + k, one, m);
            }
}

void *(bsearch)(const void *key, const void *base, size_t n, size_t s, int (*cmp)(const void *, const void *))
{
    const char *b = base;
    while (n) {
        const char *m = b + (n / 2) * s;
        int c = cmp(key, m);
        if (!c) return (void *)m;
        if (c > 0) { b = m + s; n -= n / 2 + 1; }
        else n /= 2;
    }
    return NULL;
}

/* ---- rand: glibc's default generator (TYPE_3, an additive feedback over 34
 * words seeded by a Lehmer generator), so the same seed gives the same numbers */
static int32_t rtab[34];
static int rf, rr, rready;

void srand(unsigned seed)
{
    int32_t r[34];
    r[0] = seed ? (int32_t)seed : 1;
    for (int i = 1; i < 31; i++) {
        /* 16807 * r[i-1] % 2147483647 without overflow (Schrage) */
        int32_t hi = r[i - 1] / 127773, lo = r[i - 1] % 127773;
        int32_t w = 16807 * lo - 2836 * hi;
        r[i] = w < 0 ? w + 2147483647 : w;
    }
    for (int i = 31; i < 34; i++) r[i] = r[i - 31];
    memcpy(rtab, r, sizeof r);
    /* the window: 34 words, the newest at rf; then glibc discards 310 outputs */
    rf = 33;
    rr = 0;
    rready = 1;
    for (int i = 34; i < 344; i++) (void)rand();
}

int rand(void)
{
    if (!rready) srand(1);
    /* r[i] = r[i-31] + r[i-3] over a ring of 34 */
    int n = (rf + 1) % 34;
    uint32_t v = (uint32_t)rtab[(n + 34 - 31) % 34] + (uint32_t)rtab[(n + 34 - 3) % 34];
    rtab[n] = (int32_t)v;
    rf = n;
    (void)rr;
    return (int)(v >> 1);
}

long random(void) { return rand(); }
void srandom(unsigned seed) { srand(seed); }

int abs(int x) { return x < 0 ? -x : x; }
long labs(long x) { return x < 0 ? -x : x; }
long long llabs(long long x) { return x < 0 ? -x : x; }

/* ---- the compiler's 64-bit helpers on i386 (named in the port's assembly) ---------------- */
long long __divdi3(long long a, long long b) { return a / b; }
long long __moddi3(long long a, long long b) { return a % b; }
unsigned long long __udivdi3(unsigned long long a, unsigned long long b) { return a / b; }
unsigned long long __umoddi3(unsigned long long a, unsigned long long b) { return a % b; }
