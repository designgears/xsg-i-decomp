/* string.c: <string.h>, <strings.h>, <ctype.h>'s tables and fnmatch for
 * the x32 world (port/docs/X32.md). */
#include "x32libc.h"

#include <ctype.h>
#include <fnmatch.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* memcpy and memset become the native ones: __builtin_* here are LLVM's
 * intrinsics, which x32 lower turns into native calls on window addresses */
void *memcpy(void *restrict d, const void *restrict s, size_t n) { __builtin_memcpy(d, s, n); return d; }
void *memmove(void *d, const void *s, size_t n) { __builtin_memmove(d, s, n); return d; }
void *memset(void *d, int c, size_t n) { __builtin_memset(d, c, n); return d; }
void bcopy(const void *s, void *d, size_t n) { __builtin_memmove(d, s, n); }
void bzero(void *d, size_t n) { __builtin_memset(d, 0, n); }

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = a, *q = b;
    for (; n; n--, p++, q++)
        if (*p != *q) return *p - *q;
    return 0;
}

int bcmp(const void *a, const void *b, size_t n) { return memcmp(a, b, n); }

void *(memchr)(const void *s, int c, size_t n)
{
    const unsigned char *p = s;
    for (; n; n--, p++)
        if (*p == (unsigned char)c) return (void *)p;
    return NULL;
}

void *memrchr(const void *s, int c, size_t n)
{
    const unsigned char *p = (const unsigned char *)s + n;
    while (n--)
        if (*--p == (unsigned char)c) return (void *)p;
    return NULL;
}

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

size_t strnlen(const char *s, size_t n)
{
    size_t i = 0;
    while (i < n && s[i]) i++;
    return i;
}

char *strcpy(char *restrict d, const char *restrict s)
{
    char *r = d;
    while ((*d++ = *s++)) {}
    return r;
}

char *stpcpy(char *restrict d, const char *restrict s)
{
    while ((*d = *s++)) d++;
    return d;
}

char *strncpy(char *restrict d, const char *restrict s, size_t n)
{
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}

char *strcat(char *restrict d, const char *restrict s)
{
    strcpy(d + strlen(d), s);
    return d;
}

char *strncat(char *restrict d, const char *restrict s, size_t n)
{
    char *p = d + strlen(d);
    while (n-- && *s) *p++ = *s++;
    *p = 0;
    return d;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        if (!*a) return 0;
    }
    return 0;
}

int strcoll(const char *a, const char *b) { return strcmp(a, b); }

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

int strcasecmp(const char *a, const char *b)
{
    while (*a && lower((unsigned char)*a) == lower((unsigned char)*b)) a++, b++;
    return lower((unsigned char)*a) - lower((unsigned char)*b);
}

int strncasecmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        int x = lower((unsigned char)*a), y = lower((unsigned char)*b);
        if (x != y) return x - y;
        if (!x) return 0;
    }
    return 0;
}

char *(strchr)(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c) return (char *)s;
        if (!*s) return NULL;
    }
}

char *strchrnul(const char *s, int c)
{
    while (*s && *s != (char)c) s++;
    return (char *)s;
}

char *(strrchr)(const char *s, int c)
{
    const char *r = NULL;
    for (;; s++) {
        if (*s == (char)c) r = s;
        if (!*s) return (char *)r;
    }
}

size_t strspn(const char *s, const char *set)
{
    size_t n = 0;
    while (s[n] && strchr(set, s[n])) n++;
    return n;
}

size_t strcspn(const char *s, const char *set)
{
    size_t n = 0;
    while (s[n] && !strchr(set, s[n])) n++;
    return n;
}

char *(strpbrk)(const char *s, const char *set)
{
    s += strcspn(s, set);
    return *s ? (char *)s : NULL;
}

char *(strstr)(const char *h, const char *n)
{
    size_t l = strlen(n);
    if (!l) return (char *)h;
    for (; *h; h++)
        if (*h == *n && !strncmp(h, n, l)) return (char *)h;
    return NULL;
}

char *strcasestr(const char *h, const char *n)
{
    size_t l = strlen(n);
    for (; *h; h++)
        if (!strncasecmp(h, n, l)) return (char *)h;
    return l ? NULL : (char *)h;
}

char *strtok_r(char *restrict s, const char *restrict sep, char **restrict save)
{
    if (!s) s = *save;
    if (!s) return NULL;
    s += strspn(s, sep);
    if (!*s) { *save = NULL; return NULL; }
    char *e = s + strcspn(s, sep);
    if (*e) *e++ = 0;
    else e = NULL;
    *save = e;
    return s;
}

char *strtok(char *restrict s, const char *restrict sep)
{
    static char *save;
    return strtok_r(s, sep, &save);
}

char *strsep(char **sp, const char *sep)
{
    char *s = *sp;
    if (!s) return NULL;
    char *e = s + strcspn(s, sep);
    if (*e) { *e = 0; *sp = e + 1; }
    else *sp = NULL;
    return s;
}

char *strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    return d ? memcpy(d, s, n) : NULL;
}

