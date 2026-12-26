/*
 * The cheats that are switches ([cheat] in settings.ini), and the mark a game gets from any cheat.  What is done once
 * (money, items, levels) is the menu's: pcmenu/pm_cheats.c.
 *
 * The mark is not in the game's data: the PC save's header carries it (pm_save.h PM_SAVEF_CHEATS), and a game loaded
 * from a marked save is marked from its start.  A switch that is on marks the game while it is on, whether it has done
 * anything yet or not.
 */
#include <string.h>

#include "xsg_play.h"
#include "xsg_settings.h"

extern int xsg_in_game;                 /* pcmenu/pm_system.c */

static int marked;                      /* this game */
static int at_title = 1;                /* the title is up (the start is the title): the next game is another one */
static int from_save = -1;              /* the save the next game starts from: its mark; -1 none (a new game) */

static int switched_on(void)
{
    return xsg_cfg_on("cheat.one_hit") || xsg_cfg_on("cheat.no_encounters") || xsg_cfg_on("cheat.party_haste") ||
           xsg_cfg_on("cheat.no_damage") || xsg_cfg_on("cheat.no_ailments") || xsg_cfg_on("cheat.keep_items") ||
           xsg_cfg_on("cheat.keep_ep") || xsg_cfg_on("cheat.boost") || xsg_cfg_on("cheat.drops") ||
           xsg_cfg_int("cheat.exp_rate", 1) > 1 || xsg_cfg_int("cheat.money_rate", 1) > 1 ||
           xsg_cfg_int("cheat.points_rate", 1) > 1;
}

int xsg_cheats_used(void) { return xsg_in_game && (marked || switched_on()); }

void xsg_cheats_mark(void)
{
    if (xsg_in_game)
        marked = 1;
}

void xsg_cheats_loaded(int mark) { from_save = mark; }
void xsg_cheats_title(void) { at_title = 1; }

/* A load during the game goes by the title or not; a new game always does.  The retry of a lost fight is neither. */
int xsg_cheats_game(void)
{
    if (!at_title && from_save < 0)
        return 0;
    marked = from_save > 0;
    from_save = -1;
    at_title = 0;
    return switched_on();
}

static int on(const char *key)
{
    if (!xsg_cfg_on(key))
        return 0;
    xsg_cheats_mark();
    return 1;
}

/* calcHitDmg: what the party hits falls, as with the debug menu's one-hit switch */
int xsg_cheat_one_hit(void) { return on("cheat.one_hit"); }

/* Check_Encount: touching an enemy on the map starts no fight.  The fights the story starts are not touched. */
int xsg_cheat_no_encounters(void) { return on("cheat.no_encounters"); }

/* calcWct: the party waits half as long between turns, as under Haste */
int xsg_cheat_party_haste(void) { return on("cheat.party_haste"); }

/* The fights the story lets the party lose (cfEvent 0x40: no game over) and those in which it cannot hurt the enemy
   (0x01: an escape or a defeat ends them): a party that cannot fall would keep them from ending. */
extern unsigned char cfEventGet(void);  /* ov01 battle_init.c */
static int story_fight(void) { return (cfEventGet() & 0x41) != 0; }

/* calcHp: what would take HP from the party, an A.G.W.S. in a fight too, takes none */
int xsg_cheat_no_damage(void) { return xsg_cfg_on("cheat.no_damage") && !story_fight() && on("cheat.no_damage"); }

/* calcStatSet: the bad states (calc.c: groups 0, 1, 4, 5) do not take on the party; a script's forced one does */
int xsg_cheat_no_ailments(void) { return xsg_cfg_on("cheat.no_ailments") && !story_fight() && on("cheat.no_ailments"); }

/* unitCmdSet, the menus' Use: an item used stays in the inventory.  Selling and throwing away still take it. */
int xsg_cheat_keep_items(void) { return on("cheat.keep_items"); }

/* calcTakeEpGet: an Ether, a tech or a weapon costs the party no EP */
int xsg_cheat_keep_ep(void) { return on("cheat.keep_ep"); }

/* calcBoostChk: the party's Boost stock is full whenever it is asked for */
int xsg_cheat_boost(void) { return on("cheat.boost"); }

/* monsGainSet: 0 the game's chance, 1 an item from every enemy that has one (the rare one by the game's chance),
   2 the rare one where there is one */
int xsg_cheat_drops(void)
{
    const char *v = xsg_cfg("cheat.drops");

    if (!xsg_cfg_on("cheat.drops"))
        return 0;
    xsg_cheats_mark();
    return v && !strcmp(v, "rare") ? 2 : 1;
}

static long long rate(const char *key)
{
    const long r = xsg_cfg_int(key, 1);

    if (r <= 1)
        return 1;
    xsg_cheats_mark();
    return r > 10 ? 10 : r;
}

static int times(int v, long long by, int most)
{
    const long long x = (long long)v * by;
    return x > most ? most : (int)x;
}

/* calcResult, after the difficulty: experience, T.Pts, E.Pts, S.Pts and money (CalcMonsGain, its first five), at most
   what the game holds of each (calc.c calcResultSub, data.c dataMoneyBoxInc), so no sum of them overflows */
void xsg_cheat_rewards(int *gain)
{
    const long long exp = rate("cheat.exp_rate"), points = rate("cheat.points_rate"), money = rate("cheat.money_rate");

    gain[0] = times(gain[0], exp, 9999999);
    for (int i = 1; i < 4; i++)
        gain[i] = times(gain[i], points, 9999);
    gain[4] = times(gain[4], money, 999999999);
}
