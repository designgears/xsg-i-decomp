/* What the game C divides by zero and converts out of range, by file and line (a test build:
 *     cmake -DXSG_SANITIZE=float-divide-by-zero,float-cast-overflow ...
 * MinGW has no libubsan; GCC calls these two for each such place).
 *
 * The EE has neither infinities nor NaNs: x / 0 is the largest number with the signs' sign, and 0 times that is 0 again.  On the
 * host the first becomes an infinity and 0 / 0 a NaN, which then spreads (a boss that burst over the screen, hair of metres).
 * Each place is written to the log once, with the operands' bits; the calculation goes on as it would without the check. */
#include <stdint.h>
#include <string.h>

#include "xsg_rt.h"

typedef struct { const char *file; uint32_t line, col; } Where;
typedef struct { uint16_t kind, info; char name[1]; } Type;       /* kind 1: a float, info its size in bits */

extern volatile unsigned xsg_frame;

static uint32_t first_seen(Where *w)
{
    const uint32_t col = w->col;
    w->col = ~0u;                       /* the compiler's own "reported already" */
    return col;
}
/* A value in the call: itself up to 32 bits, else its address */
static double value(const Type *t, uintptr_t v)
{
    float f;
    double d;
    if (t->kind != 1)
        return (double)(intptr_t)v;
    if (t->info <= 32) {
        memcpy(&f, &v, 4);
        return f;
    }
    memcpy(&d, (const void *)v, 8);
    return d;
}

void __ubsan_handle_divrem_overflow(void *data, uintptr_t a, uintptr_t b)
{
    struct { Where at; const Type *type; } *d = data;
    const uint32_t col = first_seen(&d->at);
    (void)b;
    if (col != ~0u)
        xsg_logf("[float] %s:%u:%u: %g / 0  (frame %u)\n", d->at.file, d->at.line, col, value(d->type, a), xsg_frame);
}
void __ubsan_handle_float_cast_overflow(void *data, uintptr_t from)
{
    struct { Where at; const Type *from, *to; } *d = data;
    const uint32_t col = first_seen(&d->at);
    if (col != ~0u)
        xsg_logf("[float] %s:%u:%u: %g does not fit %s  (frame %u)\n", d->at.file, d->at.line, col, value(d->from, from), d->to->name,
                 xsg_frame);
}
