/*
 * The native PC menu: the enemy book, the enemies the party has fought.  The PS2 has only the U.M.N.'s Gnosis database,
 * 29 Gnosis that appear once beaten and show their figures once analysed; this has every enemy of the game.
 *
 * What is kept is little: per enemy where it was first fought, whether it was analysed and how often it was beaten.  It
 * goes into the save's header (pm_save.h PmSaveFile.book: a version byte, then 2 bytes per enemy) as the area map's trail does.  Everything else is read from the
 * game's own tables when the page is published (dataUnitInitGet, dataGainGet, dataEnemyNameGet); port/docs/spec/book.md
 * has the fields, where each comes from and when the page shows it.
 *
 * All fields are always filled in: the UI hides what the player has not learned yet unless [game] progress_show_all is on.
 */
#ifndef XSG_PM_BOOK_H
#define XSG_PM_BOOK_H

#include "pm.h"
#include "pm_progress.h"

#define PM_BOOK_FIRST 0x21      /* the enemies' ids: 0x21..0xBA (data_unit_org_get.c dataUnitInitSet) */
#define PM_BOOK_N 154
#define PM_BOOK_BEATEN_MAX 511
#define PM_BOOK_ELSEWHERE PM_PROGRESS_AREAS     /* where: none of the Progress page's areas (a test room, the drill) */

/* What the enemy is, as the battle's cursor shows it (menu.c: flags 0x4000 one picture, 0x2000 another, else the third) */
enum { PM_BOOK_BIO = 0, PM_BOOK_MECH, PM_BOOK_GNOSIS };
/* How it takes the elements in resist (calc.c calcSpec, its record's word at +0x1A) */
enum { PM_BOOK_TAKES = 0, PM_BOOK_DEFENDS, PM_BOOK_ABSORBS };

typedef struct {
    int32_t id;                 /* the game's enemy id */
    int32_t named;              /* the game has a name for it: it is one the party can meet */
    int32_t met;                /* fought at least once */
    int32_t where;              /* PmProgress.area[] it was first fought in, PM_BOOK_ELSEWHERE, -1 not met */
    int32_t beaten;             /* times, up to PM_BOOK_BEATEN_MAX */
    int32_t analysed;           /* Analyze was used on it (or the U.M.N. database has it analysed) */
    int32_t stolen_item, stolen_rare;   /* that drop was stolen from it: Steal's message named it */
    int32_t kind;               /* PM_BOOK_BIO.. */
    int32_t level, hp, ep;
    int32_t str, vit, eatk, edef, dex, eva, agl;
    int32_t weak;               /* bits 0..7: Beam, Spirit, Lightning, Fire, Ice, Pierce, Slash, Hit (pm_umn.c's order) */
    int32_t resist;             /* bits 0..4, the same elements */
    int32_t resist_how;         /* PM_BOOK_DEFENDS: takes resist_pct % of the damage; ABSORBS: heals by resist_pct % of it */
    int32_t resist_pct;
    int32_t exp, money, tpts, epts, spts;
    int32_t item_pct, rare_pct; /* the chance of each drop after a win, without skills (battle_init.c monsGainSet) */
    int32_t item_look, rare_look;       /* PM_LOOK_* */
    char name[PM_NAME];
    char item[PM_NAME], rare[PM_NAME];  /* "" none.  Stealing takes the rare one first (specNusumuProc) */
} PmBookEntry;

typedef struct {
    int32_t ready;
    int32_t named, met, analysed;       /* counts */
    int32_t beaten;                     /* the sum */
    PmBookEntry e[PM_BOOK_N];           /* by id */
} PmBook;

#ifdef __cplusplus
static_assert(sizeof(PmBook) % 4 == 0, "");
#else
_Static_assert(sizeof(PmBook) % 4 == 0, "");
void pm_book_publish(PmBook *out);
int pm_book_cmd(const PmCmd *c, PmReply *r);    /* nothing to do: every op is bad */

/* The battle's (src/ov01): a unit of enemy id is set up for a fight; one is beaten; Analyze is used on one */
void xsg_book_met(int id);
void xsg_book_beaten(int id);
void xsg_book_analysed(int id);
/* Analyze, or the U.M.N. database, has told the player this enemy's weaknesses (auto_fight.c) */
int xsg_book_knows(int id);
/* Steal took the item grp/item from one (specNusumuProc) */
void xsg_book_stolen(int id, int grp, int item);
/* Every frame of the game loop: the area the party is in, for enemies met in an event */
void xsg_book_tick(void);
/* TitleGameInit: a new game, or the one a load is about to fill */
void xsg_book_clear(void);
/* The save (pm_save.c): into and out of PmSaveFile.book; a header without one gives an empty book */
void xsg_book_store(unsigned char *at, int size);
void xsg_book_restore(const unsigned char *at, int size);
/* A fight that may be lost starts; it is tried again (pm_save_keep / pm_save_put_back) */
void xsg_book_keep(void);
void xsg_book_back(void);
#endif

#endif
