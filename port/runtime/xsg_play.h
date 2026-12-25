/*
 * How the game plays, the port's own choices: [game] difficulty (difficulty.c), the cheats (cheats.c, and the menu's
 * page pcmenu/pm_cheats.h) and the automatic battle (auto_fight.c).  The game's code calls the hooks it needs by
 * their own declarations (src/ov01/calc.c, battle_init.c, src/main/set_motion.c).
 */
#ifndef XSG_PLAY_H
#define XSG_PLAY_H

#ifdef __cplusplus
extern "C" {
#endif

/* 1 once this game has used a cheat, or one is switched on while it runs: a save made now is marked
   (pm_save.h PM_SAVEF_CHEATS) and a save made later from it too.  For the achievements. */
int xsg_cheats_used(void);

/* cheats.c: the mark */
void xsg_cheats_mark(void);                     /* a cheat did something */
void xsg_cheats_loaded(int marked);             /* the save about to start has the mark (pm_save.c apply) */
void xsg_cheats_title(void);                    /* the title runs (ov02 title.c Title) */
int xsg_cheats_game(void);                      /* the field runs (pm_core.c xsg_pm_field_tick); 1: a game starts, with a switch on */

/* auto_fight.c */
int xsg_auto_fight_on(void);                    /* the party fights by itself */
int xsg_auto_fight_can(void);                   /* the button is there: a fight, the player's turn to come */
void xsg_auto_weak(void *enemy, unsigned bits);  /* a hit showed these weaknesses (hud.c xsg_hud_weak) */

/* fight_pace.c: a fight runs (or is held by the system screen in the middle of one) */
int xsg_fight_on(void);

#ifdef __cplusplus
}
#endif

#endif
