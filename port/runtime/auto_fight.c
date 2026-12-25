/*
 * [game] auto_battle: the party fights by itself.  L3 (keyboard 1), or a click on its button in the fight, switches it
 * on; any other button, key or click switches it off, and that press is not passed on to the game, but for one that
 * turns a page of the battle's messages.  Those turn by themselves while it plays, as with [game] text_auto (hud.c).
 *
 * It goes the player's way through the game's own input (src/ov01/battle_init.c): manInput's states and keyCmdGet's
 * buttons, so the attacks, combinations and Ether cost and do what they do when pressed.  Each turn:
 *   - an ally under a third of its HP is healed with an Ether the unit knows and can use now;
 *   - otherwise the enemy is chosen, and the buttons, that do the most within the turn's AP: what each attack took off
 *     its target when it was last used in this fight; one not used yet is tried, the more readily as a Tech Attack or
 *     as one the enemy is weak to (its weaknesses as the game has them);
 *   - with nothing to do, the turn ends, and its AP stays for the next one.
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

#define KEY 0x0200                      /* L3: the battle has no use for it */
#define SQUARE 0x0080
#define TRIANGLE 0x0010
#define CIRCLE 0x0020
#define CROSS 0x0040

/* the unit's parameters (CalcUnitParam) and flags */
#define UP_HP_MAX 0x00
#define UP_WEAK 0x18
#define UP_FLAGS 0x1c
#define UP_HP 0x34
#define UP_AP 0x3a
#define UP_ETHERS 0x8e                  /* the Ethers it knows, 12 */
#define UPF_AGWS 0x40
#define UNIT_ENEMY 0x40
#define UNIT_OUT 0x80

/* manInput's work (MIWork) and its states (ManSelectState) */
enum { W_STATE, W_CMD, W_SEL, W_PHASE, W_UNIT };
enum { ROOT = 0, KEY_PICKED = 1, BAT_MENU = 3, COMMAND_DONE = 4, ETH_MENU = 6, ETH_TARGET = 7, ITM_MENU = 9,
       ITM_TARGET = 0xA, ITM_TARGET_WIDE = 0xB, AGWS_POS = 0xD, MOVE_POS = 0xE, ATTACK_TARGET = 0xF };
enum { CMD_ETHER = 0x14, CMD_END = 0x1a, CMD_MENU = 0x1c };
enum { ICON_SQUARE = 1, ICON_TRIANGLE = 2, ICON_CROSS = 3, ICON_CIRCLE = 4 };

#define CALM 12                         /* vblanks with nothing under way before the next button */
#define TECHS 1024                      /* technique ids (dataTecGet) */
#define LOW_HP 33                       /* percent: an ally this low is healed first */

static int on;
static unsigned seen;                   /* the last vblank a fight read the pad */
static unsigned frame;                  /* the vblank the state below is of */
static unsigned short eaten;            /* the buttons that switched it off: kept from the game until let go */
static unsigned calm_since;
static int *work;                       /* manInput's, of the unit choosing now */
static short hurt[TECHS];               /* what each attack took off its target in this fight, + 1; 0 not seen yet */
static short most;                      /* the most of those */
static ObjectTask *struck;              /* the target of the last button it pressed, its HP then, the attack */
static int struck_hp, struck_tid;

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

