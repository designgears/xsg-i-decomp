/* stdio.c: <stdio.h> for the x32 world: FILE, printf and scanf
 * (port/docs/X32.md).
 *
 * A FILE starts with glibc's struct _IO_FILE, whose buffer pointers stay
 * empty, so glibc's inline getc_unlocked/putc_unlocked fall back to
 * __uflow/__overflow here.  All FILEs share one recursive lock. */
#include "x32libc.h"

#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BUFSZ 8192

enum { RD = 1, WR = 2, APP = 4 };

struct xfile {
    struct _IO_FILE io;   /* glibc's; must come first */
    int fd, mode, eof, err, line, unbuf, ungot;
    char *buf;
    size_t rpos, rend, wpos;
    char own[BUFSZ];
    struct xfile *next;
};

static pthread_mutex_t lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
#define LOCK() pthread_mutex_lock(&lock)
#define UNLOCK() pthread_mutex_unlock(&lock)

static struct xfile f_in = {.fd = 0, .mode = RD, .ungot = -1, .buf = f_in.own};
static struct xfile f_out = {.fd = 1, .mode = WR, .line = 1, .ungot = -1, .buf = f_out.own};
static struct xfile f_err = {.fd = 2, .mode = WR, .unbuf = 1, .ungot = -1, .buf = f_err.own};
FILE *stdin = &f_in.io, *stdout = &f_out.io, *stderr = &f_err.io;
static struct xfile *files;   /* the ones fopen made */

#define X(f) ((struct xfile *)(f))

