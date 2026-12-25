/* The randomizer's mix: see xsg_mix.h, and port/docs/spec/randomizer.md for the rules.  Only fixed-size integers and
 * their wrap-around, no floating point and no library's random numbers: the same seed mixes the same on every system. */
#include "xsg_mix.h"

#include <string.h>

#include "xsg_mix_fights.h"
#include "xsg_mix_table.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))
enum { KIND_KEY = 10 };         /* ItemBoxTbl's kind of a key item (create_evt_item_get_task.c SetItemSymbolRsrc) */
enum { PART_BOX = 1, PART_BOX_LOST, PART_BOX_MONEY, PART_GAIN, PART_SHOP = 16, PART_FIGHT = 256 };
#define ROW_IDS 20
#define AHEAD 2                 /* a shop may sell what shops sell this many stretches of the story later */
#define MIXED_ROWS 7            /* items, the characters' weapons, accessories, ammo, the A.G.W.S.' weapons, accessories, ammo;
                                   frames and generators fit one unit each, and the A.G.W.S. themselves are counted finds */

/* splitmix32: one stream of numbers per part of the mix, so that one part does not move another */
static uint32_t next(uint32_t *s)
{
    uint32_t z = (*s += 0x9E3779B9u);
    z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
    z = (z ^ (z >> 13)) * 0xC2B2AE35u;
    return z ^ (z >> 16);
}
static uint32_t stream(uint32_t seed, uint32_t part)
{
    uint32_t s = seed ^ (part * 0x632BE5ABu);
    next(&s);
    return s;
}
static int below(uint32_t *s, int n)     /* 0..n-1, every one as likely */
{
    const uint32_t lim = 0xFFFFFFFFu - 0xFFFFFFFFu % (uint32_t)n;
    uint32_t v;
    do
        v = next(s);
    while (v >= lim);
    return (int)(v % (uint32_t)n);
}
static void shuffle(short *a, int n, uint32_t *s)
{
    for (int i = n - 1; i > 0; i--) {
        const int j = below(s, i + 1);
        const short t = a[i];
        a[i] = a[j], a[j] = t;
    }
}

static int32_t le32(const unsigned char *p) { return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24); }

static int in(const short *list, int n, int v)
{
    for (int i = 0; i < n; i++)
        if (list[i] == v)
            return 1;
    return 0;
}

/* ---- containers -------------------------------------------------------------------------------- */

/* The rows of one pool trade places: row at[k] gets what row from[k] held */
static void deal(unsigned char *rows, const unsigned char *was, short *at, int n, uint32_t s)
{
    short from[COUNT(xsg_mix_box_list)];
    memcpy(from, at, sizeof *at * (size_t)n);
    shuffle(from, n, &s);
    for (int k = 0; k < n; k++)
        memcpy(rows + 8 * at[k], was + 8 * from[k], 8);
}

/* Key items stay (scripts ask for them by checkItem, and every one is needed or counted); money stays in the purses, which
   look like money; what lies in rooms that close for good swaps only with what lies in others of those. */
void xsg_mix_boxes(unsigned char *rows, int n, uint32_t seed)
{
    static unsigned char was[XSG_MIX_BOX_ROWS * 8];
    short item[COUNT(xsg_mix_box_list)], lost[COUNT(xsg_mix_box_list)], money[COUNT(xsg_mix_box_list)];
    int ni = 0, nl = 0, nm = 0;

    if (n > XSG_MIX_BOX_ROWS)
        n = XSG_MIX_BOX_ROWS;
    memcpy(was, rows, (size_t)n * 8);
    for (int i = 0; i < COUNT(xsg_mix_box_list); i++) {
        const int no = xsg_mix_box_list[i];
        const unsigned char *r = rows + 8 * no;
        if (no >= n || r[0] == KIND_KEY || (!r[1] && !le32(r + 4)))
            continue;
        if (le32(r + 4))
            money[nm++] = (short)no;
        else if (in(xsg_mix_box_lost, COUNT(xsg_mix_box_lost), no))
            lost[nl++] = (short)no;
        else
            item[ni++] = (short)no;
    }
    deal(rows, was, item, ni, stream(seed, PART_BOX));
    deal(rows, was, lost, nl, stream(seed, PART_BOX_LOST));
    deal(rows, was, money, nm, stream(seed, PART_BOX_MONEY));
}

/* ---- what enemies leave and can be robbed of --------------------------------------------------- */

/* Each of the three (the item, the rare one, the one a hit can take) moves to another enemy that has one there; how likely
   it is stays the enemy's.  The kinds are 0..3 (item, weapon, ammo, accessory): no enemy has a key item. */
