/*
 * OV01 original TU 4: 0x00a10bb8..0x00a191c0 (116 functions)
 */
#include "common.h"
#include "main/xgl_2.h"
#include "ov01/battle_init.h"
#include "calc.h"

/* calcCfEncount's own callees; both are still asm in this TU. */
extern void calcPartyStat(int, int);
extern void menuTimeSet(int);

/*
 * calcStatGet (this TU, still asm) as every caller in this file invokes it:
 * a status/flag lookup keyed by category and bit.
 */
extern int calcStatGet(ObjectTask *unit, int category, int flag);

/*
 * The one queued-command word calcTurnStart (this TU) reads
 * through unitCmdPtrGet's return (`lw $3,0x0($2)`), and the two further
 * words calcTurnStart writes through unitCmdSet's second argument
 * (`sw $2,0x0($29)` / `sw $3,0x4($29)` / `sw $0,0x8($29)` at 0x00a12c00,
 * both still asm in src/ov01/unit_cmd.c).
 */
typedef struct CalcCmdEntry CalcCmdEntry;

struct CalcCmdEntry {
    int selector;      /* +0x00 */
    int argument;      /* +0x04 */
    int extra;         /* +0x08: calcTurnStart always sets it to 0 */
    unsigned char unmodeled_0c[8]; /* +0x0C: unwritten by the one evidenced
                                     * call; only its total size (the local's
                                     * stack reservation before unitCmdSet)
                                     * is evidenced here. */
};

extern int calcAp(ObjectTask *unit, int ap);
extern CalcCmdEntry *unitCmdPtrGet(ObjectTask *unit);
extern void unitCmdSet(ObjectTask *unit, CalcCmdEntry *cmd);

/* calcDeadUnitNum: calcSpecChk's own callee, still asm in this TU. */
extern int calcDeadUnitNum(ObjectTask *unit, int flag);

/* calcBattleChk: calcWctDec's own callee, still asm in this TU. */
extern int calcBattleChk(ObjectTask *unit);

/*
 * calcWct/calcStatTurn/rnd: calcTurnEnd's own callees, defined later in
 * this TU (calcWct and rnd below, calcStatTurn still asm).
 */
extern int calcWct(ObjectTask *unit);
extern void calcStatTurn(ObjectTask *unit);
extern int rnd(int max);

/*
 * dataWpnGet's return type, as far as calcAttWpnChk reads it: a byte at
 * +0x10 that it tests for zero/nonzero (data_unit_org_get.c, dataWpnGet's
 * own TU, still asm, owns the rest of the layout).
 */
typedef struct WpnData WpnData;

struct WpnData {
    unsigned char unmodeled_00[0x10]; /* +0x00 */
    u8 equipped;                      /* +0x10: calcAttWpnChk's own check */
};

extern WpnData *dataWpnGet(int weaponId);

/*
 * calcSpline/calcSplineSub (both still asm in this TU) advance this
 * descriptor every frame; calcSplineInit sets it up with the value range,
 * the duration in frames as a float and a fixed 0.5 midpoint, the frame
 * counter starting at zero.
 */
typedef struct CalcSpline {
    int start;
    int end;
    float duration;
    float midpoint;
    int frame;
} CalcSpline;

typedef struct CalcParaTable {
    short maxHp;            /* +0x00 */
    short maxEp;            /* +0x02 */
    short val4;             /* +0x04 */
    short val6;             /* +0x06 */
    short eatk;             /* +0x08 */
    short edef;             /* +0x0A */
    signed char hit;        /* +0x0C */
    signed char eva;        /* +0x0D */
    unsigned char valE;     /* +0x0E */
    unsigned char unmodeled_0f[0x36 - 0x0F];
    short ep;               /* +0x36 */
    short agwsId;           /* +0x38 */
    unsigned char unmodeled_3a[0x56 - 0x3A];
    short engineId;         /* +0x56 */
    short frameId;          /* +0x58 */
    unsigned char unmodeled_5a[0x180 - 0x5A];
} CalcParaTable;
typedef struct CalcPartAdj {
    unsigned char unmodeled_00[8];
    short a8;               /* +0x08 */
    short aA;               /* +0x0A */
    short aC;               /* +0x0C */
    unsigned char aE;       /* +0x0E */
} CalcPartAdj;
extern CalcCharParaData *calcTotalParaMenuSub(int charaId, int *attack, int *defense, unsigned char *table);
extern int unitAgwsPilotGet(int charaId);
extern unsigned char *dataFrmGet(int index);
extern unsigned char *dataEngGet(int index);
extern int printf(const char *format, ...);

void calcCopyParaMake(CalcCharParaData *origin, unsigned char *table)
{
    unsigned char buf[0x180];
    CalcParaTable *t;
    CalcParaTable *r;
    CalcPartAdj *frm;
    CalcPartAdj *eng;
    int pilot;

    frm = 0;
    eng = 0;
    t = (CalcParaTable *)table;
    *t = *(CalcParaTable *)origin;
    if (t->agwsId > 0x10) {
        pilot = unitAgwsPilotGet(t->agwsId);
        if (t->frameId != 0) {
            frm = (CalcPartAdj *)dataFrmGet(t->frameId);
        }
        if (t->engineId != 0) {
            eng = (CalcPartAdj *)dataEngGet(t->engineId);
        }
        if (pilot != 0) {
            r = (CalcParaTable *)calcTotalParaMenuSub(pilot, 0, 0, buf);
            t->eatk = r->eatk;
            t->edef = r->edef;
            t->hit = r->hit;
            t->eva = r->eva;
            t->ep = r->ep;
            t->maxEp = r->maxEp;
#ifndef PORT_HOST /* every calculation of every piloted A.G.W.S.: only noise in the port's log */
            printf("** AGWS para = EP=%d EPMAX=%d\n", t->ep, t->maxEp);
            printf("** AGWS para = Eatk=%d Edef=%d HIT=%d EVA=%d\n", t->eatk, t->edef, t->hit, t->eva);
#endif
        }
        if (frm != 0) {
            t->maxHp += frm->a8;
            t->val6 += frm->aA;
            t->valE += frm->aE;
            t->edef += frm->aC;
        }
        if (eng != 0) {
            t->val4 += eng->a8;
        }
    }
}

/*
 * calcTotalParaMenuSub/calcSkillEquChkAll's (this TU) own fake unit: a
 * stack-local ObjectTask/CalcActorRecord pair whose `work`/`up` chain
 * (calcUPGet's own traversal, 0x00a11010..0x00a1101c) is pointed at a
 * temporary CalcUnitParam-compatible record instead of a live battle unit,
 * so the two functions can reuse calcSkillInit/calcWpnAtkGet/calcPhyDefGet/
 * calcMagDefGet/calcSkillEquChk for a unit that has no ObjectTask.
 * calcTotalParaMenuSub allocates 0x80/0x110 bytes for the pair
 * (`addiu v0,sp,128`, sp+0x190 for the outer's own end), matching the
 * ObjectTask/CalcActorRecord prefixes it actually writes through plus the
 * task-specific payload xglTaskEntryNext callers leave unwritten here.
 */
typedef struct CalcScratchActor {
    CalcActorRecord actor;      /* +0x00 */
    unsigned char unmodeled_88[0x110 - 0x88];
} CalcScratchActor;

typedef struct CalcScratchUnit {
    ObjectTask task;            /* +0x00 */
    unsigned char unmodeled_14[0x80 - 0x14];
} CalcScratchUnit;

/* dataUnitOrgGet (src/ov01/data_unit_org_get.c, still asm), this TU's own
 * private view (see CalcCharParaData, src/ov01/calc.h). */
extern CalcCharParaData *dataUnitOrgGet(int charaId);

extern int unitTblGet(int type, ObjectTask ***table);

void calcPara2OrgSub(ObjectTask *unit);

void calcPara2Org(void)
{
    CalcScratchUnit fakeUnit;
    CalcScratchActor fakeActor;
    ObjectTask **table;
    int count;
    int i;

    i = 0;
    count = unitTblGet(0, &table);
    if (count > 0) {
        do {
            if (table[i] != 0) {
                calcPara2OrgSub(table[i]);
                if (calcUPGet(table[i])->flags & 0x40) {
                    fakeUnit.task.work = &fakeActor;
                    fakeActor.actor.up = calcUPGet(table[i])->linkedUnit;
                    fakeActor.actor.flags = 0;
                    fakeActor.actor.up->currentEp = calcUPGet(table[i])->currentEp;
                    calcPara2OrgSub(&fakeUnit.task);
                } else if (calcUPGet(table[i])->linkedUnit != 0) {
                    fakeUnit.task.work = &fakeActor;
                    fakeActor.actor.up = calcUPGet(table[i])->linkedUnit;
                    fakeActor.actor.flags = 0;
                    calcPara2OrgSub(&fakeUnit.task);
                }
            }
            i++;
        } while (i < count);
    }
}

void calcPara2OrgSub(ObjectTask *unit) {
    CalcUnitParam *param;
    CalcCharParaData *origin;

    param = calcUPGet(unit);
    origin = dataUnitOrgGet(param->charaId);
    origin->hp = param->currentHp;
    origin->ep = param->currentEp;
}

void calcDeadReset(void)
{
    ObjectTask **table;
    ObjectTask **t;
    ObjectTask **nt;
    ObjectTask *u;
    CalcCharParaData *origin;
    int count;
    int i;

    i = 0;
    count = unitTblGet(0, &table);
    if (count > 0) {
        t = table;
        do {
            if (t[i] != 0) {
                origin = dataUnitOrgGet(calcUPGet(t[i])->charaId);
                nt = table;
                t = nt;
                u = nt[i];
                if (u == 0 || (((CalcActorRecord *)u->work)->flags & 0x80) || origin->hp == 0) {
                    origin->hp = 1;
                }
            }
            i++;
        } while (i < count);
    }
}

CalcUnitParam *calcUPGet(ObjectTask *unit)
{
    return ((CalcActorRecord *)unit->work)->up;
}

int calcHp(ObjectTask *unit, int delta);
int calcEp(ObjectTask *unit, int delta);

int calcHpDmg(ObjectTask *src, ObjectTask *dst, unsigned char type, int val)
{
    int ret;

    switch (type) {
    case 1:
        ret = calcHp(dst, -val);
        break;
    case 3:
        ret = calcEp(dst, -val);
        break;
    case 2:
        ret = calcHp(dst, val);
        break;
    case 4:
        ret = calcEp(dst, val);
        break;
    case 7:
    case 8:
        ret = calcHp(dst, -val);
        calcHp(src, val);
        break;
    case 9:
    case 10:
        ret = calcEp(dst, -val);
        calcEp(src, val);
        break;
    default:
        ret = 1;
        break;
    }
    return ret;
}

/*
 * calcTotalParaMenuSub (this TU, still asm, 0x00a11128): calcTotalParaMenu's
 * tail-called worker, given the same three arguments plus the per-charaId
 * table below.
 */
extern CalcCharParaData *calcTotalParaMenuSub(int charaId, int *attack, int *defense, unsigned char *table);

/* The per-charaId table calcTotalParaMenu hands calcTotalParaMenuSub. */
extern unsigned char D_00A57CE8[];

CalcCharParaData *calcTotalParaMenu(int charaId, int *attack, int *defense)
{
    return calcTotalParaMenuSub(charaId, attack, defense, D_00A57CE8);
}

/* calcCopyParaMake/calcSkillInit/calcWpnAtkGet/calcPhyDefGet/calcMagDefGet:
 * calcTotalParaMenuSub's own callees, still asm in this TU except
 * calcMagDefGet (this TU, below); the latter four each read their argument
 * through calcUPGet, so calcTotalParaMenuSub hands them its own fake unit
 * above. */
extern void calcCopyParaMake(CalcCharParaData *origin, unsigned char *table);
extern int calcSkillInit(ObjectTask *unit);
extern int calcWpnAtkGet(ObjectTask *unit, int slot);
extern int calcPhyDefGet(ObjectTask *unit);
extern int calcMagDefGet(ObjectTask *unit);

CalcCharParaData *calcTotalParaMenuSub(int charaId, int *attack, int *defense, unsigned char *table)
{
    CalcScratchUnit fakeUnit;
    CalcScratchActor fakeActor;
    CalcCharParaData *scratch;
    CalcCharParaData *origin;
    int i;

    scratch = (CalcCharParaData *) table;
    fakeUnit.task.work = &fakeActor;
    calcCopyParaMake(dataUnitOrgGet(charaId), table);
    fakeActor.actor.up = (CalcUnitParam *) table;
    calcSkillInit(&fakeUnit.task);

    origin = dataUnitOrgGet(charaId);
    if (scratch->maxHp < origin->hp) {
        origin->hp = scratch->maxHp;
    }
    if (origin->ep > scratch->maxEp) {
        origin->ep = scratch->maxEp;
    }
    if (attack != 0) {
        for (i = 0; i < 3; i++) {
            attack[i] = calcWpnAtkGet(&fakeUnit.task, i);
        }
    }
    if (defense != 0) {
        defense[0] = calcPhyDefGet(&fakeUnit.task);
        defense[1] = calcMagDefGet(&fakeUnit.task);
    }
    return scratch;
}

/*
 * The record calcTakeEpGetMenu builds calcTotalParaMenu's recalculated
 * record into; nothing else in this TU fills the rest of it.
 */
typedef struct CalcTakeEpPara {
    unsigned char unmodeled_00[0x84];
    CalcCharParaData *totalPara; /* +0x84: calcTotalParaMenu's own return value */
    unsigned char unmodeled_88[0x110 - 0x88];
} CalcTakeEpPara;

/*
 * The context block calcTakeEpGetMenu builds for its only call to
 * calcTakeEpGet (this TU, still asm, 0x00a15670); nothing else in this TU
 * fills the rest of it.
 */
typedef struct CalcTakeEpArg {
    unsigned char unmodeled_00[0x10];
    CalcTakeEpPara *totalPara; /* +0x10: the record above */
    unsigned char unmodeled_14[0x80 - 0x14];
} CalcTakeEpArg;

extern int calcTakeEpGet(CalcTakeEpArg *arg, int tecId);

/* dataEthGet (src/ov01/data_unit_org_get.c, still asm), this TU's own
 * private view (see CalcEtherStatus, src/ov01/calc.h). */
extern CalcEtherStatus *dataEthGet(int etherId);

extern int xsg_cheat_keep_ep(void);             /* port/runtime/cheats.c */

int calcTakeEpGetMenu(int charaId, int etherId) {
    CalcTakeEpArg arg;
    CalcTakeEpPara para;

    if (xsg_cheat_keep_ep())    /* before calcTakeEpGet: this record has no unit flags to tell the party by */
        return 0;
    arg.totalPara = &para;
    para.totalPara = calcTotalParaMenu(charaId, 0, 0);
    return calcTakeEpGet(&arg, dataEthGet(etherId)->tecId);
}

typedef struct CalcUseItemSub {
    unsigned char unmodeled_00[0xB0];
    short tbl[8]; /* +0xB0 (org/total +0xBC) */
} CalcUseItemSub;

typedef struct CalcHitDmgArg {
    int unk0;
    ObjectTask *unit;
} CalcHitDmgArg;

typedef struct CalcHitDmgOut {
    int hit;
    int dmg;
    int unk8;
    int unkC;
    int unk10;
    int unk14;
    int unk18;
} CalcHitDmgOut;

extern unsigned short *dataTecGet(int tecId);

extern int PartyAllPartyGet(int *out, int mode);
int calcHitDmg(ObjectTask *attacker, CalcHitDmgArg *arg, CalcHitDmgOut *out);
typedef struct CalcUseEtherHitArg {
    int tecId;
    CalcTakeEpArg *unit;
    int etherId;
    int type;
} CalcUseEtherHitArg;

