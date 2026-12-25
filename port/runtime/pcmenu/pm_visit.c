/* The native PC menu: rooms not to save in during part of a visit, and rooms a load puts right.  See pm_visit.h. */
#include "pm_visit.h"

#include "../xsg_rt.h"

extern int xglFlagsGet(int bit_offset, int bit_count);

static const struct {
    unsigned short scene, flag;
} k_rooms[] = {
    /* the Kukai Foundation's café: Ziggy's group is made only while 7123 is clear; the arrival (ST2020 BAYBAY) sets it,
       their scene at the door (KickEvent 2, flag 7153) is the only way out */
    { 2020, 7123 },
};
#define ROOMS (int)(sizeof k_rooms / sizeof k_rooms[0])

static unsigned g_scene = ~0u;
static unsigned char g_clear[ROOMS];        /* the row's flag was clear when the room was entered */

void pm_visit_tick(unsigned scene)
{
    if (scene == g_scene)
        return;
    g_scene = scene;
    for (int i = 0; i < ROOMS; ++i)
        g_clear[i] = k_rooms[i].scene == scene && !xglFlagsGet(k_rooms[i].flag, 1);
}

int pm_visit_unsafe(unsigned scene)
{
    for (int i = 0; i < ROOMS; ++i)
        if (scene == g_scene && k_rooms[i].scene == scene && g_clear[i] && xglFlagsGet(k_rooms[i].flag, 1))
            return 1;
    return 0;
}

static const struct {
    unsigned short scene, flag;
    float above;                            /* only for a save made higher than this */
} k_loads[] = {
    /* the Cathedral Ship's lift shaft: the lift up from cf1490 (whose setup clears 8017) sets it on arrival, and set up
       with it set (ST1510 init: "back from cf1520") the room puts its inner lift at the bottom, out of reach of the top
       level at 127.5.  Clear, the room plays her arrival by that lift again, as from cf1490 */
    { 1510, 8017, 100.0f },
};

void pm_visit_loaded(unsigned char *flags, unsigned scene, const float pos[4])
{
    for (int i = 0; i < (int)(sizeof k_loads / sizeof k_loads[0]); ++i)
        if (scene == k_loads[i].scene && pos[1] > k_loads[i].above && flags[k_loads[i].flag >> 3] >> (k_loads[i].flag & 7) & 1) {
            flags[k_loads[i].flag >> 3] &= (unsigned char)~(1u << (k_loads[i].flag & 7));
            xsg_logf("[save] scene %u loaded at height %.1f: flag %u cleared, as on entering the room\n", scene, pos[1],
                     (unsigned)k_loads[i].flag);
        }
}