char *strndup(const char *s, size_t n)
{
    n = strnlen(s, n);
    char *d = malloc(n + 1);
    if (!d) return NULL;
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

char *strerror(int e) { return (char *)x32h_strerror(e); }

char *strerror_r(int e, char *buf, size_t n)   /* the GNU one */
{
    strncpy(buf, strerror(e), n);
    if (n) buf[n - 1] = 0;
    return buf;
}

/* ---- ctype: glibc's tables for the C locale, indexed -128..255 ---------------------- */
static unsigned short ctype_b[384];
static int32_t ctype_lower[384], ctype_upper[384];
static const unsigned short *ctype_b_p = ctype_b + 128;
static const int32_t *ctype_lower_p = ctype_lower + 128, *ctype_upper_p = ctype_upper + 128;

static int ctype_ready;

static void ctype_init(void)
{
    ctype_ready = 1;
    for (int i = -128; i < 256; i++) {
        int c = i & 0xff;
        unsigned short b = 0;
        if (i >= 0 && c < 128) {
            int up = c >= 'A' && c <= 'Z', lo = c >= 'a' && c <= 'z', dig = c >= '0' && c <= '9';
            int sp = c == ' ' || (c >= '\t' && c <= '\r'), pr = c >= 0x20 && c < 0x7f;
            if (up) b |= _ISupper;
            if (lo) b |= _ISlower;
            if (up || lo) b |= _ISalpha;
            if (dig) b |= _ISdigit;
            if (dig || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) b |= _ISxdigit;
            if (sp) b |= _ISspace;
            if (pr) b |= _ISprint;
            if (pr && c != ' ') b |= _ISgraph;
            if (c == ' ' || c == '\t') b |= _ISblank;
            if (c < 0x20 || c == 0x7f) b |= _IScntrl;
            if (pr && c != ' ' && !up && !lo && !dig) b |= _ISpunct;
            if (up || lo || dig) b |= _ISalnum;
        }
        ctype_b[i + 128] = b;
        ctype_lower[i + 128] = i >= 'A' && i <= 'Z' ? i + 32 : i;
        ctype_upper[i + 128] = i >= 'a' && i <= 'z' ? i - 32 : i;
    }
}

/* filled on first use: constructors may run in any order */
#define READY() (ctype_ready ? (void)0 : ctype_init())
const unsigned short **__ctype_b_loc(void) { READY(); return &ctype_b_p; }
const int32_t **__ctype_tolower_loc(void) { READY(); return &ctype_lower_p; }
const int32_t **__ctype_toupper_loc(void) { READY(); return &ctype_upper_p; }

int (tolower)(int c) { READY(); return c >= -128 && c < 256 ? ctype_lower_p[c] : c; }
int (toupper)(int c) { READY(); return c >= -128 && c < 256 ? ctype_upper_p[c] : c; }
#define CT(name, bit) int (name)(int c) { READY(); return c >= -128 && c < 256 ? !!(ctype_b_p[c] & (bit)) : 0; }
CT(isalpha, _ISalpha) CT(isdigit, _ISdigit) CT(isalnum, _ISalnum) CT(isspace, _ISspace)
CT(isupper, _ISupper) CT(islower, _ISlower) CT(isxdigit, _ISxdigit) CT(isprint, _ISprint)
CT(isgraph, _ISgraph) CT(ispunct, _ISpunct) CT(iscntrl, _IScntrl) CT(isblank, _ISblank)

/* ---- fnmatch: *, ?, [...] and backslash escapes; FNM_PATHNAME, FNM_NOESCAPE, FNM_PERIOD, FNM_CASEFOLD */
static int fold(int c, int flags) { return flags & FNM_CASEFOLD ? lower(c) : c; }

static int fnm(const char *p, const char *s, int flags, const char *start)
{
    for (;; p++, s++) {
        int c = (unsigned char)*p;
        if (*s == '.' && (flags & FNM_PERIOD) &&
            (s == start || ((flags & FNM_PATHNAME) && s[-1] == '/')) && c != '.')
            return FNM_NOMATCH;
        switch (c) {
        case 0:
            return *s ? FNM_NOMATCH : 0;
        case '?':
            if (!*s || (*s == '/' && (flags & FNM_PATHNAME))) return FNM_NOMATCH;
            break;
        case '*':
            while (p[1] == '*') p++;
            for (const char *t = s;; t++) {
                if (!fnm(p + 1, t, flags & ~FNM_PERIOD, start)) return 0;
                if (!*t || (*t == '/' && (flags & FNM_PATHNAME))) return FNM_NOMATCH;
            }
        case '[': {
            if (!*s || (*s == '/' && (flags & FNM_PATHNAME))) return FNM_NOMATCH;
            const char *q = p + 1;
            int neg = *q == '!' || *q == '^';
            if (neg) q++;
            int ok = 0, first = 1;
            while (*q && (*q != ']' || first)) {
                first = 0;
                int a = (unsigned char)*q++;
                if (a == '\\' && !(flags & FNM_NOESCAPE) && *q) a = (unsigned char)*q++;
                int b = a;
                if (*q == '-' && q[1] && q[1] != ']') {
                    q++;
                    b = (unsigned char)*q++;
                    if (b == '\\' && !(flags & FNM_NOESCAPE) && *q) b = (unsigned char)*q++;
                }
                int x = fold((unsigned char)*s, flags);
                if (x >= fold(a, flags) && x <= fold(b, flags)) ok = 1;
            }
            if (!*q) {   /* no closing ]: a plain [ */
                if (*s != '[') return FNM_NOMATCH;
                break;
            }
            if (ok == neg) return FNM_NOMATCH;
            p = q;
            break;
        }
        case '\\':
            if (!(flags & FNM_NOESCAPE) && p[1]) c = (unsigned char)*++p;
            /* fall through */
        default:
            if (fold(c, flags) != fold((unsigned char)*s, flags)) return FNM_NOMATCH;
        }
    }
}

int fnmatch(const char *pattern, const char *s, int flags) { return fnm(pattern, s, flags, s); }