int calcUseEtherMenu(int charaId, int target, int etherId)
{
    CalcTakeEpArg arg;
    CalcTakeEpArg dst;
    CalcTakeEpPara para;
    CalcTakeEpPara dpara;
    CalcUseEtherHitArg hit;
    CalcHitDmgOut out;
    int ids[8];
    short save[8];
    CalcCharParaData *org;
    CalcCharParaData *tot;
    short hp, ep;
    CalcUseItemSub *pt;
    unsigned char flag;
    int *p;
    int count;
    int n;
    int i;

    arg.totalPara = &para;
    para.totalPara = dataUnitOrgGet(charaId);
    dst.totalPara = &dpara;
    hit.tecId = dataEthGet(etherId)->tecId;
    hit.type = 2;
    hit.unit = &dst;
    hit.etherId = etherId;
    flag = ((unsigned char *)dataTecGet(dataEthGet(etherId)->tecId))[0];
    if (flag & 0x10) {
        p = ids;
        count = PartyAllPartyGet(p, 0);
    } else {
        p = ids;
        count = 1;
        *p = target;
    }
    for (n = 0; n < count; n++) {
        org = dataUnitOrgGet(p[n]);
        tot = calcTotalParaMenu(p[n], 0, 0);
        hp = org->maxHp;
        ep = org->maxEp;
        for (i = 0; i < 8; i++) {
            save[i] = ((CalcUseItemSub *)((char *)org + 0xC))->tbl[i];
        }
        pt = (CalcUseItemSub *)((char *)tot + 0xC);
        org->maxHp = tot->maxHp;
        org->maxEp = tot->maxEp;
        for (i = 0; i < 8; i++) {
            ((CalcUseItemSub *)((char *)org + 0xC))->tbl[i] = pt->tbl[i];
        }
        dpara.totalPara = org;
        calcHitDmg((ObjectTask *)&arg, (CalcHitDmgArg *)&hit, &out);
        ((int (*)(ObjectTask *, ObjectTask *, int, int))calcHpDmg)((ObjectTask *)&arg, (ObjectTask *)&dst, out.hit, out.dmg);
        org->maxHp = hp;
        org->maxEp = ep;
        for (i = 0; i < 8; i++) {
            ((CalcUseItemSub *)((char *)org + 0xC))->tbl[i] = save[i];
        }
    }
    org = dataUnitOrgGet(charaId);
    tot = calcTotalParaMenu(charaId, 0, 0);
    ep = org->maxEp;
    org->maxEp = tot->maxEp;
    calcEp((ObjectTask *)&arg, -calcTakeEpGetMenu(charaId, etherId));
    org->maxEp = ep;
    return 1;
}

extern unsigned char *dataItmGet(int index);
extern int PartyAllPartyGet(int *out, int mode);
extern int calcUseItem(int mode, CalcTakeEpArg *arg, int itm);
int calcUseItemMenu(int charaId, int itm)
{
    CalcTakeEpArg arg;
    CalcTakeEpPara para;
    int ids[8];
    short save[8];
    CalcCharParaData *org;
    CalcCharParaData *tot;
    short hp, ep;
    CalcUseItemSub *pt;
    unsigned char flag;
    int *p;
    int count;
    int n;
    int i;

    arg.totalPara = &para;
    flag = dataItmGet(itm)[8];
    if (flag & 0x10) {
        p = ids;
        count = PartyAllPartyGet(p, 0);
    } else {
        p = ids;
        count = 1;
        *p = charaId;
    }
    for (n = 0; n < count; n++) {
        org = dataUnitOrgGet(p[n]);
        tot = calcTotalParaMenu(p[n], 0, 0);
        hp = org->maxHp;
        ep = org->maxEp;
        for (i = 0; i < 8; i++) {
            save[i] = ((CalcUseItemSub *)((char *)org + 0xC))->tbl[i];
        }
        pt = (CalcUseItemSub *)((char *)tot + 0xC);
        org->maxHp = tot->maxHp;
        org->maxEp = tot->maxEp;
        for (i = 0; i < 8; i++) {
            ((CalcUseItemSub *)((char *)org + 0xC))->tbl[i] = pt->tbl[i];
        }
        para.totalPara = org;
        calcUseItem(0, &arg, itm);
        org->maxHp = hp;
        org->maxEp = ep;
        for (i = 0; i < 8; i++) {
            ((CalcUseItemSub *)((char *)org + 0xC))->tbl[i] = save[i];
        }
    }
    return 1;
}

typedef struct CalcHitItemArg {
    int unk0;
    ObjectTask *unit;
    int itm;
} CalcHitItemArg;

extern char *dataPlChaGet(int chara);
extern void calcStatReset(ObjectTask *unit, int category, int mask, int unused);
extern void calcStatResetCha(ObjectTask *unit);
extern int calcDmgItem(ObjectTask *attacker, CalcHitItemArg *arg);
extern int calcBc(BattleUnit *unit, int delta);
extern void specEscapeProc(void);

int calcUseItem(int mode, CalcTakeEpArg *arg, int itm)
{
    CalcHitItemArg hit;
    int tbl[4] = {0, 1, 2, 3};
    unsigned char *item;
    CalcUnitParam *up;
    char *p;
    int ret;

    item = dataItmGet(itm);
    up = calcUPGet((ObjectTask *)arg);
    hit.itm = itm;
    hit.unk0 = 0;
    hit.unit = (ObjectTask *)arg;
    ret = 1;
    if (*(unsigned short *)(item + 0xC) & 1) {
        ret = calcHp((ObjectTask *)arg, calcDmgItem((ObjectTask *)mode, &hit));
    }
    if (*(unsigned short *)(item + 0xC) & 2) {
        calcEp((ObjectTask *)arg, calcDmgItem((ObjectTask *)mode, &hit));
    }
    if (*(unsigned short *)(item + 0xC) & 4) {
        if (calcBattleChk((ObjectTask *)arg) == 0) {
            *(int *)arg->totalPara &= ~0x10;
        }
        if (item[0xB] == 0) {
            calcStatResetCha((ObjectTask *)arg);
        } else if (item[0xB] == 1) {
            calcStatReset((ObjectTask *)arg, 0, 0x7FFF, 0);
        } else if (item[0xB] == 2) {
            calcStatReset((ObjectTask *)arg, 1, 0x7FFF, 0);
        }
    }
    if (*(unsigned short *)(item + 0xC) & 8) {
        ret = calcHp((ObjectTask *)arg, calcDmgItem((ObjectTask *)mode, &hit));
    }
    if (*(unsigned short *)(item + 0xC) & 0x10) {
        calcStatSet((ObjectTask *)arg, tbl[item[0xA]], *(short *)(item + 0xE), 0);
    }
    if (*(unsigned short *)(item + 0xC) & 0x20) {
        up->statProtect[tbl[item[0xA]]] |= *(unsigned short *)(item + 0xE);
    }
    if (*(unsigned short *)(item + 0xC) & 0x40) {
        if (*(short *)(item + 0xE) & 0x8000) {
            *(unsigned short *)(dataPlChaGet(up->charaId) + 8) += item[0xE];
        } else {
            *(unsigned short *)(dataPlChaGet(up->charaId) + 8) -= item[0xE];
        }
    }
    if (*(unsigned short *)(item + 0xC) & 0x80) {
        if (*(short *)(item + 0xE) & 0x8000) {
                {
        int v;
        int b;
        unsigned short w;

        b = item[0xA];
        w = *(unsigned short *)((char *)up + 4);
        v = w + b;
        *(unsigned short *)((char *)up + 4) = (unsigned short)v;
        if ((short)v >= 0x3E8) {
            *(unsigned short *)((char *)up + 4) = 0x3E7;
        }
    }
        }
        if (*(unsigned short *)(item + 0xE) & 0x4000) {
                {
        int v;
        int b;
        unsigned short w;

        b = item[0xA];
        w = *(unsigned short *)((char *)up + 6);
        v = w + b;
        *(unsigned short *)((char *)up + 6) = (unsigned short)v;
        if ((short)v >= 0x3E8) {
            *(unsigned short *)((char *)up + 6) = 0x3E7;
        }
    }
        }
        if (*(unsigned short *)(item + 0xE) & 0x2000) {
                {
        int v;
        int b;
        unsigned short w;

        b = item[0xA];
        w = *(unsigned short *)((char *)up + 8);
        v = w + b;
        *(unsigned short *)((char *)up + 8) = (unsigned short)v;
        if ((short)v >= 0x3E8) {
            *(unsigned short *)((char *)up + 8) = 0x3E7;
        }
    }
        }
        if (*(unsigned short *)(item + 0xE) & 0x1000) {
                {
        int v;
        int b;
        unsigned short w;

        b = item[0xA];
        w = *(unsigned short *)((char *)up + 0xA);
        v = w + b;
        *(unsigned short *)((char *)up + 0xA) = (unsigned short)v;
        if ((short)v >= 0x3E8) {
            *(unsigned short *)((char *)up + 0xA) = 0x3E7;
        }
    }
        }
        if (*(unsigned short *)(item + 0xE) & 0x800) {
                {
        int v;
        int b;
        unsigned short w;

        b = item[0xA];
        w = *(unsigned short *)((char *)up + 0);
        v = w + b;
        *(unsigned short *)((char *)up + 0) = (unsigned short)v;
        if ((short)v >= 0x2710) {
            *(unsigned short *)((char *)up + 0) = 0x270F;
        }
    }
        }
        if (*(unsigned short *)(item + 0xE) & 0x400) {
                {
        int v;
        int b;
        unsigned short w;

        b = item[0xA];
        w = *(unsigned short *)((char *)up + 2);
        v = w + b;
        *(unsigned short *)((char *)up + 2) = (unsigned short)v;
        if ((short)v >= 0x64) {
            *(unsigned short *)((char *)up + 2) = 0x63;
        }
    }
        }
    }
    if (*(unsigned short *)(item + 0xC) & 0x200) {
        *(int *)(dataPlChaGet(up->charaId) + 0x14) += item[0xA];
        if (*(int *)(dataPlChaGet(up->charaId) + 0x14) >= 0x2710) {
            *(int *)(dataPlChaGet(up->charaId) + 0x14) = 0x270F;
        }
    }
    if (*(unsigned short *)(item + 0xC) & 0x400) {
        *(int *)(dataPlChaGet(up->charaId) + 0x10) += item[0xA];
        if (*(int *)(dataPlChaGet(up->charaId) + 0x10) >= 0x2710) {
            *(int *)(dataPlChaGet(up->charaId) + 0x10) = 0x270F;
        }
    }
    if (*(unsigned short *)(item + 0xC) & 0x800) {
        *(int *)(dataPlChaGet(up->charaId) + 0xC) += item[0xA];
        if (*(int *)(dataPlChaGet(up->charaId) + 0xC) >= 0x2710) {
            *(int *)(dataPlChaGet(up->charaId) + 0xC) = 0x270F;
        }
    }
    if (*(unsigned short *)(item + 0xC) & 0x1000) {
        unsigned char *pd = PartyDataGet();
        int t = up->charaId;
        t += 0x13F;
        pd[t] += item[0xA];
        if (*(unsigned char *)((int)up->charaId + (int)PartyDataGet() + 0x13F) >= 6) {
            *(unsigned char *)((int)up->charaId + (int)PartyDataGet() + 0x13F) = 5;
        }
    }
    if (*(unsigned short *)(item + 0xC) & 0x2000) {
        ret = calcHp((ObjectTask *)arg, calcDmgItem((ObjectTask *)mode, &hit));
    }
    if (*(unsigned short *)(item + 0xC) & 0x100) {
        switch (item[0xA]) {
        case 1:
            ret = calcHp((ObjectTask *)arg, -calcDmgItem((ObjectTask *)mode, &hit));
            break;
        case 2:
            calcBc((BattleUnit *)arg, 1);
            break;
        case 3:
            specEscapeProc();
            break;
        case 4:
            if (*(int *)((char *)calcUPGet((ObjectTask *)arg) + 0x17C) < 0x19) {
                *(int *)((char *)calcUPGet((ObjectTask *)arg) + 0x17C) = 0x19;
            }
            break;
        case 5:
            if (*(int *)((char *)calcUPGet((ObjectTask *)arg) + 0x17C) < 0x32) {
                *(int *)((char *)calcUPGet((ObjectTask *)arg) + 0x17C) = 0x32;
            }
            break;
        }
    }
    return ret;
}

typedef struct CalcSkillView {
    unsigned char unmodeled_00[0xA6];
    short skillId[3];
} CalcSkillView;

typedef struct CalcAccSkillView {
    unsigned char unmodeled_00[0xE];
    unsigned short skillId;
} CalcAccSkillView;
extern AccessoryData *dataAccGet(int accessoryId);

void calcSkillInitSub(ObjectTask *unit, int skillId);

int calcSkillInit(ObjectTask *unit)
{
    int i;
    int id;
    short acc;

    for (i = 0; i < 3; i++) {
        acc = calcUPGet(unit)->accessoryId[i];
        if (acc != 0) {
            id = ((CalcAccSkillView *)dataAccGet(acc))->skillId;
            if (id != 0) {
                calcSkillInitSub(unit, id);
            }
        }
    }
    for (i = 0; i < 3; i++) {
        id = ((CalcSkillView *)calcUPGet(unit))->skillId[i];
        if (id != 0) {
            calcSkillInitSub(unit, id);
        }
    }
    return 1;
}

/*
 * dataSklGet's return record (src/ov01/data_unit_org_get.c, still asm), as
 * far as calcSkillSub reads it: two halfword bit sets.
 */
typedef struct SkillData SkillData;

struct SkillData {
    u16 typeFlags;   /* +0x00: calcSkillSub's own mask test */
    u16 levelFlags;  /* +0x02: calcSkillSub returns bits 0-6 of this field */
};

extern SkillData *dataSklGet(int skillId);

typedef struct CalcSkillInitView {
    u16 hp;            /* +0x00 */
    u16 ep;            /* +0x02 */
    u16 stat4;         /* +0x04 */
    u16 stat6;         /* +0x06 */
    u16 stat8;         /* +0x08 */
    u16 statA;         /* +0x0A */
    u8 statC;          /* +0x0C */
    u8 statD;          /* +0x0D */
    u8 statE;          /* +0x0E */
} CalcSkillInitView;
void calcStatProtectSet(ObjectTask *unit, int group, int mask);
int calcStatSet(ObjectTask *unit, int group, int mask, int force);

void calcSkillInitSub(ObjectTask *unit, int skillId)
{
    SkillData *skill;
    CalcSkillInitView *up;
    u16 type;
    int lv;

    skill = dataSklGet(skillId);
    up = (CalcSkillInitView *)calcUPGet(unit);
    type = skill->typeFlags;
    if (type & 0x8000) {
        lv = skill->levelFlags & 0x7F;
        if (skill->levelFlags & 0x8000) {
            up->stat4 += lv;
            if ((short)up->stat4 >= 1000) {
                up->stat4 = 999;
            }
        }
        if (skill->levelFlags & 0x4000) {
            up->stat6 += lv;
            if ((short)up->stat6 >= 1000) {
                up->stat6 = 999;
            }
        }
        if (skill->levelFlags & 0x2000) {
            up->statC += lv;
            if ((signed char)up->statC >= 100) {
                up->statC = 99;
            }
        }
        if (skill->levelFlags & 0x1000) {
            up->statD += lv;
            if ((signed char)up->statD >= 100) {
                up->statD = 99;
            }
        }
        if (skill->levelFlags & 0x800) {
            up->stat8 += lv;
            if ((short)up->stat8 >= 1000) {
                up->stat8 = 999;
            }
        }
        if (skill->levelFlags & 0x400) {
            up->statA += lv;
            if ((short)up->statA >= 1000) {
                up->statA = 999;
            }
        }
        if (skill->levelFlags & 0x200) {
            up->statE += lv;
            if ((signed char)up->statE >= 100) {
                up->statE = 99;
            }
        }
        if (skill->levelFlags & 0x100) {
            up->hp += (short)up->hp * lv / 100;
            if ((short)up->hp >= 10000) {
                up->hp = 9999;
            }
        }
        if (skill->levelFlags & 0x80) {
            up->ep += (short)up->ep * lv / 100;
            if ((short)up->ep >= 100) {
                up->ep = 99;
            }
        }
    } else if (type & 0x800) {
        calcStatProtectSet(unit, type & 0xFF, skill->levelFlags);
    } else if (type & 0x400) {
        calcStatSet(unit, type & 0xFF, skill->levelFlags, 1);
    }
}

int calcSkillSub(ObjectTask *unit, int skillId, int typeMask, int levelMask);
int calcSkill(ObjectTask *unit, int typeMask, int levelMask)
{
    int total;
    int i;
    int id;
    short acc;

    total = 0;
    for (i = 0; i < 3; i++) {
        acc = calcUPGet(unit)->accessoryId[i];
        if (acc != 0) {
            id = ((CalcAccSkillView *)dataAccGet(acc))->skillId;
            if (id != 0) {
                total += calcSkillSub(unit, id, typeMask, levelMask);
            }
        }
    }
    for (i = 0; i < 3; i++) {
        id = ((CalcSkillView *)calcUPGet(unit))->skillId[i];
        if (id != 0) {
            total += calcSkillSub(unit, id, typeMask, levelMask);
        }
    }
    return total;
}

int calcSkillSub(ObjectTask *unit, int skillId, int typeMask, int levelMask) {
    SkillData *skill;
    unsigned short levelFlags;
    int result;

    skill = dataSklGet(skillId);
    calcUPGet(unit);
    result = 0;
    if (skill->typeFlags & typeMask) {
        levelFlags = skill->levelFlags;
        result = (levelFlags & levelMask) != 0 ? (levelFlags & 0x7F) : 0;
    }
    return result;
}

int calcAccEquChk(ObjectTask *unit, int id) {
    int i;
    int off;

    i = 0;
    off = 0x60;
    do {
        if (id == *(short *)((char *)calcUPGet(unit) + off + 4)) {
            return 1;
        }
        i++;
        off += 2;
    } while (i < 3);
    return 0;
}

