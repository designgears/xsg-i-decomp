/*
 * [game] auto_battle: the party fights by itself.  L3 (keyboard 1), or a click on its button in the fight, switches it
 * on; any other button, key or click switches it off, and that press is not passed on to the game, but for one that
 * turns a page of the battle's messages.  Those turn by themselves while it plays, as with [game] text_auto (hud.c).
 *
 * It goes the player's way through the game's own input (src/ov01/battle_init.c): manInput's states and keyCmdGet's
 * buttons, so the attacks, combinations and Ether cost and do what they do when pressed; Boost as R1 with the member's
 * button (battleCtrlBoostPl).  Each turn:
 *   - an ally is healed with an Ether the unit knows and can use now, else with a plain Med Kit, when under a third of
 *     its HP, or when the enemies' next blows could fell it (the hardest blow an ally took in this fight, else the
 *     enemies' plain attack by the game's formula, once for each enemy standing) and it is under three quarters;
 *   - otherwise the enemy that falls soonest is chosen, and the buttons that take the most off it within the turn's AP,
 *     no more than it has left: what each attack does is reckoned from the game's own data and formula (calc.c calcDmg,
 *     calcHitRate, calcCrit, calcSpec: weapon, power, defence, the chance to miss or graze, a weakness's critical hit,
 *     resistance), on the average of the dice;
 *   - with nothing to do, the turn ends, and its AP stays for the next one.
 * A Boost in stock is used as soon as the game takes one: the member acts after the one acting now and keeps its own place
 * in the round (actStockPick; only the fallen leave it, actStockRemove), so it is a turn more.  It goes to a member who
 * can heal an ally in danger, else to the one whose turn brings an enemy nearest its fall.
 * It presses one button at a time, once nothing is under way any more, as a calm player does.  The battle_speed's
 * faster pace (fight_pace.c) goes on while it plays.
 */
#include <stdint.h>
#include <string.h>

#include "xsg_mouse.h"
#include "xsg_play.h"
#include "xsg_rt.h"
#include "xsg_settings.h"

/* ov01's */
typedef struct ObjectTask ObjectTask;
typedef struct { const int (*rows)[2]; const int *pressed; } KeyGuide;
extern KeyGuide keyGuideTblChr[], keyGuideTblAgws[];
extern unsigned short PadData[];
extern int batCtrl[], fifoCmd, keyBuffIdx;
extern int unitTblGet(int side, ObjectTask ***table);
extern void *calcUPGet(ObjectTask *unit);
extern unsigned char *dataTecGet(int id), *dataEthGet(int id);
extern int keyCmdChk(ObjectTask *unit, ObjectTask *target, int cmd), keyCmdApGet(ObjectTask *unit, int cmd);
extern int keyCmd2tid(ObjectTask *unit, int cmd), calcAtrChg(ObjectTask *unit, int attribute);
extern int calcEthEnableChk(ObjectTask *unit, int id), menuCmdExecChk(ObjectTask *unit, int cmd);
extern int calcTgtUnitTbl(int unit, int flags, int out);
extern ObjectTask *tgtUnitGet(void);
extern void tgtUnitSet(ObjectTask *unit);
extern int fifoNumGet(void *fifo), busyUnitChk(int side), battleMsgEndChk(void), menuChk(void);
extern void menuCloseBat(void), menuCloseEth(void), menuCloseItm(void), camEventTurnStartSet(void);
extern int sndSysSePlay(int id);
extern int calcWpnAtkGet(ObjectTask *unit, int slot), calcPhyDefGet(ObjectTask *unit), calcMagDefGet(ObjectTask *unit);
extern int calcPowLevGet(ObjectTask *unit, int id), calcHitParaGet(ObjectTask *unit), calcBattleChk(ObjectTask *unit);
extern int calcSkill(ObjectTask *unit, int type, int level), calcBoostChk(ObjectTask *unit, int mode);
extern int keyCmd2wno(ObjectTask *unit, int cmd);
extern unsigned char *dataItmGet(int id);
extern int dataItmBoxChk(int id), calcItmEnableChk(int unit, int itm);
extern int *actStockGet(void);
extern ObjectTask *actUnitGet(void);

