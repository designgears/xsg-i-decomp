/*
 * The native PC menu: the cheats that are done once (the System page's section "Cheats", port/gpu/pcui/page_system.cpp).
 * The PS2 has nothing like it.  The switches among the cheats are settings ([cheat], port/runtime/cheats.c).
 *
 * Each one marks the game (xsg_play.h): its saves carry PM_SAVEF_CHEATS.  The UI warns before the first one while
 * `used` is 0.  In a fight only PM_CHEATS_HEAL works; the rest is denied with a sentence.
 */
#ifndef XSG_PM_CHEATS_H
#define XSG_PM_CHEATS_H

#include "pm.h"

enum {
    PM_CHEATS_MONEY = PM_OP(PM_PAGE_CHEATS, 1),     /* + PM_CHEATS_MONEY_STEP G, up to the most the game holds */
    PM_CHEATS_ITEMS = PM_OP(PM_PAGE_CHEATS, 2),     /* 99 of every item the party has, and of every one a shop sells */
    PM_CHEATS_POINTS = PM_OP(PM_PAGE_CHEATS, 3),    /* + PM_CHEATS_POINTS_STEP T.Pts, E.Pts and S.Pts for each member */
    PM_CHEATS_LEVEL = PM_OP(PM_PAGE_CHEATS, 4),     /* every member one level up, by the experience it lacks */
    PM_CHEATS_HEAL = PM_OP(PM_PAGE_CHEATS, 5),      /* HP and EP full: the members, in a fight those still standing */
};
#define PM_CHEATS_MONEY_STEP 100000
#define PM_CHEATS_POINTS_STEP 1000

typedef struct {
    int32_t used;               /* this game is marked already: no warning */
    int32_t fight;              /* a fight runs under the system screen */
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