int calcSkillEquChk(ObjectTask *unit, int skillId) {
    int i;
    short acc;

    for (i = 0; i < 3; i++) {
        acc = calcUPGet(unit)->accessoryId[i];
        if (acc != 0 && skillId == ((CalcAccSkillView *)dataAccGet(acc))->skillId) {
            return 1;
        }
    }
    for (i = 0; i < 3; i++) {
        if (skillId == ((CalcSkillView *)calcUPGet(unit))->skillId[i]) {
            return 1;
        }
    }
    return 0;
}

/* calcSkillEquChk/unitTblGet: calcSkillEquChkAll's own callees, still asm
 * in this TU. calcSkillEquChk's second call below hands it the same fake
 * unit calcMagDefGet (this TU) takes; unitTblGet writes the active unit
 * table's base address through its second argument and returns its count. */
extern int calcSkillEquChk(ObjectTask *unit, int skillId);
extern int unitTblGet(int type, ObjectTask ***table);

int calcSkillEquChkAll(int skillId)
{
    CalcScratchUnit fakeUnit;
    CalcScratchActor fakeActor;
    ObjectTask **table;
    ObjectTask *unit;
    int count;
    int i;
    int found;

    i = 0;
    count = unitTblGet(0, &table);
    found = 0;
    if (count > 0) {
        for (; i < count; i++) {
            unit = table[i];
            if (unit != 0) {
                found = 1;
                if (calcSkillEquChk(unit, skillId) == 0) {
                    if (calcUPGet(table[i])->flags & 0x40) {
                        fakeUnit.task.work = &fakeActor;
                        fakeActor.actor.up = calcUPGet(table[i])->linkedUnit;
                        if (calcSkillEquChk(&fakeUnit.task, skillId) != 0) {
                            return 1;
                        }
                    }
                } else {
                    return found;
                }
            }
        }
        return 0;
    }
    return found;
}

int calcAp(ObjectTask *unit, int delta)
{
    int ap;

    ap = *(signed char *)&calcUPGet(unit)->unmodeled_3a[0];
    if (delta < 0 && ap < -delta)
    {
        return 0;
    }
    ap += delta;
    if (ap > 6)
    {
        ap = 6;
    }
    calcUPGet(unit)->unmodeled_3a[0] = ap;
    return 1;
}

extern int printf(const char *format, ...);
extern int plMutekiGet(void);
extern int enMutekiGet(void);
extern int xsg_cheat_no_damage(void);           /* port/runtime/cheats.c */

int calcHp(ObjectTask *unit, int delta)
{
    int hp;

    if (delta < 0 && !(*(unsigned int *)unit->work & 0x40) && xsg_cheat_no_damage())
        return (short)calcUPGet(unit)->currentHp != 0;
    if (!(*(unsigned int *)unit->work & 0x40)) {
        if (plMutekiGet() != 0) {
            printf("** PL MUTEKI\n");
            return 1;
        }
    } else if (enMutekiGet() != 0) {
        printf("** EN MUTEKI\n");
        return 1;
    }
    hp = (short)calcUPGet(unit)->currentHp;
    hp += delta;
    if (hp < 0) {
        hp = 0;
    } else if (*(short *)calcUPGet(unit) < hp) {
        hp = *(short *)calcUPGet(unit);
    }
    calcUPGet(unit)->currentHp = hp;
    return hp != 0;
}

int calcEp(ObjectTask *unit, int delta)
{
    int ep;

    ep = (short) calcUPGet(unit)->currentEp;
    ep += delta;
    if (ep < 0)
    {
        ep = 0;
    }
    else if (calcUPGet(unit)->maxEp < ep)
    {
        ep = calcUPGet(unit)->maxEp;
    }
    calcUPGet(unit)->currentEp = ep;
    return 1;
}

extern int xsg_boost_scaled(int delta);        /* [game] difficulty */

int calcBp(ObjectTask *unit, int delta)
{
    CalcUnitParam *up;
    signed char level;
    signed char max;
    unsigned char lv;
    unsigned char mx;
    int temp;

    up = calcUPGet(unit);
    if (!(*(unsigned *)unit->work & 0x40))
        delta = xsg_boost_scaled(delta);
    level = up->unmodeled_3a[2];
    max = up->unmodeled_3a[1];
    lv = up->unmodeled_3a[2];
    mx = up->unmodeled_3a[1];
    if (level < max)
    {
        temp = up->unmodeled_3a[3] + delta;
        up->unmodeled_3a[3] = temp;
        if ((signed char)temp >= 50)
        {
            up->unmodeled_3a[3] = (signed char)temp % 50;
            calcBc((BattleUnit *)unit, 1);
            lv = up->unmodeled_3a[2];
            mx = up->unmodeled_3a[1];
        }
        if ((lv << 24) >= (mx << 24))
        {
            goto reset;
        }
    }
    else
    {
reset:
        up->unmodeled_3a[3] = 0;
    }
    return 1;
}

extern int menuTimeGet(void);
extern int printf(const char *format, ...);

int calcBp2Tid(ObjectTask *unit, int tecId)
{
    int delta;
    signed char cat;

    if (*(unsigned *)unit->work & 0x40) {
        return 0;
    }
    delta = 4;
    cat = ((signed char *)dataTecGet(tecId))[0x11];
    if (cat != 0) {
        delta = 6;
        if (cat != 1) {
            delta = 10;
            if (cat != 2) {
                delta = 0;
            }
        }
    }
    if (menuTimeGet() == 2) {
        delta *= 3;
        printf("** BP up: EventTimer G (%d)\n", delta);
    }
    calcBp(unit, delta);
    return 1;
}

int calcBc(BattleUnit *bu, int delta)
{
    ObjectTask *unit = (ObjectTask *)bu;
    int bc;

    bc = *((signed char *)calcUPGet(unit) + 0x3C);
    bc += delta;
    if (bc < 0)
    {
        bc = 0;
    }
    else if (*((signed char *)calcUPGet(unit) + 0x3B) < bc)
    {
        bc = *((signed char *)calcUPGet(unit) + 0x3B);
    }
    *((signed char *)calcUPGet(unit) + 0x3C) = bc;
    return 1;
}

extern unsigned short *dataTecGet(int tecId);
extern int calcSkill(ObjectTask *unit, int a, int b);

int calcCounter(ObjectTask *unit, int tecId)
{
    int rate;

    if (dataTecGet(tecId)[1] & 0x800) {
        return 0;
    }
    rate = *((signed char *)calcUPGet(unit) + 0x16);
    rate += calcSkill(unit, 0x4000, 0x4000);
    if (rate > 100) {
        rate = 100;
    }
    return rnd(100) < rate;
}

extern BattleUnit *actUnitGet(void);
extern int *actStockGet(void);
extern int xsg_cheat_boost(void);               /* port/runtime/cheats.c */

int calcBoostChk(ObjectTask *unit, int mode)
{
    if (unit != 0 && !(*(unsigned *)unit->work & 0x40) && xsg_cheat_boost())
        calcBc((BattleUnit *)unit, 99);     /* up to the most it holds */
    if (unit != 0 && !(*(u64 *)unit->work & 0x480)
        && actUnitGet() != (BattleUnit *)unit
        && ((CalcActStock *)actStockGet())->slot[mode] == 0
        && (short)calcUPGet(unit)->currentHp != 0) {
        if ((calcUPGet(unit)->flags & 0x40) && calcAccEquChk(unit, 0x83) == 0) {
            return 0;
        }
        if (mode == 1 && *((signed char *)calcUPGet(unit) + 0x3C) <= 0) {
            return 0;
        }
        if (calcStatGet(unit, 1, 4) == 0) {
            goto ok;
        }
    }
    return 0;
ok:
    if (mode == 1) {
        if (((CalcActorRecord *)unit->work)->flags & 0x10) {
            return 0;
        }
        return 1;
    }
    return 1;
}

extern int *actStockGet(void);
int calcBc(BattleUnit *unit, int delta);
void decoEffCall(BattleUnit *unit, int effectId);
int sndSysSePlay(int soundId);

int calcBoost(BattleUnit *unit, int mode) {
    CalcActorRecord *work;

    if (mode == 1) {
        calcBc(unit, -1);
    }
    work = (CalcActorRecord *) ((ObjectTask *) unit)->work;
    work->flags |= 0x400;
    ((CalcActStock *) actStockGet())->slot[mode] = (ObjectTask *) unit;
    decoEffCall(unit, 0x64);
    return sndSysSePlay(9);
}

int calcIdol2Chk(ObjectTask *unit)
{
    short v = *(short *)((char *)calcUPGet(unit) + 0x34);

    if (!(((CalcActorRecord *)unit->work)->flags & 0x40)) {
        if (v < *(short *)calcUPGet(unit) / 5) {
            return 1;
        }
    }
    return 0;
}

int calcTuigekiChk(ObjectTask *unit)
{
    return calcStatGet(unit, 7, 0x80) != 0;
}

int calcSpecChk(ObjectTask *unit, int specId)
{
    int result;

    if (specId == 0x34 && calcDeadUnitNum(unit, 0x40) <= 0)
    {
        return 0;
    }

    if (specId != 0x5A || (result = calcStatGet(unit, 7, 2)) != 0)
    {
        if (specId != 0x59 || (result = calcStatGet(unit, 7, 1)) != 0)
        {
            result = 1;
        }
    }

    return result;
}

extern unsigned char *dataItmGet(int index);
int dataItmBoxChk(int id);

int calcDItemChk(ObjectTask *unit, int itm)
{
    if (((signed char *)calcUPGet(unit))[0x3A] >= 6
        && !(dataItmGet(itm)[8] & 0x10)
        && dataItmBoxChk(itm) >= 2) {
        unsigned char f = dataItmGet(itm)[9] & 1;
        if (f) {
            return 1;
        }
    }
    return 0;
}

void calcTurnStart(ObjectTask *unit)
{
    int ap = 4;
    int apForSelect;
    CalcActorRecord *work = (CalcActorRecord *) unit->work;

    if (calcStatGet(unit, 2, 0x10) != 0 || calcStatGet(unit, 6, 0x1000) != 0)
    {
        ap = 6;
    }

    if (calcStatGet(unit, 0, 0x40) != 0 || calcStatGet(unit, 4, 0x20) != 0)
    {
        ap /= 2;
    }

    apForSelect = ap;
    calcAp(unit, calcStatGet(unit, 7, 0x20) ? apForSelect + 1 : ap);

    if (((CalcActorRecord *) unit->work)->flags & 0x800)
    {
        CalcCmdEntry *cmd = unitCmdPtrGet(unit);

        if (cmd->selector == 0)
        {
            CalcCmdEntry newCmd;

            newCmd.selector = 0xD;
            newCmd.argument = 0x1C;
            newCmd.extra = 0;
            unitCmdSet(unit, &newCmd);
        }

        work->flags &= ~0x800;
    }
}

void calcTurnEnd(ObjectTask *unit)
{
    CalcUnitParam *up;
    short wct;

    ((CalcActorRecord *) unit->work)->flags &= ~0x6418;

    up = calcUPGet(unit);
    calcUPGet(unit)->waitCount = wct = calcWct(unit);
    up->waitCountBase = wct;

    calcUPGet(unit)->turnBias = 0;

    calcStatTurn(unit);
}

extern int xsg_cheat_party_haste(void);         /* port/runtime/cheats.c */

int calcWct(ObjectTask *unit)
{
    int base;
    int accum = 0;

    base = (calcUPGet(unit)->turnBias - calcUPGet(unit)->agility) * 9 + 0xB4;

    if (calcStatGet(unit, 0, 0x1000) != 0 || calcStatGet(unit, 4, 0x800) != 0)
    {
        accum = base / 2;
    }

    if (calcStatGet(unit, 2, 0x100) != 0 || calcStatGet(unit, 6, 0x4000) != 0)
    {
        accum -= base / 4;
    }

    if (calcStatGet(unit, 2, 0x80) != 0 || calcStatGet(unit, 6, 0x2000) != 0)
    {
        accum -= base / 2;
    }

    if (!(*(unsigned *)unit->work & 0x40) && xsg_cheat_party_haste())
        return (base + accum) / 2;
    return base + accum;
}

int calcWctDec(ObjectTask *unit)
{
    int wait = calcUPGet(unit)->waitCount;

    if (calcBattleChk(unit) != 0)
    {
        int decremented = wait - ((rnd(100) < 30) ? 1 : 0);

        wait = decremented - 1;
        if (wait < 0)
        {
            wait = 0;
        }
    }

    calcUPGet(unit)->waitCount = wait;
    return wait;
}

extern int dataMtdRead(ObjectTask *unit, int n);

int calcHitMotChk(ObjectTask *unit)
{
    int r;
    if ((unsigned)(unitCmdPtrGet(unit)->selector - 1) >= 3) {
        return 0;
    }
    r = dataMtdRead(unit, 1);
    switch (r) {
    case 0:
        return 0;
    case 1:
        return r;
    }
    return 0;
}

extern int calcHit(ObjectTask *attacker, CalcHitDmgArg *arg, CalcHitDmgOut *out);
extern int calcDmg(ObjectTask *attacker, CalcHitDmgArg *arg, CalcHitDmgOut *out);
extern int plIchigekiGet(void);
extern int xsg_hit_scaled(int dmg, int hit, int from_enemy, int to_enemy);     /* [game] difficulty (port/runtime/difficulty.c) */
extern int xsg_cheat_one_hit(void);                                             /* port/runtime/cheats.c */
#ifdef PORT_HOST  /* the callee returns unsigned char; on i386 the upper bits of eax are undefined */
extern unsigned char cfEventGet(void);
#else
extern int cfEventGet(void);
#endif

int calcHitDmg(ObjectTask *attacker, CalcHitDmgArg *arg, CalcHitDmgOut *out)
{
    unsigned char hit;
    int r;
    CalcUnitParam *up;

    out->unkC = 8;
    out->unk14 = 8;
    out->unk10 = 0;
    out->unk18 = 0;
    r = calcHit(attacker, arg, out);
    out->hit = r;
    if ((unsigned char)r == 0) {
        out->dmg = 0;
        printf("** DMG: EVA \n");
    } else {
        out->dmg = calcDmg(attacker, arg, out);
    }
    if (!(*(unsigned *)attacker->work & 0x40) && (cfEventGet() & 1)
        && (*(unsigned *)arg->unit->work & 0x40)) {
        out->dmg = 0;
        return 1;
    }
    out->dmg = xsg_hit_scaled(out->dmg, out->hit, (*(unsigned *)attacker->work & 0x40) != 0,
                              (*(unsigned *)arg->unit->work & 0x40) != 0);
    hit = out->hit;
    if (!(*(unsigned *)attacker->work & 0x40) && (plIchigekiGet() != 0 || xsg_cheat_one_hit())) {
        if (hit < 2) {
            out->hit = 1;
            up = calcUPGet(arg->unit);
            out->unk8 = 1;
            out->dmg = *(short *)up->unmodeled_00;
            printf("** PL ICHIGEKI\n");
        }
    }
    return 1;
}

typedef struct CalcHitRateArg {
    int tecId;
    ObjectTask *unit;
} CalcHitRateArg;
extern int calcHitParaGet(ObjectTask *unit);

int calcHitRate(ObjectTask *attacker, CalcHitRateArg *arg)
{
    int hit;
    int eva;
    int rate;

    hit = calcHitParaGet(attacker);
    eva = (signed char)calcUPGet(arg->unit)->unmodeled_0d[0];
    if (calcStatGet(arg->unit, 0, 0x200) != 0 || calcStatGet(arg->unit, 4, 0x100) != 0) {
        eva /= 2;
    } else if (calcStatGet(attacker, 2, 0x20) != 0) {
        eva += eva / 4;
    }
    if ((short)calcUPGet(arg->unit)->currentHp == 0) {
        return 0;
    }
    if (*(unsigned *)arg->unit->work & 0x800) {
        return 1;
    }
    if (dataTecGet(arg->tecId)[1] & 0x200) {
        return 0;
    }
    rate = hit - eva;
    if (rnd(100) - rate >= 90 && !(calcUPGet(arg->unit)->flags & 1)
        && !(dataTecGet(arg->tecId)[1] & 0x400) && calcBattleChk(arg->unit) != 0) {
        return 2;
    }
    if (rnd(100) - rate >= 85 && !(calcUPGet(arg->unit)->flags & 2) && calcBattleChk(arg->unit) != 0) {
        return 1;
    }
    return 0;
}

int calcHitParaGet(ObjectTask *unit) {
    int hitRate;

    hitRate = (signed char) calcUPGet(unit)->hitStat;
    if (calcStatGet(unit, 0, 0x400) != 0 || calcStatGet(unit, 4, 0x200) != 0) {
        hitRate /= 2;
    } else if (calcStatGet(unit, 2, 0x40) != 0) {
        hitRate += hitRate / 4;
    }
    return hitRate;
}