static int write_all(int fd, const char *p, size_t n)
{
    while (n) {
        int32_t k = x32h_write(fd, (void *)p, n);
        if (k < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += k;
        n -= (size_t)k;
    }
    return 0;
}

static int flush_w(struct xfile *f)
{
    if (!f->wpos) return 0;
    int r = write_all(f->fd, f->buf, f->wpos);
    f->wpos = 0;
    if (r) f->err = 1;
    return r ? EOF : 0;
}

/* before writing: forget read-ahead (moving the file back to where the reader is) */
static void drop_r(struct xfile *f)
{
    if (f->rend > f->rpos) x32h_lseek(f->fd, -(int64_t)(f->rend - f->rpos), SEEK_CUR);
    f->rpos = f->rend = 0;
    f->ungot = -1;
}

int fflush(FILE *fp)
{
    LOCK();
    int r = 0;
    if (!fp) {
        r |= flush_w(&f_out) | flush_w(&f_err);
        for (struct xfile *f = files; f; f = f->next) r |= flush_w(f);
    } else
        r = flush_w(X(fp));
    UNLOCK();
    return r ? EOF : 0;
}

void x32_stdio_flush_all(void) { fflush(NULL); }

static int parse_mode(const char *m)
{
    int fl;
    switch (*m) {
    case 'r': fl = O_RDONLY; break;
    case 'w': fl = O_WRONLY | O_CREAT | O_TRUNC; break;
    case 'a': fl = O_WRONLY | O_CREAT | O_APPEND; break;
    default: return -1;
    }
    for (m++; *m; m++)
        if (*m == '+') fl = (fl & ~O_ACCMODE) | O_RDWR;
        else if (*m == 'x') fl |= O_EXCL;
        else if (*m == 'e') fl |= O_CLOEXEC;
    return fl;
}

static FILE *make(int fd, int fl)
{
    struct xfile *f = calloc(1, sizeof *f);
    if (!f) return NULL;
    f->fd = fd;
    int acc = fl & O_ACCMODE;
    f->mode = (acc != O_WRONLY ? RD : 0) | (acc != O_RDONLY ? WR : 0) | (fl & O_APPEND ? APP : 0);
    f->ungot = -1;
    f->buf = f->own;
    LOCK();
    f->next = files;
    files = f;
    UNLOCK();
    return &f->io;
}

FILE *fopen(const char *path, const char *mode)
{
    int fl = parse_mode(mode);
    if (fl < 0) { errno = EINVAL; return NULL; }
    int fd = x32h_open((void *)path, fl, 0666);
    if (fd < 0) return NULL;
    FILE *f = make(fd, fl);
    if (!f) x32h_close(fd);
    return f;
}

FILE *fopen64(const char *path, const char *mode) { return fopen(path, mode); }

FILE *fdopen(int fd, const char *mode)
{
    int fl = parse_mode(mode);
    if (fl < 0) { errno = EINVAL; return NULL; }
    return make(fd, fl);
}

int fclose(FILE *fp)
{
    struct xfile *f = X(fp);
    LOCK();
    int r = flush_w(f);
    if (f != &f_in && f != &f_out && f != &f_err) {
        for (struct xfile **p = &files; *p; p = &(*p)->next)
            if (*p == f) { *p = f->next; break; }
    }
    UNLOCK();
    if (x32h_close(f->fd) < 0) r = EOF;
    if (f != &f_in && f != &f_out && f != &f_err) free(f);
    return r;
}

int fileno(FILE *f) { return X(f)->fd; }
int feof(FILE *f) { return X(f)->eof; }
int ferror(FILE *f) { return X(f)->err; }
void clearerr(FILE *f) { X(f)->eof = X(f)->err = 0; }

int setvbuf(FILE *fp, char *buf, int mode, size_t size)
{
    (void)buf; (void)size;   /* our own buffer always */
    struct xfile *f = X(fp);
    f->unbuf = mode == _IONBF;
    f->line = mode == _IOLBF;
    return 0;
}

void setbuf(FILE *f, char *buf) { setvbuf(f, buf, buf ? _IOFBF : _IONBF, BUFSZ); }

/* ---- writing ------------------------------------------------------------------------------- */
static size_t put(struct xfile *f, const char *p, size_t n)
{
    if (!(f->mode & WR)) { f->err = 1; errno = EBADF; return 0; }
    if (f->rend) drop_r(f);
    if (f->unbuf) {
        if (flush_w(f) || write_all(f->fd, p, n)) { f->err = 1; return 0; }
        return n;
    }
    size_t done = 0;
    while (done < n) {
        size_t k = n - done;
        if (k > BUFSZ - f->wpos) k = BUFSZ - f->wpos;
        memcpy(f->buf + f->wpos, p + done, k);
        f->wpos += k;
        done += k;
        if (f->wpos == BUFSZ && flush_w(f)) return done - k;
    }
    if (f->line && memchr(p, '\n', n) && flush_w(f)) return 0;
    return n;
}

size_t fwrite(const void *p, size_t s, size_t n, FILE *fp)
{
    if (!s || !n) return 0;
    LOCK();
    size_t r = put(X(fp), p, s * n);
    UNLOCK();
    return r / s;
}

int fputc(int c, FILE *fp)
{
    char ch = (char)c;
    LOCK();
    size_t r = put(X(fp), &ch, 1);
    UNLOCK();
    return r ? (unsigned char)c : EOF;
}

int putc(int c, FILE *f) { return fputc(c, f); }
int putchar(int c) { return fputc(c, stdout); }
int __overflow(FILE *f, int c) { return c == EOF ? (fflush(f) ? EOF : 0) : fputc(c, f); }
int _IO_putc(int c, FILE *f) { return fputc(c, f); }
int fputc_unlocked(int c, FILE *f) { return fputc(c, f); }
int putc_unlocked(int c, FILE *f) { return fputc(c, f); }

int fputs(const char *s, FILE *fp)
{
    size_t n = strlen(s);
    LOCK();
    size_t r = put(X(fp), s, n);
    UNLOCK();
    return r == n ? 0 : EOF;
}

int puts(const char *s)
{
    LOCK();
    int r = fputs(s, stdout) == EOF || fputc('\n', stdout) == EOF ? EOF : 0;
    UNLOCK();
    return r;
}

void perror(const char *s)
{
    int e = errno;
    if (s && *s) fprintf(stderr, "%s: %s\n", s, strerror(e));
    else fprintf(stderr, "%s\n", strerror(e));
}

/* ---- reading -------------------------------------------------------------------------------- */
static int fill(struct xfile *f)
{
    if (!(f->mode & RD)) { f->err = 1; errno = EBADF; return -1; }
    if (f->wpos && flush_w(f)) return -1;
    if (f == &f_in) fflush(stdout);
    for (;;) {
        int32_t k = x32h_read(f->fd, f->buf, BUFSZ);
        if (k < 0 && errno == EINTR) continue;
        if (k < 0) { f->err = 1; return -1; }
        if (!k) { f->eof = 1; return -1; }
        f->rpos = 0;
        f->rend = (size_t)k;
        return 0;
    }
}

static int get(struct xfile *f)
{
    if (f->ungot >= 0) {
        int c = f->ungot;
        f->ungot = -1;
        return c;
    }
    if (f->rpos == f->rend && fill(f)) return EOF;
    return (unsigned char)f->buf[f->rpos++];
}

int fgetc(FILE *fp)
{
    LOCK();
    int c = get(X(fp));
    UNLOCK();
    return c;
}

int getc(FILE *f) { return fgetc(f); }
int getchar(void) { return fgetc(stdin); }
int __uflow(FILE *f) { return fgetc(f); }
int __underflow(FILE *f)
{
    LOCK();
    int c = get(X(f));
    if (c != EOF) X(f)->ungot = c;
    UNLOCK();
    return c;
}
int _IO_getc(FILE *f) { return fgetc(f); }
int getc_unlocked(FILE *f) { return fgetc(f); }
int fgetc_unlocked(FILE *f) { return fgetc(f); }

int ungetc(int c, FILE *fp)
{
    if (c == EOF) return EOF;
    X(fp)->ungot = (unsigned char)c;
    X(fp)->eof = 0;
    return (unsigned char)c;
}

char *fgets(char *s, int n, FILE *fp)
{
    if (n <= 0) return NULL;
    struct xfile *f = X(fp);
    LOCK();
    int i = 0;
    while (i < n - 1) {
        int c = get(f);
        if (c == EOF) break;
        s[i++] = (char)c;
        if (c == '\n') break;
    }
    UNLOCK();
    if (!i) return NULL;
    s[i] = 0;
    return s;
}

size_t fread(void *p, size_t s, size_t n, FILE *fp)
{
    if (!s || !n) return 0;
    struct xfile *f = X(fp);
    size_t want = s * n, got = 0;
    char *d = p;
    LOCK();
    if (f->ungot >= 0 && want) {
        d[got++] = (char)f->ungot;
        f->ungot = -1;
    }
    while (got < want) {
        size_t have = f->rend - f->rpos;
        if (have) {
            size_t k = want - got < have ? want - got : have;
            memcpy(d + got, f->buf + f->rpos, k);
            f->rpos += k;
            got += k;
            continue;
        }
        if (want - got >= BUFSZ) {   /* large reads go straight in */
            if (f->wpos && flush_w(f)) break;
            int32_t k = x32h_read(f->fd, d + got, want - got);
            if (k < 0 && errno == EINTR) continue;
            if (k < 0) { f->err = 1; break; }
            if (!k) { f->eof = 1; break; }
            got += (size_t)k;
            continue;
        }
        if (fill(f)) break;
    }
    UNLOCK();
    return got / s;
}

/* ---- positions -------------------------------------------------------------------------------- */
__off64_t ftello64(FILE *fp)
{
    struct xfile *f = X(fp);
    LOCK();
    int64_t p = x32h_lseek(f->fd, 0, SEEK_CUR);
    if (p >= 0) p += (int64_t)f->wpos - (int64_t)(f->rend - f->rpos) - (f->ungot >= 0);
    UNLOCK();
    return p;
}

int fseeko64(FILE *fp, __off64_t off, int whence)
{
    struct xfile *f = X(fp);
    LOCK();
    if (whence == SEEK_CUR) {
        off += (int64_t)f->wpos - (int64_t)(f->rend - f->rpos) - (f->ungot >= 0);
    }
    int r = flush_w(f);
    f->rpos = f->rend = 0;
    f->ungot = -1;
    if (!r && x32h_lseek(f->fd, off, whence) < 0) r = -1;
    if (!r) f->eof = 0;
    UNLOCK();
    return r ? -1 : 0;
}

long ftell(FILE *f)
{
    int64_t p = ftello64(f);
    if (p > LONG_MAX) { errno = EOVERFLOW; return -1; }
    return (long)p;
}

int fseek(FILE *f, long off, int whence) { return fseeko64(f, off, whence); }
off_t ftello(FILE *f) { return (off_t)ftello64(f); }
int fseeko(FILE *f, off_t off, int whence) { return fseeko64(f, off, whence); }
void rewind(FILE *f) { fseeko64(f, 0, SEEK_SET); clearerr(f); }

int fgetpos(FILE *f, fpos_t *p)
{
    int64_t o = ftello64(f);
    if (o < 0) return -1;
    memset(p, 0, sizeof *p);
    p->__pos = (long)o;
    return 0;
}

int fsetpos(FILE *f, const fpos_t *p) { return fseeko64(f, p->__pos, SEEK_SET); }

int remove(const char *path)
{
    if (x32h_unlink((void *)path) == 0) return 0;
    return x32h_rmdir((void *)path) == 0 ? 0 : -1;
}

/* ---- printf ----------------------------------------------------------------------------------- */
/* an i386 long double (x87 80-bit) from its bits, as a double */
static double ld_to_d(const uint32_t w[3])
{
    uint64_t m = (uint64_t)w[1] << 32 | w[0];
    int e = (int)(w[2] & 0x7fff), neg = (w[2] >> 15) & 1;
    union { uint64_t u; double d; } r;
    if (e == 0x7fff) r.u = 0x7ff0000000000000ull | (m << 1 ? 0x8000000000000ull : 0);
    else if (!m) r.u = 0;
    else {
        while (!(m >> 63)) { m <<= 1; e--; }
        int de = e - 16383 + 1023;
        if (de >= 0x7ff) r.u = 0x7ff0000000000000ull;
        else if (de <= 0) r.u = 0;   /* below double's normal range: the port never prints those */
        else {
            uint64_t f = (m >> 11) & 0xfffffffffffffull;
            uint64_t rest = m & 0x7ff;
            r.u = (uint64_t)de << 52 | f;
            if (rest > 0x400 || (rest == 0x400 && (f & 1))) r.u++;
        }
    }
    if (neg) r.u |= 1ull << 63;
    return r.d;
}

struct ld80 { uint32_t w[3]; };

static void pad(void (*out)(const char *, size_t, void *), void *ctx, char c, int n, int *count)
{
    char b[32];
    memset(b, c, sizeof b);
    while (n > 0) {
        int k = n < 32 ? n : 32;
        out(b, (size_t)k, ctx);
        *count += k;
        n -= k;
    }
}

int x32_vformat(void (*out)(const char *, size_t, void *), void *ctx, const char *fmt, va_list ap)
{
    int count = 0;
    while (*fmt) {
        const char *p = fmt;
        while (*p && *p != '%') p++;
        if (p > fmt) {
            out(fmt, (size_t)(p - fmt), ctx);
            count += (int)(p - fmt);
        }
        if (!*p) break;
        const char *spec0 = p++;
        int left = 0, plus = 0, sp = 0, alt = 0, zero = 0, width = -1, prec = -1;
        for (;; p++) {
            if (*p == '-') left = 1;
            else if (*p == '+') plus = 1;
            else if (*p == ' ') sp = 1;
            else if (*p == '#') alt = 1;
            else if (*p == '0') zero = 1;
            else if (*p == '\'') {}
            else break;
        }
        if (*p == '*') {
            width = va_arg(ap, int);
            if (width < 0) { left = 1; width = -width; }
            p++;
        } else if (*p >= '0' && *p <= '9') {
            width = 0;
            while (*p >= '0' && *p <= '9') width = width * 10 + (*p++ - '0');
        }
        if (*p == '.') {
            p++;
            prec = 0;
            if (*p == '*') {
                prec = va_arg(ap, int);
                if (prec < 0) prec = -1;
                p++;
            } else
                while (*p >= '0' && *p <= '9') prec = prec * 10 + (*p++ - '0');
        }
        int len = 0;   /* 1 hh, 2 h, 3 l, 4 ll, 5 L */
        for (;; p++) {
            if (*p == 'h') len = len == 2 ? 1 : 2;
            else if (*p == 'l') len = len == 3 ? 4 : 3;
            else if (*p == 'q' || *p == 'j') len = 4;
            else if (*p == 'L') len = 5;
            else if (*p == 'z' || *p == 't') len = 3;
            else break;
        }
        char conv = *p;
        if (!conv) break;
        fmt = p + 1;
        char nb[72];
        const char *s = nb;
        int n = 0;
        char sign = 0;
        const char *prefix = "";
        switch (conv) {
        case '%':
            out("%", 1, ctx);
            count++;
            continue;
        case 'c':
            nb[0] = (char)va_arg(ap, int);
            n = 1;
            prec = -1;
            break;
        case 'm':
            s = strerror(errno);
            n = (int)strlen(s);
            break;
        case 's':
            s = va_arg(ap, const char *);
            if (!s) s = prec < 0 || prec >= 6 ? "(null)" : "";
            n = prec < 0 ? (int)strlen(s) : (int)strnlen(s, (size_t)prec);
            prec = -1;
            break;
        case 'n': {
            void *q = va_arg(ap, void *);
            if (len == 1) *(signed char *)q = (signed char)count;
            else if (len == 2) *(short *)q = (short)count;
            else if (len == 4) *(long long *)q = count;
            else *(int *)q = count;
            continue;
        }
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': case 'b': case 'B': {
            unsigned long long v;
            int is_signed = conv == 'd' || conv == 'i';
            if (conv == 'p') {
                v = (uintptr_t)va_arg(ap, void *);
                if (!v) {
                    s = "(nil)";
                    n = 5;
                    prec = -1;
                    break;
                }
                alt = 1;
                len = 0;
            } else if (len == 4 || len == 5)
                v = va_arg(ap, unsigned long long);
            else
                v = va_arg(ap, unsigned int);
            if (is_signed) {
                long long sv = len == 4 || len == 5 ? (long long)v : len == 1 ? (signed char)v
                             : len == 2 ? (short)v : (int)(unsigned)v;
                if (sv < 0) { sign = '-'; v = 0 - (unsigned long long)sv; }
                else { v = (unsigned long long)sv; sign = plus ? '+' : sp ? ' ' : 0; }
            } else if (len == 1) v = (unsigned char)v;
            else if (len == 2) v = (unsigned short)v;
            int base = conv == 'o' ? 8 : conv == 'x' || conv == 'X' || conv == 'p' ? 16
                     : conv == 'b' || conv == 'B' ? 2 : 10;
            const char *dig = conv == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            char *e = nb + sizeof nb, *q = e;
            while (v) { *--q = dig[v % (unsigned)base]; v /= (unsigned)base; }
            n = (int)(e - q);
            if (prec < 0 && !n) { *--q = '0'; n = 1; }
            if (alt && n && *q != '0') {
                if (base == 16) prefix = conv == 'X' ? "0X" : "0x";
                else if (base == 2) prefix = conv == 'B' ? "0B" : "0b";
                else if (base == 8 && (prec < 0 || prec <= n)) { *--q = '0'; n++; }
            }
            s = q;
            if (prec >= 0) zero = 0;
            break;
        }
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': {
            double d;
            if (len == 5) {
                struct ld80 x = va_arg(ap, struct ld80);
                d = ld_to_d(x.w);
            } else
                d = va_arg(ap, double);
            char spec[40], *w = spec;
            *w++ = '%';
            if (left) *w++ = '-';
            if (plus) *w++ = '+';
            if (sp) *w++ = ' ';
            if (alt) *w++ = '#';
            if (zero) *w++ = '0';
            w += width >= 0 ? snprintf(w, 12, "%d", width) : 0;
            w += prec >= 0 ? snprintf(w, 13, ".%d", prec) : 0;
            *w++ = conv;
            *w = 0;
            char small[512];
            int k = x32h_fmt_double(small, sizeof small, spec, d);
            if (k >= (int)sizeof small) {
                char *big = malloc((size_t)k + 1);
                if (big) {
                    x32h_fmt_double(big, (uint32_t)k + 1, spec, d);
                    out(big, (size_t)k, ctx);
                    free(big);
                    count += k;
                }
            } else if (k > 0) {
                out(small, (size_t)k, ctx);
                count += k;
            }
            continue;
        }
        default:   /* unknown: print it as it was */
            out(spec0, (size_t)(fmt - spec0), ctx);
            count += (int)(fmt - spec0);
            continue;
        }
        int zeros = prec > n ? prec - n : 0;
        int body = (sign ? 1 : 0) + (int)strlen(prefix) + zeros + n;
        int padn = width > body ? width - body : 0;
        if (!left && !zero) pad(out, ctx, ' ', padn, &count);
        if (sign) { out(&sign, 1, ctx); count++; }
        if (*prefix) { out(prefix, strlen(prefix), ctx); count += (int)strlen(prefix); }
        if (!left && zero) pad(out, ctx, '0', padn, &count);
        pad(out, ctx, '0', zeros, &count);
        out(s, (size_t)n, ctx);
        count += n;
        if (left) pad(out, ctx, ' ', padn, &count);
    }
    return count;
}