#define KEY 0x0200                      /* L3: the battle has no use for it */
#define SQUARE 0x0080
#define TRIANGLE 0x0010
#define CIRCLE 0x0020
#define CROSS 0x0040
#define R1 0x0008

/* the unit's parameters (CalcUnitParam) and flags */
#define UP_HP_MAX 0x00
#define UP_ATK 0x04
#define UP_DEF 0x06
#define UP_MAG 0x08
#define UP_MDEF 0x0a
#define UP_EVA 0x0d
#define UP_WEAK 0x18
#define UP_GUARD 0x1a                   /* the attributes it resists (calcSpec) */
#define UP_FLAGS 0x1c
#define UP_HP 0x34
#define UP_AP 0x3a
#define UP_NORMAL 0x76                  /* its plain attacks' techniques */
#define UP_ETHERS 0x8e                  /* the Ethers it knows, 12 */
#define UPF_AGWS 0x40
#define UNIT_ENEMY 0x40
#define UNIT_OUT 0x80
#define UNIT_GUARD 0x800                /* calcHitRate: every blow grazes it */

/* a technique (dataTecGet) */
#define TEC_FLAGS 0x02
#define TEC_JOB 0x04                    /* 0 a blow, 1 a heal, ... (calcHit) */
#define TEC_MAGIC 0x05                  /* calcDmg: 0 by attack and weapon, 1 by Ether */
#define TEC_KIND 0x08                   /* three bytes, against the three kinds of monster (calcCrit, calcSpec) */
#define TEC_ATTR 0x12
#define TECF_EP 0x40                    /* it takes EP, not HP */
#define TECF_BY_HIT 0x80                /* by the hit rate, not the attack */
#define TECF_SURE 0x200                 /* never misses */
#define TECF_NO_MISS 0x400

/* manInput's work (MIWork) and its states (ManSelectState) */
enum { W_STATE, W_CMD, W_SEL, W_PHASE, W_UNIT };
enum { ROOT = 0, KEY_PICKED = 1, BAT_MENU = 3, COMMAND_DONE = 4, ETH_MENU = 6, ETH_TARGET = 7, ITM_MENU = 9,
       ITM_TARGET = 0xA, ITM_TARGET_WIDE = 0xB, AGWS_POS = 0xD, MOVE_POS = 0xE, ATTACK_TARGET = 0xF };
enum { CMD_ETHER = 0x14, CMD_ITEM = 0x15, CMD_END = 0x1a, CMD_MENU = 0x1c };
enum { ICON_SQUARE = 1, ICON_TRIANGLE = 2, ICON_CROSS = 3, ICON_CIRCLE = 4 };

#define CALM 12                         /* vblanks with nothing under way before the next button */
#define LOW_HP 33                       /* percent: an ally this low is healed first */
#define SAFE_HP 75                      /* percent: an ally this high is not healed for what may come */
#define TURN_AP 4                       /* calc.c calcTurnStart */
#define ITM_TARGETS 0x08                /* an item's targets (dataItmGet: calcItmEnableChk) */
#define ITM_DOES 0x0c                   /* what it does: 1 HP back (calcUseItem) */

/* The items it may use, when no Ether heals: the plain Med Kits, sold in every shop; the rarer ones stay the player's */
static const int kits[] = {1, 2};       /* Med Kit, Med Kit S */

static int on;
static unsigned seen;                   /* the last vblank a fight read the pad */
static unsigned frame;                  /* the vblank the state below is of */
static unsigned short eaten;            /* the buttons that switched it off: kept from the game until let go */
static unsigned calm_since;
static int *work;                       /* manInput's, of the unit choosing now */
static int worst;                       /* the hardest blow an ally took from an enemy in this fight */
static ObjectTask *watched[4];          /* the party, and its HP at the last look */
static int watched_hp[4];
static unsigned short boost_keys;       /* R1 and the member's button, for the vblank the Boost is pressed in */

