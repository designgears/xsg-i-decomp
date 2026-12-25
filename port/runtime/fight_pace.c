/*
 * [game] battle_speed: what is only watched in a fight goes faster.
 *
 * Nothing in the fight is changed.  It takes the same steps in the same order with the same random numbers; the
 * vblanks that carry them follow each other sooner while there is nothing to operate (kernel.c xsg_vblank), as with
 * fast-forward.  It is decided anew at every step of the fight (src/ov01/entry_first_init.c entryPhase50), so its
 * opening, the victory and the results keep their pace, and with them the lines spoken there.
 */
#include <stdlib.h>
#include <string.h>

#include "xsg_play.h"
#include "xsg_rt.h"
#include "xsg_settings.h"

/* ov01's: battle_init.c, menu.c, cmd.c */
typedef struct BattleUnit BattleUnit;
extern int batCtrl[];                   /* 0: 1 somebody chooses, 2 the next one, 3 it is carried out; 1: 1 nothing is under way */
extern int manWk[];                     /* 0: what the player is choosing (battle_init.c ManSelectState) */
extern int fifoCmd;
extern BattleUnit *actUnitGet(void);
extern int fifoNumGet(void *fifo), busyUnitChk(int side), battleMsgEndChk(void), menuChk(void);
extern unsigned short dataPadRead(int which);

#define SETTLE 4                        /* steps with nothing to operate before it gets faster: no stutter in between */
#define UNIT_BY_ITSELF 0x20             /* the unit's flags: it is not the player's to command */
#define BOOST_KEYS 0xa                  /* R1, R2: held, the next button is a boost (battleCtrlBoostPl) */

static int quiet;                       /* steps since there was something to operate */
static unsigned at;                     /* the vblank of the last step */
static int pace = 1;
static unsigned fast_until;             /* the last vblank that came early */
static unsigned read_at;                /* the last one with the analysis up */

static int wanted(void)
{
    const char *s = xsg_cfg("game.battle_speed");
    return !s ? 1 : !strcmp(s, "fast") ? 2 : !strcmp(s, "fastest") ? 3 : 1;
}

/* e_battle_win_open.c eBattleWinMain3: the analysis of an enemy, which stays until a button closes it */
void xsg_fight_analysis(void) { read_at = xsg_frame; }

/* Something is asked of the player, or there is something to read */
static int operated(void)
{
    const BattleUnit *u = actUnitGet();
    unsigned flags = UNIT_BY_ITSELF;

    if (!battleMsgEndChk() || (read_at && xsg_frame - read_at <= 4) || menuChk() || (dataPadRead(0) & BOOST_KEYS))
        return 1;
    if (u)
        memcpy(&flags, *(void *const *)((const char *)u + 0x10), sizeof flags);
    if (batCtrl[0] != 1 || (flags & UNIT_BY_ITSELF) || xsg_auto_fight_on())
        return 0;
    /* his turn: he chooses, or the attack he has pressed is under way and the next one can wait */
    return manWk[0] != 1 || (batCtrl[1] == 1 && !fifoNumGet(&fifoCmd) && !busyUnitChk(2));
}

void xsg_fight_step(void)
{
    const int k = wanted();

    if (xsg_frame - at > 8)             /* another fight */
        quiet = 0;
    at = xsg_frame;
    quiet = k == 1 || operated() ? 0 : quiet + 1;
    pace = quiet > SETTLE ? k : 1;
}

int xsg_fight_on(void) { return at && xsg_frame - at <= 8; }

/* How long the vblank lasts that would last `ns`.  Fast-forward and an FPS limit that are faster still win. */
long xsg_fight_period(long ns)
{
    const char *limit;
    long usual;

    if (pace == 1 || xsg_frame - at > 8)
        return ns;
    limit = xsg_cfg("game.fps_limit");
    usual = limit && atol(limit) > 0 ? 1000000000L / atol(limit) : 0;
    if (!usual || usual / pace >= ns)
        return ns;
    fast_until = xsg_frame;
    return usual / pace;
}

/* The game runs, or just ran, faster by this alone: its effects are not crowded as in fast-forward (iop_sound.c). */
int xsg_fight_fast(void) { return fast_until && xsg_frame - fast_until < 40; }
