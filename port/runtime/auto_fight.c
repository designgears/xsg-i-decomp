/*
 * [game] auto_battle: the party fights by itself.  L3 (keyboard 1), or a click on its button in the fight, switches it
 * on; any other button, key or click switches it off, and that press is not passed on to the game, but for one that
 * turns a page of the battle's messages: that only turns it.  The pages turn by themselves while it plays, as with
 * [game] text_auto (hud.c).
 *
 * It goes the player's way through the game's own input (src/ov01/battle_init.c): manInput's states and keyCmdGet's
 * buttons, so the attacks, combinations, Ethers and items cost and do what they do when pressed; Boost as R1 with the
 * member's button (battleCtrlBoostPl).  It knows only what a player sees: the party's numbers, the enemies' HP bars, the
 * blows dealt so far, and an enemy's weaknesses once a hit has shown one or Analyze has put it in the U.M.N. database.
 * Each turn:
 *   - an ally in danger (the two hardest of the enemies' blows may fell it before its next turn) is healed, the lowest
 *     share of HP first, with the smallest Ether or item that lifts it above the blows to come before its next turn,
 *     else above the next one, if that takes one blow more to fell it.  With none to save, a fallen ally is revived.
 *     Not when the party ends the fight within this round, and not by the whole party in a row: one member a round
 *     at least attacks.  An enemy that raises its attack counts double until it strikes.  Items: [game]
 *     auto_battle_items, those the shops sell or all;
 *   - a member boards its A.G.W.S. when on foot the enemies would take it many turns and the machine can take a blow,
 *     and leaves it again for good when it does far less there or is about to fall;
 *   - one whose attacks reach no enemy from where it stands moves to a place from which they do;
 *   - in a long fight, an Ether that sets a status the enemy with the most HP, or an ally, has not yet (support);
 *   - otherwise the enemy that falls soonest is chosen: one that falls to this turn, else the one that takes the fewest
 *     turns, a hurt one before a fresh one, a helper (it raised another enemy's HP or status) before others, and
 *     not one the party's last attacks have not hurt while others stand; an attack Ether that does a quarter more
 *     than the turn's buttons is cast on it (one that would do twice as much but wants more EP: an Ether Pack first),
 *     else the buttons that take the most off it within the turn's AP are pressed, no more than it has left: what
 *     each attack does is reckoned from the game's own data and formula (calc.c calcDmg, calcHitRate, calcCrit,
 *     calcSpec: weapon, power, defence, the chance to miss or graze, a known weakness's critical hit, resistance;
 *     nothing on one its hits heal), on the average of the dice;
 *   - with nothing to do, the turn ends, and its AP stays for the next one.
 * A Boost in stock is used as soon as the game takes one: the member acts after the one acting now and keeps its own place
 * in the round (actStockPick; only the fallen leave it, actStockRemove), so it is a turn more.  It goes to a member who
 * can save an ally, else to the one whose turn brings an enemy nearest its fall.
 * It presses one button at a time, once nothing is under way any more, as a calm player does.  The battle_speed's
 * faster pace (fight_pace.c) goes on while it plays.  [debug] auto_log writes its choices to the log.
 */
#include <stdint.h>
#include <string.h>

#include "pcmenu/pm.h"
#include "pcmenu/pm_common.h"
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
extern void *dataUnitOrgGet(int id);
extern int dataItmBoxChk(int id), calcItmEnableChk(int unit, int itm);
extern int *actStockGet(void);
extern ObjectTask *actUnitGet(void);
extern int chaTbl_00A3D7E0[];           /* the places of those on foot, 0 ends (curPosProcInit) */
extern int calcMoveChk(ObjectTask *unit, int place);
extern int xsg_book_knows(int id);      /* pcmenu/pm_book.c */
extern int calcTakeEpGet(ObjectTask *unit, int tid);
extern int calcStatGetNorm(ObjectTask *unit, int category, int mask);
extern struct { int mask, u, v; } *statTbl[];     /* by status category, 0 ends */
extern const char **dataStatNameGet(int category, int index);
extern int calcStatSetChk(ObjectTask *unit, unsigned int group, int mask, int force);

#define KEY 0x0200                      /* L3: the battle has no use for it */
#define SQUARE 0x0080
#define TRIANGLE 0x0010
#define CIRCLE 0x0020
#define CROSS 0x0040
#define R1 0x0008
#define RIGHT 0x2000                    /* a place cursor's next (curSel) */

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
#define UP_PLACE 0x44                   /* where it stands (curPosProcInit, calcAtkChk) */
#define UP_NORMAL 0x76                  /* its plain attacks' techniques */
#define UP_ETHERS 0x8e                  /* the Ethers it knows, 12 */
#define UP_AGWS_ID 0x54                 /* on foot: its A.G.W.S. (0 none) */
#define ORG_HP 0x34                     /* dataUnitOrgGet: the HP now (+0 the most) */
#define UP_PILOT 0x50                   /* in an A.G.W.S.: the pilot's own parameters (calc.h linkedUnit) */
#define UPF_AGWS 0x40
#define UPF_REVERSED 0x200              /* calcSpec: its hits heal and its heals hurt */
#define UNIT_ENEMY 0x40
#define UNIT_OUT 0x80
#define UNIT_GUARD 0x800                /* calcHitRate: every blow grazes it */

/* a technique (dataTecGet) */
#define TEC_FLAGS 0x02
#define TEC_JOB 0x04                    /* 0 a blow, 1 a heal, ... (calcHit) */
#define TEC_MAGIC 0x05                  /* calcDmg: 0 by attack and weapon, 1 by Ether */
#define TEC_KIND 0x08                   /* three bytes, against the three kinds of monster (calcCrit, calcSpec) */
#define TEC_ATTR 0x12
#define TEC_GROUP 0x0c                  /* the status it sets (calcStatAtk): its category, */
#define TEC_RATE 0x0d                   /* ... the chance in percent, */
#define TEC_MASK 0x0e                   /* ... its bit */
#define JOB_STATUS 3                    /* calcHit: a technique that only sets a status */
#define TECF_EP 0x40                    /* it takes EP, not HP */
#define TECF_BY_HIT 0x80                /* by the hit rate, not the attack */
#define TECF_SURE 0x200                 /* never misses */
#define TECF_NO_MISS 0x400

/* manInput's work (MIWork) and its states (ManSelectState) */
enum { W_STATE, W_CMD, W_SEL, W_PHASE, W_UNIT };
enum { ROOT = 0, KEY_PICKED = 1, BAT_MENU = 3, COMMAND_DONE = 4, ETH_MENU = 6, ETH_TARGET = 7, ITM_MENU = 9,
       ITM_TARGET = 0xA, ITM_TARGET_WIDE = 0xB, AGWS_POS = 0xD, MOVE_POS = 0xE, ATTACK_TARGET = 0xF };
enum { CMD_ETHER = 0x14, CMD_ITEM = 0x15, CMD_AGWS = 0x17, CMD_MOVE = 0x18, CMD_END = 0x1a, CMD_MENU = 0x1c };
#define MENU_MOVE 5
#define MENU_AGWS 4                     /* the battle menu's Board, in an A.G.W.S. its Leave (menu.c menuCmdExecChk) */
enum { ICON_SQUARE = 1, ICON_TRIANGLE = 2, ICON_CROSS = 3, ICON_CIRCLE = 4 };