void xsg_mix_gain(unsigned char *gain, int n, uint32_t seed)
{
    enum { MAX = 512 };
    short at[MAX];
    unsigned char kind[MAX], id[MAX];

    if (n > MAX)
        n = MAX;
    for (int slot = 0; slot < 3; slot++) {
        uint32_t s = stream(seed, PART_GAIN + (uint32_t)slot);
        int m = 0;
        for (int i = 0; i < n; i++) {
            const unsigned char *g = gain + 20 * i;
            if (g[0x10 + slot] && g[0x0D + slot] < 4)
                kind[m] = g[0x0D + slot], id[m] = g[0x10 + slot], at[m++] = (short)i;
        }
        for (int i = m - 1; i > 0; i--) {
            const int j = below(&s, i + 1);
            const unsigned char k = kind[i], d = id[i];
            kind[i] = kind[j], id[i] = id[j], kind[j] = k, id[j] = d;
        }
        for (int k = 0; k < m; k++)
            gain[20 * at[k] + 0x0D + slot] = kind[k], gain[20 * at[k] + 0x10 + slot] = id[k];
    }
}

/* ---- shops ------------------------------------------------------------------------------------- */

/* A shop sells as many things of each kind as it did, chosen from what any shop sells of that kind up to AHEAD stretches of
   the story later: the first shop can have the dock's, never the last shops'.  Its own are among them. */
void xsg_mix_shop(uint16_t *stock, int shop, const uint16_t *file, uint32_t seed)
{
    enum { POOL = XSG_MIX_SHOPS_N * ROW_IDS };
    if (shop < 1 || shop > XSG_MIX_SHOPS_N || xsg_mix_shop_level[shop] < 0)
        return;
    for (int row = 0; row < MIXED_ROWS; row++) {
        uint16_t pool[POOL];
        signed char level[POOL];
        short pick[POOL];
        int np = 0, nc = 0, len = 0;
        uint32_t s = stream(seed, PART_SHOP + (uint32_t)(shop * MIXED_ROWS + row));

        while (len < ROW_IDS && stock[row * ROW_IDS + len])
            len++;
        if (!len)
            continue;
        for (int sh = 1; sh <= XSG_MIX_SHOPS_N; sh++) {      /* every id once, at the earliest stretch that sells it */
            const signed char l = xsg_mix_shop_level[sh];
            const uint16_t *ids = file + (sh - 1) * XSG_MIX_SHOP_U16 + row * ROW_IDS;
            if (l < 0)
                continue;
            for (int k = 0; k < ROW_IDS && ids[k]; k++) {
                int j = 0;
                while (j < np && pool[j] != ids[k])
                    j++;
                if (j == np)
                    pool[np] = ids[k], level[np++] = l;
                else if (l < level[j])
                    level[j] = l;
            }
        }
        for (int j = 0; j < np; j++)
            if (level[j] <= xsg_mix_shop_level[shop] + AHEAD)
                pick[nc++] = (short)j;
        if (nc < len)       /* cannot be: the shop's own are in the pool */
            continue;
        for (int k = 0; k < len; k++) {    /* the first len of a shuffle */
            const int j = k + below(&s, nc - k);
            const short t = pick[k];
            pick[k] = pick[j], pick[j] = t;
        }
        for (int k = 1; k < len; k++)      /* in the order of their ids */
            for (int j = k; j > 0 && pool[pick[j - 1]] > pool[pick[j]]; j--) {
                const short t = pick[j];
                pick[j] = pick[j - 1], pick[j - 1] = t;
            }
        for (int k = 0; k < len; k++)
            stock[row * ROW_IDS + k] = pool[pick[k]];
    }
}

/* ---- ordinary fights -------------------------------------------------------------------------- */

/* The groups of one bucket trade places as the containers' rows do, so a fight is always the same other one */
int xsg_mix_fight(int think, int set, uint32_t seed)
{
    short order[XSG_MIX_FIGHT_N];
    int k = 0, lo, hi;
    uint32_t s;

    while (k < XSG_MIX_FIGHT_N && (xsg_mix_fight_group[k].think != think || xsg_mix_fight_group[k].set != set))
        k++;
    if (k == XSG_MIX_FIGHT_N)
        return -1;
    for (lo = k; lo > 0 && xsg_mix_fight_group[lo - 1].bucket == xsg_mix_fight_group[k].bucket; lo--)
        ;
    for (hi = k + 1; hi < XSG_MIX_FIGHT_N && xsg_mix_fight_group[hi].bucket == xsg_mix_fight_group[k].bucket; hi++)
        ;
    for (int i = lo; i < hi; i++)
        order[i - lo] = (short)i;
    s = stream(seed, PART_FIGHT + xsg_mix_fight_group[k].bucket);
    shuffle(order, hi - lo, &s);
    k = order[k - lo];
    return xsg_mix_fight_group[k].think << 8 | xsg_mix_fight_group[k].set;
}

/* ---- the seed ---------------------------------------------------------------------------------- */

void xsg_mix_seed_text(uint32_t seed, char out[10])
{
    static const char hex[] = "0123456789ABCDEF";
    for (int i = 0, k = 0; i < 9; i++)
        out[i] = i == 4 ? '-' : hex[seed >> (28 - 4 * k++) & 15];
    out[9] = 0;
}
