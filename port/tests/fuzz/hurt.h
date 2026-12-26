/* Damage for the fuzz drivers: a copy of a good file with a few bytes changed, cut short or grown. */
#ifndef XSG_FUZZ_HURT_H
#define XSG_FUZZ_HURT_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned fz_r32(void) { return (unsigned)rand() << 16 ^ (unsigned)rand(); }

/* d holds n bytes and has room for cap; changes up to a dozen places (most within the first `hot` bytes, where the
   headers are), sometimes cuts it short; returns the new length. */
static size_t fz_hurt(unsigned char *d, size_t n, size_t cap, size_t hot)
{
    static const unsigned odd[] = {0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0xFFFFFFFE, 0x10000, 0x8000, 0xFFFF, 0x7FFF, 41, 8192};
    if (!n)
        return 0;
    for (int k = 1 + rand() % 12; k--;) {
        const size_t at = rand() % 3 ? fz_r32() % (hot && hot < n ? hot : n) : fz_r32() % n;
        const unsigned v = rand() % 2 ? odd[rand() % 12] : fz_r32();
        const size_t w = rand() % 3 == 0 ? 4 : rand() % 2 ? 2 : 1;
        if (at + w <= n) {
            if (rand() % 2) {       /* big-endian, as TrueType and PNG are */
                const unsigned char b[4] = {(unsigned char)(v >> 24), (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v};
                memcpy(d + at, b + 4 - w, w);
            } else {
                memcpy(d + at, &v, w);
            }
        }
    }
    if (rand() % 5 == 0)
        n = 1 + fz_r32() % n;
    else if (rand() % 9 == 0 && n < cap) {     /* a block copied over another */
        const size_t len = 1 + fz_r32() % (n / 4 + 1), from = fz_r32() % n, to = fz_r32() % n;
        if (from + len <= n && to + len <= n)
            memmove(d + to, d + from, len);
    }
    return n;
}

static unsigned char *fz_slurp(const char *p, size_t *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) {
        perror(p);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    *n = (size_t)ftell(f);
    rewind(f);
    unsigned char *b = (unsigned char *)malloc(*n + 1);
    if (!b || fread(b, 1, *n, f) != *n)
        exit(2);
    fclose(f);
    return b;
}
#endif