static int s16at(const void *p, int off)
{
    short v;
    memcpy(&v, (const char *)p + off, 2);
    return v;
}
static unsigned u16at(const void *p, int off) { return (unsigned)(unsigned short)s16at(p, off); }
static unsigned flags_of(ObjectTask *u)
{
    unsigned f;
    memcpy(&f, *(void **)((char *)u + 0x10), sizeof f);
    return f;
}
static int standing(ObjectTask *u) { return u && !(flags_of(u) & UNIT_OUT) && s16at(calcUPGet(u), UP_HP) > 0; }

int xsg_auto_fight_can(void) { return xsg_cfg_on("game.auto_battle") && xsg_fight_on(); }
int xsg_auto_fight_on(void) { return on; }

static void watch(void), boost(void);

/* Once a vblank, on the first read of the pad: the button, and what stops it */
static void update(void)
{
    const XsgMouse *m = xsg_mouse();
    const unsigned short held = PadData[0x18], pressed = PadData[0x19] & ~xsg_mouse_tapping();   /* (a page turned for it) */
    const int click = m->active && (m->pressed & (XSG_MB_LEFT | XSG_MB_RIGHT)) && !(m->ui_kind == XSG_UI_PROMPT && m->ui_index == KEY);

    frame = xsg_frame;
    boost_keys = 0;
    if (xsg_frame - seen > 30) {        /* another fight */
        on = 0;
        worst = 0;
        memset(watched, 0, sizeof watched);
    }
    seen = xsg_frame;
    eaten &= held;
    if (!xsg_auto_fight_can()) {
        on = 0;
        return;
    }
    if (pressed & KEY) {
        on = !on;
        calm_since = 0;
        eaten |= KEY;
    } else if (on && (pressed || click)) {
        on = 0;
        if (battleMsgEndChk())          /* a page that is open turns with it */
            eaten |= pressed;
        if (click) {
            xsg_mouse_claim(XSG_MB_LEFT);
            xsg_mouse_claim(XSG_MB_RIGHT);
        }
    }
    if (on) {
        watch();
        boost();
    }
}

/* data_unit_org_get.c dataPadRead: which 0 held, 1 pressed, 2 repeating */
unsigned short xsg_auto_pad(int which, unsigned short r)
{
    if (frame != xsg_frame)
        update();
    r &= (unsigned short)~eaten;
    if (which == 0)
        return r | (boost_keys & R1);
    return which == 1 ? r | (boost_keys & ~R1) : r;
}

/* Nothing is under way and nothing is to be read: the next button, after a moment */
static int calm(void)
{
    if (!battleMsgEndChk() || menuChk() || batCtrl[1] != 1 || fifoNumGet(&fifoCmd) || busyUnitChk(2)) {
        calm_since = 0;
        return 0;
    }
    if (!calm_since)
        calm_since = xsg_frame ? xsg_frame : 1;
    return xsg_frame - calm_since >= CALM;
}

static const KeyGuide *guide(ObjectTask *u, int phase)
{
    return u16at(calcUPGet(u), UP_FLAGS) & UPF_AGWS ? &keyGuideTblAgws[phase] : &keyGuideTblChr[phase];
}

static int clamp100(int v) { return v < 0 ? 0 : v > 100 ? 100 : v; }

/* The target's kind of monster against the technique's byte for it (calcCrit, calcSpec) */
static int against(const unsigned char *tec, unsigned tflags, int what)
{
    return ((tflags & 0x4000) && tec[TEC_KIND] == what) || ((tflags & 0x2000) && tec[TEC_KIND + 1] == what) ||
           ((tflags & 0x1000) && tec[TEC_KIND + 2] == what);
}

/* What an attack takes off its target's HP on the average, in sixteenths: calc.c calcHit, calcHitRate, calcDmg,
   calcCrit and calcSpec with the mean of their dice.  The statuses that shift attack and defence by a quarter are left
   out; an attack the target drinks counts as nothing. */
