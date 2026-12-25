/*
 * [debug] disc_race: reads from the disc that land over memory still in use (port/docs/DISC_RACES.md).
 *
 * The PS2's drive took frames for a file; the port's reads land when asked for.  Where the game started a read into a
 * buffer whose old contents something still used, the slow disc hid it; the port exposes it (sound3: a wave bank still
 * going over to the sound chip; albedo: an effect script with commands left to run).  With 1, every file read
 * (src/main/xgl_cd.c) is compared, as it lands, with what still uses that memory, and one line is logged per hit:
 *   - the rest of a wave bank not yet sent to the sound chip (src/main/ssd_1.c),
 *   - a live script task whose program counter lies in it (src/main/sc_get.c),
 *   - for a queued read, meshes, texture sets and DMA data drawn from it in the last RACE_DRAWN vblanks (eg_game.cpp,
 *     gs_bridge.cpp), and the same object drawn from it again after the read changed it ("drawn again"),
 *   - a 32nd file queued, which emptied the CD thread's ring on a PS2 (xgl_cd.c keeps it waiting).
 * With 2, each queued read (the CD thread's, mode 1) also lands only after the time a PS2's drive would take, a seek
 * and 4 MB/s, one file at a time: what differs between 1 and 2 is suspect.  Off (0), nothing of this runs.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "disc_race.h"
#include "xsg_rt.h"
#include "xsg_settings.h"

int xsg_race_on; /* 1 check, 2 check and a PS2's pace; the drawing code tests it before marking */

enum { PAGE = 12, PAGES = PS2_RAM_SIZE >> PAGE, RACE_DRAWN = 4, RACE_AFTER = 30, SEEK = 8, BYTES_PER_VBLANK = 70000 };

static unsigned drawn[PAGES];           /* the vblank each page was last drawn from, +1 */
static unsigned char drawn_what[PAGES]; /* by what (RACE_* bits) */
static unsigned drawn_by[PAGES];        /* the last object drawn from it (its address, size and kind) */
static unsigned char landed[PAGES];     /* the recent read (1..8) that wrote the page, 0 none */

static struct Landing {
    char name[48];
    const char *how;
    unsigned lo, hi, vblank, reported, sum; /* sum: of what lay there before */
} recent[8];
static unsigned next_landing;

/* The deferred read of mode 2 */
static struct {
    int busy;
    unsigned lsn, sectors, due, bytes;
    void *buf;       /* where the sectors go */
    uintptr_t dest;  /* where the file lies when unpacked */
    char name[48];
} slow;

extern int xsg_ssd_sending(unsigned *from, unsigned *bytes);                 /* src/main/ssd_1.c */
extern int xsg_sc_tasks_in(unsigned lo, unsigned hi, int *script, int *eft); /* src/main/sc_get.c */
extern int sceCdRead(uint32_t lsn, uint32_t sectors, void *buf, void *mode);  /* runtime/disc.c */

/* A game address in main RAM (the uncached views folded in); PS2_RAM_SIZE when it is not one */
static unsigned ram(uintptr_t p)
{
    unsigned a = (unsigned)p;
    if ((a >> 28) == 2 || (a >> 28) == 3)
        a &= 0x0fffffffu;
    return a < PS2_RAM_SIZE ? a : PS2_RAM_SIZE;
}

int xsg_race_mode(void)
{
    static int read;
    if (!read) {
        read = 1;
        xsg_race_on = (int)xsg_cfg_int("debug.disc_race", 0);
        if (xsg_race_on)
            xsg_logf("[race] disc race check on%s\n", xsg_race_on > 1 ? ", reads at a PS2's pace" : "");
    }
    return xsg_race_on;
}

static unsigned sum(unsigned lo, unsigned hi)
{
    const unsigned char *p = (const unsigned char *)(uintptr_t)lo;
    unsigned h = 2166136261u;
    for (unsigned i = 0; i < hi - lo; i += 4)
        h = (h ^ (p[i] | p[i + 1] << 8 | p[i + 2] << 16 | (unsigned)p[i + 3] << 24)) * 16777619u;
    return h;
}

static const char *what_name(unsigned w)
{
    static char s[32];
    s[0] = 0;
    if (w & RACE_MESH)
        strcat(s, " mesh");
    if (w & RACE_SET)
        strcat(s, " textures");
    if (w & RACE_DMA)
        strcat(s, " dma");
    return s[0] ? s + 1 : "?";
}

