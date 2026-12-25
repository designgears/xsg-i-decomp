/*
 * A lost fight fought again: the modern UI's defeat screen (src/main/game_over.c) comes up where the fight ended, in
 * the field loop (src/main/game.c GameModeCfMain), and not after the game has been taken down.
 *
 * Every fight that can be lost starts there, a scripted one too, and what it interrupted is still whole at that point:
 * the script that asked for it waits, Game_Data_Push has put the room's people away, the request says who fights.  A
 * fight changes only what a save holds (the party, items, money, flags), so that is kept as a save would keep it
 * (pm_save.c), in memory, and put back; then the same request runs once more.
 */
#include <stdlib.h>
#include <string.h>

#include "../hud_shared.h"
#include "../xsg_rt.h"
#include "pm_common.h"
#include "pm_save.h"

/* the game's */
extern int GameOverFight(void);         /* game_over.c: the screen; HUD_OVER_* */
extern int xglCdGetFileSize(const char *name);
extern const char GameOverImagePath[];
extern unsigned char *PartyDataGet(void);
extern void Game_Data_Pop(void), MenuGameDataPush(void), GameCfPlayerLoadResource(int use_cache);
/* pm_core.c, pm_system.c */
extern int xsg_pm_on(void), xsg_pm_title_asked(void);
extern void xsg_pm_fight_menu(void), xsg_pm_new_leader(void);

#define LEADER (*(unsigned short *)(PartyDataGet() + 0x2c)) /* party.h leader_battle_id */
/* game_over.c's IMAGE_FRAME_BUFFER, and the file behind it (IMAGE_LOAD_BUFFER).  The leader's model lies there as well
   (look_at_player.c), which both the fight and the field take to be still loaded. */
#define PICTURE ((void *)0x01000000)
#define PICTURE_SIZE 0xe0000

static int kept;                /* there is a state to go back to */
static int went_in;             /* the leader in the field, when the menu before the fight named another; else 0 */
static int model;               /* whose model is loaded */
static unsigned times;          /* how often this one was lost */
unsigned xsg_fights_lost;       /* every fight lost: the test tools (autoplay.py) stop at one rather than take its retry */
int xsg_fight_again;            /* the room's own models are gone: every one comes from the disc (data_unit_org_get.c) */

/* Each time a fight is about to start.  again: it was lost */
void xsg_fight_begins(int again)
{
    xsg_fight_again = again;
    if (!again) {
        went_in = 0;
        times = 0;
        model = LEADER;
    }
    kept = xsg_pm_on() && pm_save_keep();
}

/* The defeat screen's "Change equipment first": the main menu, in the state before the fight */
void xsg_fight_change(void)
{
    int leader;

    pm_save_put_back();
    leader = LEADER;
    xsg_pm_fight_menu();
    if (LEADER != leader && !went_in)
        went_in = leader;
}

/* The leader's model, motions and textures still lie where the field left them (the heads look_at_player.c
   GameCfPlayerLoadResource looks at).  A leader who boarded an A.G.W.S. had the A.G.W.S.'s loaded over them, and the
   fight fought again takes them for the leader's (Shion in cf1450: a crash in ACT_setHumanHand as she was created). */
static int leader_whole(void)
{
    return *(int *)0x01000000 == 0x78656c && *(int *)0x01070800 == 0x585458 && *(int *)0x010B1000 == 0x544e4a;
}

/* The party has lost.  0: the game goes the way it always did, 1: the same fight again, 2: to the title, which may have
   a save to start */
int xsg_fight_lost(void)
{
    int size, next;
    void *under;

    xsg_fights_lost++;
    if (!kept || !xsg_pm_on())
        return 0;
    size = PICTURE_SIZE + ((xglCdGetFileSize(GameOverImagePath) + 0x7ff) & ~0x7ff);
    if (!(under = malloc((size_t)size)))
        return 0;
    memcpy(under, PICTURE, (size_t)size);
    next = GameOverFight();
    memcpy(PICTURE, under, (size_t)size);
    free(under);
    if ((next != HUD_OVER_RETRY && next != HUD_OVER_EQUIP) || xsg_pm_title_asked())
        return 2;
    if (next == HUD_OVER_RETRY)
        pm_save_put_back();
    if (LEADER != model || !leader_whole()) {
        GameCfPlayerLoadResource(1);
        model = LEADER;
    }
    xsg_logf("[fight] lost, and again (%u)\n", ++times);
    return 1;
}

/* Game_Data_Pop, for a party that may have another leader than the one who walked into the fight: the field comes back
   as it was left, and then its leader changes the way the main menu changes one. */
void xsg_fight_pop(void)
{
    const int leader = LEADER;

    if (!went_in || leader == went_in) {
        Game_Data_Pop();
        return;
    }
    LEADER = (unsigned short)went_in;
    Game_Data_Pop();
    LEADER = (unsigned short)leader;
    MenuGameDataPush();
    xsg_pm_new_leader();
    went_in = 0;
}