#define CALM 12                         /* vblanks with nothing under way before the next button */
#define LOW_HP 33                       /* percent: an ally this low is healed first */
#define TURN_AP 4                       /* calc.c calcTurnStart */
#define PROOF 3                         /* the party's attacks in a row that take no HP off an enemy: it cannot be hurt now */
#define FELLS 2000000                   /* falls(): the enemy falls to this turn (and more for a stronger one) */
#define HELPER 2500                     /* a helper is aimed at before an enemy that falls up to 2.5 turns sooner */
#define LONG_FIGHT 12                   /* turns: a member this slow on foot against the enemies standing boards */
#define ITM_TARGETS 0x08                /* an item's targets (dataItmGet: calcItmEnableChk) */
#define TGT_ALL 0x10                    /* targets: all of them at once (calc.c calcTgtChk, battle_init.c) */
#define ITM_DOES 0x0c                   /* what it does (calcUseItem): */
#define ITM_HP 0x01                     /* ... HP back */
#define ITM_REVIVE 0x08                 /* ... a fallen one up again */
#define ITM_EP 0x02                     /* ... EP back */

static int on;
static unsigned seen;                   /* the last vblank a fight read the pad */
static unsigned frame;                  /* the vblank the state below is of */
static unsigned short eaten;            /* the buttons that switched it off: kept from the game until let go */
static unsigned calm_since;
static int *work;                       /* manInput's, of the unit choosing now */
static int blow_sum[32], blow_n[32];    /* by ally (UP_CHARA & 31): the HP each enemy action took off it in this fight */
#define FOES 8
typedef struct {                        /* an enemy, as its actions end */
    ObjectTask *unit;
    int wide;                           /* the most one ally lost to one of its blows on the whole party */
    int quiet;                          /* its last action took no HP off anybody: it charged, or set a status */
    int strong;                         /* its attack raised (attack_up) when first seen */
    unsigned long long now, bad;        /* its good and bad statuses (stats_of), for the log */
    int helps;                          /* one of its actions raised another enemy's status or HP (helper) */
    int proof;                          /* the party's attacks on it in a row that took no HP off it */
    int hp0;                            /* ... its HP, and */
    unsigned long long good0;           /* ... its good statuses, as the action under way began */
} Foe;
static Foe foe[FOES];
static ObjectTask *struck;              /* the enemy the member acting now attacks (its buttons or an attack Ether) */
static int foes_standing;               /* how many stood at the last look: one fewer, and the proof is tried again */
static int heals_row;                   /* the party's turns in a row spent on a heal or a revive */
static ObjectTask *watched[4];          /* the party, and its HP at the last look */
static int watched_hp[4];
static unsigned short boost_keys;       /* R1 and the member's button, for the vblank the Boost is pressed in */
static unsigned short tap;              /* a button pressed for manInput and its cursor, in this vblank only */
static unsigned tap_frame;
static ObjectTask *placing;             /* the unit it has put on a place cursor: to board, leave, or move */
static unsigned placing_since;
static int place_wanted;                /* ... the place to move to (UP_PLACE) */
static int placing_steps;
static int on_foot[16];                 /* by pilot: the HP the best turn on foot takes, x16 (0 not seen) */
static unsigned char stay_out[16];      /* by pilot: its A.G.W.S. did worse than its turns on foot */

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
#define UP_CHARA 0x38
#define UP_EP 0x36
#define UP_EP_MAX 0x02

/* [debug] auto_log: what it chose and why, a line each, in the game's log */
static void trace(const char *what, ObjectTask *u, ObjectTask *t, int a, int b)
{
    const unsigned char *p, *q;
    if (!xsg_cfg_on("debug.auto_log"))
        return;
    p = u ? calcUPGet(u) : 0;
    q = t ? calcUPGet(t) : 0;
    xsg_logf("[auto %u] %s unit %d hp %d ep %d ap %d -> %s%d hp %d/%d (%d %d)\n", xsg_frame, what,
             p ? s16at(p, UP_CHARA) : 0, p ? s16at(p, UP_HP) : 0, p ? s16at(p, UP_EP) : 0, p ? ((const signed char *)p)[UP_AP] : 0,
             t && (flags_of(t) & UNIT_ENEMY) ? "enemy " : "", q ? s16at(q, UP_CHARA) : 0, q ? s16at(q, UP_HP) : 0,
             q ? s16at(q, UP_HP_MAX) : 0, a, b);
}

static int standing(ObjectTask *u) { return u && !(flags_of(u) & UNIT_OUT) && s16at(calcUPGet(u), UP_HP) > 0; }

/* The unit's good statuses (categories 2, 3 and 6, as the HUD tells them apart) or bad ones (0, 1, 4, 5), a bit each */
static int good_group(int group) { return group == 2 || group == 3 || group == 6; }
static unsigned long long stats_of(ObjectTask *u, int good)
{
    unsigned long long bits = 0;

    for (int c = 0, k = 0; c < 7; c++) {
        if (good_group(c) != good)
            continue;
        for (int i = 0; i < 16 && statTbl[c] && statTbl[c][i].mask; i++)
            if (calcStatGetNorm(u, c, statTbl[c][i].mask))
                bits |= 1ull << (k * 16 + i);
        k++;
    }
    return bits;
}

/* Its attack or Ether attack raised (the statuses calc.c calcDmg raises a blow for: +20 %, +25 %, Great Joe's Focus Ether
   Atk).  Not any good status: Mintia's ST Lock only keeps statuses off her. */
static int attack_up(ObjectTask *u) { return calcStatGetNorm(u, 2, 0x1000 | 0x400) || calcStatGetNorm(u, 3, 0x20); }

static unsigned known_weak(ObjectTask *t);

/* The record of an enemy: with `add`, a new one the first time (0 when they are all taken).  (Without, for one whose
   action has ended: it may be gone.) */
static Foe *foe_of(ObjectTask *u, int add)
{
    for (int i = 0; i < FOES; i++)
        if (foe[i].unit == u)
            return &foe[i];
    for (int i = 0; add && i < FOES; i++)
        if (!foe[i].unit) {
            foe[i].unit = u;
            foe[i].strong = attack_up(u);
            foe[i].now = stats_of(u, 1);
            foe[i].bad = stats_of(u, 0);
            if (xsg_cfg_on("debug.auto_log"))   /* (not what the player knows: for reading the log) */
                xsg_logf("[auto %u] foe unit %d hp %d weak %x guard %x known %x\n", xsg_frame,
                         s16at(calcUPGet(u), UP_CHARA), s16at(calcUPGet(u), UP_HP_MAX), u16at(calcUPGet(u), UP_WEAK),
                         u16at(calcUPGet(u), UP_GUARD), known_weak(u));
            return &foe[i];
        }
    return 0;
}

/* debug.auto_log: an enemy's statuses as they change, by name, to tell which of its actions strengthen it */
static void log_stats(ObjectTask *u)
{
    char line[256];
    int len = 0;

    for (int cat = 0; cat < 7; cat++)
        for (int i = 0; statTbl[cat] && statTbl[cat][i].mask && len < (int)sizeof line - 40; i++)
            if (calcStatGetNorm(u, cat, statTbl[cat][i].mask)) {
                const char **name = dataStatNameGet(cat, i);
                len += snprintf(line + len, sizeof line - len, " %d/%x %s", cat, statTbl[cat][i].mask,
                                name && *name ? *name : "?");
            }
    xsg_logf("[auto %u] stats unit %d:%s\n", xsg_frame, s16at(calcUPGet(u), UP_CHARA), len ? line : " none");
}