static int expect(ObjectTask *u, ObjectTask *t, int tid, int wno)
{
    const unsigned char *tec = (const unsigned char *)dataTecGet(tid), *a = calcUPGet(u), *d = calcUPGet(t);
    const unsigned flags = u16at(tec, TEC_FLAGS), tflags = u16at(d, UP_FLAGS), attr = calcAtrChg(u, (int)u16at(tec, TEC_ATTR));
    const unsigned weak = u16at(d, UP_WEAK) & attr, guard = u16at(d, UP_GUARD);
    int base, cut, miss = 0, graze = 0, crit = 10, mul = 3, rate;
    long long full, grazed;

    if (tid <= 0 || tec[TEC_JOB] != 0 || (flags & TECF_EP) || (tflags & 0x80) || s16at(d, UP_HP) <= 0)
        return 0;
    if (tec[TEC_MAGIC] == 0) {
        const int at = (flags & TECF_BY_HIT ? calcHitParaGet(u) : s16at(a, UP_ATK)) + calcWpnAtkGet(u, wno);
        base = at * 4 * calcPowLevGet(u, tid) / 20 - (s16at(d, UP_DEF) + calcPhyDefGet(t)) * 3;
        cut = attr & 2 ? 20 : 50;
    } else if (tec[TEC_MAGIC] == 1) {
        base = s16at(a, UP_MAG) * 5 * calcPowLevGet(u, tid) / 20 - (s16at(d, UP_MDEF) + calcMagDefGet(t)) * 4;
        cut = 20;
    } else {
        return 0;
    }
    if (base <= 0)
        return 0;
    base = base * 16 + (base / 10 + 1) * 8;            /* + rnd(base / 10 + 2) */
    if (flags_of(t) & UNIT_GUARD)
        graze = 100;
    else if (!(flags & TECF_SURE) && calcBattleChk(t)) {
        rate = calcHitParaGet(u) - ((const signed char *)d)[UP_EVA];
        miss = tflags & 1 || flags & TECF_NO_MISS ? 0 : clamp100(10 - rate);
        graze = tflags & 2 ? 0 : clamp100(15 - rate);
    }
    if (weak) {
        crit = 100;
        mul = (u16at(d, UP_WEAK) & 0x4000 ? 4 : 3) + !!(weak & 0x300) + !!(weak & 0xE0) + !!(weak & 0x1F);
    }
    if (against(tec, tflags, 4))
        crit += 50;
    crit = clamp100(crit + calcSkill(u, 0x4000, 0x8000));
    full = (long long)base * (200 + crit * (mul - 2)) / 200;
    grazed = (long long)base * (100 - cut) / 100;
    if (against(tec, tflags, 2))
        full /= 2, grazed /= 2;
    if (guard & attr & 0x1F) {
        if (guard & 0x4000)
            return 0;
        if (guard & 0x2000) {
            const int keep = guard & 0x800 ? 0 : guard & 0x400 ? 25 : guard & 0x200 ? 50 : guard & 0x100 ? 75 : 100;
            full = full * keep / 100, grazed = grazed * keep / 100;
        }
    }
    full -= full * clamp100(calcSkill(t, 0x2000, 0x8000) + calcSkill(t, 0x2000, (attr & 0x1F) << 8)) / 100;
    grazed -= grazed * clamp100(calcSkill(t, 0x2000, 0x8000) + calcSkill(t, 0x2000, (attr & 0x1F) << 8)) / 100;
    return (int)((full * (100 - graze) + grazed * graze) * (100 - miss) / 10000);
}

/* The best buttons from this phase on with the AP there is, as worth: what they take off the target, no more than the
   *left it has, less a little for the AP they cost.  *first: the first of them (an ICON_*), 0 none; *dealt: the HP. */