/* Once a vblank, on the first read of the pad: the button, and what stops it */
static void update(void)
{
    const XsgMouse *m = xsg_mouse();
    const unsigned short held = PadData[0x18], pressed = PadData[0x19] & ~xsg_mouse_tapping();   /* (a page turned for it) */
    const int click = m->active && (m->pressed & (XSG_MB_LEFT | XSG_MB_RIGHT)) && !(m->ui_kind == XSG_UI_PROMPT && m->ui_index == KEY);

    frame = xsg_frame;
    if (xsg_frame - seen > 30) {        /* another fight */
        on = 0;
        memset(hurt, 0, sizeof hurt);
        most = 0;
        struck = 0;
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
}

/* data_unit_org_get.c dataPadRead: which 0 held, 1 pressed, 2 repeating */
unsigned short xsg_auto_pad(int which, unsigned short r)
{
    (void)which;
    if (frame != xsg_frame)
        update();
    return r & (unsigned short)~eaten;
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

static int weak(ObjectTask *u, ObjectTask *target, int tid)
{
    return tid && (u16at(calcUPGet(target), UP_WEAK) & calcAtrChg(u, (int)u16at(dataTecGet(tid), 0x12)) & 0xff) != 0;
}

/* What a button brings: what its attack did before, else a guess above the best seen so far, so it is tried once */
static int value(ObjectTask *u, ObjectTask *target, int icon, int next, int cost)
{
    const int tid = keyCmd2tid(u, next);

    if (tid > 0 && tid < TECHS && hurt[tid])
        return hurt[tid] - 1;
    return most + 2 + (icon == ICON_CIRCLE ? 4 : 0) + (weak(u, target, tid) ? 3 : 0) + cost;
}

/* After the attack of the last button: what it did */
static void learn(void)
{
    int drop;

    if (!struck)
        return;
    drop = struck_hp - s16at(calcUPGet(struck), UP_HP);
    if (drop > 0 || !hurt[struck_tid])     /* (a miss keeps what it did before) */
        hurt[struck_tid] = (short)(drop > 0 ? (drop < 9999 ? drop : 9999) + 1 : 1);
    if (hurt[struck_tid] - 1 > most)
        most = (short)(hurt[struck_tid] - 1);
    struck = 0;
}

/* What the best buttons from this phase on bring with the AP there is; *first: the first of them (an ICON_*), 0 none */
static int plan(ObjectTask *u, ObjectTask *target, int phase, int ap, int depth, int *first)
{
    const KeyGuide *g = guide(u, phase);
    const int least = u16at(calcUPGet(u), UP_FLAGS) & UPF_AGWS ? 3 : 2;   /* keyCmdGet: with less the turn ends */
    int best = 0;

    *first = 0;
    if (depth > 3 || ap < least || !g->rows)
        return 0;
    for (int i = 0; g->rows[i][0]; i++) {
        const int icon = g->rows[i][0], next = g->rows[i][1];
        int cost, worth, then;
        if (icon == ICON_CROSS || next == 0 || next == CMD_MENU || keyCmdChk(u, target, next) != 0)
            continue;
        cost = keyCmdApGet(u, next);
        if (cost > ap)
            continue;
        worth = value(u, target, icon, next, cost) + plan(u, target, next, ap - cost, depth + 1, &then);
        if (worth > best) {
            best = worth;
            *first = icon;
        }
    }
    return best;
}

static int ap_of(ObjectTask *u) { return ((const signed char *)calcUPGet(u))[UP_AP]; }

/* At the turn's start: the enemy its buttons do the most to, the weaker one of two */
static void aim(ObjectTask *u, ObjectTask **target)
{
    ObjectTask **tbl, *best = 0;
    int best_worth = -1, first;
    const int n = unitTblGet(1, &tbl);

    for (int i = 0; i < n; i++) {
        int worth;
        if (!standing(tbl[i]))
            continue;
        worth = plan(u, tbl[i], 0, ap_of(u), 1, &first);
        if (worth > best_worth || (worth == best_worth && s16at(calcUPGet(tbl[i]), UP_HP) < s16at(calcUPGet(best), UP_HP))) {
            best = tbl[i];
            best_worth = worth;
        }
    }
    if (best && best != *target) {
        tgtUnitSet(best);
        *target = best;
    }
}

/* An Ether that heals HP, and the ally lowest in HP it reaches, when one is under LOW_HP; 0 none */
static int healer(ObjectTask *u, ObjectTask **ally)
{
    const unsigned char *up = calcUPGet(u);

    if (u16at(up, UP_FLAGS) & UPF_AGWS || ap_of(u) < keyCmdApGet(u, CMD_ETHER) || !menuCmdExecChk(u, 1))
        return 0;
    for (int i = 0; i < 12; i++) {
        const int eth = s16at(up, UP_ETHERS + 2 * i);
        const unsigned char *tec;
        ObjectTask *reach[16];
        int n, low = LOW_HP;
        if (eth <= 0 || !calcEthEnableChk(u, eth))
            continue;
        tec = dataTecGet(s16at(dataEthGet(eth), 6));
        if (((const signed char *)tec)[4] != 1 || (u16at(tec, 2) & 0x40))    /* calcHit: job 1 heals, 0x40 EP */
            continue;
        n = calcTgtUnitTbl((int)(intptr_t)u, tec[0], (int)(intptr_t)reach);
        *ally = 0;
        for (int k = 0; k < n && k < 16; k++) {
            const unsigned char *p = calcUPGet(reach[k]);
            const int max = s16at(p, UP_HP_MAX), pct = max > 0 ? s16at(p, UP_HP) * 100 / max : 100;
            if (!(flags_of(reach[k]) & UNIT_ENEMY) && standing(reach[k]) && pct < low) {
                low = pct;
                *ally = reach[k];
            }
        }
        if (*ally)
            return eth;
    }
    return 0;
}

/* battle_init.c battleCtrlMan, in place of manInput while it plays: the AP the command takes, or -1 for manInput to
   go on (it presses its buttons through keyCmdGet then) */
int xsg_auto_input(ObjectTask *u, int *wk, ObjectTask **target)
{
    ObjectTask *ally;
    int eth;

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
    learn();
    if ((eth = healer(u, &ally)) != 0) {
        tgtUnitSet(ally);
        *target = ally;
        wk[W_STATE] = COMMAND_DONE;     /* as the Ether's target cursor leaves it (manInput MAN_SELECT_ETH_TARGET) */
        wk[W_CMD] = CMD_ETHER;
        wk[W_SEL] = eth;
        wk[W_UNIT] = (int)(intptr_t)u;
        calm_since = 0;
        sndSysSePlay(1);
        return keyCmdApGet(u, CMD_ETHER);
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
    int phase, first;

    if (!on || !work || !calm())
        return on ? 0 : key;
    calm_since = 0;
    learn();
    phase = work[W_STATE] != ROOT ? work[W_PHASE] : 0;
    again = u == last_unit && phase == last_phase && ap_of(u) == last_ap ? again + 1 : 0;
    last_unit = u, last_phase = phase, last_ap = ap_of(u);
    plan(u, tgtUnitGet(), phase, ap_of(u), 1, &first);
    if (!first || again >= 3)
        return CROSS;                   /* it ends the turn (keyCmdGet) */
    for (const int (*r)[2] = guide(u, phase)->rows; (*r)[0]; r++)
        if ((*r)[0] == first) {
            const int tid = keyCmd2tid(u, (*r)[1]);
            if (tid > 0 && tid < TECHS && tgtUnitGet()) {
                struck = tgtUnitGet();
                struck_hp = s16at(calcUPGet(struck), UP_HP);
                struck_tid = tid;
            }
            break;
        }
    return mask[first];
}