/* Each vblank: the enemies standing, their good statuses now */
static void foes_seen(void)
{
    ObjectTask **tbl;
    const int n = unitTblGet(1, &tbl);

    for (int i = 0; i < n; i++) {
        Foe *f;
        unsigned long long now, bad;
        if (!standing(tbl[i]) || !(f = foe_of(tbl[i], 1)))
            continue;
        now = stats_of(tbl[i], 1);
        bad = stats_of(tbl[i], 0);
        if ((now != f->now || bad != f->bad) && xsg_cfg_on("debug.auto_log"))
            log_stats(tbl[i]);
        f->now = now;
        f->bad = bad;
    }
}

/* The enemy is strengthened for a blow to come: its attack is raised as it was not at first, or its last action
   took no HP off anybody (a boss charging, as Great Joe's Ether before his blow on the whole party).  2: surely, by
   the status; 1: a quiet action only, which may be a miss or a status of no harm (Great Joe's others: taken for a
   charge every time, they kept the whole party healing with Med Kits). */
static int charged(ObjectTask *u)
{
    const Foe *f = foe_of(u, 1);

    return !f ? 0 : attack_up(u) && !f->strong ? 2 : f->quiet;
}

/* The most charged of the enemies standing */
static int warned(void)
{
    ObjectTask **tbl;
    const int n = unitTblGet(1, &tbl);
    int most = 0;

    for (int i = 0; i < n; i++)
        if (standing(tbl[i]) && charged(tbl[i]) > most)
            most = charged(tbl[i]);
    return most;
}

static unsigned listed;                 /* by chara: its Ethers are in the log of this fight */
static unsigned char supported[64];     /* by Ether (& 63): the times it was cast for its status in this fight */

/* debug.auto_log: the Ethers a member knows, once a fight, for why one is cast or not: each with its technique, what it
   does (TEC_JOB: 0 a blow, 1 a heal, 2 a revive, more a support), its flags and whether the game takes it now */