static int plan(ObjectTask *u, ObjectTask *target, int phase, int ap, int depth, int left, int *first, int *dealt)
{
    const KeyGuide *g = guide(u, phase);
    const int least = u16at(calcUPGet(u), UP_FLAGS) & UPF_AGWS ? 3 : 2;   /* keyCmdGet: with less the turn ends */
    int best = 0;

    *first = 0;
    *dealt = 0;
    if (depth > 3 || ap < least || left <= 0 || !g->rows)
        return 0;
    for (int i = 0; g->rows[i][0]; i++) {
        const int icon = g->rows[i][0], next = g->rows[i][1];
        int cost, got, worth, then, more;
        if (icon == ICON_CROSS || next == 0 || next == CMD_MENU || keyCmdChk(u, target, next) != 0)
            continue;
        cost = keyCmdApGet(u, next);
        if (cost > ap)
            continue;
        got = expect(u, target, keyCmd2tid(u, next), keyCmd2wno(u, next));
        got = got < left ? got : left;
        worth = got * 8 - cost + plan(u, target, next, ap - cost, depth + 1, left - got, &then, &more);
        if (worth > best) {
            best = worth;
            *first = icon;
            *dealt = got + more;
        }
    }
    return best;
}

/* The cheapest button the game takes from this phase on, an ICON_*; 0 none.  For when no button is foreseen to hurt: a
   blow still may (a critical hit, the one-hit cheat), and ending every turn would never end the fight. */
static int any_button(ObjectTask *u, ObjectTask *target, int phase, int ap)
{
    const KeyGuide *g = guide(u, phase);
    const int least = u16at(calcUPGet(u), UP_FLAGS) & UPF_AGWS ? 3 : 2;
    int icon = 0, cheapest = ap + 1;

    if (ap < least || !g->rows)
        return 0;
    for (int i = 0; g->rows[i][0]; i++) {
        const int next = g->rows[i][1];
        if (g->rows[i][0] == ICON_CROSS || next == 0 || next == CMD_MENU || keyCmdChk(u, target, next) != 0)
            continue;
        if (keyCmdApGet(u, next) < cheapest) {
            cheapest = keyCmdApGet(u, next);
            icon = g->rows[i][0];
        }
    }
    return icon;
}

static int ap_of(ObjectTask *u) { return ((const signed char *)calcUPGet(u))[UP_AP]; }
static int hp_of(ObjectTask *u) { return s16at(calcUPGet(u), UP_HP); }
static int next_ap(ObjectTask *u) { return ap_of(u) + TURN_AP < 6 ? ap_of(u) + TURN_AP : 6; }   /* calcAp: at most 6 */

/* How soon the enemy falls to this member's turn with this AP: one it fells first (the stronger the better), then
   the share of its HP it takes; -1 none it can hurt */
static int falls(ObjectTask *u, ObjectTask *enemy, int ap)
{
    const int left = hp_of(enemy) * 16;
    int first, dealt;

    plan(u, enemy, 0, ap, 1, left, &first, &dealt);
    if (!first || left <= 0)
        return -1;
    return dealt >= left ? 1000000 + left : (int)((long long)dealt * 1000 / left);
}

/* At the turn's start: the enemy that falls soonest, the weaker one of two; one it cannot hurt (-1) still beats none */
static void aim(ObjectTask *u, ObjectTask **target)
{
    ObjectTask **tbl, *best = 0;
    int best_worth = -2;
    const int n = unitTblGet(1, &tbl);

    for (int i = 0; i < n; i++) {
        int worth;
        if (!standing(tbl[i]))
            continue;
        worth = falls(u, tbl[i], ap_of(u));
        if (worth > best_worth || (worth == best_worth && hp_of(tbl[i]) < hp_of(best))) {
            best = tbl[i];
            best_worth = worth;
        }
    }
    if (best && best != *target) {
        tgtUnitSet(best);
        *target = best;
    }
}

/* What the enemies standing may do to an ally before it is healed again: each the hardest blow seen in this fight, or
   its plain attack by the formula with the dice's highest and a critical hit */
static int threat(ObjectTask *ally)
{
    ObjectTask **tbl;
    const int n = unitTblGet(1, &tbl);
    int sum = 0;

    for (int i = 0; i < n; i++) {
        int blow;
        if (!standing(tbl[i]))
            continue;
        blow = expect(tbl[i], ally, s16at(calcUPGet(tbl[i]), UP_NORMAL), -1) * 3 / 2 / 16;
        sum += blow > worst ? blow : worst;
    }
    return sum;
}

