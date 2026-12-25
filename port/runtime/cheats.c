/*
 * The cheats that are switches ([cheat] in settings.ini), and the mark a game gets from any cheat.  What is done once
 * (money, items, levels) is the menu's: pcmenu/pm_cheats.c.
 *
 * The mark is not in the game's data: the PC save's header carries it (pm_save.h PM_SAVEF_CHEATS), and a game loaded
 * from a marked save is marked from its start.  A switch that is on marks the game while it is on, whether it has done
 * anything yet or not.
 */
#include "xsg_play.h"
#include "xsg_settings.h"

extern int xsg_in_game;                 /* pcmenu/pm_system.c */

static int marked;                      /* this game */
static int at_title = 1;                /* the title is up (the start is the title): the next game is another one */
static int from_save = -1;              /* the save the next game starts from: its mark; -1 none (a new game) */

static int switched_on(void)
{
    return xsg_cfg_on("cheat.one_hit") || xsg_cfg_on("cheat.no_encounters") || xsg_cfg_on("cheat.party_haste");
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