struct sbuf { char *p; size_t n, len; };

static void to_str(const char *s, size_t n, void *ctx)
{
    struct sbuf *b = ctx;
    if (b->len + 1 < b->n) {
        size_t k = b->n - 1 - b->len;
        if (k > n) k = n;
        memcpy(b->p + b->len, s, k);
    }
    b->len += n;
}

int vsnprintf(char *buf, size_t n, const char *fmt, va_list ap)
{
    struct sbuf b = {buf, n, 0};
    int r = x32_vformat(to_str, &b, fmt, ap);
    if (n) buf[b.len < n ? b.len : n - 1] = 0;
    return r;
}

int vsprintf(char *buf, const char *fmt, va_list ap) { return vsnprintf(buf, INT_MAX, fmt, ap); }

int snprintf(char *buf, size_t n, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, n, fmt, ap);
    va_end(ap);
    return r;
}

int sprintf(char *buf, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, INT_MAX, fmt, ap);
    va_end(ap);
    return r;
}

struct dbuf { char *p; size_t len, cap; int fail; };

static void to_dyn(const char *s, size_t n, void *ctx)
{
    struct dbuf *b = ctx;
    if (b->fail) return;
    if (b->len + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 256;
        while (c < b->len + n + 1) c *= 2;
        char *q = realloc(b->p, c);
        if (!q) { b->fail = 1; return; }
        b->p = q;
        b->cap = c;
    }
    memcpy(b->p + b->len, s, n);
    b->len += n;
}

