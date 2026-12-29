/*
 * RetroAchievements: PS2 addresses as the set reads them -> the port's memory (port/docs/ACHIEVEMENTS.md).
 *
 * The program's variables are not at their PS2 addresses in the port: link_xsg.py writes a table per unit
 * (xsg_ramtab_<unit>: PS2 address, size, the port's object) of every variable the port defines under the same
 * name at the same size (port/build/ram_map.txt says which were refused and why).  The port also keeps a copy
 * of the PS2 program at its own addresses, which would read as if it were right, so within the program's range
 * only the table counts.  The rest of the 32 MB (the work memory, loaded files) and the scratchpad are mapped
 * where the PS2 had them.
 *
 * Every address read for the first time goes into the work list (achievements_addresses.txt beside settings.ini,
 * and the log): where it went, or why it was refused.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xsg_rt.h"

struct ramtab_ent {
    uint32_t addr, size;
    const unsigned char *host;
    const char *name;
};
struct ramtab {
    uint32_t lo, hi, n;
    struct ramtab_ent e[];
};
#define TAB(u) extern const struct ramtab xsg_ramtab_##u __attribute__((weak));
TAB(main) TAB(ov01) TAB(ov02) TAB(ov10) TAB(ov11) TAB(ov12)
extern int xsg_active_overlay;   /* overlay.c */

/* The PS2's thread stacks.  The port's threads have their own, so a local variable the set reads there has to be named
   here; the rest reads as zeros, so that an achievement with another way to its condition stays active. */
#define STACKS_LO 0x1E5000u
#define STACKS_HI 0x1F8000u
#define RG_INFO 0x1F4E00u        /* _VsCpuGame's RgGameInfo (src/ov12/rg_main.c): A.G.W.S. Battle's wins and round */
uint32_t xsg_rg_info[12];

/* "Unworldly Invasion" is the save screen that ends the Woglinde's chapter: map word 3 (Intermission writes the
   chapter's number there) and this halfword 1.  It is in the work memory where the PS2's save menu had its list of
   things to draw, which the port's screen does not have, so the 1 is given while a chapter's save screen is up. */
#define CHAPTER_WORD 0xC008D0u
uint16_t xsg_ach_chapter;   /* src/main/game_over.c: 1 while the screen is up */

enum { M_REFUSED = 0, M_TABLE, M_DIRECT, M_SCRATCH, M_ABSENT, M_STACK, M_CHAPTER };

static const struct ramtab *overlay_tab(int ov)
{
    switch (ov) {
    case 1: return &xsg_ramtab_ov01;
    case 2: return &xsg_ramtab_ov02;
    case 10: return &xsg_ramtab_ov10;
    case 11: return &xsg_ramtab_ov11;
    case 12: return &xsg_ramtab_ov12;
    }
    return NULL;
}
static const int overlays[] = {1, 2, 10, 11, 12};

static const struct ramtab_ent *find(const struct ramtab *t, uint32_t a)
{
    uint32_t lo = 0, hi = t->n;
    while (lo < hi) {
        const uint32_t m = (lo + hi) / 2;
        if (t->e[m].addr <= a)
            lo = m + 1;
        else
            hi = m;
    }
    return lo && a < t->e[lo - 1].addr + t->e[lo - 1].size ? &t->e[lo - 1] : NULL;
}

/* Where PS2 address a is: *p and how many bytes from there belong to the same piece, or M_REFUSED with the
   table the refusal comes from (for the work list).  rc_client switches an achievement off for good at the first
   refused read, so only what can never be mapped is refused; a variable of an overlay that is not loaded now is
   M_ABSENT and reads as zeros until it is. */
