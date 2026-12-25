/* The native PC menu, game side: the enemy book.  See pm_book.h; port/docs/spec/book.md has the evidence. */
#include "pm_book.h"

#include <string.h>

#include "pm_common.h"
#include "../xsg_rt.h"

/* the game's */
extern unsigned char GameLoopState[];
extern void *dataUnitInitGet(int id);
extern unsigned char *dataGainGet(int index);
extern const char **dataEnemyNameGet(int index);
extern int UmnDataBaseAnalisisCheck(int monster_id);
extern int itemGrpChk(int grp, int id);
extern const short D_004C32F8[11];      /* a drop's kind -> PM_CAT_* (UmnInterface) */

#define GL_SCENE (*(const unsigned *)(GameLoopState + 0x18))
#define EVENT 0xF0000000u               /* in GL_SCENE: a scene of the story, not a room */
#define VERSION 2                       /* 1: bits 5..15 times beaten, nothing stolen */

/* Per enemy, as in the save: bits 0..3 where + 1 (0: not met), bit 4 analysed, 5 and 6 its item and its rare item stolen, bits 7..15 times
   beaten */
static unsigned short enemy_book[PM_BOOK_N], book_kept[PM_BOOK_N];
static int here = PM_BOOK_ELSEWHERE;    /* the area of the last room the party was in */

#define WHERE(v) ((v) & 15)
#define ANALYSED 0x10
#define STOLE_ITEM 0x20
#define STOLE_RARE 0x40
#define BEATEN(v) ((v) >> 7)

static int slot(int id) { return id >= PM_BOOK_FIRST && id < PM_BOOK_FIRST + PM_BOOK_N ? id - PM_BOOK_FIRST : -1; }
static int u16at(const unsigned char *p, int at) { unsigned short v; memcpy(&v, p + at, 2); return v; }
static int s16at(const unsigned char *p, int at) { short v; memcpy(&v, p + at, 2); return v; }
static int name_of(int id, char *dst, int size)
{
    const char **name = dataEnemyNameGet(id);
    pm_text(dst, size, name ? *name : NULL);
    return dst[0] != 0;
}

static int room_area(void)
{
    const int a = GL_SCENE & EVENT ? -1 : pm_progress_area_of((int)(GL_SCENE & 0xffff));
    return a < 0 ? PM_BOOK_ELSEWHERE : a;
}

void xsg_book_tick(void)
{
    if (!(GL_SCENE & EVENT))
        here = room_area();
}

void xsg_book_met(int id)
{
    const int i = slot(id);
    char name[PM_NAME];

    if (i < 0 || WHERE(enemy_book[i]))
        return;
    enemy_book[i] |= (unsigned short)((GL_SCENE & EVENT ? here : room_area()) + 1);
    name_of(id, name, sizeof name);
    xsg_logf("[book] met %#x %s, area %d\n", id, name, WHERE(enemy_book[i]) - 1);
}

void xsg_book_beaten(int id)
{
    const int i = slot(id);

    if (i < 0)
        return;
    if (!WHERE(enemy_book[i]))        /* set up some other way than dataUnitInitSet: it was fought all the same */
        xsg_book_met(id);
    if (BEATEN(enemy_book[i]) < PM_BOOK_BEATEN_MAX)
        enemy_book[i] += 1 << 7;
    xsg_logf("[book] beaten %#x, %d times\n", id, BEATEN(enemy_book[i]));
}

void xsg_book_analysed(int id)
{
    const int i = slot(id);

    if (i < 0 || enemy_book[i] & ANALYSED)
        return;
    if (!WHERE(enemy_book[i]))
        xsg_book_met(id);
    enemy_book[i] |= ANALYSED;
    xsg_logf("[book] analysed %#x\n", id);
}

int xsg_book_knows(int id)
{
    const int i = slot(id);

    return i >= 0 && (enemy_book[i] & ANALYSED || UmnDataBaseAnalisisCheck(id));
}

void xsg_book_stolen(int id, int grp, int item)
{
    const int i = slot(id);
    const unsigned char *gain = dataGainGet(id);

    if (i < 0)
        return;
    if (!WHERE(enemy_book[i]))
        xsg_book_met(id);
    if (grp == gain[0x0d] && item == gain[0x10])
        enemy_book[i] |= STOLE_ITEM;
    if (grp == gain[0x0e] && item == gain[0x11])
        enemy_book[i] |= STOLE_RARE;
    xsg_logf("[book] stolen from %#x: %d/%d\n", id, grp, item);
}

void xsg_book_clear(void)
{
    memset(enemy_book, 0, sizeof enemy_book);
    here = PM_BOOK_ELSEWHERE;
}

void xsg_book_store(unsigned char *at, int size)
{
    memset(at, 0, (size_t)size);
    if (size < 1 + (int)sizeof enemy_book)
        return;
    at[0] = VERSION;
    for (int i = 0; i < PM_BOOK_N; i++)         /* little-endian, as the rest of the header */
        at[1 + i * 2] = (unsigned char)enemy_book[i], at[2 + i * 2] = (unsigned char)(enemy_book[i] >> 8);
}

