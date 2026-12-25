/* The native PC menu: the randomizer's options for a new game (port/runtime/xsg_mix.h; port/docs/spec/randomizer.md).
 * Part of the new game's screen (PM_SCREEN_NEWGAME, pm_newgame.h); the UI's part is port/gpu/pcui/page_random.cpp. */
#ifndef XSG_PM_MIX_H
#define XSG_PM_MIX_H

#include "pm.h"

enum {
    PM_MIX_SET = PM_OP(PM_PAGE_MIX, 1),     /* arg0: the seed, arg1: XSG_MIX_* (0: an ordinary game), for the new game */
    PM_MIX_LIST = PM_OP(PM_PAGE_MIX, 2),    /* arg0: a save's seed, arg1: its XSG_MIX_*: the list of what is where, as a file
                                               beside the saves (xsg_mix_list.c); msg: where.  Only while a game runs */
};

typedef struct {
    int32_t chosen;             /* 1: what follows was set in this run (the last new game's, or one set since) */
    int32_t what;               /* XSG_MIX_* */
    uint32_t seed;
} PmMix;

void pm_mix_publish(PmMix *out);
int pm_mix_cmd(const PmCmd *c, PmReply *r);
int xsg_mix_list(uint32_t seed, int what, PmReply *r);     /* PM_MIX_LIST (xsg_mix_list.c) */

#endif