/* An ally that needs HP now: under LOW_HP, or under SAFE_HP with the enemies' next blows enough to fell it */
static int in_danger(ObjectTask *ally)
{
    const unsigned char *p = calcUPGet(ally);
    const int max = s16at(p, UP_HP_MAX), hp = s16at(p, UP_HP), pct = max > 0 ? hp * 100 / max : 100;

    return !(flags_of(ally) & UNIT_ENEMY) && standing(ally) && (pct < LOW_HP || (pct < SAFE_HP && hp <= threat(ally)));
}

/* The ally in danger lowest in HP among those a heal with these target flags reaches; 0 none */
static ObjectTask *neediest(ObjectTask *u, int targets)
{
    ObjectTask *reach[16], *ally = 0;
    const int n = calcTgtUnitTbl((int)(intptr_t)u, targets, (int)(intptr_t)reach);
    int low = 101;

    for (int k = 0; k < n && k < 16; k++) {
        const unsigned char *p = calcUPGet(reach[k]);
        const int max = s16at(p, UP_HP_MAX), pct = max > 0 ? s16at(p, UP_HP) * 100 / max : 100;
        if (pct < low && in_danger(reach[k])) {
            low = pct;
            ally = reach[k];
        }
    }
    return ally;
}

/* A Med Kit for an ally in danger, by a unit that has no Ether for it; 0 none.  ap: the AP the unit has for it. */
static int medkit(ObjectTask *u, int ap, ObjectTask **ally)
{
    if (u16at(calcUPGet(u), UP_FLAGS) & UPF_AGWS || ap < keyCmdApGet(u, CMD_ITEM) || !menuCmdExecChk(u, 2))
        return 0;
    for (unsigned i = 0; i < sizeof kits / sizeof kits[0]; i++) {
        const unsigned char *itm = dataItmGet(kits[i]);
        if (dataItmBoxChk(kits[i]) > 0 && (u16at(itm, ITM_DOES) & 1) && calcItmEnableChk((int)(intptr_t)u, kits[i]) &&
            (*ally = neediest(u, itm[ITM_TARGETS])) != 0)
            return kits[i];
    }
    return 0;
}

/* An Ether that heals HP, and the ally in danger lowest in HP it reaches; 0 none.  ap: the AP the unit has for it. */
static int healer(ObjectTask *u, int ap, ObjectTask **ally)
{
    const unsigned char *up = calcUPGet(u);

    if (u16at(up, UP_FLAGS) & UPF_AGWS || ap < keyCmdApGet(u, CMD_ETHER) || !menuCmdExecChk(u, 1))
        return 0;
    for (int i = 0; i < 12; i++) {
        const int eth = s16at(up, UP_ETHERS + 2 * i);
        const unsigned char *tec;
        if (eth <= 0 || !calcEthEnableChk(u, eth))
            continue;
        tec = (const unsigned char *)dataTecGet(s16at(dataEthGet(eth), 6));
        if (tec[TEC_JOB] != 1 || (u16at(tec, TEC_FLAGS) & TECF_EP))     /* calcHit: job 1 heals */
            continue;
        if ((*ally = neediest(u, tec[0])) != 0)
            return eth;
    }
    return 0;
}

/* Once a vblank: the hardest blow an ally took from one enemy's action */
static void watch(void)
{
    static ObjectTask *actor;
    ObjectTask **tbl, *now = actUnitGet();
    const int n = unitTblGet(0, &tbl);

    for (int i = 0; i < n && i < 4; i++) {
        if (!tbl[i] || tbl[i] != watched[i] || now != actor) {
            watched[i] = tbl[i];
            watched_hp[i] = tbl[i] ? hp_of(tbl[i]) : 0;
        } else if (now && (flags_of(now) & UNIT_ENEMY) && watched_hp[i] - hp_of(tbl[i]) > worst)
            worst = watched_hp[i] - hp_of(tbl[i]);
    }
    actor = now;
}