void xsg_race_drawn(const void *p, unsigned n, int what)
{
    const unsigned lo = ram((uintptr_t)p), now = xsg_frame, by = lo ^ n * 0x9e3779b1u ^ (unsigned)what;
    if (lo >= PS2_RAM_SIZE || !n)
        return;
    const unsigned hi = lo + n > PS2_RAM_SIZE ? PS2_RAM_SIZE : lo + n;
    for (unsigned pg = lo >> PAGE; pg <= (hi - 1) >> PAGE; pg++) {
        const unsigned l = landed[pg];
        struct Landing *const r = l ? &recent[l - 1] : 0;
        if (r && now != r->vblank) {
            /* the same object drawn from it shortly before the read and again after it, and the read changed it: the old
               contents were still in use (a new object there is what the read was for; the same file read again is not
               a change) */
            if (!r->reported && lo < r->hi && hi > r->lo && now - r->vblank <= RACE_AFTER && drawn[pg]
                && drawn[pg] - 1 + RACE_DRAWN >= r->vblank && drawn_by[pg] == by) {
                r->reported = 1; /* (summed once a read) */
                if (sum(r->lo, r->hi) != r->sum)
                    xsg_logf("[race] %s (%s) at %08x..%08x: %s at %08x..%08x drawn again %u vblanks after it landed\n",
                             r->name, r->how, r->lo, r->hi, what_name((unsigned)what), lo, hi, now - r->vblank);
            }
            landed[pg] = 0;
        }
        if (drawn[pg] != now + 1)
            drawn_what[pg] = 0;
        drawn[pg] = now + 1;
        drawn_what[pg] |= (unsigned char)what;
        drawn_by[pg] = by;
    }
}

/* queued: read while the game goes on.  A blocking read stops the game, which drew the old contents just before it and
   draws what it read after it by design (a room's files over the last room's), so only the sound chip and the scripts
   count there. */
static void land(const char *name, uintptr_t buf, unsigned bytes, int queued, const char *how)
{
    const unsigned lo = ram(buf), now = xsg_frame;
    if (lo >= PS2_RAM_SIZE || !bytes)
        return;
    const unsigned hi = lo + bytes > PS2_RAM_SIZE ? PS2_RAM_SIZE : lo + bytes;
    unsigned from, left;
    if (xsg_ssd_sending(&from, &left) && from < hi && from + left > lo)
        xsg_logf("[race] %s (%s) at %08x..%08x: over the %u bytes of a wave bank not yet sent to the sound chip at %08x\n",
                 name, how, lo, hi, left, from);
    int script, eft;
    const int tasks = xsg_sc_tasks_in(lo, hi, &script, &eft);
    if (tasks)
        xsg_logf("[race] %s (%s) at %08x..%08x: over the commands of %d script task(s) still running (script %d, "
                 "event %d)\n", name, how, lo, hi, tasks, script, eft);
    if (!queued)
        return;
    unsigned pages = 0, what = 0, first = 0;
    for (unsigned pg = lo >> PAGE; pg <= (hi - 1) >> PAGE; pg++)
        if (drawn[pg] && now - (drawn[pg] - 1) < RACE_DRAWN) {
            if (!pages++)
                first = pg << PAGE;
            what |= drawn_what[pg];
        }
    if (pages)
        xsg_logf("[race] %s (%s) at %08x..%08x: over %u pages drawn in the last %d vblanks (%s, from %08x)\n", name, how,
                 lo, hi, pages, RACE_DRAWN, what_name(what), first);
    struct Landing *r = &recent[next_landing];
    snprintf(r->name, sizeof r->name, "%s", name);
    r->how = how, r->lo = lo, r->hi = hi, r->vblank = now, r->reported = 0, r->sum = sum(lo, hi);
    for (unsigned pg = lo >> PAGE; pg <= (hi - 1) >> PAGE; pg++)
        landed[pg] = (unsigned char)(next_landing + 1);
    next_landing = (next_landing + 1) & 7;
}

/* src/main/xgl_cd.c: a file's sectors go to buf (bytes: all it will take there, unpacked).  Returns 1 when mode 2 holds
   the read back; xsg_race_wait then makes it. */
int xsg_race_read(const char *name, void *buffer, unsigned bytes, unsigned lsn, unsigned sectors, void *buf, int async)
{
    if (async && xsg_race_on > 1) {
        slow.busy = 1;
        slow.lsn = lsn, slow.sectors = sectors, slow.buf = buf, slow.dest = (uintptr_t)buffer, slow.bytes = bytes;
        slow.due = xsg_frame + SEEK + sectors * 2048u / BYTES_PER_VBLANK;
        snprintf(slow.name, sizeof slow.name, "%s", name);
        return 1;
    }
    land(name, (uintptr_t)buffer, bytes, async, async ? "queued" : "blocking");
    return 0;
}

/* src/main/xgl_cd.c, the CD thread: 1 while the held read has not yet landed */
int xsg_race_wait(void)
{
    if (!slow.busy)
        return 0;
    if ((int)(xsg_frame - slow.due) < 0)
        return 1;
    slow.busy = 0;
    land(slow.name, slow.dest, slow.bytes, 1, "queued, PS2 pace");
    sceCdRead(slow.lsn, slow.sectors, slow.buf, 0);
    return 0;
}