int calcHit(ObjectTask *attacker, CalcHitDmgArg *arg, CalcHitDmgOut *out)
{
    unsigned short *tec;
    unsigned short attr;
    int r;
    int hr;

    tec = dataTecGet(arg->unk0);
    attr = tec[1];
    switch (((signed char *)tec)[4]) {
    case 0:
        r = 0;
        if (!(calcUPGet(arg->unit)->flags & 0x80)) {
            hr = calcHitRate(attacker, (CalcHitRateArg *)arg);
            r = (attr & 0x40) ? 3 : 1;
            if (hr == 1) {
                r |= 0x200;
            } else if (hr == 2) {
                r = 0;
            }
        }
        break;
    case 1:
        r = (attr & 0x40) ? 4 : 2;
        break;
    case 2:
        r = 0x802;
        break;
    case 3:
        r = 5;
        break;
    case 4:
        r = 6;
        break;
    case 5:
        r = (attr & 0x40) ? 9 : 7;
        if (calcHitRate(attacker, (CalcHitRateArg *)arg) == 1) {
            r |= 0x200;
        }
        break;
    case 6:
        r = (attr & 0x40) ? 10 : 8;
        if (calcHitRate(attacker, (CalcHitRateArg *)arg) == 1) {
            r |= 0x200;
        }
        break;
    default:
        printf("** jobType err -> %d\n", arg->unk0);
        r = 1;
        break;
    }
    return r;
}

extern int calcAttWpnChk(int weaponId);
extern unsigned char *dataAttGet(int index);

int calcWpnAtkGet(ObjectTask *unit, int slot)
{
    int atk;
    short id;
    short att;

    atk = 0;
    if (slot != -1) {
        id = calcUPGet(unit)->sefSetupParams[slot];
        if (id != 0) {
            if (calcAttWpnChk(id) != 0) {
                att = calcUPGet(unit)->sefSetupParams[slot + 6];
                if (att != 0) {
                    atk = *(short *)dataAttGet(att);
                } else {
                    printf("** calcWpnAtkGet: Att equip err! %d\n", id);
                }
            } else {
                atk = *(short *)dataWpnGet(id);
            }
        }
        if (*(int *)((char *)calcUPGet(unit) + 0x17C) != 0) {
            calcUPGet(unit);
            if (!(*(unsigned *)unit->work & 0x40) && !(calcUPGet(unit)->flags & 0x40)
                && (calcUPGet(unit)->charaId < 0xBB || calcUPGet(unit)->charaId >= 0xC3)) {
                atk = *(short *)((char *)calcUPGet(unit) + 4);
            }
            atk += atk * *(int *)((char *)calcUPGet(unit) + 0x17C) / 100;
            printf("** calcWpnAtkGet: wpnAtkAdj=%d\n", atk);
        }
    }
    return atk;
}

int calcPhyDefGet(ObjectTask *unit) {
    int res;
    int i;

    res = 0;
    for (i = 0; i < 3; i++) {
        short id = calcUPGet(unit)->accessoryId[i];
        if (id != 0) {
            res += ((CalcAccSkillView *)dataAccGet(id))->unmodeled_00[0xC];
        }
    }
    for (i = 0; i < 3; i++) {
        short id = calcUPGet(unit)->sefSetupParams[i];
        if (id != 0) {
            res += *(short *)(((char *)dataWpnGet(id)) + 0x1C);
        }
    }
    return res;
}

/* dataAccGet (src/ov01/data_unit_org_get.c, still asm), this TU's own
 * private view (see AccessoryData, src/ov01/calc.h). */
extern AccessoryData *dataAccGet(int accessoryId);

int calcMagDefGet(ObjectTask *unit)
{
    int magicDef;
    int i;
    short accessoryId;

    magicDef = 0;
    for (i = 0; i < 3; i++) {
        accessoryId = calcUPGet(unit)->accessoryId[i];
        if (accessoryId != 0) {
            magicDef += dataAccGet(accessoryId)->magicDefense;
        }
    }
    return magicDef;
}

extern short *dataSpecDataGet(int chara, int id);
extern char *dataPlChaGet(int chara);

int calcPowLevGet(ObjectTask *unit, int id)
{
    int pow;
    short *spec;

    pow = ((unsigned char *)dataTecGet(id))[6];
    if (((signed char *)dataTecGet(id))[0x11] == 2 && (*(unsigned *)unit->work & 0x40) == 0
        && (calcUPGet(unit)->flags & 0x40) == 0
        && (calcUPGet(unit)->charaId < 0xBB || calcUPGet(unit)->charaId >= 0xC3)) {
        spec = dataSpecDataGet(calcUPGet(unit)->charaId, id);
        if (spec != 0) {
            pow += spec[2];
        }
    }
    if ((unsigned)(id - 0x262) < 2) {
        pow += *(short *)(dataPlChaGet(calcUPGet(unit)->charaId) + 0x9A) / 5;
    }
    return pow;
}

int calcPlusAglGet(ObjectTask *unit, int id)
{
    int agl;
    short *spec;

    agl = ((signed char *)dataTecGet(id))[7];
    if (((signed char *)dataTecGet(id))[0x11] == 2 && (*(unsigned *)unit->work & 0x40) == 0
        && (calcUPGet(unit)->flags & 0x40) == 0
        && (calcUPGet(unit)->charaId < 0xBB || calcUPGet(unit)->charaId >= 0xC3)) {
        spec = dataSpecDataGet(calcUPGet(unit)->charaId, id);
        if (spec != 0) {
            agl += spec[3];
        }
    }
    return agl;
}

typedef struct DmgTecView {
    u8 attr;
    signed char epCost;
    u16 flags;
    int effectType : 8;
    int doubleDamageKind : 8;
    u8 powLevBase;
    signed char agility;
    unsigned char statFlagKind[3];
    unsigned char unmodeled_0b[0x0C - 0x0B];
    signed char statCategory;
    signed char statRate;
    u16 statMask;
    unsigned char unmodeled_10[0x11 - 0x10];
    signed char kind;
    u16 attribute;
} DmgTecView;
typedef struct DmgTgtCmd {
    int tecId;
    ObjectTask *target;
    int itmId;
    int mode;
} DmgTgtCmd;
typedef struct DmgHitInfo {
    int result;
    int damage;
    int ichigekiHit;
    int setCategory;
    int setMask;
    int clearCategory;
    int clearMask;
} DmgHitInfo;
typedef struct DmgUPView {
    short maxHp;
    short maxEp;
    short baseAtk;
    short phyDefense;
    short magAttack;
    short magDefense;
    unsigned char unmodeled_0c[0x1C - 0x0C];
    u16 flags;
    unsigned char unmodeled_1e[0x34 - 0x1E];
    short currentHp;
    short currentEp;
} DmgUPView;
typedef int CalcDamage;
#define DMGUP(u) ((DmgUPView *)calcUPGet(u))
extern int calcStatProtectGet(ObjectTask *unit, int group, int mask);
extern int calcBackLineChk(ObjectTask *unit, int selector);
extern int calcPowLevGet(ObjectTask *unit, int id);
extern int futtobiChk(ObjectTask *unit, unsigned short *tec);
extern int calcStat();
extern int calcStatAtk();
extern int calcStatClr();
extern int calcCrit();
extern int calcSpec();
extern int calcLinePos();
extern int calcAtrChg(ObjectTask *unit, int attribute);
extern const char D_00A44498[];
extern const char D_00A444B0[];
extern const char D_00A444E0[];
extern const char D_00A44508[];
extern const char D_00A44518[];
extern const char D_00A44528[];

int calcDmg(ObjectTask *attacker, CalcHitDmgArg *cmdArg, CalcHitDmgOut *hitArg)
{
    DmgTgtCmd *cmd = (DmgTgtCmd *)cmdArg;
    DmgHitInfo *hit = (DmgHitInfo *)hitArg;
    DmgTecView *tec;
    int dmg;
    int phyArm;
    int magArm;
    int atk;
    int def;
    int magAtk;
    int magDef;
    unsigned char mode;
    short maxPoint;
    short curPoint;
    int wpn;
    int a;
    int d;
    int adj;
    int rate;
    int statOk;
    int category;
    int first;

    tec = (DmgTecView *)dataTecGet(cmd->tecId);
    atk = DMGUP(attacker)->baseAtk;
    def = DMGUP(cmd->target)->phyDefense;
    magAtk = DMGUP(attacker)->magAttack;
    magDef = DMGUP(cmd->target)->magDefense;
    if (calcStatGet(attacker, 0, 0x100) != 0 || calcStatGet(attacker, 4, 0x1000) != 0) {
        atk -= atk / 4;
    }
    if (calcStatGet(cmd->target, 0, 0x80) != 0 || calcStatGet(cmd->target, 4, 0x400) != 0) {
        def -= def / 4;
    }
    if (calcStatGet(attacker, 1, 0x800) != 0) {
        magAtk -= magAtk / 4;
    }
    if (calcStatGet(attacker, 3, 0x20) != 0) {
        magAtk += magAtk / 4;
        magDef -= magDef / 4;
    } else if (calcStatGet(attacker, 3, 0x10) != 0) {
        magAtk -= magAtk / 4;
        magDef += magDef / 4;
    }
    if (calcStatGet(cmd->target, 7, 0x4000) != 0) {
        magDef += magDef / 4 * calcDeadUnitNum(cmd->target, 0x40);
    }
    if (calcStatGet(cmd->target, 7, 0x2000) != 0) {
        def += def / 4 * calcDeadUnitNum(cmd->target, 0x40);
    }
    if (calcStatGet(attacker, 7, 0x400) != 0) {
        atk = atk * (14 - DMGUP(attacker)->currentHp / (DMGUP(attacker)->maxHp / 10)) / 4;
    }
    mode = hit->result;
    {
        int v = hit->setMask;

        hit->setMask = v;
    }
    switch (tec->effectType) {
    case 0:
        phyArm = calcPhyDefGet(cmd->target);
        magArm = calcMagDefGet(cmd->target);
        printf(D_00A44498, phyArm, magArm);
        if (mode == 3) {
            dmg = DMGUP(cmd->target)->maxEp * tec->powLevBase / 20;
        } else {
            switch (tec->doubleDamageKind) {
            case 0:
                wpn = calcWpnAtkGet(attacker, cmd->itmId);
                if (tec->flags & 0x80) {
                    a = calcHitParaGet(attacker) + wpn;
                } else {
                    a = atk + wpn;
                }
                if (calcStatGet(attacker, 2, 0x1000) != 0) {
                    a += a / 5;
                } else if (calcStatGet(attacker, 2, 0x400) != 0) {
                    a += a / 4;
                } else if (calcStatGet(attacker, 2, 0x200) != 0) {
                    a -= a / 4;
                }
                d = def + phyArm;
                if (calcStatGet(cmd->target, 2, 0x800) != 0) {
                    d += d / 5;
                } else if (calcStatGet(cmd->target, 2, 0x400) != 0) {
                    d -= d / 4;
                } else if (calcStatGet(cmd->target, 2, 0x200) != 0) {
                    d += d / 4;
                }
                if (calcStatGet(attacker, 3, 0x400) != 0 && calcBackLineChk(attacker, 1) == 0) {
                    a += a / 4;
                }
                if (calcStatGet(cmd->target, 3, 0x400) != 0 && calcBackLineChk(cmd->target, 1) == 0) {
                    d += d / 4;
                }
                d *= 3;
                a *= 4;
                dmg = a * calcPowLevGet(attacker, cmd->tecId) / 20 - d;
                if (dmg < 0) {
                    dmg = 0;
                } else {
                    dmg += rnd(dmg / 10 + 2);
                }
                if (((hit->result >> 8) & 0xFF) == 2) {
                    rate = (calcAtrChg(attacker, tec->attribute) & 2) ? 20 : 50;
                    dmg -= dmg * rate / 100;
                }
                break;
            case 1:
                magAtk *= 5;
                magArm = (magDef + magArm) * 4;
                dmg = magAtk * calcPowLevGet(attacker, cmd->tecId) / 20 - magArm;
                if (dmg < 0) {
                    dmg = 0;
                } else {
                    dmg += rnd(dmg / 10 + 2);
                }
                if (calcStatGet(attacker, 3, 0x40) != 0) {
                    dmg *= 2;
                }
                if (!(tec->flags & 0x1000)) {
                    adj = 0;
                    if (calcStatGet(cmd->target, 3, 8) != 0) {
                        adj = -(dmg / 4);
                    }
                    if (calcStatGet(cmd->target, 3, 4) != 0) {
                        adj += dmg / 2;
                    }
                    dmg += adj;
                    if (calcStatGet(cmd->target, 6, 0x800) != 0) {
                        dmg -= dmg / 4;
                    }
                }
                if (((hit->result >> 8) & 0xFF) == 2) {
                    dmg -= dmg / 5;
                }
                break;
            default:
                dmg = 0;
                break;
            }
        }
        break;
    case 1:
        if (mode == 4) {
            dmg = DMGUP(cmd->target)->maxEp * tec->powLevBase / 20;
        } else {
            dmg = DMGUP(attacker)->magAttack * calcPowLevGet(attacker, cmd->tecId);
            if (calcStatGet(cmd->target, 3, 0x80) != 0) {
                dmg *= 2;
                calcStatReset(cmd->target, 3, 0x80, 0);
            }
            if (!(tec->flags & 0x1000)) {
                adj = 0;
                if (calcStatGet(cmd->target, 3, 8) != 0) {
                    adj = -(dmg / 4);
                }
                if (calcStatGet(cmd->target, 3, 4) != 0) {
                    adj += dmg / 4;
                }
                dmg += adj;
                if (calcStatGet(cmd->target, 6, 0x800) != 0) {
                    dmg -= dmg / 4;
                }
            }
            if (tec->flags & 0x10) {
                if (DMGUP(cmd->target)->flags & 0x1000) {
                    dmg = 0;
                }
            }
        }
        break;
    case 2:
        dmg = DMGUP(cmd->target)->maxHp * calcPowLevGet(attacker, cmd->tecId) / 10;
        break;
    case 5:
        if (mode == 7) {
            maxPoint = DMGUP(cmd->target)->maxHp;
            curPoint = DMGUP(cmd->target)->currentHp;
        } else {
            maxPoint = DMGUP(cmd->target)->maxEp;
            curPoint = DMGUP(cmd->target)->currentEp;
        }
        if (mode == 9 && calcStatGet(cmd->target, 3, 2) != 0) {
            dmg = 0;
        } else {
            dmg = maxPoint * tec->powLevBase / 20;
        }
        if (curPoint < dmg) {
            dmg = curPoint;
        }
        if (((hit->result >> 8) & 0xFF) == 2) {
            dmg -= dmg / 2;
        }
        break;
    case 6: {
        if (mode == 8) {
            dmg = DMGUP(cmd->target)->currentHp - 1;
        } else {
            dmg = DMGUP(cmd->target)->currentEp - 1;
        }
        if (mode == 10 && calcStatGet(cmd->target, 3, 2) != 0) {
            dmg = 0;
        }
        if (((hit->result >> 8) & 0xFF) == 2) {
            dmg -= dmg / 2;
        }
        break;
    }
    default:
        dmg = 0;
        break;
    }
    if (dmg < 0) {
        dmg = 0;
    }
    printf(D_00A444B0, tec->attr, tec->effectType, tec->doubleDamageKind, tec->flags);
    printf(D_00A444E0, (unsigned char) hit->result, (hit->result >> 8) & 0xFF, dmg);
    calcStat(attacker, cmd, hit, &dmg);
    statOk = calcStatAtk(attacker, cmd, hit, &dmg);
    calcStatClr(attacker, cmd, hit, &dmg);
    calcCrit(attacker, cmd, hit, &dmg);
    calcSpec(attacker, cmd, &hit->result, &dmg);
    calcLinePos(attacker, cmd, hit, &dmg);
    if (statOk == 0 && tec->effectType == 3) {
        hit->result &= 0xFF00;
    }
    category = hit->setCategory;
    if (cmd->tecId == 0x23E && (category != 1 || hit->setMask != 0x100)) {
        hit->setCategory = 1;
        hit->setMask = 2;
        category = 1;
    }
    first = category;
    if (category == 1) {
        if (hit->setMask == 0x100) {
            calcStatSet(cmd->target, 1, 0x100, 0);
            *(CalcDamage *) &dmg = DMGUP(cmd->target)->currentHp;
            hit->result = category;
            printf(D_00A44508);
            category = hit->setCategory;
        }
        if (category == first && hit->setMask == 2 && calcStatProtectGet(cmd->target, 1, 2) == 0) {
            *(CalcDamage *) &dmg = DMGUP(cmd->target)->currentHp / 4;
            hit->result = category;
            printf(D_00A44518);
        }
    }
    category = hit->result & 0xFF;
    if (category != 1) {
        hit->ichigekiHit = 0;
    } else {
        if (calcStatGet(cmd->target, 7, 2) != 0) {
            *(CalcDamage *) &dmg /= 2;
        }
        if (calcStatGet(attacker, 7, 1) != 0) {
            *(CalcDamage *) &dmg += *(CalcDamage *) &dmg / 2;
        }
        if ((hit->result & 0xFF) == category) {
            if (futtobiChk(cmd->target, (unsigned short *)tec) != 0) {
                hit->ichigekiHit = 2;
            } else {
                hit->ichigekiHit = (hit->result >> 8) & 1;
            }
        } else {
            hit->ichigekiHit = 0;
        }
    }
    if (tec->flags & 8) {
        *(CalcDamage *) &dmg = 9999;
    }
    if (*(CalcDamage *) &dmg >= 10000) {
        *(CalcDamage *) &dmg = 9999;
    }
    {
        int value = *(CalcDamage *) &dmg;

        printf(D_00A44528, hit->result & 0xFF, (hit->result >> 8) & 0xFF, value);
    }
    return *(CalcDamage *) &dmg;
}