int vasprintf(char **out, const char *fmt, va_list ap)
{
    struct dbuf b = {0};
    x32_vformat(to_dyn, &b, fmt, ap);
    to_dyn("", 1, &b);
    if (b.fail) { free(b.p); *out = NULL; return -1; }
    *out = b.p;
    return (int)b.len - 1;
}

int asprintf(char **out, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vasprintf(out, fmt, ap);
    va_end(ap);
    return r;
}

/* to a FILE: formatted into a local buffer, written in one go (so lines
 * from threads do not interleave) */
struct fbuf { struct xfile *f; char b[1024]; size_t n; int fail; };

static void to_file(const char *s, size_t n, void *ctx)
{
    struct fbuf *b = ctx;
    if (b->n + n > sizeof b->b) {
        if (b->n && put(b->f, b->b, b->n) != b->n) b->fail = 1;
        b->n = 0;
        if (n > sizeof b->b) {
            if (put(b->f, s, n) != n) b->fail = 1;
            return;
        }
    }
    memcpy(b->b + b->n, s, n);
    b->n += n;
}

int vfprintf(FILE *fp, const char *fmt, va_list ap)
{
    struct fbuf b;
    b.f = X(fp);
    b.n = 0;
    b.fail = 0;
    LOCK();
    int r = x32_vformat(to_file, &b, fmt, ap);
    if (b.n && put(b.f, b.b, b.n) != b.n) b.fail = 1;
    UNLOCK();
    return b.fail ? -1 : r;
}