void xsg_book_restore(const unsigned char *at, int size)
{
    int met = 0;

    xsg_book_clear();
    if (!at[0] || at[0] > VERSION || size < 1 + (int)sizeof enemy_book) {
        xsg_logf("[book] the save has no enemy book: it starts empty\n");
        return;
    }
    for (int i = 0; i < PM_BOOK_N; i++) {
        unsigned v = (unsigned)(at[1 + i * 2] | at[2 + i * 2] << 8);
        if (at[0] == 1) {
            const unsigned beaten = v >> 5;
            v = (v & 0x1f) | (beaten < PM_BOOK_BEATEN_MAX ? beaten : PM_BOOK_BEATEN_MAX) << 7;
        }
        enemy_book[i] = (unsigned short)v;
        met += WHERE(enemy_book[i]) != 0;
    }
    xsg_logf("[book] from the save: %d enemies met\n", met);
}

void xsg_book_keep(void) { memcpy(book_kept, enemy_book, sizeof enemy_book); }
void xsg_book_back(void) { memcpy(enemy_book, book_kept, sizeof enemy_book); }

/* ---- the snapshot --------------------------------------------------------------------------------------------- */

static void drop(char *name, int *look, int kind, int id)
{
    if (!id || !itemGrpChk(kind, id))   /* what monsGainSet and specNusumuProc give */
        return;
    pm_name(name, PM_NAME, PM_PACK(D_004C32F8[kind], id));
    *look = pm_look(PM_PACK(D_004C32F8[kind], id));
}

static void entry(PmBookEntry *e, int id)
{
    const int v = enemy_book[id - PM_BOOK_FIRST];
    const unsigned char *init = dataUnitInitGet(id), *gain = dataGainGet(id);
    const int flags = u16at(init, 0x1c), def = u16at(init, 0x1a);
    int rare;

    e->id = id;
    e->named = name_of(id, e->name, sizeof e->name);
    e->met = WHERE(v) != 0;
    e->where = WHERE(v) - 1;
    e->beaten = BEATEN(v);
    e->analysed = e->met && (v & ANALYSED || UmnDataBaseAnalisisCheck(id));
    e->stolen_item = (v & STOLE_ITEM) != 0;
    e->stolen_rare = (v & STOLE_RARE) != 0;
    /* the record is laid out as a character's (dataUnitInitSet copies it to the same place; pm_chars.c CharRec) */
    e->kind = flags & 0x4000 ? PM_BOOK_BIO : flags & 0x2000 ? PM_BOOK_GNOSIS : PM_BOOK_MECH;
    e->hp = u16at(init, 0);
    e->ep = s16at(init, 2);
    e->str = s16at(init, 4), e->vit = s16at(init, 6), e->eatk = s16at(init, 8), e->edef = s16at(init, 0x0a);
    e->dex = (signed char)init[0x0c], e->eva = (signed char)init[0x0d], e->agl = (signed char)init[0x0e];
    e->level = (signed char)init[0x14];
    e->weak = u16at(init, 0x18) & 0xff;
    /* calcSpec: the elements in the low bits, then absorbed or defended, then how much of it */
    if (def & 0x6000 && def & 0x1f && def & 0xf00) {
        e->resist = def & 0x1f;
        e->resist_how = def & 0x4000 ? PM_BOOK_ABSORBS : PM_BOOK_DEFENDS;
        e->resist_pct = def & 0x800 ? (def & 0x4000 ? 100 : 0) : def & 0x400 ? 25 : def & 0x200 ? 50 : 75;
    }
    e->exp = (int)(gain[0] | gain[1] << 8 | gain[2] << 16 | (unsigned)gain[3] << 24);
    e->money = u16at(gain, 4);
    e->tpts = gain[6], e->epts = gain[7], e->spts = gain[8];
    /* monsGainSet: the rare one is tried first; only when that fails the other (and a rare one of id 0 is nothing) */
    rare = gain[0x0b] > 100 ? 100 : gain[0x0b];
    drop(e->rare, &e->rare_look, gain[0x0e], gain[0x11]);
    drop(e->item, &e->item_look, gain[0x0d], gain[0x10]);
    e->rare_pct = e->rare[0] ? rare : 0;
    e->item_pct = e->item[0] ? (100 - rare) * gain[0x0a] / 100 : 0;
}

void pm_book_publish(PmBook *out)
{
    out->ready = 1;
    for (int i = 0; i < PM_BOOK_N; i++) {
        PmBookEntry *e = &out->e[i];
        entry(e, PM_BOOK_FIRST + i);
        out->named += e->named;
        out->met += e->met;
        out->analysed += e->analysed;
        out->beaten += e->beaten;
    }
}

int pm_book_cmd(const PmCmd *c, PmReply *r)
{
    (void)c;
    return pm_bad(r, "the enemy book has no commands");
}