int futtobiChk(ObjectTask *unit, unsigned short *tec)
{
    ObjectTask **table;
    int count;
    int i;
    int lv;

    if ((tec[1] & 0x100) == 0) {
        return 0;
    }
    if ((*(unsigned *)unit->work & 0x40)
        || (calcUPGet(unit)->flags & 0x40)
        || (calcUPGet(unit)->charaId >= 0xBB && calcUPGet(unit)->charaId < 0xC3)) {
        return 0;
    }
    lv = *(short *)calcUPGet(unit)->unmodeled_44;
    if (lv >= 4) {
        return 0;
    }
    count = unitTblGet(0, &table);
    lv += 3;
    for (i = 0; i < count; i++) {
        if (table[i] != 0 && *(short *)calcUPGet(table[i])->unmodeled_44 == lv) {
            return 0;
        }
    }
    return 1;
}

extern void calcStatReset(ObjectTask *unit, int category, int mask, int unused);
extern int calcRevHit(int hitMode);
typedef struct CalcStatMainArg {
    int tecId;
    ObjectTask *unit;
} CalcStatMainArg;

int calcStat(int unused, CalcStatMainArg *arg, unsigned char *mode, int *val)
{
    unsigned char m;
    int v;
    int pct;
    signed char *tec;

    tec = (signed char *)dataTecGet(arg->tecId);
    m = *mode;
    if (tec[5] == 1 && calcStatGet(arg->unit, 0, 0x20) != 0) {
        calcStatReset(arg->unit, 0, 0x20, 0);
        *val *= 2;
    }
    if ((unsigned)(m - 1) < 2 && calcStatGet(arg->unit, 0, 0x10) != 0) {
        *(int *)mode = calcRevHit(*(int *)mode);
    }
    if (m == 2 && calcStatGet(arg->unit, 0, 8) != 0) {
        *val /= 2;
    }
    if (m == 4 && calcStatGet(arg->unit, 1, 0x40) != 0) {
        *val /= 2;
    }
    if (m == 1 && calcStatGet(arg->unit, 7, 0x40) != 0) {
        v = *val;
        pct = v % 10 / 2 * 20;
        if (v & 1) {
            *val = v - v * pct / 100;
        } else {
            *val = v + v * pct / 100;
        }
    }
    if (m == 3 && calcStatGet(arg->unit, 3, 2) != 0) {
        *val = 0;
    }
    if (m == 1) {
        if (calcBattleChk(arg->unit) == 0) {
            ((CalcActorRecord *)arg->unit->work)->flags &= ~0x10;
        }
        calcStatReset(arg->unit, 1, 0x2000, 0);
        calcStatReset(arg->unit, 5, 0x2000, 0);
        if (calcStatGet(arg->unit, 5, 0x4000) != 0 && rnd(100) < 50) {
            calcStatReset(arg->unit, 5, 0x4000, 0);
        }
    }
    return 1;
}

extern int calcStatSetChk(ObjectTask *unit, unsigned int group, int mask, int force);
typedef struct CalcStatAtkArg {
    int tecId;
    ObjectTask *unit;
    int slot;
    int kind;
} CalcStatAtkArg;

int calcStatAtk(ObjectTask *self, CalcStatAtkArg *arg, unsigned char *out, int *val)
{
    unsigned char *tec;
    unsigned char *att;
    unsigned short flags;
    int rate;
    int group;
    unsigned short mask;

    tec = (unsigned char *)dataTecGet(arg->tecId);
    flags = calcUPGet(arg->unit)->flags;
    if (*out == 0 || *out == 6) {
        return 0;
    }
    if (((flags & 0x4000) && tec[8] == 1) || ((flags & 0x2000) && tec[9] == 1)
        || ((flags & 0x1000) && tec[10] == 1)) {
        printf("** Stat: no effect\n");
        return 0;
    }
    rate = (signed char)tec[0xD];
    group = (signed char)tec[0xC];
    mask = *(unsigned short *)(tec + 0xE);
    if (arg->kind == 1 && arg->slot != -1) {
        if ((*(unsigned *)self->work & 0x40) == 0
            && (calcUPGet(self)->flags & 0x40) == 0
            && (calcUPGet(self)->charaId < 0xBB || calcUPGet(self)->charaId >= 0xC3)) {
            if (*(unsigned short *)(tec + 2) & 0x4000) {
                short id = calcUPGet(self)->sefSetupParams[arg->slot];
                if (!(*(unsigned short *)(tec + 2) & 0x2000)) {
                    att = dataAttGet(calcUPGet(self)->sefSetupParams[arg->slot + 6]);
                    if (att != 0) {
                        rate = (signed char)att[3];
                        group = (signed char)att[2];
                        mask = *(unsigned short *)(att + 4);
                        printf("** calcStatAtk: Att stat\n");
                    } else {
                        printf("** calcStatAtk: Att equip err!\n");
                    }
                } else {
                    unsigned char *wtec = (unsigned char *)dataTecGet(*(short *)((char *)dataWpnGet(id) + 0x14));
                    rate = (signed char)wtec[0xD];
                    group = (signed char)wtec[0xC];
                    mask = *(unsigned short *)(wtec + 0xE);
                    printf("** calcStatAtk: Wpn stat\n");
                }
            }
        } else if (calcAttWpnChk(calcUPGet(self)->sefSetupParams[arg->slot]) != 0) {
            att = dataAttGet(calcUPGet(self)->sefSetupParams[arg->slot + 6]);
            if (att != 0) {
                rate = (signed char)att[3];
                group = (signed char)att[2];
                mask = *(unsigned short *)(att + 4);
                printf("** calcStatAtk: Att stat\n");
            } else {
                printf("** calcStatAtk: Att equip err!\n");
            }
        }
    }
    if (mask == 0) {
        return 0;
    }
    if (calcStatSetChk(arg->unit, group, mask, 0) == 0) {
        printf("** Stat: Chk NG\n");
        return 0;
    }
    if (calcStatGet(arg->unit, 1, 8) != 0) {
        rate *= 2;
        if (rate > 100) {
            rate = 100;
        }
    }
    if (rnd(99) + 1 <= rate) {
        *(int *)(out + 0xC) = group;
        *(int *)(out + 0x10) = mask;
        printf("** Stat: Atk (%d%%) %d %04X\n", rate, group, mask);
        return 1;
    }
    *(int *)(out + 0x10) = 0;
    *(int *)(out + 0xC) = 8;
    return 0;
}

typedef struct CalcStatClrArg {
    int tecId;
    ObjectTask *unit;
} CalcStatClrArg;
typedef struct CalcStatClrOut {
    int pad[5];
    int category;
    int mask;
} CalcStatClrOut;

int calcStatClr(int unused, CalcStatClrArg *arg, CalcStatClrOut *out, int *val_param)
{
    unsigned char *tec;
    int cat;
    int val;

    tec = (unsigned char *)dataTecGet(arg->tecId);
    if ((signed char)tec[4] == 4) {
        if (calcBattleChk(arg->unit) == 0) {
            ((CalcActorRecord *)arg->unit->work)->flags &= ~0x10;
        }
        cat = (signed char)tec[0xC];
        if (cat == 8) {
            out->category = cat;
            out->mask = 0xFFFF;
        } else {
            out->category = cat;
            out->mask = *(unsigned short *)(tec + 0xE);
        }
        return 1;
    }
    out->mask = 0;
    out->category = 8;
    return 0;
}

int calcAtrChg(ObjectTask *unit, int attribute);
int calcSlotAChk(ObjectTask *unit, int id);
typedef struct CalcCritArg {
    int tecId;
    ObjectTask *unit;
} CalcCritArg;

int calcCrit(ObjectTask *self, CalcCritArg *arg, unsigned int *out, int *dmg)
{
    int rate;
    int mul;
    unsigned short flags;
    unsigned char *tec;
    int weak;

    rate = 10;
    mul = 3;
    flags = calcUPGet(arg->unit)->flags;
    tec = (unsigned char *)dataTecGet(arg->tecId);
    if ((((int)*out >> 8) & 2) || (*out & 0xFF) != 1 || calcStatGet(arg->unit, 2, 8) != 0) {
        printf("** Crit: no effect\n");
        return 0;
    }
    if (calcStatGet(self, 7, 0x200) != 0 && calcSlotAChk(self, arg->tecId) != 0) {
        rate = 50;
        printf("** Crit: slot A\n");
    }
    if (menuTimeGet() == 1) {
        rate = 50;
        printf("** Crit: EventTimer R\n");
    }
    if (*(unsigned int *)self->work & 0x2000) {
        rate = 80;
        printf("** Crit: OBJ_CRIT\n");
    }
    weak = *(unsigned short *)((char *)calcUPGet(arg->unit) + 0x18) & calcAtrChg(self, *(unsigned short *)(tec + 0x12));
    if (weak != 0) {
        rate = 100;

        if (*(unsigned short *)((char *)calcUPGet(arg->unit) + 0x18) & 0x4000) {
            mul = 4;
        }
        if (weak & 0x300) {
            mul++;
        }
        if (weak & 0xE0) {
            mul++;
        }
        if (weak & 0x1F) {
            mul++;
        }
        printf("** Crit: weak (%04X) x%f\n", weak, (double)((float)mul * 0.5f));
    }
    if (arg->tecId == 0xF && (flags & 0xC00) == 0x400) {
        rate += 50;
    }
    if (((flags & 0x4000) && tec[8] == 4) || ((flags & 0x2000) && tec[9] == 4)
        || ((flags & 0x1000) && tec[10] == 4)) {
        rate += 50;
        printf("** Crit: monKind %04X\n", flags);
    }
    if (calcStatGet(arg->unit, 4, 0x10) != 0) {
        rate += 70;
        calcStatReset(arg->unit, 4, 0x10, 0);
    }
    rate += calcSkill(self, 0x4000, 0x8000);
    if (rate > 100) {
        rate = 100;
    }
    if (rnd(99) + 1 <= rate) {
        ((union { int i; void *p; } *)dmg)->i = *dmg * mul / 2;
        *(unsigned int *)self->work |= 0x2000;
        *out |= 0x100;
        printf("** Crit: Atk (%d%%) %d\n", rate, *dmg);
        return 1;
    }
    return 0;
}

int calcSpec(ObjectTask *self, CalcHitDmgArg *arg, int *mode, int *dmg)
{
    int kind;
    int sub;
    int ret;
    unsigned char *tec;
    unsigned short flags;
    unsigned short up1a;
    int def;
    int atk;
    int pct;

    ret = 0;
    tec = (unsigned char *)dataTecGet(arg->unk0);
    flags = *(unsigned short *)((char *)calcUPGet(arg->unit) + 0x1C);
    up1a = *(unsigned short *)((char *)calcUPGet(arg->unit) + 0x1A);
    kind = *mode & 0xFF;
    sub = (*mode >> 8) & 0xFF;
    if (flags & 0x200) {
        *mode = calcRevHit(*mode);
    }
    if (kind != 1 && kind != 3) {
        return 0;
    }
    if ((flags & 0x4000) && tec[8] == 2 || (flags & 0x2000) && tec[9] == 2
        || (flags & 0x1000) && tec[10] == 2) {
        printf("** Spec: effect(info)\n");
        *dmg = *dmg / 2;
    }
    def = up1a;
    atk = calcAtrChg(self, *(unsigned short *)(tec + 0x12)) & 0x1F;
    if (calcStatGet(arg->unit, 6, 0x1F) != 0) {
        def = def | calcStatGet(arg->unit, 6, 0x1F) | 0x2100;
    }
    if (def & atk) {
        printf("** Spec: atk=%X def=%X\n", atk, def);
        if (def & 0x4000) {
            printf("** Spec: effect(ABSB)\n");
            if (!(def & 0x800)) {
                if (def & 0x400) {
                    *dmg = *dmg / 4;
                } else if (def & 0x200) {
                    *dmg = *dmg / 2;
                } else if (def & 0x100) {
                    *dmg = *dmg / 4 * 3;
                } else {
                    printf("** calcSpec err SPEC_ABSB\n");
                }
            }
            sub |= 0x10;
            if (kind == 1) {
                *mode = (*mode & 0xFF00) | 2;
                goto done;
            }
            ret = 1;
            if (kind == 3) {
                *mode = (*mode & 0xFF00) | 4;
            }
        } else if (def & 0x2000) {
            printf("** Spec: effect(DEF)\n");
            if (def & 0x800) {
                *dmg = 0;
            } else if (def & 0x400) {
                *dmg = *dmg / 4;
            } else if (def & 0x200) {
                *dmg = *dmg / 2;
            } else if (def & 0x100) {
                *dmg = *dmg / 4 * 3;
            } else {
                printf("** calcSpec err SPEC_DEF\n");
            }
            sub |= 0x20;
done:
            ret = 1;
        } else {
            goto done;
        }
    }
    *mode |= sub << 8;
    pct = calcSkill(arg->unit, 0x2000, 0x8000);
    if (pct != 0) {
        ret = 1;
        *dmg = *dmg - *dmg * pct / 100;
        printf("** Spec: skill(ALL)\n");
    }
    pct = calcSkill(arg->unit, 0x2000, atk << 8);
    if (pct != 0) {
        ret = 1;
        *dmg = *dmg - *dmg * pct / 100;
        printf("** Spec: skill(%X)\n", atk);
    }
    if (*dmg < 0) {
        *dmg = 0;
    }
    return ret;
}
extern short dataPosLineGet(int id);

int calcLinePos(int unused, CalcStatClrArg *arg, unsigned char *mode, int *val)
{
    int ret;
    unsigned char m;
    int line;

    ret = 0;
    m = *mode;
    line = dataPosLineGet(*(short *)((char *)calcUPGet(arg->unit) + 0x44));
    if (m == 1 && (*(unsigned *)arg->unit->work & 0x40) == 0
        && (calcUPGet(arg->unit)->flags & 0x40) == 0
        && (calcUPGet(arg->unit)->charaId < 0xBB || calcUPGet(arg->unit)->charaId >= 0xC3)
        && line == 2) {
        ret = 1;
        *val -= *val / 5;
        printf("** LinePos: adjust\n");
    }
    return ret;
}

int calcRevHit(int hitMode)
{
    int mode = hitMode & 0xFF;
    int side = (hitMode >> 8) & 0xFF;

    switch (mode)
    {
        case 1:
            mode = 2;
            break;

        case 2:
            mode = 1;
            break;

        case 3:
            mode = 4;
            break;

        case 4:
            mode = 3;
            break;
    }

    return mode | (side << 8);
}

int calcAtrChg(ObjectTask *unit, int attribute) {
    int result;

    result = attribute;
    if (calcStatGet(unit, 3, 0x4000) != 0) {
        result = (result & ~0x1F) | 0x10;
    } else if (calcStatGet(unit, 3, 0x2000) != 0) {
        result = (result & ~0x1F) | 8;
    } else if (calcStatGet(unit, 3, 0x1000) != 0) {
        result = (result & ~0x1F) | 4;
    }
    return result;
}

int calcTakeEpGet(CalcTakeEpArg *arg, int tecId)
{
    int ep;

    if (!(*(unsigned *)((ObjectTask *)arg)->work & 0x40) && xsg_cheat_keep_ep())
        return 0;
    ep = *((signed char *)dataTecGet(tecId) + 1);
    ep = calcStatGet((ObjectTask *)arg, 1, 0x10) ? ep * 2 : ep;
    if (calcStatGet((ObjectTask *)arg, 3, 0x200)) {
        ep /= 2;
    }
    ep = calcStatGet((ObjectTask *)arg, 3, 0x40) ? ep * 2 : ep;
    if (calcStatGet((ObjectTask *)arg, 7, 0x100) && calcSlotAChk((ObjectTask *)arg, tecId)) {
        ep = 0;
    }
    return ep < 100 ? ep : 99;
}

int calcSlotAChk(ObjectTask *unit, int id) {
    int i;
    int off;

    i = 0;
    off = 0x80;
    do {
        if (*(short *)((char *)calcUPGet(unit) + off + 2) == id) {
            return 1;
        }
        i++;
        off += 2;
    } while (i < 2);
    return 0;
}