static int map(uint32_t a, const unsigned char **p, uint32_t *left, const struct ramtab **from)
{
    const struct ramtab *t = NULL, *active = overlay_tab(xsg_active_overlay);

    *from = NULL;
    if (a >= 0x2000000u && a < 0x2004000u) {
        *p = (const unsigned char *)(uintptr_t)(PS2_SPR_BASE + (a - 0x2000000u));
        *left = 0x2004000u - a;
        return M_SCRATCH;
    }
    if (a >= STACKS_LO && a < STACKS_HI) {
        if (a >= RG_INFO && a < RG_INFO + sizeof xsg_rg_info) {
            *p = (const unsigned char *)xsg_rg_info + (a - RG_INFO);
            *left = RG_INFO + sizeof xsg_rg_info - a;
            return M_STACK;
        }
        *left = (a < RG_INFO ? RG_INFO : STACKS_HI) - a;
        return M_ABSENT;
    }
    if (xsg_ach_chapter && a - CHAPTER_WORD < sizeof xsg_ach_chapter) {
        *p = (const unsigned char *)&xsg_ach_chapter + (a - CHAPTER_WORD);
        *left = CHAPTER_WORD + sizeof xsg_ach_chapter - a;
        return M_CHAPTER;
    }
    if (a >= PS2_RAM_SIZE || a < xsg_ram_low)
        return M_REFUSED;
    if (&xsg_ramtab_main && a < xsg_ramtab_main.hi)
        t = &xsg_ramtab_main;
    else if (a >= 0xA00000u && active && a < active->hi)
        t = active;
    if (t) {
        const struct ramtab_ent *e = find(t, a);
        *from = t;
        if (e) {
            *p = e->host + (a - e->addr);
            *left = e->addr + e->size - a;
            return M_TABLE;
        }
        if (t == &xsg_ramtab_main)
            return M_REFUSED;
    }
    if (a >= 0xA00000u) {
        uint32_t top = 0;
        for (unsigned i = 0; i < sizeof overlays / sizeof overlays[0]; i++) {
            const struct ramtab *o = overlay_tab(overlays[i]);
            if (!o || o == active)
                continue;
            const struct ramtab_ent *e = a < o->hi ? find(o, a) : NULL;
            if (e) {
                *from = o;
                *left = e->addr + e->size - a;
                return M_ABSENT;
            }
            top = o->hi > top ? o->hi : top;
        }
        if (t || (!active && a < top))
            return M_REFUSED;   /* inside an overlay, a variable none of them has */
    }
    /* the work memory: the game's allocator hands out the PS2's places (main's end up to the overlay, above it) */
    *p = (const unsigned char *)(uintptr_t)a;
    *left = (a < 0xA00000u ? 0xA00000u : PS2_RAM_SIZE) - a;
    return M_DIRECT;
}

/* ---- the work list -------------------------------------------------------------------------------------------- */

#define SEEN_MAX 8192
static uint32_t seen[SEEN_MAX];   /* open addressing, key + 1 */
static uint32_t host_lo, host_hi; /* where the table's objects lie in the port */
static int seen_n;
static FILE *list;

/* An address the first time it goes a way: an overlay's variable is listed again once its overlay is loaded */
static int first_time(uint32_t address, int how)
{
    const uint32_t a = address | (uint32_t)how << 27;   /* addresses stay below 0x2004000 */
    uint32_t h = (a * 2654435761u) % SEEN_MAX;
    if (seen_n >= SEEN_MAX * 3 / 4)
        return 0;
    while (seen[h]) {
        if (seen[h] == a + 1)
            return 0;
        h = (h + 1) % SEEN_MAX;
    }
    seen[h] = a + 1;
    seen_n++;
    return 1;
}

/* The nearest variable at or below a, for a refusal's line */
static const struct ramtab_ent *below(const struct ramtab *t, uint32_t a)
{
    const struct ramtab_ent *b = NULL;
    for (uint32_t i = 0; i < t->n && t->e[i].addr <= a; i++)
        b = &t->e[i];
    return b;
}

