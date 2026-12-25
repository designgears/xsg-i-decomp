/* The native PC menu, game side: the cheats that are done once.  See pm_cheats.h. */
#include <stdint.h>

#include "../xsg_play.h"
#include "pm_common.h"
#include "pm_cheats.h"
#include "pm_items.h"

/* the game's */
extern int dataMoneyBoxChk(void);
extern int dataMoneyBoxInc(int amount);
extern int MenuBoxInc(int packed);
extern int MenuBoxMoneyGet(int packed, int selling);
extern int PartyAllPartyGet(int *out, int mode);            /* party.c: the attack party, then the reserves */
extern unsigned char *dataUnitOrgGet(int id);               /* ov01 data_unit_org_get.c */
extern unsigned char *dataPlChaGet(int id);
extern unsigned char *calcTotalParaMenu(int id, int *attack, int *defense);
extern int calcLvUp(int cid, int exp, char *res);           /* ov01 calc.c */
typedef struct ObjectTask ObjectTask;
extern int unitTblGet(int side, ObjectTask ***table);
extern void *calcUPGet(ObjectTask *unit);

#define MONEY_MAX 999999999                 /* data.c dataMoneyBoxInc */
#define EXP_MAX 9999999                     /* calc.c calcResultSub */
#define POINTS_MAX 9999
#define STACK 99                            /* data.c dataBoxInc */
#define CHA_EXP 0x00                        /* dataPlChaGet: experience, what the next level lacks, T.Pts, E.Pts, S.Pts */
#define CHA_NEXT 0x04
#define CHA_POINTS 0x0C
#define ORG_LEVEL 0x14                      /* dataUnitOrgGet: level, HP and EP now; the battle's units: the same */
#define UP_HP_MAX 0x00
#define UP_EP_MAX 0x02
#define UP_HP 0x34
#define UP_EP 0x36
#define UNIT_OUT 0x80                       /* the battle unit's flags: fallen */

static int s16at(const unsigned char *p, int off) { return (short)(p[off] | p[off + 1] << 8); }
static int s32at(const unsigned char *p, int off)
{
    int32_t v;
    memcpy(&v, p + off, 4);
    return v;
}
static void put16(unsigned char *p, int off, int v)
{
    const int16_t s = (int16_t)v;
    memcpy(p + off, &s, 2);
}
static void put32(unsigned char *p, int off, int v) { memcpy(p + off, &v, 4); }

/* The characters of the party, reserves too; not the A.G.W.S. */
static int members(int ids[16])
{
    int all[32], n = 0;
    const int k = PartyAllPartyGet(all, 0);

    for (int i = 0; i < k && n < 16; i++)
        if (all[i] > 0 && all[i] < PM_CHARS)
            ids[n++] = all[i];
    return n;
}

void pm_cheats_publish(PmCheats *out)
{
    out->used = xsg_cheats_used();
    out->fight = xsg_fight_on();
}

static int money(PmReply *r)
{
    const int had = dataMoneyBoxChk();

    if (had >= MONEY_MAX)
        return pm_deny(r, "You have as much money as the game can hold.");
    dataMoneyBoxInc(had > MONEY_MAX - PM_CHEATS_MONEY_STEP ? MONEY_MAX - had : PM_CHEATS_MONEY_STEP);
    snprintf(r->msg, sizeof r->msg, "You have %d G now.", dataMoneyBoxChk());
    return PM_OK;
}

static int items(PmReply *r)
{
    int kinds = 0;

    for (int id = 1; id <= PM_ITEMS_ITEM; id++) {
        const int packed = PM_PACK(PM_CAT_ITEM, id);
        char name[PM_NAME];
        int n = pm_owned(packed);
        if (n >= STACK || (n <= 0 && MenuBoxMoneyGet(packed, 0) <= 0))
            continue;
        pm_name(name, sizeof name, packed);
        if (!name[0])
            continue;
        for (; n < STACK; n++)
            MenuBoxInc(packed);
        kinds++;
    }
    if (!kinds)
        return pm_deny(r, "You have 99 of every item already.");
    snprintf(r->msg, sizeof r->msg, "%d kinds of items are at 99 now.", kinds);
    return PM_OK;
}