int calcAttWpnChk(int weaponId)
{
    return dataWpnGet(weaponId)->equipped != 0;
}

typedef struct CalcHitItemOut {
    int unk0[3];
    int unkC;
    int unk10;
    int unk14;
    int unk18;
} CalcHitItemOut;

int calcHitItem(ObjectTask *attacker, CalcHitItemArg *arg, CalcHitItemOut *out)
{
    unsigned char *itm;
    unsigned short flags;
    int hit;

    itm = dataItmGet(arg->itm);
    out->unkC = 8;
    out->unk10 = 0;
    out->unk14 = 8;
    out->unk18 = 0;
    flags = *(unsigned short *)(itm + 0xC);
    if (flags & 1) {
        hit = 2;
        if (calcUPGet(arg->unit)->flags & 0x200) {
            hit = calcRevHit(2);
        }
        if (calcStatGet(arg->unit, 0, 0x10) != 0) {
            hit = calcRevHit(hit);
        }
    } else if (flags & 2) {
        hit = 4;
    } else if (flags & 4) {
        hit = 6;
    } else if (flags & 0x10) {
        hit = 5;
    } else if (flags & 0x20) {
        hit = 5;
    } else if (flags & 8) {
        hit = 0x802;
    } else if (flags & 0x100) {
        hit = itm[10] == 1 ? 1 : 6;
    } else {
        hit = 1;
    }
    return hit;
}

extern void calcStatReset(ObjectTask *unit, int category, int mask, int unused);

int calcDmgItem(ObjectTask *attacker, CalcHitItemArg *arg)
{
    unsigned char *itm;
    unsigned short flags;
    int dmg;

    dmg = 0;
    itm = dataItmGet(arg->itm);
    flags = *(unsigned short *)(itm + 0xC);
    if (flags & 1) {
        int n = itm[10] * 25;

        dmg = n * 2;
        if (calcStatGet(arg->unit, 3, 0x80) != 0) {
            dmg = n * 4;
            calcStatReset(arg->unit, 3, 0x80, 0);
        }
        if (calcStatGet(arg->unit, 0, 8) != 0) {
            dmg /= 2;
        }
        if (calcUPGet(arg->unit)->flags & 0x200) {
            dmg = -dmg;
        }
        if (calcStatGet(arg->unit, 0, 0x10) != 0) {
            dmg = -dmg;
        }
        if (itm[9] & 2) {
            if (calcUPGet(arg->unit)->flags & 0x1000) {
                dmg = 0;
            }
        }
    } else if (flags & 2) {
        int n = itm[10] * 5;

        dmg = n * 2;
        if (calcStatGet(arg->unit, 3, 0x80) != 0) {
            dmg = n * 4;
            calcStatReset(arg->unit, 3, 0x80, 0);
        }
        if (calcStatGet(arg->unit, 1, 0x40) != 0) {
            dmg /= 2;
        }
    } else if (flags & 8) {
        dmg = itm[10];
        dmg = *(short *)calcUPGet(arg->unit) * dmg / 20;
    } else if (flags & 0x2000) {
        dmg = itm[10];
        dmg = *(short *)calcUPGet(arg->unit) * dmg / 20;
    } else if (flags & 0x100) {
        if (itm[10] == 1) {
            dmg = (short)calcUPGet(arg->unit)->currentHp - 1;
        }
    }
    return dmg;
}

typedef struct TgtFindCmd TgtFindCmd;
extern ObjectTask *tgtTbl[8];
extern int tgtIdx;
extern int tgtNum;
extern int tgtFindChk(ObjectTask *a, ObjectTask *b, TgtFindCmd *c);
extern char D_00A447B8[];
extern char D_00A447D0[];
extern char D_00A447E0[];
extern char D_00A447E8[];
static inline int tgtSideBit(ObjectTask *u)
{
    return *(int *)u->work & 0x40;
}
static inline int tgtDeadBit(ObjectTask *u)
{
    return *(int *)u->work & 0x80;
}

ObjectTask *tgtFindFirst(ObjectTask *arg0, TgtFindCmd *arg1)
{
    ObjectTask *buf;
    ObjectTask **tbl;
    int flag;
    ObjectTask *t;
    int all;
    int ok;
    int n;
    int i;
    int kind2;
    int kind;

    kind = ((int *)arg1)[3];
    t = ((ObjectTask **)arg1)[1];
    tgtNum = 0;
    tgtIdx = 0;
    if (kind != 3) {
        flag = *(unsigned char *)dataTecGet(((int *)arg1)[0]);
    } else {
        flag = dataItmGet(((int *)arg1)[2])[8];
        if (((int *)arg1)[0] != 0) {
            flag &= 0x7F;
            flag |= 0x50;
        }
    }
    all = flag & 0x10;
    if (all == 0) {
        ok = 0;
        if (tgtFindChk(arg0, t, arg1) != 0) {
            if ((flag & 4) && (calcUPGet(t)->flags & 0x40)) {
            } else if (flag & 8) {
                if (arg0 == t) {
                    ok = 1;
                }
            } else if (flag & 0x20) {
                if (t == 0 || tgtDeadBit(t)) {
                    ok = 1;
                }
            } else if (t != 0) {
                ok = tgtDeadBit(t) == 0;
            }
        }
        if (ok == 1) {
            tgtTbl[0] = t;
            tgtNum = ok;
            return tgtTbl[tgtIdx++];
        }
        printf(D_00A447B8, calcUPGet(t)->charaId);
    }
    n = 1;
    if (flag & 8) {
        buf = arg0;
        tbl = &buf;
    } else {
        kind2 = 2;
        if ((flag & 0xC0) != 0xC0) {
            if (flag & 0x80) {
                kind2 = tgtSideBit(arg0) == 0;
            } else if (flag & 0x40) {
                kind2 = tgtSideBit(arg0) != 0;
            } else {
                kind2 = tgtSideBit(arg0) == 0;
            }
        }
        n = unitTblGet(kind2, &tbl);
    }
    for (i = 0; i < n; i++) {
        if (tbl[i] != 0 && tgtFindChk(arg0, tbl[i], arg1) != 0) {
            if ((flag & 4) && (calcUPGet(tbl[i])->flags & 0x40)) {
                continue;
            }
            if (flag & 0x20) {
                if (tbl[i] != 0 && !(*(int *)tbl[i]->work & 0x80)) {
                    continue;
                }
            } else {
                if (tbl[i] == 0 || (*(int *)tbl[i]->work & 0x80)) {
                    continue;
                }
            }
            tgtTbl[tgtNum++] = tbl[i];
        }
    }
    if (tgtNum == 0) {
        return 0;
    }
    if (all == 0) {
        tgtNum = 1;
    }
    printf(D_00A447D0);
    for (i = 0; i < tgtNum; i++) {
        printf(D_00A447E0, calcUPGet(tgtTbl[i])->charaId);
    }
    printf(D_00A447E8);
    return tgtTbl[tgtIdx++];
}

typedef struct TgtFindCmd {
    int id;
    unsigned char unmodeled_04[8];
    int kind;
} TgtFindCmd;
extern int calcAtkChk(ObjectTask *a, ObjectTask *b, int id);

int tgtFindChk(ObjectTask *attacker, ObjectTask *target, TgtFindCmd *cmd)
{
    int ret;

    if (cmd->kind != 3) {
        ret = calcAtkChk(attacker, target, cmd->id);
    } else {
        ret = 1;
    }
    return ret;
}

/*
 * tgtFindFirst's own candidate table (this TU, still asm): tgtNum entries
 * of tgtTbl are filled in target-search order, tgtIdx walks them out one at
 * a time. The gap between tgtTbl and tgtIdx (0x00a57e68..0x00a57e88, 0x20
 * bytes) is this array's only size evidence.
 */
extern ObjectTask *tgtTbl[8];
extern int tgtIdx;
extern int tgtNum;

ObjectTask *tgtFindNext(void)
{
    if (tgtIdx >= tgtNum) {
        return 0;
    }
    return tgtTbl[tgtIdx++];
}

extern char cur1[];

int calcMoveChk(ObjectTask *unit, int id)
{
    short n;
    int *p;
    int i;

    n = *(short *)((char *)calcUPGet(unit) + 0x44);
    if (!(*(unsigned *)unit->work & 0x40)) {
        if (!(calcUPGet(unit)->flags & 0x40)) {
            p = (int *)(cur1 + 0x5C + n * 0x14);
            i = 0;
            do {
                if (*p != -1 && *p == id) {
                    return 1;
                }
                p++;
                i++;
            } while (i < 5);
            return 0;
        }
    }
    return 1;
}

extern short dataPosLineGet(int id);
int calcA2Chk(ObjectTask *unit);
int calcLineChk(ObjectTask *unit);

int calcAtkChk(ObjectTask *a, ObjectTask *b, int id)
{
    int line;
    int type;

    line = dataPosLineGet(*(short *)((char *)calcUPGet(a) + 0x44));
    type = *(unsigned char *)dataTecGet(id) & 3;
    if (type == 0 && (calcUPGet(b)->flags & 0x100)) {
        return 0;
    }
    if (calcStatGet(b, 1, 0x200) != 0) {
        return 0;
    }
    if (!(*(unsigned *)a->work & 0x40)) {
        if ((unsigned)line >= 2 && type != 2) {
            return 0;
        }
    } else if (type != 2) {
        if (calcLineChk(a) == 0) {
            return 0;
        }
        if (calcA2Chk(b) == 0) {
            return 0;
        }
    }
    if (calcLineChk(b) == 0) {
        return type == 2;
    }
    return 1;
}

int calcA2Chk(ObjectTask *unit)
{
    ObjectTask **table[1]; /* not `&x`: gcc 2.96 leaves an ADDRESSOF mem's alias set uninitialized (layout-dependent code) */
    ObjectTask *u;
    int count;
    int i;
    unsigned flag;

    if (*(short *)((char *)calcUPGet(unit) + 0x44) == 8) {
        i = 0;
        flag = *(unsigned *)unit->work & 0x40;
        count = unitTblGet(flag != 0, table);
        if (count > 0) {
            do {
                u = table[0][i];
                i++;
                if (u != 0 && !(*(unsigned *)u->work & 0x80)
                    && (unsigned)(*(short *)((char *)calcUPGet(u) + 0x44) - 1) < 6) {
                    return 0;
                }
            } while (i < count);
        }
    }
    return 1;
}

extern short dataPosLineGet(int id);

int calcLineChk(ObjectTask *unit)
{
    ObjectTask **table;
    ObjectTask *u;
    int count;
    int i;
    short line;
    short l;
    unsigned flag;

    line = dataPosLineGet(*(short *)((char *)calcUPGet(unit) + 0x44));
    if (line == 0) {
        return 1;
    }
    i = 0;
    flag = *(unsigned *)unit->work & 0x40;
    count = unitTblGet(flag != 0, &table);
    for (; i < count; i++) {
        u = table[i];
        if (u == 0) continue;
        if (*(unsigned *)u->work & 0x80) continue;
        l = dataPosLineGet(*(short *)((char *)calcUPGet(u) + 0x44));
        if (l == 0) continue;
        if (l < line) {
            return 0;
        }
    }
    return 1;
}

int calcBackLineChk(ObjectTask *unit, int mode)
{
    ObjectTask **table;
    ObjectTask *u;
    int count;
    int i;
    short line;
    short l;
    unsigned flag;

    line = dataPosLineGet(*(short *)((char *)calcUPGet(unit) + 0x44));
    if (line == 0) {
        return 1;
    }
    i = 0;
    flag = *(unsigned *)unit->work & 0x40;
    count = unitTblGet(flag != 0, &table);
    for (; i < count; i++) {
        u = table[i];
        if (u == 0) continue;
        if (*(unsigned *)u->work & 0x80) continue;
        l = dataPosLineGet(*(short *)((char *)calcUPGet(u) + 0x44));
        if (l == 0) continue;
        if (line < l) {
            switch (mode) {
            case 0:
                if (calcUPGet(table[i])->flags & 0x800) {
                    return 0;
                }
                break;
            case 1:
                if (calcUPGet(table[i])->charaId == 6) {
                    return 0;
                }
                break;
            }
        }
    }
    return 1;
}

int calcWpnEnableChk(ObjectTask *unit, int slot)
{
    WpnData *wpn;
    CalcUnitParam *up;
    short id;

    up = calcUPGet(unit);
    id = up->sefSetupParams[slot];
    if (id == 0) {
        return 0;
    }
    wpn = dataWpnGet(id);
    dataTecGet(*(short *)((char *)wpn + 0x14));
    if (calcAttWpnChk(id) != 0) {
        if (((short *)up->unmodeled_6a)[slot] == 0) {
            return 0;
        }
        if ((short)up->statActiveMask[slot - 30] <= 0) {
            return 0;
        }
    }
    if ((signed char)wpn->unmodeled_00[0xF] > (signed char)up->unmodeled_3a[0]) {
        return 0;
    }
    if (calcTakeEpGet((CalcTakeEpArg *)unit, *(short *)((char *)wpn + 0x14)) > (short)up->currentEp) {
        return 0;
    }
    return 1;
}

int calcWpnUse(ObjectTask *unit, int idx)
{
    CalcUnitParam *up;
    short *p;
    int w;

    if (idx == -1 || idx >= 4) {
        return 1;
    }
    up = calcUPGet(unit);
    idx <<= 1;
    w = *(short *)(idx + (int)up + 0x5E);
    idx += 0x70;
    if (calcAttWpnChk(w)) {
        p = (short *)((char *)up + idx);
        if (*p != 0xFF) {
            (*p)--;
        }
        if (*p < 0) {
            *p = 0;
        }
    }
    return 1;
}

int calcWpnEquipOrg(int charaId, int slot, int weaponId, int hand) {
    CalcCharParaData *origin;

    if (slot >= 3 || charaId >= 0x21) {
        return 0;
    }
    origin = dataUnitOrgGet(charaId);
    origin->weaponId[slot] = (short) weaponId;
    origin->hand[slot] = (signed char) hand;
    return 1;
}

int calcAccEquipOrg(int charaId, int slot, int accessoryId) {
    if (slot >= 3 || charaId >= 0x21) {
        return 0;
    }
    dataUnitOrgGet(charaId)->accessoryId[slot] = (short) accessoryId;
    return 1;
}

int calcAttEquipOrg(int charaId, int slot, int attachmentId) {
    if (slot >= 3 || charaId >= 0x21) {
        return 0;
    }
    dataUnitOrgGet(charaId)->attachmentId[slot] = (short) attachmentId;
    return 1;
}

int calcSpecEquipOrg(int charaId, int slot, int specialId) {
    if (slot >= 6 || charaId >= 0x21) {
        return 0;
    }
    dataUnitOrgGet(charaId)->specialId[slot] = (short) specialId;
    return 1;
}

int calcEtherEquipOrg(int charaId, int slot, int etherId) {
    if (slot >= 0xC || charaId >= 0x21) {
        return 0;
    }
    dataUnitOrgGet(charaId)->etherId[slot] = (short) etherId;
    return 1;
}

int calcSkillEquipOrg(int charaId, int slot, int skillId) {
    if (slot >= 3 || charaId >= 0x21) {
        return 0;
    }
    dataUnitOrgGet(charaId)->skillId[slot] = (short) skillId;
    return 1;
}

int calcAgwsEquipOrg(int charaId, int agwsId) {
    if ((unsigned int) (agwsId - 0x11) >= 0x10 || charaId >= 0x11) {
        return 0;
    }
    dataUnitOrgGet(charaId)->agwsId = (short) agwsId;
    return 1;
}

int calcEngineEquipOrg(int charaId, int engineId)
{
    CalcCharParaData *origin = dataUnitOrgGet(charaId);

    if ((origin->flags & 0x40) == 0) {
        return 0;
    }
    origin->engineId = (short) engineId;
    return 1;
}

int calcFrameEquipOrg(int charaId, int frameId)
{
    CalcCharParaData *origin = dataUnitOrgGet(charaId);

    if ((origin->flags & 0x40) == 0) {
        return 0;
    }
    origin->frameId = (short) frameId;
    return 1;
}

extern int calcSameWpnChk(ObjectTask *unit);

int calcDblActChk(ObjectTask *unit)
{
    CalcUnitParam *up;
    int idx;

    up = calcUPGet(unit);
    idx = calcSameWpnChk(unit);
    if (idx != -1 && (signed char)up->unmodeled_3a[0] == 6
        && *(short *)((char *)dataWpnGet(up->sefSetupParams[idx]) + 0x18) != 0) {
        if (calcAttWpnChk(up->sefSetupParams[idx]) != 0) {
            if ((short)up->statActiveMask[idx - 30] <= 0) {
                return 0;
            }
        }
        return 1;
    }
    return 0;
}