static void note(uint32_t a, uint32_t n, int how, const unsigned char *p, const struct ramtab *from)
{
    char line[256];
    const char *unit = from == &xsg_ramtab_main ? "main" : from ? "overlay" : "";

    if (how == M_TABLE) {
        const struct ramtab_ent *e = find(from, a);
        int k = snprintf(line, sizeof line, "0x%08X %u  %s %s+0x%X -> 0x%08X", a, n, unit, e->name, a - e->addr,
                         (unsigned)(uintptr_t)p);
        /* a word that holds one of the port's own addresses: a pointer, which the set would follow into nonsense */
        uint32_t v = 0;
        if (n == 4 && !(a & 3) && e->addr + e->size - a >= 4)
            memcpy(&v, p, 4);
        if (v >= host_lo && v < host_hi && k > 0)
            snprintf(line + k, sizeof line - (size_t)k, "  holds 0x%08X, an address of the port's: a pointer?", v);
    } else if (how == M_DIRECT) {
        snprintf(line, sizeof line, "0x%08X %u  work memory, read where the PS2 had it", a, n);
    } else if (how == M_SCRATCH) {
        snprintf(line, sizeof line, "0x%08X %u  scratchpad", a, n);
    } else if (how == M_STACK) {
        snprintf(line, sizeof line, "0x%08X %u  the game's stack: A.G.W.S. Battle's wins and round +0x%X", a, n, a - RG_INFO);
    } else if (how == M_CHAPTER) {
        snprintf(line, sizeof line, "0x%08X %u  1 while a chapter's save screen is up", a, n);
    } else if (how == M_ABSENT && !from) {
        snprintf(line, sizeof line, "0x%08X %u  the game's stack, always zeros: a local variable the port does not give", a, n);
    } else if (how == M_ABSENT) {
        const struct ramtab_ent *e = find(from, a);
        snprintf(line, sizeof line, "0x%08X %u  overlay %s+0x%X, zeros while another overlay (or none) is loaded", a, n, e->name, a - e->addr);
    } else if (from) {
        const struct ramtab_ent *b = below(from, a);
        if (b)
            snprintf(line, sizeof line, "0x%08X %u  REFUSED: in the %s program, after %s+0x%X, which the table does not have",
                     a, n, unit, b->name, a - b->addr);
        else
            snprintf(line, sizeof line, "0x%08X %u  REFUSED: in the %s program, no variable there", a, n, unit);
    } else {
        snprintf(line, sizeof line, "0x%08X %u  REFUSED: %s", a, n,
                 a >= 0xA00000u && a < PS2_RAM_SIZE ? "in the overlays' place, a variable none of them has" : "outside RAM and scratchpad");
    }
    xsg_logf("[ach] read %s\n", line);
    if (list) {
        fprintf(list, "%s\n", line);
        fflush(list);
    }
}

/* A new work list: the set is about to be read for the first time (achievements.c, when a game loads). */
void xsg_ach_map_begin(const char *path, const char *game, const char *hash)
{
    memset(seen, 0, sizeof seen);
    seen_n = 0;
    if (list)
        fclose(list);
    list = path ? fopen(path, "w") : NULL;
    if (list)
        fprintf(list, "# The addresses %s (hash %s) reads, the first time each is read, and where they went in the port.\n"
                      "# REFUSED ones are switched off by the client; \"a pointer?\" ones need their value turned back into a PS2 address.\n",
                game, hash);
    const struct ramtab *t[] = {&xsg_ramtab_main, &xsg_ramtab_ov01, &xsg_ramtab_ov02, &xsg_ramtab_ov10, &xsg_ramtab_ov11,
                                &xsg_ramtab_ov12};
    unsigned vars = 0;
    host_lo = ~0u, host_hi = 0;
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++)
        for (uint32_t k = 0; t[i] && k < t[i]->n; k++, vars++) {
            const uint32_t h = (uint32_t)(uintptr_t)t[i]->e[k].host;
            host_lo = h < host_lo ? h : host_lo;
            host_hi = h + t[i]->e[k].size > host_hi ? h + t[i]->e[k].size : host_hi;
        }
    xsg_logf("[ach] address table: %u variables of the program and its overlays; work list %s\n", vars, path ? path : "(none)");
}

void xsg_ach_map_end(void)
{
    if (list)
        fclose(list);
    list = NULL;
}

/* rc_client's read_memory: the bytes that could be read, from the start; 0 refuses the address. */
uint32_t xsg_ach_read(uint32_t address, uint8_t *buffer, uint32_t n)
{
    uint32_t done = 0;
    while (done < n) {
        const unsigned char *p = NULL;
        const struct ramtab *from;
        uint32_t left = 0;
        const int how = map(address + done, &p, &left, &from);
        if (first_time(address + done, how))
            note(address + done, n - done, how, p, from);
        if (how == M_REFUSED)
            break;
        const uint32_t k = left < n - done ? left : n - done;
        if (how == M_ABSENT)
            memset(buffer + done, 0, k);
        else
            memcpy(buffer + done, p, k);
        done += k;
    }
    return done;
}