static void list_ethers(ObjectTask *u)
{
    const unsigned char *up = calcUPGet(u);
    const int who = s16at(up, UP_CHARA) & 31;
    char line[768], name[64];
    int len = 0;

    if (!xsg_cfg_on("debug.auto_log") || (listed >> who & 1))
        return;
    listed |= 1u << who;
    for (int i = 0; i < 12 && len < (int)sizeof line - 100; i++) {
        const int eth = s16at(up, UP_ETHERS + 2 * i);
        const unsigned char *tec;
        if (eth <= 0)
            continue;
        tec = dataTecGet(s16at(dataEthGet(eth), 6));
        pm_name(name, sizeof name, PM_PACK(PM_CAT_ETHER, eth));
        len += snprintf(line + len, sizeof line - len, " %d %s(tec %d job %d tgt %x flags %x status %d/%x %d%% %s)", eth,
                        name, s16at(dataEthGet(eth), 6), tec[TEC_JOB], tec[0], u16at(tec, TEC_FLAGS),
                        (signed char)tec[TEC_GROUP], u16at(tec, TEC_MASK), (signed char)tec[TEC_RATE],
                        calcEthEnableChk(u, eth) ? "can" : "not now");
    }
    xsg_logf("[auto %u] ethers unit %d ep %d:%s\n", xsg_frame, s16at(up, UP_CHARA), s16at(up, UP_EP), len ? line : " none");
}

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
        memset(blow_sum, 0, sizeof blow_sum);
        memset(blow_n, 0, sizeof blow_n);
        memset(watched, 0, sizeof watched);
        memset(on_foot, 0, sizeof on_foot);
        memset(stay_out, 0, sizeof stay_out);
        memset(foe, 0, sizeof foe);
        memset(supported, 0, sizeof supported);
        listed = 0;
        struck = 0;
        foes_standing = 0;
        heals_row = 0;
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
    } else if (on && (pressed || click) && (click || battleMsgEndChk())) {
        on = 0;                         /* a press that turns a page of the battle's messages only turns it */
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
    if (which == 1 && tap_frame == xsg_frame)
        r |= tap;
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

/* The weaknesses a player knows of: each enemy's that a hit has shown (hud.c marks such hits), all of them once Analyze
   has put it in the U.M.N. database */
static struct { short id; unsigned short bits; } shown[64];
static unsigned shown_at;

void xsg_auto_weak(void *enemy, unsigned bits)
{
    const short id = (short)s16at(calcUPGet((ObjectTask *)enemy), UP_CHARA);

    if (!(flags_of((ObjectTask *)enemy) & UNIT_ENEMY))
        return;
    for (unsigned i = 0; i < 64; i++)
        if (shown[i].bits && shown[i].id == id) {
            shown[i].bits |= (unsigned short)bits;
            return;
        }
    shown[shown_at & 63].id = id;
    shown[shown_at++ & 63].bits = (unsigned short)bits;
}

static unsigned known_weak(ObjectTask *t)
{
    const int id = s16at(calcUPGet(t), UP_CHARA);

    if (!(flags_of(t) & UNIT_ENEMY) || xsg_book_knows(id))
        return 0xFFFF;
    for (unsigned i = 0; i < 64; i++)
        if (shown[i].bits && shown[i].id == id)
            return shown[i].bits;
    return 0;
}

/* What an attack takes off its target's HP on the average, in sixteenths: calc.c calcHit, calcHitRate, calcDmg,
   calcCrit and calcSpec with the mean of their dice.  The statuses that shift attack and defence by a quarter are left
   out; an attack the target drinks counts as nothing. */
static int expect(ObjectTask *u, ObjectTask *t, int tid, int wno)
{
    if (tid <= 0)   /* an enemy with no plain attack (UP_NORMAL 0, the Encephalon's cf2480): dataTecGet has no technique 0 */
        return 0;
    const unsigned char *tec = (const unsigned char *)dataTecGet(tid), *a = calcUPGet(u), *d = calcUPGet(t);
    const unsigned flags = u16at(tec, TEC_FLAGS), tflags = u16at(d, UP_FLAGS), attr = calcAtrChg(u, (int)u16at(tec, TEC_ATTR));
    const unsigned weak = u16at(d, UP_WEAK) & attr & known_weak(t), guard = u16at(d, UP_GUARD);
    int base, cut, miss = 0, graze = 0, crit = 10, mul = 3, rate;
    long long full, grazed;

    if (tec[TEC_JOB] != 0 || (flags & TECF_EP) || (tflags & 0x80) || s16at(d, UP_HP) <= 0)
        return 0;
    /* a target that every hit heals (calcSpec, calcStat: calcRevHit), as the cf2480 sewer's GUNO008 does; a player who
       has seen the green numbers once stops hitting it */
    if ((tflags & UPF_REVERSED) || calcStatGetNorm(t, 0, 0x10))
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

/* How soon the enemy falls to this member's turns with this AP: one it fells now first (the stronger the better), then
   the fewer turns it needs, a helper (one that raised another's status or HP) as if 2.5 turns fewer: it makes every
   other enemy stronger while it stands (cf1450's GUNO007, raising the GUNO005's attack: about 300 a blow, then 440).
   Of two that need as many, aim() takes the one with less HP, so a hurt enemy is finished before a fresh one is begun.
   0: one the party's last attacks have not hurt (Sophie behind her Jaldabaoth), tried again when one of the enemies
   falls; -1 none it can hurt. */
static int falls(ObjectTask *u, ObjectTask *enemy, int ap)
{
    const int left = hp_of(enemy) * 16;
    const Foe *f = foe_of(enemy, 0);
    int first, dealt, turns;

    plan(u, enemy, 0, ap, 1, left, &first, &dealt);
    if (!first || left <= 0 || dealt <= 0)
        return -1;
    if (dealt >= left)
        return FELLS + left;
    if (f && f->proof >= PROOF)
        return 0;
    turns = (left + dealt - 1) / dealt;
    return 1000000 - (turns < 999 ? turns : 999) * 1000 + (f && f->helps ? HELPER : 0);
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
    trace("aim", u, best, best_worth, n);
    if (best && best != *target) {
        tgtUnitSet(best);
        *target = best;
    }
}

/* The blow an enemy action deals the ally as a rule: the mean of those it took in this fight, else of those the party
   took.  Not the hardest: after one rare blow that fells anybody no heal would seem worth a turn any more. */
static int usual(ObjectTask *ally)
{
    const int who = s16at(calcUPGet(ally), UP_CHARA) & 31;
    int sum = 0, n = 0;

    if (blow_n[who])
        return blow_sum[who] / blow_n[who];
    for (int i = 0; i < 32; i++)
        sum += blow_sum[i], n += blow_n[i];
    return n ? sum / n : 0;
}

/* What the enemies standing may do to an ally before its next turn: the two hardest of their blows (two of them may
   pick it, all of them seldom), each the usual blow seen in this fight, or its plain attack by the formula with the
   dice's highest and a critical hit, the harder, or its blow on the whole party once one was seen (cf9014's
   Oudogogue: Hell's Flash took about 250 off each, after the allies at 300 had been left as out of reach); one charged
   (charged) twice that, or its blow on the whole party if that was harder.  (The sum of them all made everybody seem about to fall against three GUNO005 at 300 a blow: the
   whole party healed, round after round.) */
static int threat(ObjectTask *ally)
{
    ObjectTask **tbl;
    const int n = unitTblGet(1, &tbl);
    int top = 0, second = 0;

    for (int i = 0; i < n; i++) {
        int blow;
        const Foe *f;
        if (!standing(tbl[i]))
            continue;
        blow = expect(tbl[i], ally, s16at(calcUPGet(tbl[i]), UP_NORMAL), -1) * 3 / 2 / 16;
        blow = blow > usual(ally) ? blow : usual(ally);
        if (charged(tbl[i]) && (f = foe_of(tbl[i], 1)))
            blow = f->wide > 2 * blow ? f->wide : 2 * blow;
        else if ((f = foe_of(tbl[i], 0)) && f->wide > blow)
            blow = f->wide;             /* its blow on the whole party, once seen, may come for anybody */
        if (blow > top)
            second = top, top = blow;
        else if (blow > second)
            second = blow;
    }
    return top + second;
}

/* An ally that needs HP now: one the enemies' blows may fell before its next turn (threat).  Low but out of their reach
   it is not healed: the turn goes to the fight. */
static int in_danger(ObjectTask *ally)
{
    const unsigned char *p = calcUPGet(ally);
    const int hp = s16at(p, UP_HP);

    return !(flags_of(ally) & UNIT_ENEMY) && standing(ally) && hp < s16at(p, UP_HP_MAX) && hp <= threat(ally);
}

/* The hardest single blow an ally may take next: half as much again as the usual one, or an enemy's plain attack */
static int hardest(ObjectTask *ally)
{
    ObjectTask **tbl;
    const int n = unitTblGet(1, &tbl);
    int most = usual(ally) * 3 / 2;

    for (int i = 0; i < n; i++)
        if (standing(tbl[i])) {
            const int blow = expect(tbl[i], ally, s16at(calcUPGet(tbl[i]), UP_NORMAL), -1) * 3 / 2 / 16;
            most = blow > most ? blow : most;
        }
    return most;
}

/* A heal is worth the turn only when it lifts the ally out of LOW_HP and above the next hardest blow, or at least the
   usual one (one whose full HP is less than the hardest blow is still kept up), and only when the ally then takes
   one usual blow more before it falls: a few HP more for one the same blows fell anyway is a turn lost to the fight
   (cf1450's two GUNO005, about 300 a blow on 478 to 597 HP: Med Kits and Recharge on allies at 72 to 89 %, nobody
   attacking after the first round, the party lost).  One the next usual blow fells may stay in LOW_HP: lifted above
   that blow it lives a turn more (cf9014, about 92 a blow: chaos's Healing Dew of 108 on allies at 1 HP lifted nobody
   out of LOW_HP, and the party fell with 20 EP and more unspent). */
static int saves(ObjectTask *ally, int heal)
{
    const unsigned char *p = calcUPGet(ally);
    const int max = s16at(p, UP_HP_MAX), hp = s16at(p, UP_HP), after = hp + heal < max ? hp + heal : max;
    const int blow = usual(ally);

    return (after * 100 >= max * LOW_HP || (hp > 0 && hp <= blow)) && after > blow &&
           (blow <= 0 || hp <= 0 || (after - 1) / blow > (hp - 1) / blow);
}

/* The unit's heal or revive reaches the ally (calcTgtUnitTbl with the technique's or item's target flags) */
static int reaches(ObjectTask *u, int targets, ObjectTask *ally)
{
    ObjectTask *reach[16];
    const int n = calcTgtUnitTbl((int)(intptr_t)u, targets, (int)(intptr_t)reach);

    for (int k = 0; k < n && k < 16; k++)
        if (reach[k] == ally)
            return 1;
    return 0;
}

/* [game] auto_battle_items: basic, those the shops sell; all, any that heals, revives or gives back EP */
static int item_ok(int id)
{
    static const int basic[] = {1, 2, 3, 5, 6, 10}; /* Med Kit, S, DX, Ether Pack, S, Revive */
    const char *v = xsg_cfg("game.auto_battle_items");

    if (dataItmBoxChk(id) <= 0)
        return 0;
    if (v && !strcmp(v, "all"))
        return 1;
    for (unsigned i = 0; i < sizeof basic / sizeof basic[0]; i++)
        if (basic[i] == id)
            return 1;
    return 0;
}

typedef struct { int cmd, sel, amount; ObjectTask *ally; } Rescue;

/* The unit's Ethers and the bag's items with this effect (job: calc.c calcHit, 1 a heal, 2 a revive; does: the item's
   ITM_DOES bit), the smallest that does it (how MOST: the largest; FOR_ALL: only one on all the allies; OWN_EP: no
   item), Ether before item: on the ally, if it reaches and `good` says so */
enum { MOST = 1, FOR_ALL = 2, OWN_EP = 4 };
static int smallest(ObjectTask *u, int ap, int job, int does, ObjectTask *ally, int (*good)(ObjectTask *, int), int how,
                    Rescue *r)
{
    const unsigned char *up = calcUPGet(u);

    r->cmd = 0;
    if (u16at(up, UP_FLAGS) & UPF_AGWS)
        return 0;
    if (ap >= keyCmdApGet(u, CMD_ETHER) && menuCmdExecChk(u, 1))
        for (int i = 0; i < 12; i++) {
            const int eth = s16at(up, UP_ETHERS + 2 * i);
            const unsigned char *tec;
            int tid, amount;
            if (eth <= 0 || !calcEthEnableChk(u, eth))
                continue;
            tid = s16at(dataEthGet(eth), 6);
            tec = (const unsigned char *)dataTecGet(tid);
            if (tec[TEC_JOB] != job || (u16at(tec, TEC_FLAGS) & TECF_EP) || !reaches(u, tec[0], ally) ||
                ((how & FOR_ALL) && !(tec[0] & TGT_ALL)))
                continue;
            amount = job == 1 ? s16at(up, UP_MAG) * calcPowLevGet(u, tid)               /* calcDmg */
                              : s16at(calcUPGet(ally), UP_HP_MAX) * calcPowLevGet(u, tid) / 10;
            if (good(ally, amount) && (!r->cmd || (how & MOST ? amount > r->amount : amount < r->amount)))
                *r = (Rescue){CMD_ETHER, eth, amount, ally};
        }
    if (r->cmd || (how & OWN_EP) || ap < keyCmdApGet(u, CMD_ITEM) || !menuCmdExecChk(u, 2))
        return r->cmd;
    for (int id = 1; id < 0x23; id++) {     /* the bag's battle items (menuCmdExecChk) */
        const unsigned char *itm = dataItmGet(id);
        const int amount = does & ITM_REVIVE ? s16at(calcUPGet(ally), UP_HP_MAX) * itm[0xA] / 20    /* calcDmgItem */
                                             : itm[0xA] * 50;
        if (!(u16at(itm, ITM_DOES) & does) || !item_ok(id) || !calcItmEnableChk((int)(intptr_t)u, id) ||
            !reaches(u, itm[ITM_TARGETS], ally) || ((how & FOR_ALL) && !(itm[ITM_TARGETS] & TGT_ALL)) || !good(ally, amount))
            continue;
        if (!r->cmd || (how & MOST ? amount > r->amount : amount < r->amount))
            *r = (Rescue){CMD_ITEM, id, amount, ally};
    }
    return r->cmd;
}

static int any(ObjectTask *ally, int amount) { (void)ally; (void)amount; return 1; }

/* A heal on all the allies that saves (saves) two of those in danger or more */
static int for_all(ObjectTask *ally, int amount)
{
    ObjectTask **tbl;
    const int n = unitTblGet(0, &tbl);
    int saved = 0;

    (void)ally;
    for (int i = 0; i < n && i < 4; i++)
        saved += tbl[i] && in_danger(tbl[i]) && saves(tbl[i], amount);
    return saved >= 2;
}

/* Better: a heal that lifts the ally above all the blows the enemies standing may deal before its next turn, or to full,
   and gives back at least one usual blow (less is a turn spent for less than an enemy's turn takes) */
static int clears(ObjectTask *ally, int heal)
{
    const int max = s16at(calcUPGet(ally), UP_HP_MAX), after = hp_of(ally) + heal < max ? hp_of(ally) + heal : max;

    return saves(ally, heal) && (after > threat(ally) || after == max) && (after - hp_of(ally) >= usual(ally) || after == max);
}

static int turn_dealt(ObjectTask *u, int *total);

/* The half rounds the members standing need to take all the enemies' HP (0: none left): within two rounds, a revive only feeds
   the enemies' next blows (one brought back low falls again before it acts), and the turn is better spent on the end;
   within one, so is a heal (it puts the last blow off by a turn, and gives the enemies one more) */
static int halves(void)
{
    ObjectTask **tbl;
    const int n = unitTblGet(0, &tbl);
    int dealt = 0, total = 0;

    for (int i = 0; i < n && i < 4; i++)
        if (tbl[i] && standing(tbl[i]) && !(flags_of(tbl[i]) & UNIT_ENEMY))
            dealt += turn_dealt(tbl[i], &total);
    return total <= 0 ? 0 : dealt <= 0 ? 1 << 20 : (2 * total + dealt - 1) / dealt;
}
static int finishing(void) { const int h = halves(); return h > 0 && h <= 4; }

/* What the unit does for the party first: a heal that saves the ally in danger lowest in HP, else a revive for one
   that has fallen (not when the fight is as good as won).  Never the whole party in a row: once all the members
   standing but one have healed or revived, the next attacks (cf1450: seven heals running, the enemies untouched, the
   party lost), unless it is in danger itself and its own Ether saves it: it falls with all its turns else, and its EP
   does not come back, so it cannot heal on and on (cf9014: Ziggy at 86 to 138 HP attacked after an ally's revive and
   fell with Recharge and 12 to 16 EP).  0: nothing it can do. */
static int rescue(ObjectTask *u, int ap, Rescue *r)
{
    ObjectTask **tbl, *order[4];
    const int n = unitTblGet(0, &tbl);
    int m = 0, up = 0;

    if (halves() > 0 && halves() <= 2)
        return 0;                       /* the enemies fall this round: no heal or revive is worth a blow less */
    for (int i = 0; i < n && i < 4; i++)
        up += tbl[i] && standing(tbl[i]) && !(flags_of(tbl[i]) & UNIT_ENEMY);
    if (up > 1 && heals_row >= up - 1)
        return in_danger(u) && (smallest(u, ap, 1, ITM_HP, u, clears, OWN_EP, r) ||
                                smallest(u, ap, 1, ITM_HP, u, saves, MOST | OWN_EP, r));
    for (int i = 0; i < n && i < 4; i++)    /* in danger, the lowest share of HP first */
        if (tbl[i] && in_danger(tbl[i])) {
            int k = m++;
            for (; k > 0 && hp_of(order[k - 1]) * s16at(calcUPGet(tbl[i]), UP_HP_MAX) >
                            hp_of(tbl[i]) * s16at(calcUPGet(order[k - 1]), UP_HP_MAX); k--)
                order[k] = order[k - 1];
            order[k] = tbl[i];
        }
    if (m >= 2 && smallest(u, ap, 1, ITM_HP, order[0], for_all, FOR_ALL, r))
        return 1;                       /* several low: one heal for them all, not one of them a turn */
    for (int k = 0; k < m; k++) {
        /* the largest heal that saves it: left low it falls to the next blow (a revive brings it back with less
           and costs a turn too), but one that leaves it under the usual blow is lost with it (cf0740's boss, about
           370 a blow: four 50 HP Med Kits on Ziggy, nobody attacking, the party lost) */
        if (smallest(u, ap, 1, ITM_HP, order[k], clears, 0, r) || smallest(u, ap, 1, ITM_HP, order[k], saves, 1, r))
            return 1;
    }
    for (int i = 0; i < n && i < 4; i++)
        if (tbl[i] && !standing(tbl[i]) && !(flags_of(tbl[i]) & UNIT_ENEMY) && !finishing() &&
            (smallest(u, ap, 2, ITM_REVIVE, tbl[i], saves, 0, r) || smallest(u, ap, 2, ITM_REVIVE, tbl[i], any, 0, r)))
            return 1;
    return 0;
}

/* As an action ends, what it did to the enemies, as a player sees it on their bars and status icons: an enemy's that
   raised another one's HP or good statuses makes it a helper; an attack of the party's that took nothing off its
   target counts toward PROOF.  Then each enemy's HP and good statuses as the next action begins. */
static void foes_watch(ObjectTask *actor, int enemy)
{
    ObjectTask **tbl;
    const int n = unitTblGet(1, &tbl);
    int helped = 0, up = 0;
    Foe *f;

    for (int i = 0; i < n; i++)
        if (standing(tbl[i]) && tbl[i] != actor && (f = foe_of(tbl[i], 0)) &&
            (hp_of(tbl[i]) > f->hp0 || (stats_of(tbl[i], 1) & ~f->good0)))
            helped = 1;
    if (actor && enemy && helped && (f = foe_of(actor, 0)) && !f->helps) {
        f->helps = 1;
        trace("helper", 0, actor, 0, 0);
    }
    if (actor && !enemy && struck && standing(struck) && (f = foe_of(struck, 0))) {
        f->proof = hp_of(struck) < f->hp0 ? 0 : f->proof + 1;
        if (f->proof == PROOF)
            trace("proof", actor, struck, f->hp0, f->proof);
    }
    struck = 0;
    for (int i = 0; i < n; i++)
        up += standing(tbl[i]);
    for (int i = 0; i < n; i++)
        if (standing(tbl[i]) && (f = foe_of(tbl[i], 1))) {
            if (up < foes_standing)
                f->proof = 0;
            f->hp0 = hp_of(tbl[i]);
            f->good0 = stats_of(tbl[i], 1);
        }
    foes_standing = up;
}

/* Once a vblank: as an enemy's action ends, the HP it took off each ally */
static void watch(void)
{
    static ObjectTask *actor;
    static int enemy;                   /* (the actor may be gone by the time its action ends) */
    ObjectTask **tbl, *now = actUnitGet();
    const int n = unitTblGet(0, &tbl);
    int hit = 0, most = 0, any_lost = 0;

    for (int i = 0; i < n && i < 4; i++) {
        if (tbl[i] && tbl[i] == watched[i] && now != actor && enemy && watched_hp[i] > hp_of(tbl[i]))
            any_lost = 1;
        /* (not a blow that leaves 1 HP, as Mintia's: its size is the ally's HP, not the enemy's strength) */
        if (tbl[i] && tbl[i] == watched[i] && now != actor && enemy &&
            watched_hp[i] > hp_of(tbl[i]) && hp_of(tbl[i]) != 1) {
            const int who = s16at(calcUPGet(tbl[i]), UP_CHARA) & 31, lost = watched_hp[i] - hp_of(tbl[i]);
            blow_sum[who] += lost;
            blow_n[who]++;
            hit++;
            most = lost > most ? lost : most;
        }
        if (!tbl[i] || tbl[i] != watched[i] || now != actor) {
            watched[i] = tbl[i];
            watched_hp[i] = tbl[i] ? hp_of(tbl[i]) : 0;
        }
    }
    if (now != actor && enemy && actor) {
        Foe *f = foe_of(actor, 0);
        if (f) {
            f->quiet = !any_lost;
            if (hit >= 2 && most > f->wide)
                f->wide = most;
        }
    }
    if (now != actor)
        foes_watch(actor, enemy);
    foes_seen();
    actor = now;
    enemy = now && (flags_of(now) & UNIT_ENEMY);
}

/* A member boosted in after the one acting now, by R1 and its button (battleCtrlBoostPl) */
static void boost(void)
{
    static const unsigned short button[3] = {SQUARE, TRIANGLE, CIRCLE};
    const int *st = actStockGet();      /* the round's four, then the two boosted in */
    ObjectTask **tbl, **foes, *pick = 0, *act = actUnitGet();
    Rescue help;
    int n, nfoes, best = -1, slot = -1;

    if (st[4] || st[5])                 /* one is boosted in already */
        return;
    n = unitTblGet(0, &tbl);
    nfoes = unitTblGet(1, &foes);
    for (int i = 0; i < n && i < 3; i++) {
        int worth = -1;
        if (!tbl[i] || !standing(tbl[i]) || !calcBoostChk(tbl[i], 1))
            continue;
        /* (a member acting now does the rescue itself: a boost for it is lost to the next; not before a charged
           enemy's blow, which both had better come before) */
        if ((!(act && !(flags_of(act) & UNIT_ENEMY)) || warned()) && rescue(tbl[i], next_ap(tbl[i]), &help))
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
    if (pick && best > 0) {
        trace("boost", pick, 0, best, slot);
        boost_keys = R1 | button[slot];
    }
}

/* The HP (x16) the member's best turn takes off one enemy standing, and what they all have left together */
static int turn_dealt(ObjectTask *u, int *total)
{
    ObjectTask **tbl;
    const int n = unitTblGet(1, &tbl), ap = ap_of(u) > TURN_AP ? ap_of(u) : TURN_AP;
    int best = 0, first, dealt;

    *total = 0;
    for (int i = 0; i < n; i++)
        if (standing(tbl[i])) {
            *total += hp_of(tbl[i]) * 16;
            plan(u, tbl[i], 0, ap, 1, 1 << 28, &first, &dealt);
            best = dealt > best ? dealt : best;
        }
    return best;
}

/* In an A.G.W.S., the pilot's own HP */
static int pilot_hp(ObjectTask *u)
{
    return s16at(*(const unsigned char *const *)((const unsigned char *)calcUPGet(u) + UP_PILOT), UP_HP);
}

/* Whose turn it is: in an A.G.W.S., its pilot */
static int pilot_of(ObjectTask *u)
{
    const unsigned char *p = calcUPGet(u);
    if (u16at(p, UP_FLAGS) & UPF_AGWS)
        p = *(const unsigned char *const *)(p + UP_PILOT);
    return s16at(p, UP_CHARA) & 15;
}

/* The member is the only one standing whose Ethers heal the others (none can in an A.G.W.S.: smallest) */
static int only_healer(ObjectTask *u)
{
    ObjectTask **tbl;
    const int n = unitTblGet(0, &tbl);
    int mine = 0, others = 0;
    Rescue r;

    for (int i = 0; i < n && i < 4; i++)
        for (int k = 0; k < n && k < 4; k++)
            if (k != i && standing(tbl[i]) && standing(tbl[k]) && smallest(tbl[i], 6, 1, ITM_HP, tbl[k], any, OWN_EP, &r))
                *(tbl[i] == u ? &mine : &others) = 1;
    return mine && !others;
}

/* Board the member's A.G.W.S. when on foot the enemies standing would take it LONG_FIGHT turns or more, as a player
   does against a machine, but not the party's only healer (no Ethers in there), nor a machine the enemies' hardest
   blows (threat) fell within two rounds (cf9014: chaos, the one with a heal for all, boarded with 18 EP, his machine
   was at 7 of 700 by his next turn; Shion's lasted two rounds); leave it again, for good in this fight, when its turns
   do less than half of what the member's on foot did (its HP shield the pilot, which is worth some damage), or it is
   about to fall and the pilot has more HP of its own.  What an A.G.W.S. does is only known once it is boarded
   (unit_cmd.c makes it then). */
static int agws_wanted(ObjectTask *u)
{
    const int in = u16at(calcUPGet(u), UP_FLAGS) & UPF_AGWS, who = pilot_of(u);
    int total, dealt;

    if (!menuCmdExecChk(u, MENU_AGWS) || ap_of(u) < keyCmdApGet(u, CMD_AGWS))
        return 0;
    dealt = turn_dealt(u, &total);
    if (!in) {
        /* the machine as the menus show it (pm_agws.c): one with fewer HP than its pilot, or within one blow of its
           fall, is no shelter */
        const unsigned char *org = dataUnitOrgGet(s16at(calcUPGet(u), UP_AGWS_ID));
        const int frame = s16at(org, ORG_HP) < s16at(org, 0) ? s16at(org, ORG_HP) : s16at(org, 0);
        on_foot[who] = dealt;
        return !stay_out[who] && total > 0 && dealt * LONG_FIGHT < total && frame >= hp_of(u) && frame > 2 * threat(u) &&
               !only_healer(u);
    }
    /* (the pilot falls with the machine, but on foot keeps its own HP) */
    if ((on_foot[who] && dealt * 2 < on_foot[who]) || (in_danger(u) && pilot_hp(u) > hp_of(u))) {
        stay_out[who] = 1;
        return 1;
    }
    return 0;
}

/* One of its buttons reaches an enemy standing, from where it is */
static int reaches_any(ObjectTask *u)
{
    ObjectTask **tbl;
    const int n = unitTblGet(1, &tbl);

    for (int i = 0; i < n; i++)
        if (standing(tbl[i]) && any_button(u, tbl[i], 0, ap_of(u)))
            return 1;
    return 0;
}

/* Where to move when no button reaches an enemy from here (a near attack in the back row): the first free place the
   Move cursor offers from which one does and the AP left still pays for it; 0 none, or no need.  The reach is the
   game's own (keyCmdChk, calcAtkChk), asked with the place set for a moment. */
static int new_place(ObjectTask *u)
{
    unsigned char *up = calcUPGet(u);
    ObjectTask **all;
    const int n = unitTblGet(2, &all), cost = keyCmdApGet(u, CMD_MOVE);
    const short here = (short)s16at(up, UP_PLACE);
    int found = 0;

    if (u16at(up, UP_FLAGS) & UPF_AGWS || !menuCmdExecChk(u, MENU_MOVE) || ap_of(u) < cost || reaches_any(u))
        return 0;
    up[UP_AP] -= cost;                  /* what is left after the move */
    for (int j = 0; chaTbl_00A3D7E0[j] && !found; j++) {
        const short at = (short)chaTbl_00A3D7E0[j];
        int i;
        if (!calcMoveChk(u, at))
            continue;
        for (i = 0; i < n && (!all[i] || s16at(calcUPGet(all[i]), UP_PLACE) != at); i++)
            ;
        if (i < n)                      /* somebody stands there */
            continue;
        memcpy(up + UP_PLACE, &at, 2);
        found = reaches_any(u) ? at : 0;
        memcpy(up + UP_PLACE, &here, 2);
    }
    up[UP_AP] += cost;
    return found;
}

/* An attack Ether on the target that does more than the turn's buttons by a quarter: the one that does most */
static int strike(ObjectTask *u, ObjectTask *target, Rescue *r)
{
    const unsigned char *up = calcUPGet(u);
    int first, dealt, best;

    r->cmd = 0;
    if (!standing(target) || u16at(up, UP_FLAGS) & UPF_AGWS || ap_of(u) < keyCmdApGet(u, CMD_ETHER) || !menuCmdExecChk(u, 1))
        return 0;
    plan(u, target, 0, ap_of(u), 1, hp_of(target) * 16, &first, &dealt);
    best = dealt * 5 / 4;
    for (int i = 0; i < 12; i++) {
        const int eth = s16at(up, UP_ETHERS + 2 * i);
        int tid, got;
        if (eth <= 0 || !calcEthEnableChk(u, eth))
            continue;
        tid = s16at(dataEthGet(eth), 6);
        if (((const unsigned char *)dataTecGet(tid))[TEC_JOB] != 0 || !reaches(u, dataTecGet(tid)[0], target))
            continue;
        got = expect(u, target, tid, -1);
        got = got < hp_of(target) * 16 ? got : hp_of(target) * 16;
        if (got > best) {
            best = got;
            *r = (Rescue){CMD_ETHER, eth, got / 16, target};
        }
    }
    return r->cmd;
}

/* The smallest item that gives the unit EP up to need, on itself */
static int ep_item(ObjectTask *u, int ep, int need, Rescue *r)
{
    for (int id = 1; id < 0x23; id++) {
        const unsigned char *itm = dataItmGet(id);
        const int amount = itm[0xA] * 10;   /* calcDmgItem */
        if ((u16at(itm, ITM_DOES) & ITM_EP) && ep + amount >= need && item_ok(id) &&
            calcItmEnableChk((int)(intptr_t)u, id) && reaches(u, itm[ITM_TARGETS], u) && (!r->cmd || amount < r->amount))
            *r = (Rescue){CMD_ITEM, id, amount, u};
    }
    return r->cmd;
}

/* An attack Ether that would do twice what the turn's buttons do, but wants more EP than the unit has: the smallest item
   that gives back enough, on the unit itself, for the Ether to follow on its next turn.  Whether the game would take the
   Ether is asked with the EP full for a moment. */
static int recharge(ObjectTask *u, ObjectTask *target, Rescue *r)
{
    unsigned char *up = calcUPGet(u);
    const short ep = (short)s16at(up, UP_EP), full = (short)s16at(up, UP_EP_MAX);
    int first, dealt, need = 0;

    r->cmd = 0;
    if (!standing(target) || u16at(up, UP_FLAGS) & UPF_AGWS || ap_of(u) < keyCmdApGet(u, CMD_ITEM) || !menuCmdExecChk(u, 2))
        return 0;
    plan(u, target, 0, ap_of(u), 1, hp_of(target) * 16, &first, &dealt);
    memcpy(up + UP_EP, &full, 2);
    for (int i = 0; i < 12; i++) {
        const int eth = s16at(up, UP_ETHERS + 2 * i);
        int tid, cost;
        if (eth <= 0 || !calcEthEnableChk(u, eth))
            continue;
        tid = s16at(dataEthGet(eth), 6);
        cost = calcTakeEpGet(u, tid);
        if (dataTecGet(tid)[TEC_JOB] == 0 && cost > ep && cost <= full && (!need || cost < need) &&
            reaches(u, dataTecGet(tid)[0], target) && expect(u, target, tid, -1) > dealt * 2)
            need = cost;
    }
    memcpy(up + UP_EP, &ep, 2);
    return need ? ep_item(u, ep, need, r) : 0;
}

/* A healer out of EP: when it has no heal to give now (rescue), in a long fight (the members standing need four rounds
   or more for the enemies' HP; a short one a player ends without), and its cheapest Ether that heals a hurt ally (itself
   too: Ziggy's Recharge) wants more EP than it has, the smallest item that gives back enough, on itself.  Not only
   while nobody is in danger: where the enemies hit the whole party, somebody always is (cf9014: Shion, the one with
   Medica All, fell with 0 EP and 38 Ether Packs in the bag; Ziggy at 137 HP with 4 EP attacked).  It cannot come round
   after round: the EP lasts until a heal spends it. */
static int refill(ObjectTask *u, Rescue *r)
{
    ObjectTask **tbl;
    unsigned char *up = calcUPGet(u);
    const short ep = (short)s16at(up, UP_EP), full = (short)s16at(up, UP_EP_MAX);
    const int n = unitTblGet(0, &tbl);
    int need = 0;

    r->cmd = 0;
    if (u16at(up, UP_FLAGS) & UPF_AGWS || ap_of(u) < keyCmdApGet(u, CMD_ITEM) || !menuCmdExecChk(u, 2) || halves() < 8)
        return 0;
    memcpy(up + UP_EP, &full, 2);
    for (int i = 0; i < 12; i++) {
        const int eth = s16at(up, UP_ETHERS + 2 * i);
        const unsigned char *tec;
        int tid, cost;
        if (eth <= 0 || !calcEthEnableChk(u, eth))
            continue;
        tid = s16at(dataEthGet(eth), 6);
        tec = (const unsigned char *)dataTecGet(tid);
        cost = calcTakeEpGet(u, tid);
        if (tec[TEC_JOB] != 1 || (u16at(tec, TEC_FLAGS) & TECF_EP) || cost > full || (need && cost >= need))
            continue;
        for (int k = 0; k < n && k < 4; k++)
            if (standing(tbl[k]) && hp_of(tbl[k]) < s16at(calcUPGet(tbl[k]), UP_HP_MAX) && reaches(u, tec[0], tbl[k])) {
                need = cost;
                break;
            }
    }
    memcpy(up + UP_EP, &ep, 2);
    return need > ep ? ep_item(u, ep, need, r) : 0;
}

/* In a long fight (the members standing need four rounds or more for the enemies' HP), an Ether that only sets a status
   where that status is not yet and can be: a bad one on the enemy with the most HP (KOS-MOS's Down Force against Great
   Joe), at most SUPPORTS casts of each a fight (one that misses is not tried for ever), else a good one on an ally
   (Mode A7), once a fight.  Not when the target falls to this turn, and the EP for two of the member's heals is kept.
   (Protective Wear and My Guard on each ally in turn, again as they wore off: three to six turns of a fight against
   cf1450's GUNO005, a GUNO007 at 83 of 180 HP left standing meanwhile) */
#define SUPPORTS 3
static int support(ObjectTask *u, ObjectTask *target, Rescue *r)
{
    const unsigned char *up = calcUPGet(u);
    ObjectTask **foes, **party;
    const int nfoes = unitTblGet(1, &foes), nparty = unitTblGet(0, &party), ep = s16at(up, UP_EP);
    int keep = 0;

    r->cmd = 0;
    if (u16at(up, UP_FLAGS) & UPF_AGWS || ap_of(u) < keyCmdApGet(u, CMD_ETHER) || !menuCmdExecChk(u, 1) || halves() < 8 ||
        (target && falls(u, target, ap_of(u)) >= FELLS))
        return 0;
    for (int i = 0; i < 12; i++) {      /* the EP of the cheapest heal, twice */
        const int eth = s16at(up, UP_ETHERS + 2 * i), tid = eth > 0 ? s16at(dataEthGet(eth), 6) : 0;
        if (tid && dataTecGet(tid)[TEC_JOB] == 1 && (!keep || 2 * calcTakeEpGet(u, tid) < keep))
            keep = 2 * calcTakeEpGet(u, tid);
    }
    for (int bad = 1; bad >= 0; bad--)
        for (int i = 0; i < 12; i++) {
            const int eth = s16at(up, UP_ETHERS + 2 * i);
            const unsigned char *tec;
            const int many = bad ? nfoes : nparty < 4 ? nparty : 4;
            int tid, group, mask, best = -1;
            if (eth <= 0 || supported[eth & 63] >= (bad ? SUPPORTS : 1) || !calcEthEnableChk(u, eth))
                continue;
            tid = s16at(dataEthGet(eth), 6);
            tec = dataTecGet(tid);
            group = (signed char)tec[TEC_GROUP];
            mask = u16at(tec, TEC_MASK);
            if (tec[TEC_JOB] != JOB_STATUS || !mask || group < 0 || group > 6 || good_group(group) == bad ||
                ep - calcTakeEpGet(u, tid) < keep)
                continue;
            for (int k = 0; k < many; k++) {
                ObjectTask *t = bad ? foes[k] : party[k];
                if (t && standing(t) && reaches(u, tec[0], t) && calcStatSetChk(t, group, mask, 0) &&
                    !calcStatGetNorm(t, group, mask) && hp_of(t) > best) {
                    best = hp_of(t);
                    *r = (Rescue){CMD_ETHER, eth, 0, t};
                }
            }
            if (r->cmd) {
                supported[eth & 63]++;
                return 1;
            }
        }
    return 0;
}

/* The Ether or item chosen, on its target, as the target cursor of the Ether or item leaves it (manInput) */
static int command(ObjectTask *u, const Rescue *r, ObjectTask **target, int *wk)
{
    trace(r->cmd == CMD_ITEM ? "item" : !r->amount ? "support" : flags_of(r->ally) & UNIT_ENEMY ? "strike" : "ether", u,
          r->ally, r->sel, r->amount);
    tgtUnitSet(r->ally);
    *target = r->ally;
    wk[W_STATE] = COMMAND_DONE;
    wk[W_CMD] = r->cmd;
    wk[W_SEL] = r->sel;
    wk[W_UNIT] = (int)(intptr_t)u;
    calm_since = 0;
    sndSysSePlay(1);
    return keyCmdApGet(u, r->cmd);
}

/* battle_init.c battleCtrlMan, in place of manInput while it plays: the AP the command takes, or -1 for manInput to
   go on (it presses its buttons through keyCmdGet then) */
int xsg_auto_input(ObjectTask *u, int *wk, ObjectTask **target)
{
    Rescue help;
    int agws;

    if (frame != xsg_frame)
        update();
    work = wk;
    if (!on)
        return -1;
    switch (wk[W_STATE]) {              /* a menu or a cursor the player had open: closed as Cross closes it */
    case BAT_MENU: menuCloseBat(); break;
    case ETH_MENU: menuCloseEth(); break;
    case ITM_MENU: menuCloseItm(); break;
    case AGWS_POS: case MOVE_POS:       /* its own: the cursor on to the place, a button a moment, then Circle */
        if (placing == u) {
            if (xsg_frame - placing_since >= CALM) {
                tap_frame = xsg_frame;
                /* every place has come round once: it takes the one there is */
                tap = wk[W_STATE] == MOVE_POS && wk[W_SEL] != place_wanted && ++placing_steps < 9 ? RIGHT : CIRCLE;
                placing_since = xsg_frame;
                placing = tap == CIRCLE ? 0 : u;
            }
            return -1;
        }
        break;
    case ETH_TARGET: case ITM_TARGET: case ITM_TARGET_WIDE: case ATTACK_TARGET: break;
    default: goto choose;               /* the rest leads to these or ends by itself */
    }
    wk[W_STATE] = ROOT;
    camEventTurnStartSet();
    return -1;
choose:
    if (wk[W_STATE] != ROOT || keyBuffIdx > 0 || !calm())
        return -1;
    list_ethers(u);
    if (rescue(u, ap_of(u), &help)) {
        heals_row++;
        return command(u, &help, target, wk);
    }
    heals_row = 0;                      /* this turn goes to the fight (a status Ether too): the heals' row is broken */
    if (xsg_cfg_on("debug.auto_log")) {
        ObjectTask **tbl;
        const int n = unitTblGet(0, &tbl);
        for (int i = 0; i < n && i < 4; i++)
            if (tbl[i] && in_danger(tbl[i]))
                trace("no heal saves", u, tbl[i], hardest(tbl[i]), usual(tbl[i]));
    }
    if (refill(u, &help))
        return command(u, &help, target, wk);
    agws = agws_wanted(u);
    if (agws || (place_wanted = new_place(u)) != 0) {   /* as the battle menu leaves it (manInput) */
        const int move = !agws;
        trace(move ? "move" : u16at(calcUPGet(u), UP_FLAGS) & UPF_AGWS ? "leave" : "board", u, 0, place_wanted, 0);
        wk[W_STATE] = move ? MOVE_POS : AGWS_POS;
        placing = u;
        placing_since = xsg_frame;
        placing_steps = 0;
        calm_since = 0;
        return -1;
    }
    aim(u, target);
    if (support(u, *target, &help))
        return command(u, &help, target, wk);
    if (strike(u, *target, &help)) {
        struck = help.ally;
        heals_row = 0;
        return command(u, &help, target, wk);
    }
    if (recharge(u, *target, &help))
        return command(u, &help, target, wk);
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
    trace(!first || again >= 3 ? "end" : "key", u, target, first, phase);
    if (!first || again >= 3)
        return CROSS;                   /* it ends the turn (keyCmdGet) */
    struck = target;
    heals_row = 0;
    return mask[first];
}