int calcSameWpnChk(ObjectTask *unit)
{
    CalcUnitParam *up;

    up = calcUPGet(unit);
    if (up->sefSetupParams[0] != 0) {
        if (up->sefSetupParams[0] == up->sefSetupParams[1]) return 0;
        if (up->sefSetupParams[0] == up->sefSetupParams[2]) return 0;
        if (up->sefSetupParams[0] == 0x5B || up->sefSetupParams[0] == 0x70) {
            if (up->sefSetupParams[1] == 0x5B || up->sefSetupParams[1] == 0x70) return 0;
        }
        if (up->sefSetupParams[0] == 0x5B || up->sefSetupParams[0] == 0x70) {
            if (up->sefSetupParams[2] == 0x5B || up->sefSetupParams[2] == 0x70) return 0;
        }
        if (up->sefSetupParams[0] == 0x5C || up->sefSetupParams[0] == 0x71) {
            if (up->sefSetupParams[1] == 0x5C || up->sefSetupParams[1] == 0x71) return 0;
        }
        if (up->sefSetupParams[0] == 0x5C || up->sefSetupParams[0] == 0x71) {
            if (up->sefSetupParams[2] == 0x5C || up->sefSetupParams[2] == 0x71) return 0;
        }
    }
    if (up->sefSetupParams[1] != 0) {
        if (up->sefSetupParams[1] == up->sefSetupParams[2]) return 1;
        if (up->sefSetupParams[1] == 0x5B || up->sefSetupParams[1] == 0x70) {
            if (up->sefSetupParams[2] == 0x5B || up->sefSetupParams[2] == 0x70) return 1;
        }
        if (up->sefSetupParams[1] == 0x5C || up->sefSetupParams[1] == 0x71) {
            if (up->sefSetupParams[2] == 0x5C || up->sefSetupParams[2] == 0x71) return 1;
        }
    }
    return -1;
}

extern int calcTgtUnitTbl(int, int, int);
extern int calcEtherDisableGet(ObjectTask *unit, int bit);

int calcEthEnableChk(ObjectTask *unit, int id)
{
    int i;
    int off;

    if (calcTgtUnitTbl((int)unit, *(unsigned char *)dataTecGet(dataEthGet(id)->tecId), 0) == 0) {
        return 0;
    }
    if ((short)calcUPGet(unit)->currentEp < calcTakeEpGet((CalcTakeEpArg *)unit, dataEthGet(id)->tecId)) {
        return 0;
    }
    if (id == 3 && (cfEventGet() & 8)) {
        return 0;
    }
    if ((calcStatGet(unit, 7, 2) && id == 0x2B)
        || (!calcStatGet(unit, 7, 2) && (id == 0x2C || id == 0x2D))
        || (calcStatGet(unit, 7, 1) && id == 0x2E)
        || (!calcStatGet(unit, 7, 1) && (id == 0x2F || id == 0x30))) {
        return 0;
    }
    i = 0;
    off = 0x80;
    do {
        if (*(short *)((char *)calcUPGet(unit) + off + 0xE) == id && calcEtherDisableGet(unit, i)) {
            return 0;
        }
        i++;
        off += 2;
    } while (i < 12);
    return 1;
}

extern int calcTgtUnitTbl(int, int, int);
#ifdef PORT_HOST  /* the callee returns unsigned char; on i386 the upper bits of eax are undefined */
extern unsigned char cfEventGet(void);
#else
extern int cfEventGet(void);
#endif

int calcItmEnableChk(int unit, int itm)
{
    if (calcTgtUnitTbl(unit, dataItmGet(itm)[8], 0) == 0) {
        return 0;
    }
    if (itm == 0x10 && (cfEventGet() & 8)) {
        return 0;
    }
    return 1;
}

int calcTrg2PE(ObjectTask *unit, int trgFlags);

int calcTgtUnitTbl(int unit, int flag, int out)
{
    ObjectTask **table;
    int count;
    int i;
    int n;

    n = 0;
    if (flag & 8) {
        if (!(flag & 4) || !(calcUPGet((ObjectTask *)unit)->flags & 0x40)) {
            if (out != 0) {
                *(int *)out = unit;
            }
            n = 1;
        }
    } else {
        i = 0;
        count = unitTblGet(calcTrg2PE((ObjectTask *)unit, flag), &table);
        if (count > 0) {
            do {
                if (table[i] != 0) {
                    if (!(flag & 0x20)) {
                        if (*(int *)table[i]->work & 0x80) {
                            goto next;
                        }
                    } else if (!(*(int *)table[i]->work & 0x80)) {
                        goto next;
                    }
                    if (!(flag & 4) || !(calcUPGet(table[i])->flags & 0x40)) {
                        if (out != 0) {
                            ((ObjectTask **)out)[n] = table[i];
                        }
                        n++;
                    }
                }
            next:
                i++;
            } while (i < count);
        }
    }
    return n;
}

int calcDeadUnitNum(ObjectTask *unit, int flag)
{
    ObjectTask **table;
    int count;
    int i;
    int n;

    count = unitTblGet(calcTrg2PE(unit, flag), &table);
    n = 0;
    for (i = 0; i < count; i++) {
        if (table[i] != 0) {
            if (*(int *)table[i]->work & 0x80) {
                n++;
            }
        }
    }
    return n;
}

int calcBattleChk(ObjectTask *unit)
{
    if (unit != 0 && !(*(u32 *)unit->work & 0x80)
        && calcStatGet(unit, 0, 0x2000) == 0 && calcStatGet(unit, 1, 0x2000) == 0
        && calcStatGet(unit, 4, 0x2000) == 0 && calcStatGet(unit, 5, 0x4000) == 0) {
        if (calcStatGet(unit, 5, 0x2000) == 0) {
            goto ok;
        }
    }
    return 0;
ok:
    return 1;
}

/*
 * Answers a target-selection flag word (cmdAtktbl, calcTgtUnitTbl and
 * calcDeadUnitNum supply it) against the unit's own side bit, bit 0x40 of
 * CalcActorRecord's flags: a selection of 0x40, and any word carrying 0x08,
 * asks whether the unit is on that side; a selection of 0x80 asks whether it
 * is not; every other selection answers 2.
 */
int calcTrg2PE(ObjectTask *unit, int trgFlags)
{
    if ((trgFlags & 0xC0) == 0x40 || (trgFlags & 8) != 0) {
        if ((((CalcActorRecord *)unit->work)->flags & 0x40) != 0) {
            return 1;
        }
        return 0;
    }
    if ((trgFlags & 0xC0) == 0x80) {
        if ((((CalcActorRecord *)unit->work)->flags & 0x40) == 0) {
            return 1;
        }
        return 0;
    }
    return 2;
}

/* calcStatIdx2Bit/calcStatReset: calcStatTurn's own callees, defined later
 * in this TU (calcStatIdx2Bit below) or still asm (calcStatReset). */
extern int calcStatIdx2Bit(int statIdx);
extern void calcStatReset(ObjectTask *unit, int category, int mask, int unused);

void calcStatTurn(ObjectTask *unit)
{
    CalcUnitParam *param;
    int category;
    int statIdx;
    unsigned char remaining;

    param = calcUPGet(unit);
    for (category = 0; category < 8; category++) {
        for (statIdx = 0; statIdx < 16; statIdx++) {
            if (param->statActiveMask[category] & calcStatIdx2Bit(statIdx)) {
                remaining = param->statTurnCount[category][statIdx];
                if (remaining != 0xFF) {
                    remaining--;
                    if (remaining == 0) {
                        calcStatReset(unit, category, calcStatIdx2Bit(statIdx), 0);
                    }
                    param->statTurnCount[category][statIdx] = remaining;
                }
            }
        }
    }
}

int calcStatProtectGet(ObjectTask *unit, int group, int mask)
{
    return calcUPGet(unit)->statProtect[group] & mask;
}

void calcStatProtectSet(ObjectTask *unit, int group, int mask)
{
    calcUPGet(unit)->statProtect[group] |= mask;
}

int calcStatGet(ObjectTask *unit, int category, int flag) {
    int res;

    if ((category == 3 && (flag & 1)) || (category == 6 && (flag & 0x800))) {
        ObjectTask **table;
        int count = unitTblGet(0, &table);
        int i;

        res = 0;
        for (i = 0; i < count; i++) {
            ObjectTask *u = table[i];

            if (u == 0) {
                continue;
            }
            res = calcUPGet(u)->statActiveMask[category] & flag;
            if (res != 0) {
                break;
            }
        }
    } else {
        CalcUnitParam *up;

        res = calcUPGet(unit)->statActiveMask[category] & flag;
        up = calcUPGet(unit);
        res |= *(u16 *)(up->unmodeled_bc + category * 2) & flag;
    }
    return res;
}

int calcStatGetNorm(ObjectTask *unit, int category, int flag) {
    int res;

    if ((category == 3 && (flag & 1)) || (category == 6 && (flag & 0x800))) {
        ObjectTask **table[1]; /* not `&x`: gcc 2.96 leaves an ADDRESSOF mem's alias set uninitialized (layout-dependent code) */
        int count = unitTblGet(0, table);
        int i;

        res = 0;
        for (i = 0; i < count; i++) {
            ObjectTask *u = table[0][i];

            if (u == 0) {
                continue;
            }
            res = calcUPGet(u)->statActiveMask[category] & flag;
            if (res != 0) {
                break;
            }
        }
    } else {
        res = calcUPGet(unit)->statActiveMask[category] & flag;
    }
    return res;
}

int calcStatSetChk(ObjectTask *unit, unsigned int group, int mask, int force)
{
    unsigned short flags;

    flags = calcUPGet(unit)->flags;
    if (flags & 0x1000) {
        if (group < 4) {
            return 0;
        }
        if (!(flags & 8) && group == 5) {
            return 0;
        }
    } else if (group - 4 < 3) {
        return 0;
    }
    if (force != 0) {
        return 1;
    }
    if (calcStatProtectGet(unit, group, mask) != 0) {
        return 0;
    }
    if (calcStatGet(unit, 2, 0x2000) != 0 && group != 7) {
        return 0;
    }
    return 1;
}

int calcStatBit2Idx(int mask);
int calcStatDefTurnGet(ObjectTask *unit, int group, int mask);

extern int xsg_cheat_no_ailments(void);         /* port/runtime/cheats.c */

int calcStatSet(ObjectTask *unit, int group, int mask, int force)
{
    CalcUnitParam *up;
    int idx;
    int turn;
    int o1;
    int o2;
    int ret;
    u8 *hs;

    /* the groups the HUD counts as bad (hud.c stats: 2, 3 and 6 are good, 7 the game's own) */
    if (!force && (group == 0 || group == 1 || group == 4 || group == 5) && !(*(unsigned *)unit->work & 0x40)
        && xsg_cheat_no_ailments())
        return 0;
    up = calcUPGet(unit);
    ret = calcStatSetChk(unit, group, mask, force);
    if (ret == 0) {
        return ret;
    }
    {
        if (force == 0) {
            hs = (u8 *)up + 0xC;
            o1 = group * 2 + 0xA0;
            *(u16 *)(hs + o1) |= mask;
            idx = calcStatBit2Idx(mask);
            turn = calcStatDefTurnGet(unit, group, mask);
            if (turn != 0xFF && calcStatGet(unit, 3, 0x100) != 0) {
                turn *= 2;
                calcStatReset(unit, 3, 0x100, 0);
            }
            o2 = group * 16;
            *((signed char *)((char *)(idx + o2) + (int)hs) + 0xC0) = turn;
        } else {
            if (group == 2 && (mask & 0x100)) {
                if (calcStatGet(unit, 2, 0x100) != 0) {
                    mask = (mask & ~0x100) | 0x80;
                }
            }
            *(u16 *)((u8 *)up + 0xBC + group * 2) |= mask;
        }
        switch (group) {
        case 0:
            if (mask & 0x1000) {
                calcStatReset(unit, 2, 0x100, force);
                calcStatReset(unit, 2, 0x80, force);
            }
            if (mask & 0x400) {
                calcStatReset(unit, 2, 0x40, force);
            }
            if (mask & 0x200) {
                calcStatReset(unit, 2, 0x20, force);
            }
            if (mask & 0x40) {
                calcStatReset(unit, 2, 0x10, force);
            }
            break;
        case 2:
            if (mask & 0x100) {
                calcStatReset(unit, 0, 0x1000, force);
                calcStatReset(unit, 2, 0x80, force);
            }
            if (mask & 0x80) {
                calcStatReset(unit, 0, 0x1000, force);
                calcStatReset(unit, 2, 0x100, force);
            }
            if (mask & 0x40) {
                calcStatReset(unit, 0, 0x400, force);
            }
            if (mask & 0x20) {
                calcStatReset(unit, 0, 0x200, force);
            }
            if (mask & 0x1000) {
                calcStatReset(unit, 2, 0x400, force);
            }
            if (mask & 0x800) {
                calcStatReset(unit, 2, 0x200, force);
            }
            if (mask & 0x400) {
                calcStatReset(unit, 2, 0x1000, force);
                calcStatReset(unit, 2, 0x200, force);
            }
            if (mask & 0x200) {
                calcStatReset(unit, 2, 0x800, force);
                calcStatReset(unit, 2, 0x400, force);
            }
            if (mask & 0x10) {
                calcStatReset(unit, 0, 0x40, force);
            }
            break;
        case 1:
            if (mask & 0x10) {
                calcStatReset(unit, 3, 0x200, force);
            }
            break;
        case 3:
            if (mask & 0x4000) {
                calcStatReset(unit, 3, 0x2000, force);
                calcStatReset(unit, 3, 0x1000, force);
            }
            if (mask & 0x2000) {
                calcStatReset(unit, 3, 0x4000, force);
                calcStatReset(unit, 3, 0x1000, force);
            }
            if (mask & 0x1000) {
                calcStatReset(unit, 3, 0x4000, force);
                calcStatReset(unit, 3, 0x2000, force);
            }
            if (mask & 0x200) {
                calcStatReset(unit, 1, 0x10, force);
            }
            if (mask & 0x20) {
                calcStatReset(unit, 3, 0x10, force);
            }
            if (mask & 0x10) {
                calcStatReset(unit, 3, 0x20, force);
            }
            if (mask & 0x8) {
                calcStatReset(unit, 3, 0x4, force);
            }
            if (mask & 0x4) {
                calcStatReset(unit, 3, 0x8, force);
            }
            break;
        case 7:
            if (mask & 0x2) {
                calcStatReset(unit, 7, 0x1, force);
            }
            if (mask & 0x1) {
                calcStatReset(unit, 7, 0x2, force);
            }
            break;
        }
    }
    return 1;
}

void calcStatReset(ObjectTask *unit, int category, int mask, int unused)
{
    CalcUnitParam *up = calcUPGet(unit);

    if (unused == 0) {
        up->statActiveMask[category] &= ~mask;
        up->statTurnCount[category][calcStatBit2Idx(mask)] = 0;
    } else {
        *(u16 *)(up->unmodeled_bc + category * 2) &= ~mask;
    }
}

extern signed char turn_1[8][16];

int calcStatDefTurnGet(ObjectTask *unit, int category, int mask)
{
    int turn;
    int idx;

    idx = calcStatBit2Idx(mask);
    turn = turn_1[category][idx];
    if (category == 7 && (mask & 3)) {
        turn += (short)calcUPGet(unit)->currentHp < *(short *)calcUPGet(unit) / 2;
        turn += (short)calcUPGet(unit)->currentHp < *(short *)calcUPGet(unit) / 4;
    }
    return turn;
}

/*
 * The inverse of calcStatIdx2Bit below: the index of statBit's lowest set bit
 * among the 16 status bits calcStatSet, calcStatReset and calcStatDefTurnGet
 * index with it, or 16 when statBit holds none of them.
 */
int calcStatBit2Idx(int statBit)
{
    int statIdx;
    int mask;

    mask = 1;
    for (statIdx = 0; statIdx < 16; statIdx++) {
        if (statBit & mask) {
            break;
        }
        mask <<= 1;
    }
    return statIdx;
}

int calcStatIdx2Bit(int statIdx)
{
    return 1 << statIdx;
}

void calcStatReset(ObjectTask *unit, int category, int mask, int unused);

void calcStatResetCha(ObjectTask *unit) {
    calcStatReset(unit, 0, 0x7FFF, 0);
    calcStatReset(unit, 1, 0x7FFF, 0);
    calcStatReset(unit, 2, 0x7FFF, 0);
    calcStatReset(unit, 3, 0x7FFF, 0);
}

void calcStatResetAll(ObjectTask *unit) {
    calcStatReset(unit, 0, 0x7FFF, 0);
    calcStatReset(unit, 1, 0x7FFF, 0);
    calcStatReset(unit, 2, 0x7FFF, 0);
    calcStatReset(unit, 3, 0x7FFF, 0);
    calcStatReset(unit, 4, 0x7FFF, 0);
    calcStatReset(unit, 5, 0x7FFF, 0);
    calcStatReset(unit, 6, 0x7FFF, 0);
}

