/*
 * rcheevos 12.5 reads the progress as it wrote it and checks little of it: a chunk's end is offset + size in 32 bits,
 * which a large size wraps; the rich presence's variables are read as many times as the blob says, 4 bytes each, past
 * their chunk; and an achievement's or leaderboard's state is read as long as the set has it, whatever its chunk holds.
 * A save's .rach file can hold any bytes (damaged on a disk, or written by hand), so before rcheevos sees it:
 *
 *   - the chunks follow each other to the end without a wrap, and the last is DONE with the MD5 of all before it;
 *   - VARS holds at least 4 bytes for each variable it counts;
 *   - rcheevos gets a copy with zeros behind it as long as the most its readers can take for the set loaded now (every
 *     condition as if both its operands were indirect, every variable with its conditions), so what an achievement,
 *     a leaderboard or the rich presence reads past a short chunk ends in those zeros.
 *
 * The layout: "RAP\n", then chunks of (id, size, size bytes), little-endian (rcheevos/runtime_progress.c).
 */
#include <stdlib.h>
#include <string.h>

#include "ach_progress.h"
#include "md5.h"
#include "rc_client_internal.h"

#define MARKER 0x0A504152u      /* RAP\n */
#define CHUNK_VARS 0x53524156u  /* VARS */
#define CHUNK_DONE 0x454E4F44u  /* DONE */

static uint32_t u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* 1 when the chunks are laid out as rcheevos writes them */
static int laid_out(const uint8_t *b, size_t n)
{
    if (n < 4 + 8 + 16 || n > 0x7FFFFFFF || u32(b) != MARKER)
        return 0;
    size_t at = 4;
    while (n - at >= 8) {
        const uint32_t id = u32(b + at), size = u32(b + at + 4);
        at += 8;
        if (size > n - at)
            return 0;
        if (id == CHUNK_VARS && (size < 4 || u32(b + at) > (size - 4) / 4))
            return 0;
        if (id == CHUNK_DONE) {
            if (size != 16 || at + 16 != n)
                return 0;
            md5_state_t st;
            md5_byte_t sum[16];
            md5_init(&st);
            md5_append(&st, b, (int)at);
            md5_finish(&st, sum);
            return !memcmp(sum, b + at, 16);
        }
        at += size;
    }
    return 0;
}

/* The most read_condset takes: is_paused, then hits, flags and two indirect operands' value and prior per condition */
static size_t condset_most(const rc_condset_t *s)
{
    size_t n = 4;
    for (const rc_condition_t *c = s ? s->conditions : NULL; c; c = c->next)
        n += 24;
    return n;
}

static size_t trigger_most(const rc_trigger_t *t)
{
    size_t n = 8 + condset_most(t->requirement);
    for (const rc_condset_t *s = t->alternative; s; s = s->next)
        n += condset_most(s);
    return n;
}

/* The most read_variable takes, its djb2 in VARS included */
static size_t variable_most(const rc_value_t *v)
{
    return 4 + 12 + condset_most(v->conditions);
}

/* What all of the readers can take together, the chunks' headers, ids and MD5s besides */
static size_t most(const rc_client_t *c)
{
    const rc_runtime_t *r = c->game ? &c->game->runtime : NULL;
    size_t n = 64;
    for (uint32_t i = 0; r && i < r->trigger_count; i++)
        if (r->triggers[i].trigger)
            n += 28 + trigger_most(r->triggers[i].trigger);
    for (uint32_t i = 0; r && i < r->lboard_count; i++) {
        const rc_lboard_t *l = r->lboards[i].lboard;
        if (l)
            n += 32 + trigger_most(&l->start) + trigger_most(&l->submit) + trigger_most(&l->cancel) + variable_most(&l->value);
    }
    const rc_richpresence_t *p = r && r->richpresence ? r->richpresence->richpresence : NULL;
    if (p) {
        n += 16;
        for (const rc_richpresence_display_t *d = p->first_display; d; d = d->next)
            n += trigger_most(&d->trigger);
        for (const rc_value_t *v = p->values; v; v = v->next)
            n += variable_most(v);
    }
    return n;
}

int xsg_ach_progress_put(rc_client_t *c, const uint8_t *b, size_t n)
{
    if (!b)
        return rc_client_deserialize_progress_sized(c, NULL, 0);   /* a save without progress: all from the start */
    uint8_t *copy = laid_out(b, n) ? calloc(1, n + most(c)) : NULL;
    if (!copy) {
        rc_client_deserialize_progress_sized(c, NULL, 0);
        return RC_INVALID_STATE;
    }
    memcpy(copy, b, n);
    const int r = rc_client_deserialize_progress_sized(c, copy, n);
    free(copy);
    return r;
}