int vprintf(const char *fmt, va_list ap) { return vfprintf(stdout, fmt, ap); }

int fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vfprintf(f, fmt, ap);
    va_end(ap);
    return r;
}

int printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vfprintf(stdout, fmt, ap);
    va_end(ap);
    return r;
}

int vdprintf(int fd, const char *fmt, va_list ap)
{
    char *s;
    int n = vasprintf(&s, fmt, ap);
    if (n < 0) return -1;
    int r = write_all(fd, s, (size_t)n) ? -1 : n;
    free(s);
    return r;
}

int dprintf(int fd, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vdprintf(fd, fmt, ap);
    va_end(ap);
    return r;
}

/* ---- scanf -------------------------------------------------------------------------------------- */
struct src {
    int (*get)(struct src *);
    void (*unget)(struct src *, int);
    const char *s;     /* a string */
    struct xfile *f;   /* or a FILE */
    int n;             /* characters consumed */
};

static int s_get(struct src *r) { int c = (unsigned char)*r->s; if (!c) return EOF; r->s++; r->n++; return c; }
static void s_unget(struct src *r, int c) { if (c != EOF) { r->s--; r->n--; } }
static int f_get(struct src *r) { int c = get(r->f); if (c != EOF) r->n++; return c; }
static void f_unget(struct src *r, int c) { if (c != EOF) { r->f->ungot = c; r->n--; } }