static int points(PmReply *r)
{
    int ids[16], gave = 0;
    const int n = members(ids);

    for (int i = 0; i < n; i++)
        for (int k = 0; k < 3; k++) {
            unsigned char *cha = dataPlChaGet(ids[i]);
            const int had = s32at(cha, CHA_POINTS + 4 * k);
            if (had < POINTS_MAX) {
                put32(cha, CHA_POINTS + 4 * k, had + PM_CHEATS_POINTS_STEP > POINTS_MAX ? POINTS_MAX : had + PM_CHEATS_POINTS_STEP);
                gave = 1;
            }
        }
    if (!gave)
        return pm_deny(r, "Everyone has as many points as the game can hold.");
    snprintf(r->msg, sizeof r->msg, "Everyone has %d more T.Pts, E.Pts and S.Pts.", PM_CHEATS_POINTS_STEP);
    return PM_OK;
}

/* As a fight's experience does it (calc.c calcResultSub, calcLvUp): what this level lacks, so the next one comes with
   what it brings, Skills learned at it too */
static int level(PmReply *r)
{
    int ids[16], up = 0;
    const int n = members(ids);

    for (int i = 0; i < n; i++) {
        unsigned char *cha = dataPlChaGet(ids[i]);
        const int lacks = s32at(cha, CHA_NEXT) > 0 ? s32at(cha, CHA_NEXT) : 1, exp = s32at(cha, CHA_EXP);
        char learned[0x3C] = {0};
        if ((signed char)dataUnitOrgGet(ids[i])[ORG_LEVEL] >= 99)
            continue;
        put32(cha, CHA_EXP, exp > EXP_MAX - lacks ? EXP_MAX : exp + lacks);
        up += calcLvUp(ids[i], lacks, learned) != 0;
    }
    if (!up)
        return pm_deny(r, "Everyone is at level 99.");
    snprintf(r->msg, sizeof r->msg, "Everyone is one level higher.");
    return PM_OK;
}

static int heal(PmReply *r)
{
    int ids[16], n;

    if (xsg_fight_on()) {
        ObjectTask **tbl;
        n = unitTblGet(0, &tbl);
        for (int i = 0; i < n; i++) {
            unsigned char *up;
            unsigned flags;
            if (!tbl[i])
                continue;
            memcpy(&flags, *(void **)((char *)tbl[i] + 0x10), sizeof flags);
            up = (unsigned char *)calcUPGet(tbl[i]);
            if ((flags & UNIT_OUT) || s16at(up, UP_HP) <= 0)    /* a fallen one is the game's to raise */
                continue;
            put16(up, UP_HP, s16at(up, UP_HP_MAX));
            put16(up, UP_EP, s16at(up, UP_EP_MAX));
        }
        snprintf(r->msg, sizeof r->msg, "Everyone still standing has full HP and EP.");
        return PM_OK;
    }
    n = members(ids);
    for (int i = 0; i < n; i++) {
        const unsigned char *para = calcTotalParaMenu(ids[i], 0, 0);   /* with skills and accessories */
        unsigned char *org = dataUnitOrgGet(ids[i]);
        put16(org, UP_HP, s16at(para, UP_HP_MAX));
        put16(org, UP_EP, s16at(para, UP_EP_MAX));
    }
    snprintf(r->msg, sizeof r->msg, "Everyone has full HP and EP.");
    return PM_OK;
}

int pm_cheats_cmd(const PmCmd *c, PmReply *r)
{
    extern int xsg_in_game;
    int code;

    if (!xsg_in_game)
        return pm_deny(r, "Start or load a game first.");
    if (xsg_fight_on() && c->op != PM_CHEATS_HEAL)
        return pm_deny(r, "Not during a fight.");
    switch (c->op) {
    case PM_CHEATS_MONEY: code = money(r); break;
    case PM_CHEATS_ITEMS: code = items(r); break;
    case PM_CHEATS_POINTS: code = points(r); break;
    case PM_CHEATS_LEVEL: code = level(r); break;
    case PM_CHEATS_HEAL: code = heal(r); break;
    default: return pm_bad(r, "cheats op");
    }
    if (code == PM_OK)
        xsg_cheats_mark();
    return code;
}
