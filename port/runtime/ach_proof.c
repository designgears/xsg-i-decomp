/*
 * An unlock that waits on disk for the server (ach_unsent.c) brings the game's state along: every value its conditions
 * looked at in that frame, and how often each had been met before it.  Before it is sent, the conditions are fetched
 * from the server and run over those values again; when they do not come out true, the unlock was not earned.
 *
 *   MD5:HITS[.VALUE.PRIOR.CHANGED[.VALUE.PRIOR.CHANGED]],...      hexadecimal; one group for each condition
 *
 * MD5 is that of the achievement's definition, so that a state counts for the achievement it was taken for and no other.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ach_proof.h"
#include "rc_client_internal.h"
#include "rcheevos/rc_internal.h"
#include "xsg_rt.h"

#define PER_CONDITION 64        /* characters at most: 1 + 8 + 2 * (9 + 9 + 2) */

/* All conditions of a trigger, the requirement's first, then those of each alternative; malloc'd */
static rc_condition_t **conditions(const rc_trigger_t *t, int *count)
{
    rc_condition_t **all = NULL;
    for (int fill = 0; fill < 2; fill++) {
        int n = 0;
        for (rc_condset_t *s = t->requirement ? t->requirement : t->alternative; s;
             s = s == t->requirement ? t->alternative : s->next)
            for (rc_condition_t *c = s->conditions; c; c = c->next, n++)
                if (fill)
                    all[n] = c;
        *count = n;
        if (!fill && !(all = malloc((size_t)(n + 1) * sizeof *all)))
            return NULL;
    }
    return all;
}

/* The memory an operand reads, or NULL */
static rc_memref_value_t *memory(const rc_operand_t *o)
{
    rc_operand_t as = *o;
    if (as.type == RC_OPERAND_RECALL)
        as.type = as.memref_access_type;
    return as.type != RC_OPERAND_RECALL && rc_operand_is_memref(&as) && o->value.memref ? &o->value.memref->value : NULL;
}

/* rc_evaluate_trigger without reading the memory again.  It counts hits. */
static int fulfilled(rc_trigger_t *t)
{
    rc_eval_state_t e;
    int any = !t->alternative, all;

    memset(&e, 0, sizeof e);
    all = !t->requirement || rc_test_condset(t->requirement, &e);
    for (rc_condset_t *s = t->alternative; s; s = s->next)
        any |= rc_test_condset(s, &e);
    return all && any && !e.was_reset;
}

static void md5_text(const uint8_t md5[16], char out[33])
{
    for (int i = 0; i < 16; i++)
        snprintf(out + 2 * i, 3, "%02x", md5[i]);
}

/* The hits as they were before this frame: a condition true in it has counted it already */
static uint32_t hits_before(const rc_condition_t *c)
{
    return c->current_hits - ((c->is_true & 1) && c->current_hits);
}

/* Tried out at once on the live trigger, which is put back as it was: values that do not lead to the unlock again would
   be thrown away later, so the log says it now, and the unlock only waits in memory. */
char *xsg_ach_proof_make(const rc_client_achievement_t *a)
{
    const rc_client_achievement_info_t *info = (const rc_client_achievement_info_t *)a;
    rc_trigger_t *t = info->trigger;
    int n = 0, good = 0;
    rc_condition_t **c = t ? conditions(t, &n) : NULL;
    uint32_t *hits = malloc((size_t)(n + 1) * 2 * sizeof *hits);
    const size_t most = 40 + (size_t)n * PER_CONDITION;
    char *out = malloc(most);
    size_t at;

    if (!out)
        goto end;
    md5_text(info->md5, out);
    at = 32;
    out[at++] = ':';
    if (c && hits) {
        for (int i = 0; i < n; i++) {
            const rc_memref_value_t *m[2] = {memory(&c[i]->operand1), memory(&c[i]->operand2)};
            hits[2 * i] = c[i]->current_hits;
            hits[2 * i + 1] = c[i]->is_true;
            c[i]->current_hits = hits_before(c[i]);
            at += (size_t)snprintf(out + at, most - at, "%s%x", i ? "," : "", c[i]->current_hits);
            for (int k = 0; k < 2; k++)
                if (m[k])
                    at += (size_t)snprintf(out + at, most - at, ".%x.%x.%x", m[k]->value, m[k]->prior, m[k]->changed);
        }
        good = fulfilled(t);
        for (int i = 0; i < n; i++) {
            c[i]->current_hits = hits[2 * i];
            c[i]->is_true = (uint8_t)hits[2 * i + 1];
        }
    }
    if (!good) {
        xsg_logf("[ach] the game's state at unlock %u could not be written down: it is lost if the game is closed before"
                 " the server has it\n", a->id);
        free(out);
        out = NULL;
    }
end:
    free(hits);
    free(c);
    return out;
}

/* One hexadecimal number and the character before it, which must be `lead` (0: none) */
static int number(const char **p, char lead, uint32_t *v)
{
    int digits = 0;
    if (lead && *(*p)++ != lead)
        return 0;
    for (*v = 0; digits < 9; digits++, (*p)++) {
        const char k = **p;
        if (k >= '0' && k <= '9')
            *v = *v << 4 | (uint32_t)(k - '0');
        else if (k >= 'a' && k <= 'f')
            *v = *v << 4 | (uint32_t)(k - 'a' + 10);
        else
            break;
    }
    return digits >= 1 && digits <= 8;
}

static int fill(rc_trigger_t *t, const char *p)
{
    int n, ok = 1;
    rc_condition_t **c = conditions(t, &n);

    if (!c)
        return 0;
    for (int i = 0; ok && i < n; i++) {
        rc_memref_value_t *m[2] = {memory(&c[i]->operand1), memory(&c[i]->operand2)};
        ok = number(&p, i ? ',' : 0, &c[i]->current_hits);
        for (int k = 0; ok && k < 2; k++) {
            uint32_t changed = 0;
            if (!m[k])
                continue;
            ok = number(&p, '.', &m[k]->value) && number(&p, '.', &m[k]->prior) && number(&p, '.', &changed) && changed < 2;
            m[k]->changed = (uint8_t)changed;
        }
    }
    free(c);
    return ok && !*p;
}

int xsg_ach_proof_check(const char *proof, const char *definition)
{
    uint8_t md5[16];
    char have[33];
    void *room;
    int size, ok;

    if (strlen(proof) < 34 || proof[32] != ':')
        return 0;
    rc_runtime_checksum(definition, md5);
    md5_text(md5, have);
    if (memcmp(have, proof, 32))
        return 0;
    size = rc_trigger_size(definition);
    room = size > 0 ? malloc((size_t)size) : NULL;
    rc_trigger_t *t = room ? rc_parse_trigger(room, definition, NULL, 0) : NULL;
    ok = t && fill(t, proof + 33) && fulfilled(t);
    free(room);
    return ok;
}