static int isspc(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

static int vscan(struct src *r, const char *fmt, va_list ap)
{
    int assigned = 0, c;
    for (; *fmt; fmt++) {
        if (isspc((unsigned char)*fmt)) {
            while (isspc(c = r->get(r))) {}
            r->unget(r, c);
            continue;
        }
        if (*fmt != '%' || fmt[1] == '%') {
            if (*fmt == '%') fmt++;
            c = r->get(r);
            if (c != (unsigned char)*fmt) {
                r->unget(r, c);
                return c == EOF && !assigned ? EOF : assigned;
            }
            continue;
        }
        fmt++;
        int skip = 0, width = 0, len = 0;
        if (*fmt == '*') { skip = 1; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        for (;; fmt++) {
            if (*fmt == 'h') len = len == 2 ? 1 : 2;
            else if (*fmt == 'l') len = len == 3 ? 4 : 3;
            else if (*fmt == 'q' || *fmt == 'j' || *fmt == 'L') len = 4;
            else if (*fmt == 'z' || *fmt == 't') len = 3;
            else break;
        }
        char conv = *fmt;
        if (!width) width = INT_MAX;
        if (conv == 'n') {
            if (!skip) *va_arg(ap, int *) = r->n;
            continue;
        }
        if (conv != 'c' && conv != '[') {
            while (isspc(c = r->get(r))) {}
            r->unget(r, c);
        }
        char tok[512];
        int n = 0;
        if (conv == 'c') {
            if (width == INT_MAX) width = 1;
            char *d = skip ? NULL : va_arg(ap, char *);
            for (; n < width; n++) {
                if ((c = r->get(r)) == EOF) break;
                if (d) d[n] = (char)c;
            }
            if (n < width) return assigned ? assigned : EOF;
            if (!skip) assigned++;
            continue;
        }
        if (conv == 's' || conv == '[') {
            char set[256] = {0};
            int neg = 0;
            if (conv == '[') {
                fmt++;
                if (*fmt == '^') { neg = 1; fmt++; }
                if (*fmt == ']') { set[']'] = 1; fmt++; }
                for (; *fmt && *fmt != ']'; fmt++) {
                    if (fmt[1] == '-' && fmt[2] && fmt[2] != ']') {
                        for (int k = (unsigned char)fmt[0]; k <= (unsigned char)fmt[2]; k++) set[k] = 1;
                        fmt += 2;
                    } else
                        set[(unsigned char)*fmt] = 1;
                }
                if (!*fmt) return assigned;
            }
            char *d = skip ? NULL : va_arg(ap, char *);
            for (; n < width; n++) {
                c = r->get(r);
                if (c == EOF) break;
                int in = conv == 's' ? !isspc(c) : set[c] != neg;
                if (!in) { r->unget(r, c); break; }
                if (d) d[n] = (char)c;
            }
            if (!n) return c == EOF && !assigned ? EOF : assigned;
            if (d) { d[n] = 0; assigned++; }
            continue;
        }
        /* numbers: collect the longest prefix that can be one, then convert */
        int fl = conv == 'f' || conv == 'e' || conv == 'g' || conv == 'a' || conv == 'E' || conv == 'G' || conv == 'F';
        int base = conv == 'd' || conv == 'u' ? 10 : conv == 'x' || conv == 'X' || conv == 'p' ? 16
                 : conv == 'o' ? 8 : 0;
        if (!fl && conv != 'd' && conv != 'i' && conv != 'u' && conv != 'x' && conv != 'X' && conv != 'o' && conv != 'p')
            return assigned;
        if (width > (int)sizeof tok - 1) width = (int)sizeof tok - 1;
        while (n < width) {
            c = r->get(r);
            if (c == EOF) break;
            int ok;
            if (fl) ok = (c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' || c == 'x' || c == 'X' ||
                         (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == 'n' || c == 'i' || c == 'p' ||
                         c == 'P' || c == 't' || c == 'y' || c == 'N' || c == 'I' || c == 'T' || c == 'Y' ||
                         ((c == '+' || c == '-') && (!n || tok[n - 1] == 'e' || tok[n - 1] == 'E' ||
                                                     tok[n - 1] == 'p' || tok[n - 1] == 'P'));
            else {
                ok = c >= '0' && c <= '9';
                if (base == 16 || base == 0) ok |= (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') ||
                                                   ((c == 'x' || c == 'X') && n && tok[n - 1] == '0');
                if (base == 8) ok = c >= '0' && c <= '7';
                ok |= (c == '+' || c == '-') && !n;
            }
            if (!ok) { r->unget(r, c); break; }
            tok[n++] = (char)c;
        }
        tok[n] = 0;
        char *end;
        if (fl) {
            double v = strtod(tok, &end);
            if (end == tok) return c == EOF && !assigned ? EOF : assigned;
            /* give back what strtod did not take (only the last character can be pushed back) */
            if (*end && !end[1]) r->unget(r, (unsigned char)*end);
            if (!skip) {
                if (len == 3 || len == 4) *va_arg(ap, double *) = v;
                else *va_arg(ap, float *) = (float)v;
                assigned++;
            }
        } else {
            unsigned long long v = conv == 'd' || conv == 'i' ? (unsigned long long)strtoll(tok, &end, base)
                                                              : strtoull(tok, &end, base);
            if (end == tok) return c == EOF && !assigned ? EOF : assigned;
            if (*end && !end[1]) r->unget(r, (unsigned char)*end);
            if (!skip) {
                void *d = va_arg(ap, void *);
                if (conv == 'p') *(void **)d = (void *)(uintptr_t)v;
                else if (len == 1) *(char *)d = (char)v;
                else if (len == 2) *(short *)d = (short)v;
                else if (len == 4) *(long long *)d = (long long)v;
                else *(int *)d = (int)v;
                assigned++;
            }
        }
    }
    return assigned;
}

int vsscanf(const char *s, const char *fmt, va_list ap)
{
    struct src r = {s_get, s_unget, s, NULL, 0};
    return vscan(&r, fmt, ap);
}

int vfscanf(FILE *f, const char *fmt, va_list ap)
{
    struct src r = {f_get, f_unget, NULL, X(f), 0};
    LOCK();
    int n = vscan(&r, fmt, ap);
    UNLOCK();
    return n;
}

int sscanf(const char *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vsscanf(s, fmt, ap);
    va_end(ap);
    return r;
}

int fscanf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vfscanf(f, fmt, ap);
    va_end(ap);
    return r;
}

/* glibc's headers name the C23 forms sscanf and so on (__isoc23_sscanf);
 * the same code serves the older names */
#define SCANF_S(name, sym) \
    int name(const char *s, const char *fmt, ...) __asm__(sym); \
    int name(const char *s, const char *fmt, ...) \
    { va_list ap; va_start(ap, fmt); int r = vsscanf(s, fmt, ap); va_end(ap); return r; }
#define SCANF_F(name, sym) \
    int name(FILE *f, const char *fmt, ...) __asm__(sym); \
    int name(FILE *f, const char *fmt, ...) \
    { va_list ap; va_start(ap, fmt); int r = vfscanf(f, fmt, ap); va_end(ap); return r; }
SCANF_S(old_sscanf, "sscanf") SCANF_S(c99_sscanf, "__isoc99_sscanf")
SCANF_F(old_fscanf, "fscanf") SCANF_F(c99_fscanf, "__isoc99_fscanf")
int old_vsscanf(const char *s, const char *fmt, va_list ap) __asm__("vsscanf");
int old_vsscanf(const char *s, const char *fmt, va_list ap) { return vsscanf(s, fmt, ap); }
int old_vfscanf(FILE *f, const char *fmt, va_list ap) __asm__("vfscanf");
int old_vfscanf(FILE *f, const char *fmt, va_list ap) { return vfscanf(f, fmt, ap); }
