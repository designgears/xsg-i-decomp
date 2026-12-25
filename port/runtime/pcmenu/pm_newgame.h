/*
 * The native PC menu: the new game's screen, opened by the title's "New game": the difficulty, and New Game+ once a
 * finished game's clear data is in the save folder.
 *
 * What the game has: at the end the story asks for a save (game_over.c GameEnd), and one made then is the clear data,
 * map 10 "Episode 1 End" in the save, its count of clears raised (pm_save.c image_make).  It cannot be continued; the
 * PS2 has no use for it beyond the count.  Here a new game can start from one and keep chosen parts of what it holds:
 * the rule of what may be kept, and what never is, is port/docs/spec/newgameplus.md.
 *
 * A game started so is round 2 (3 after a clear data of round 2, ...): its saves say so (PmSaveFile.round), a game loaded
 * from one is that round again, and an ordinary new game is round 0.  The clear data it came from is only read.
 */
#ifndef XSG_PM_NEWGAME_H
#define XSG_PM_NEWGAME_H

#include "pm.h"
#include "pm_save.h"

#define PM_NEWGAME_CLEARS 16

/* What can be kept (bits of PM_NEWGAME_START's arg2) */
enum {
    PM_NG_LEVELS = 1,           /* levels, experience and the stats they and the T.Pts gave */
    PM_NG_GROWTH = 2,           /* Tech Attacks and their levels, Ethers, skills, the points not spent yet */
    PM_NG_ITEMS = 4,            /* items, weapons, ammunition, accessories, and what everyone has equipped */
    PM_NG_MONEY = 8,
    PM_NG_AGWS = 16,            /* the A.G.W.S. as fitted, and those bought */
    PM_NG_CARDS = 32,           /* the Xenocards and the deck */
    PM_NG_RECORDS = 64,         /* the U.M.N. database's enemies, met and analysed */
    PM_NG_ALL = 127,
    PM_NG_ONLY_RECORDS = PM_NG_CARDS | PM_NG_RECORDS,   /* the preset: what was collected, but none of the strength */
};

typedef struct {
    int32_t n;                  /* clears[0..n-1], newest first */
    int32_t at;                 /* the one the save list asked for (index), -1: none */
    char dir[PM_SAVE_DIR];      /* the save folder, for their pictures */
    PmSaveEntry clears[PM_NEWGAME_CLEARS];
} PmNewGame;

enum {
    /* arg0: 0..4 the difficulty as game.difficulty names it (story, easy, original, hard, expert): set by the UI, the
       game only logs it.  arg1: a clear data's id (PmSaveEntry.id), 0: an ordinary new game.  arg2: PM_NG_* kept.  The
       screen closes and the game starts.  Denied: the save cannot be read. */
    PM_NEWGAME_START = PM_OP(PM_PAGE_NEWGAME, 1),
    /* From the save list at the title.  arg0: a clear data's id: the list closes, and the new game's screen opens with
       New Game+ from it chosen.  Denied: it is no clear data. */
    PM_NEWGAME_OFFER = PM_OP(PM_PAGE_NEWGAME, 2),
};

#ifndef __cplusplus
void pm_newgame_publish(PmNewGame *out);
int pm_newgame_cmd(const PmCmd *c, PmReply *r);
void pm_newgame_open(void);
void pm_newgame_tick(void);     /* every frame of the field: the kept people's HP and EP, once */

/* The round of the game in progress: 0 the first (or not known), 2, 3, ... a New Game+ (pm_save.c stores it) */
int pm_newgame_round(void);
void pm_newgame_round_set(int round);
#endif

#endif