/* A member boosted in after the one acting now, by R1 and its button (battleCtrlBoostPl) */
static void boost(void)
{
    static const unsigned short button[3] = {SQUARE, TRIANGLE, CIRCLE};
    const int *st = actStockGet();      /* the round's four, then the two boosted in */
    ObjectTask **tbl, **foes, *ally, *pick = 0;
    int n, nfoes, best = -1, slot = -1;

    if (st[4] || st[5])                 /* one is boosted in already */
        return;
    n = unitTblGet(0, &tbl);
    nfoes = unitTblGet(1, &foes);
    for (int i = 0; i < n && i < 3; i++) {
        int worth = -1;
        if (!tbl[i] || !standing(tbl[i]) || !calcBoostChk(tbl[i], 1))
            continue;
        if (healer(tbl[i], next_ap(tbl[i]), &ally) || medkit(tbl[i], next_ap(tbl[i]), &ally))
            worth = 3000000;
        else
            for (int k = 0; k < nfoes; k++)
                if (standing(foes[k])) {
                    const int f = falls(tbl[i], foes[k], next_ap(tbl[i]));
                    worth = f > worth ? f : worth;
                }
        if (worth > best) {
            best = worth;
            pick = tbl[i];
            slot = i;
        }
    }
    if (pick && best > 0)
        boost_keys = R1 | button[slot];
}

/* battle_init.c battleCtrlMan, in place of manInput while it plays: the AP the command takes, or -1 for manInput to
   go on (it presses its buttons through keyCmdGet then) */
int xsg_auto_input(ObjectTask *u, int *wk, ObjectTask **target)
{
    ObjectTask *ally;
    int sel, cmd = CMD_ETHER;

    if (frame != xsg_frame)
        update();
    work = wk;
    if (!on)
        return -1;
    switch (wk[W_STATE]) {              /* a menu or a cursor the player had open: closed as Cross closes it */
    case BAT_MENU: menuCloseBat(); break;
    case ETH_MENU: menuCloseEth(); break;
    case ITM_MENU: menuCloseItm(); break;
    case ETH_TARGET: case ITM_TARGET: case ITM_TARGET_WIDE: case AGWS_POS: case MOVE_POS: case ATTACK_TARGET: break;
    default: goto choose;               /* the rest leads to these or ends by itself */
    }
    wk[W_STATE] = ROOT;
    camEventTurnStartSet();
    return -1;
choose:
    if (wk[W_STATE] != ROOT || keyBuffIdx > 0 || !calm())
        return -1;
    if ((sel = healer(u, ap_of(u), &ally)) != 0 || (cmd = CMD_ITEM, sel = medkit(u, ap_of(u), &ally)) != 0) {
        tgtUnitSet(ally);
        *target = ally;
        wk[W_STATE] = COMMAND_DONE;     /* as the target cursor of the Ether or item leaves it (manInput) */
        wk[W_CMD] = cmd;
        wk[W_SEL] = sel;
        wk[W_UNIT] = (int)(intptr_t)u;
        calm_since = 0;
        sndSysSePlay(1);
        return keyCmdApGet(u, cmd);
    }
    aim(u, target);
    return -1;
}

/* keyCmdGet: the button pressed now.  One the game turns down three times running ends the turn instead. */
unsigned short xsg_auto_key(ObjectTask *u, unsigned short key)
{
    static const unsigned short mask[5] = {0, SQUARE, TRIANGLE, CROSS, CIRCLE};
    static ObjectTask *last_unit;
    static int last_phase, last_ap, again;
    ObjectTask *target;
    int phase, first, dealt;

    if (!on || !work || !calm())
        return on ? 0 : key;
    calm_since = 0;
    target = tgtUnitGet();
    if (!standing(target))              /* it fell to the blows before: the next one */
        aim(u, &target);
    phase = work[W_STATE] != ROOT ? work[W_PHASE] : 0;
    again = u == last_unit && phase == last_phase && ap_of(u) == last_ap ? again + 1 : 0;
    last_unit = u, last_phase = phase, last_ap = ap_of(u);
    plan(u, target, phase, ap_of(u), 1, target ? hp_of(target) * 16 : 0, &first, &dealt);
    if (!first && target)
        first = any_button(u, target, phase, ap_of(u));
    if (!first || again >= 3)
        return CROSS;                   /* it ends the turn (keyCmdGet) */
    return mask[first];
}