typedef struct {
  int exp, tp, ep, sp, money;
  int grp[8];
  int item[8];
  int num;
} CalcMonsGain;
extern CalcMonsGain *monsGainPtrGet(void);
extern int calcLvUp(int cid, int exp, char *res);
extern int dataBoxInc(int category, int id);
extern int dataMoneyBoxInc(int amount);
void calcResultSub(ObjectTask *unit, int *gain, int div, int *out);
extern void xsg_rewards_scaled(int *gain);      /* [game] difficulty */
extern void xsg_cheat_rewards(int *gain);       /* port/runtime/cheats.c: the multipliers, after the difficulty */

int calcResult(int *out)
{
  CalcScratchUnit fakeUnit;
  CalcScratchActor fakeActor;
  int party[8];
  int gain[24];
  int tmp[15];
  CalcScratchActor fakeActor2;
  CalcScratchUnit fakeUnit2;
  ObjectTask **table;
  int alive;
  CalcMonsGain *g;
  int count;
  int i;
  int found;
  int n;
  int id;
  int j;
  ObjectTask *t;
  CalcUnitParam *up;
  CalcCharParaData *org;
  short cid;
  signed char lv;
  short hp;
  short ep;
  g = monsGainPtrGet();
  xsg_rewards_scaled(&g->exp);    /* the results screen shows the same record */
  xsg_cheat_rewards(&g->exp);
  count = unitTblGet(0, &table);
  alive = 0;
  for (i = 0; i < count; i++)
  {
    if ((table[i] != 0) && (!((*((int *) table[i]->work)) & 0x80)))
    {
      alive++;
    }
  }

  for (i = 0; i < g->num; i++)
  {
    dataBoxInc(g->grp[i], g->item[i]);
  }

  dataMoneyBoxInc(g->money);
  for (i = 0; i < count; i++)
  {
    t = table[i];
    if ((t != 0) && (!((*((int *) t->work)) & 0x80)))
    {
      if (calcUPGet(t)->flags & 0x40)
      {
        up = calcUPGet(table[i])->linkedUnit;
        fakeUnit.task.work = &fakeActor;
        fakeActor.actor.up = up;
        t = &fakeUnit.task;
      }
      else
      {
        up = calcUPGet(table[i]);
        t = table[i];
      }
      cid = up->charaId;
      calcResultSub(t, (int *) g, alive, out);
      org = dataUnitOrgGet(cid);
      lv = ((signed char *) org)[0x14];
      out[0] = cid;
      hp = org->maxHp;
      ep = org->maxEp;
      if (calcLvUp(cid, out[1], out))
      {
        out[5] = ((signed char *) org)[0x14] - lv;
        out[6] = org->maxHp - hp;
        out[7] = org->maxEp - ep;
        printf("Lv UP! (ID=%d) %d\n", cid, ((signed char *) org)[0x14]);
      }
      out = out + 15;
    }
  }

  __builtin_memcpy(gain, g, 0x58);
  gain[1] = 0;
  gain[2] = 0;
  gain[3] = 0;
  gain[0] = (gain[0] / 4) * 3;
  n = PartyAllPartyGet(party, 2);
  for (j = 0; j < n; j++)
  {
    id = party[j];
    found = 0;
    for (i = 0; i < count; i++)
    {
      if (table[i] != 0)
      {
        if ((id == calcUPGet(table[i])->charaId) || ((calcUPGet(table[i])->flags & 0x40) && (id == calcUPGet(table[i])->linkedUnit->charaId)))
        {
          found = 1;
          break;
        }
      }
    }

    if (found != 1)
    {
      fakeActor2.actor.up = (CalcUnitParam *) dataUnitOrgGet(id);
      fakeUnit2.task.work = &fakeActor2;
      memset(tmp, 0, 0x3C);
      calcResultSub(&fakeUnit2.task, gain, alive, tmp);
      if (calcLvUp(id, tmp[1], tmp))
      {
        printf("Alt Lv UP! (ID=%d) %d\n", id, ((signed char *) calcUPGet(&fakeUnit2.task))[0x14]);
      }
    }
  }

  return alive;
}

typedef struct CalcResPl {
    int exp;        /* +0x00 */
    int pad4[2];
    int ep;         /* +0x0C */
    int sp;         /* +0x10 */
    int tp;         /* +0x14 */
} CalcResPl;

void calcResultSub(ObjectTask *unit, int *gain, int div, int *out)
{
    CalcResPl *pl;
    int v;
    int pct;

    pl = (CalcResPl *)dataPlChaGet(calcUPGet(unit)->charaId);

    v = gain[0] / div;
    pct = calcSkill(unit, 0x1000, 0x4000);
    if (pct > 0) {
        v += v * pct / 100;
    }
    pl->exp += v;
    if (pl->exp > 9999999) {
        pl->exp = 9999999;
    }
    out[1] = v;

    v = gain[1] / div;
    pct = calcSkill(unit, 0x1000, 0x2000);
    if (pct > 0) {
        v += v * pct / 100;
    }
    pl->ep += v;
    if (pl->ep > 9999) {
        pl->ep = 9999;
    }
    out[2] = v;

    v = gain[2] / div;
    pct = calcSkill(unit, 0x1000, 0x1000);
    if (pct > 0) {
        v += v * pct / 100;
    }
    pl->sp += v;
    if (pl->sp > 9999) {
        pl->sp = 9999;
    }
    out[3] = v;

    v = gain[3] / div;
    pct = calcSkill(unit, 0x1000, 0x800);
    if (pct > 0) {
        v += v * pct / 100;
    }
    pl->tp += v;
    if (pl->tp > 9999) {
        pl->tp = 9999;
    }
    out[4] = v;
}

typedef struct { int v; } __attribute__((packed)) CalcExpEnt;
typedef struct { unsigned short id; unsigned short lv; } CalcSpecEnt;
extern CalcExpEnt *dataExpTblGet(int cid);
extern unsigned short *dataSpecTblGet(int cid);
extern char *dataParaTblGet(int cid);
extern short dataSpecLearnGet(int cid, int id);
extern void dataSpecLearnSet(int cid, int id);

int calcLvUp(int cid, int exp, char *res)
{
    char *pl;
    CalcCharParaData *org;
    int i;
    unsigned short *spec;
    char *para;
    char *base;
    unsigned short id;
    short *p;
    int old;
    int v;
    int d;
    int off;
    int *cnt;
    int n;
    int nv;

    pl = dataPlChaGet(cid);
    org = dataUnitOrgGet(cid);
    if ((signed char)org->unmodeled_04[0x10] >= 99) return 0;
    if ((*(int *)(pl + 4) -= exp) > 0) goto ret0;
    while ((signed char)org->unmodeled_04[0x10] < 99) {
        org->unmodeled_04[0x10]++;
        *(int *)(pl + 4) += dataExpTblGet(cid)[(signed char)org->unmodeled_04[0x10]].v;
        spec = dataSpecTblGet(cid) + 1;
        for (i = 0; i < 8; i++, spec += 2) {
            id = spec[-1];
            if (id != 0 && dataSpecLearnGet(cid, id) == 0 && spec[0] != 0
                && (signed char)org->unmodeled_04[0x10] >= spec[0]) {
                dataSpecLearnSet(cid, id);
                cnt = (int *)(res + 0x38);
                n = *cnt;
                ((int *)(res + 0x20))[n] = id;
                *cnt = n + 1;
                printf("** Spec Learn: (%d) %d\n", cid, id);
            }
        }
        para = dataParaTblGet(cid);
        base = pl + 8;
        for (i = 0; i < 8; i++) {
            off = i * 2 + 0x10;
            nv = *(unsigned short *)(para + off);
            old = *(short *)(base + off);
            v = ((nv - old) * 100 / (100 - (signed char)org->unmodeled_04[0x10]) + 25) / 50 + old;
            *(short *)(base + off) = v;
            d = v - old;
            switch (i) {
            case 0: if ((short)(*(u16 *)&org->unmodeled_04[0] += d) >= 1000) *(u16 *)&org->unmodeled_04[0] = 999; break;
            case 1: if ((short)(*(u16 *)&org->unmodeled_04[2] += d) >= 1000) *(u16 *)&org->unmodeled_04[2] = 999; break;
            case 2: if ((short)(*(u16 *)&org->unmodeled_04[4] += d) >= 1000) *(u16 *)&org->unmodeled_04[4] = 999; break;
            case 3: if ((short)(*(u16 *)&org->unmodeled_04[6] += d) >= 1000) *(u16 *)&org->unmodeled_04[6] = 999; break;
            case 4: if ((signed char)(org->unmodeled_04[8] += d) >= 100) org->unmodeled_04[8] = 99; break;
            case 5: if ((signed char)(org->unmodeled_04[9] += d) >= 100) org->unmodeled_04[9] = 99; break;
            case 6: if ((org->maxHp += d) >= 10000) org->maxHp = 9999; break;
            case 7: if ((org->maxEp += d) >= 100) org->maxEp = 99; break;
            }
        }
        if (*(int *)(pl + 4) > 0) return 1;
    }
    return 1;
ret0:
    return 0;
}

/*
 * entryPhase40 (src/ov01/entry_first_init.c) calls this as a bare statement
 * and never reads a result, but the original ends with a real jal to
 * calcPartyStat plus its own separate epilogue rather than a tail jump into
 * it, which this int return type (left unset) reproduces.
 */
int calcCfEncount(int flags)
{
    if (flags & 1)
    {
        calcPartyStat(0, 0);
        menuTimeSet(1);
    }
    if (flags & 2)
    {
        calcPartyStat(0, 0);
        calcPartyStat(0, 1);
    }
}

void calcPartyStat(int type, int mode)
{
    ObjectTask **table;
    ObjectTask *u;
    int count;
    int i = 0;

    count = unitTblGet(type, &table);
    if (count > 0) {
        do {
            u = table[i];
            i++;
            if (u != 0) {
                switch (mode) {
                case 0:
                    calcUPGet(u)->waitCount = 0;
                    break;
                case 1:
                    calcUPGet(u)->unmodeled_3a[2]++;
                    break;
                }
            }
        } while (i < count);
    }
}

int calcEtherDisableGet(ObjectTask *unit, int bit)
{
    u16 mask;

    mask = 1 << bit;
    return calcUPGet(unit)->etherDisableFlags & mask;
}

void calcEtherDisableSet(ObjectTask *unit, int bit)
{
    CalcUnitParam *param;
    u16 mask;

    mask = 1 << bit;
    param = calcUPGet(unit);
    param->etherDisableFlags |= mask;
}

int rnd(int max)
{
    return xglSRand() % (max + 1);
}

void calcSplineInit(CalcSpline *spline, int start, int end, int duration)
{
    spline->start = start;
    spline->end = end;
    spline->duration = (float) duration;
    spline->midpoint = 0.5f;
    spline->frame = 0;
}

struct CalcLinerVec;
struct CalcHermiteList;
void calcLinerSub(float t, struct CalcLinerVec **list, float *out, int idx);
void calcBezierSub(float t, struct CalcLinerVec **list, float *out, int idx);
void calcSplineSub(float t, CalcSpline *spline, float *out, int idx);
void calcHermiteSub(float t, struct CalcHermiteList *list, float *out, int idx);

int calcSpline(CalcSpline *spline, float *out, int type)
{
    float frame;
    float step;
    int idx;
    float *p;

    switch (type) {
    case 2:
        frame = (float)spline->frame;
        calcBezierSub(1.0f / (spline->duration - 1.0f) * frame, (struct CalcLinerVec **)spline, out, 0);
        break;
    case 1:
        frame = (float)spline->frame;
        step = (spline->duration - 1.0f) / (float)(spline->end - 3);
        idx = (int)(frame / step);
        calcSplineSub(1.0f / step * (frame - (float)idx * step), spline, out, idx);
        break;
    case 3:
        frame = (float)spline->frame;
        step = (spline->duration - 1.0f) / (float)(spline->end - 1);
        idx = (int)(frame / step);
        calcHermiteSub(1.0f / step * (frame - (float)idx * step), (struct CalcHermiteList *)spline, out, idx);
        break;
    case 0:
    default:
        frame = (float)spline->frame;
        step = (spline->duration - 1.0f) / (float)(spline->end - 1);
        idx = (int)(frame / step);
        calcLinerSub(1.0f / step * (frame - (float)idx * step), (struct CalcLinerVec **)spline, out, idx);
        break;
    }
    if (spline->duration <= frame) {
        idx = spline->end - 1;
        p = (float *)((idx << 4) + spline->start);
        out[0] = p[0];
        out[1] = p[1];
        out[2] = p[2];
        return 1;
    }
    frame += 1.0f;
    spline->frame = frame;
    return 0;
}

typedef struct CalcLinerVec {
    float x, y, z, w;
} CalcLinerVec;

void calcLinerSub(float t, CalcLinerVec **list, float *out, int idx)
{
    CalcLinerVec s[2];

    s[0] = (*list)[idx];
    s[1] = (*list)[idx + 1];
    out[0] = s[0].x + (s[1].x - s[0].x) * t;
    out[1] = s[0].y + (s[1].y - s[0].y) * t;
    out[2] = s[0].z + (s[1].z - s[0].z) * t;
}

void calcBezierSub(float t, CalcLinerVec **list, float *out, int idx)
{
    CalcLinerVec s[4];
    float u, uu, t3;
    float a, b, c, d;

    s[0] = (*list)[idx];
    s[1] = (*list)[idx + 1];
    s[2] = (*list)[idx + 2];
    s[3] = (*list)[idx + 3];
    u = 1.0f - t;
    t3 = t * 3.0f;
    uu = u * u;
    a = uu * u;
    b = t3 * uu;
    c = t3 * t * u;
    d = t * t * t;
    out[0] = a * s[0].x + b * s[1].x + c * s[2].x + d * s[3].x;
    out[1] = a * s[0].y + b * s[1].y + c * s[2].y + d * s[3].y;
    out[2] = a * s[0].z + b * s[1].z + c * s[2].z + d * s[3].z;
}

void calcSplineSub(float t, CalcSpline *spline, float *out, int idx)
{
    CalcLinerVec s[4];
    float tt, ttt, tt3, t3;
    float a, b, c, d;

    tt = t * t;
    tt3 = tt * 3.0f;
    t3 = t * 3.0f;
    ttt = tt * t;
    s[0] = (*(CalcLinerVec **)spline)[idx];
    s[1] = (*(CalcLinerVec **)spline)[idx + 1];
    s[2] = (*(CalcLinerVec **)spline)[idx + 2];
    s[3] = (*(CalcLinerVec **)spline)[idx + 3];
    a = ((tt3 - ttt) - t3 + 1.0f) / 6.0;
    b = (ttt * 3.0f - tt * 6.0f + 4.0f) / 6.0;
    c = (ttt * -3.0f + tt3 + t3 + 1.0f) / 6.0;
    d = ttt / 6.0;
    out[0] = a * s[0].x + b * s[1].x + c * s[2].x + d * s[3].x;
    out[1] = a * s[0].y + b * s[1].y + c * s[2].y + d * s[3].y;
    out[2] = a * s[0].z + b * s[1].z + c * s[2].z + d * s[3].z;
}

typedef struct CalcHermiteList {
    CalcLinerVec *pts;
    int count;
    int pad8;
    float tension;
} CalcHermiteList;

void calcHermiteSub(float t, CalcHermiteList *list, float *out, int idx)
{
    CalcLinerVec s[4];
    float tt, ttt;
    float a, b, c, d;
    CalcLinerVec *v;
    int i, prev, next;

    tt = t * t;
    ttt = tt * t;
    s[0] = list->pts[idx];
    s[1] = list->pts[idx + 1];
    v = &s[2];
    d = ttt - tt;
    b = ttt * -2.0f + tt * 3.0f;
    c = (ttt - 2.0f * tt) + t;
    a = (2.0f * ttt - tt * 3.0f) + 1.0f;
    for (i = 1; i >= 0; i--) {
        if (idx == 0) {
            prev = 0;
            next = 1;
        } else if (idx >= list->count - 1) {
            prev = idx - 1;
            next = idx;
        } else {
            prev = idx - 1;
            next = idx + 1;
        }
        v->x = list->tension * (list->pts[next].x - list->pts[prev].x);
        v->y = list->tension * (list->pts[next].y - list->pts[prev].y);
        v->z = list->tension * (list->pts[next].z - list->pts[prev].z);
        idx++;
        v = &s[3];
    }
    out[0] = a * s[0].x + b * s[1].x + c * s[2].x + d * s[3].x;
    out[1] = a * s[0].y + b * s[1].y + c * s[2].y + d * s[3].y;
    out[2] = a * s[0].z + b * s[1].z + c * s[2].z + d * s[3].z;
}

void calcNormal(float *v)
{
    float r;

    r = 1.0f / __builtin_sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (r == 0.0f) {
        v[0] = 0.0f;
        v[1] = 0.0f;
        v[2] = 0.0f;
    } else {
        v[0] = v[0] * r;
        v[1] = v[1] * r;
        v[2] = v[2] * r;
    }
}
