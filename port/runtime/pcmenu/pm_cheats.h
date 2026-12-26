/*
 * The native PC menu: the cheats that are done once (the System page's section "Cheats", port/gpu/pcui/page_system.cpp).
 * The PS2 has nothing like it.  The switches among the cheats are settings ([cheat], port/runtime/cheats.c).
 *
 * Each one marks the game (xsg_play.h): its saves carry PM_SAVEF_CHEATS.  The UI warns before the first one while
 * `used` is 0.  In a fight only PM_CHEATS_HEAL works; the rest is denied with a sentence.
 *
 * PM_CHEATS_SET puts one value where the game keeps it, within what the game holds; the snapshot has the values.
 */
#ifndef XSG_PM_CHEATS_H
#define XSG_PM_CHEATS_H

#include "pm.h"
#include "pm_items.h"

enum {
    PM_CHEATS_MONEY = PM_OP(PM_PAGE_CHEATS, 1),     /* + PM_CHEATS_MONEY_STEP G, up to the most the game holds */
    PM_CHEATS_ITEMS = PM_OP(PM_PAGE_CHEATS, 2),     /* 99 of every item the party has, and of every one a shop sells */
    PM_CHEATS_POINTS = PM_OP(PM_PAGE_CHEATS, 3),    /* + PM_CHEATS_POINTS_STEP T.Pts, E.Pts and S.Pts for each member */
    PM_CHEATS_LEVEL = PM_OP(PM_PAGE_CHEATS, 4),     /* every member one level up, by the experience it lacks */
    PM_CHEATS_HEAL = PM_OP(PM_PAGE_CHEATS, 5),      /* HP and EP full: the members, in a fight those still standing */
    PM_CHEATS_SET = PM_OP(PM_PAGE_CHEATS, 6),       /* arg0 PM_CHEATS_V_*, arg1 the member or the item id, arg2 the value */
};
/* What PM_CHEATS_SET sets, and from what to what */
enum { PM_CHEATS_V_MONEY = 1, PM_CHEATS_V_LEVEL, PM_CHEATS_V_HP, PM_CHEATS_V_EP, PM_CHEATS_V_TP, PM_CHEATS_V_ETP,
       PM_CHEATS_V_SP, PM_CHEATS_V_ITEM };
#define PM_CHEATS_MONEY_MAX 999999999       /* data.c dataMoneyBoxInc */
#define PM_CHEATS_POINTS_MAX 9999           /* calc.c calcResultSub */
#define PM_CHEATS_LEVEL_MAX 99              /* calc.c calcLvUp; a level only goes up, as in the game */
#define PM_CHEATS_STACK 99                  /* data.c dataBoxInc */
#define PM_CHEATS_MONEY_STEP 100000
#define PM_CHEATS_POINTS_STEP 1000

typedef struct {
    int32_t id;                 /* member id */
    int32_t level, hp, hp_max, ep, ep_max;     /* the maxima with what is worn, as the menu's */
    int32_t points[3];          /* T.Pts, E.Pts, S.Pts */
    char name[PM_NAME];
} PmCheatsMember;

typedef struct {
    int32_t id;                 /* the item's (PM_CAT_ITEM) */
    int32_t count;
    char name[PM_NAME];
} PmCheatsItem;

typedef struct {
    int32_t used;               /* this game is marked already: no warning */
    int32_t fight;              /* a fight runs under the system screen */
    int32_t money;
    int32_t n_members;          /* the party, reserves too, not the A.G.W.S.; 0 at the title */
    PmCheatsMember member[PM_CHARS];
    int32_t n_items;            /* every item that has a name, by id */
    PmCheatsItem item[PM_ITEMS_ITEM];
} PmCheats;
#ifdef __cplusplus
static_assert(sizeof(PmCheats) % 4 == 0, "");
#else
_Static_assert(sizeof(PmCheats) % 4 == 0, "");
#endif

#ifndef __cplusplus
void pm_cheats_publish(PmCheats *out);
int pm_cheats_cmd(const PmCmd *c, PmReply *r);
#endif

#endif
