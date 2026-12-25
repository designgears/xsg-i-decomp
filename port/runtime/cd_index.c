/* The archives' lists of files, indexed (src/main/xgl_cd.c xglCdGetFilePosSub).
 *
 * The game finds a file by walking an archive's packed list of paths from the start, for each of four archives in turn; a name in none of
 * them (the townspeople's FACE.LEX files on every room change) walks them all.  That took 8 ms of a room change.  Here each list is walked
 * once, the same way, into a table of its paths; a lookup then gives the record the walk would have stopped at (the first of a name), or
 * none.  The lists are read only by xglCdArcInit, which forgets the tables (xsg_cd_index_forget).  Only the game thread looks files up. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xsg_rt.h"

typedef struct {
    uint32_t hash, name, record;   /* name: in names; record: its offset in the list */
    unsigned char mode, used;
} Slot;

typedef struct {
    const unsigned char *list;
    char root[0x100];
    Slot *slots;
    uint32_t mask;
    char *names;
    int walk;                      /* not indexed: walked as the game does */
} Index;

static Index indexes[4];

static uint32_t hash_of(const char *s)
{
    uint32_t h = 2166136261u;
    for (; *s; s++)
        h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

static void drop(Index *x)
{
    free(x->slots);
    free(x->names);
    memset(x, 0, sizeof *x);
}

void xsg_cd_index_forget(void)
{
    for (int i = 0; i < 4; i++)
        drop(&indexes[i]);
}

/* The walk of xglCdGetFilePosSub, every path it builds into the table; 0 when the list is not one it could walk the same way */
static int build(Index *x, const unsigned char *list, const char *root)
{
    char path[0x100];
    char *ptrs[0x10];
    size_t count = 0, names_len = 0, names_cap = 1 << 16, n_root = strlen(root);
    const unsigned char *src = list + 1;

    if (n_root >= sizeof path)
        return 0;
    for (const unsigned char *s = src; *s;) {      /* records, for the table's size */
        const int b = *s;
        if (b & 0x80)
            s += 2 + ((b & 0x3f) + 0xfe & 0xff);
        else
            s += 1 + ((b & 0x3f) + 0xff & 0xff) + 7 + (b & 0x40 ? 3 : 0), count++;
    }
    x->mask = 1;
    while (x->mask < 2 * count + 16)
        x->mask <<= 1;
    x->slots = calloc(x->mask, sizeof *x->slots);
    x->names = malloc(names_cap);
    x->mask--;
    if (!x->slots || !x->names)
        return 0;
    memcpy(path, root, n_root + 1);
    ptrs[0] = path + n_root;
    int i = 0;
    for (int b = *src; b; b = *src) {
        int mode = b & 0x40, data = b & 0x3f;
        if (b & 0x80) {
            const int dist = src[1];
            src += 2;
            data = (data + 0xfe) & 0xff;
            i -= dist;
            if (i < 0 || i >= 0x10 - 1 || ptrs[i] + data + 2 > path + sizeof path)
                return 0;
            char *dst = ptrs[i];
            memcpy(dst, src, (size_t)data);
            src += data, dst += data;
            i++;
            dst[0] = 0x5c;
            dst[1] = 0;
            ptrs[i] = dst + 1;
            continue;
        }
        data = (data + 0xff) & 0xff;
        if (i < 0 || i >= 0x10 || ptrs[i] + data + 1 > path + sizeof path)
            return 0;
        src++;
        memcpy(ptrs[i], src, (size_t)data);
        ptrs[i][data] = 0;
        src += data;
        const size_t len = strlen(path) + 1;
        if (names_len + len > names_cap) {
            char *more = realloc(x->names, names_cap * 2);
            if (!more)
                return 0;
            x->names = more, names_cap *= 2;
        }
        const uint32_t h = hash_of(path);
        uint32_t at = h & x->mask;
        for (; x->slots[at].used; at = (at + 1) & x->mask)
            if (x->slots[at].hash == h && !strcmp(x->names + x->slots[at].name, path))
                break;
        if (!x->slots[at].used) {     /* the first of a name is the one the walk finds */
            memcpy(x->names + names_len, path, len);
            x->slots[at] = (Slot){h, (uint32_t)names_len, (uint32_t)(src - list), (unsigned char)mode, 1};
            names_len += len;
        }
        src += 7 + (mode ? 3 : 0);
    }
    x->list = list;
    snprintf(x->root, sizeof x->root, "%s", root);
    return 1;
}

/* 1: the record the walk would stop at (*record: its 7 or 10 bytes, *mode: the 0x40 bit); 0: no such path in the list;
   -1: walk it yourself */
int xsg_cd_index_find(const unsigned char *list, const char *root, const char *name, const unsigned char **record, int *mode)
{
    Index *x = 0;
    for (int i = 0; i < 4 && !x; i++)
        if (indexes[i].list == list && !strcmp(indexes[i].root, root))
            x = &indexes[i];
    if (!x) {
        for (int i = 0; i < 4 && !x; i++)
            if (!indexes[i].list)
                x = &indexes[i];
        if (!x)
            drop(x = &indexes[0]);
        if (!build(x, list, root)) {
            xsg_logf("[disc] an archive's list could not be indexed: walked as the game does\n");
            drop(x);
            x->list = list, x->walk = 1;
            snprintf(x->root, sizeof x->root, "%s", root);
        }
    }
    if (x->walk)
        return -1;
    const uint32_t h = hash_of(name);
    for (uint32_t at = h & x->mask; x->slots[at].used; at = (at + 1) & x->mask)
        if (x->slots[at].hash == h && !strcmp(x->names + x->slots[at].name, name)) {
            *record = list + x->slots[at].record;
            *mode = x->slots[at].mode;
            return 1;
        }
    return 0;
}
