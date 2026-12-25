/* The randomizer, the game's side: which game is mixed how, and the mix put into the tables the game reads.  See xsg_mix.h. */
#include "xsg_mix.h"

#include <stdlib.h>
#include <string.h>

#include "pcmenu/pm_common.h"
#include "pcmenu/pm_mix.h"
#include "xsg_rt.h"
#include "xsg_settings.h"

extern unsigned char ItemBoxTbl[];      /* init_uwamono_sys.c: karakama\itembox.dat, read by InitUwamonoSys */
extern unsigned char batDatBuf[];       /* data_unit_org_get.c: yamamoto\batdat.bin, read by entryFirstInit */

#define BATDAT 0x10000
#define GAIN_AT 0x34                    /* batdat.bin's header: where dataGainGet's rows are, and the next table */
#define GAIN_END 0x38
#define STORED 1                        /* the header's [0]: the layout of what follows */

typedef struct { int what; uint32_t seed; } Mix;
static Mix cur;                         /* this game's */
static Mix chosen;                      /* for the next new game */
static Mix last;                        /* set last in this run: the page shows it again */
static int last_set;
static Mix loaded;                      /* the save being loaded: its header's */
static int at_title = 1;                /* a game started from here is new or loaded; one that starts again without it goes on */

static int32_t le32(const unsigned char *p) { return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24); }

void xsg_mix_title(void)
{
    at_title = 1;
    loaded.what = 0;
}

int xsg_mix_test(void)
{
    const char *test = xsg_cfg("debug.mix");    /* a test's mixed game, "SEED[:options]" in hex */

    if (test) {
        char *rest;
        chosen.seed = (uint32_t)strtoul(test, &rest, 16);
        chosen.what = *rest == ':' ? (int)strtol(rest + 1, 0, 16) & XSG_MIX_ALL : XSG_MIX_ALL;
        return 1;
    }
    return xsg_cfg("debug.room") || xsg_cfg("debug.jump");      /* a test room: the title's presses go on into the game */
}

void xsg_mix_game(int is_load)
{
    char seed[10];
    const int gain = le32(batDatBuf + GAIN_AT), end = le32(batDatBuf + GAIN_END);

    if (at_title) {
        cur = is_load ? loaded : chosen;
        if (!is_load)
            chosen.what = 0;    /* the next new game is an ordinary one unless chosen again */
    }
    at_title = 0;
    loaded.what = 0;
    if (!cur.what)
        return;
    xsg_mix_seed_text(cur.seed, seed);
    if (cur.what & XSG_MIX_BOXES)
        xsg_mix_boxes(ItemBoxTbl, XSG_MIX_BOX_ROWS, cur.seed);
    if (cur.what & XSG_MIX_DROPS) {
        if (gain > 0 && end > gain && end <= BATDAT && (end - gain) % 20 == 0)
            xsg_mix_gain(batDatBuf + gain, (end - gain) / 20, cur.seed);
        else
            xsg_logf("[mix] batdat.bin is not as expected (%#x..%#x): drops are not mixed\n", gain, end);
    }
    xsg_logf("[mix] a mixed game: seed %s, options %d\n", seed, cur.what);
}

void xsg_mix_shop_open(uint16_t *stock, int shop, const void *file)
{
    if (cur.what & XSG_MIX_SHOPS)
        xsg_mix_shop(stock, shop, (const uint16_t *)file, cur.seed);
}

int xsg_mix_on(uint32_t *seed)
{
    if (seed)
        *seed = cur.seed;
    return cur.what;
}

/* ---- the save ---------------------------------------------------------------------------------- */

void xsg_mix_store(unsigned char *b, int size)
{
    memset(b, 0, (size_t)size);
    if (!cur.what || size < 8)
        return;
    b[0] = STORED;
    b[1] = (unsigned char)cur.what;
    for (int i = 0; i < 4; i++)
        b[4 + i] = (unsigned char)(cur.seed >> 8 * i);
}

int xsg_mix_of(const unsigned char *b, int size, uint32_t *seed)
{
    if (size < 8 || b[0] != STORED)
        return 0;
    *seed = (uint32_t)le32(b + 4);
    return b[1] & XSG_MIX_ALL;
}

void xsg_mix_restore(const unsigned char *b, int size)
{
    loaded.what = xsg_mix_of(b, size, &loaded.seed);
}

/* ---- the page ---------------------------------------------------------------------------------- */

void pm_mix_publish(PmMix *out)
{
    out->chosen = last_set;
    out->what = last.what;
    out->seed = last.seed;
}

int pm_mix_cmd(const PmCmd *c, PmReply *r)
{
    switch (c->op) {
    case PM_MIX_SET:
        chosen.seed = (uint32_t)c->arg[0];
        chosen.what = c->arg[1] & XSG_MIX_ALL;
        last = chosen;
        last_set = 1;
        return PM_OK;
    }
    return pm_bad(r, "mix op");
}
