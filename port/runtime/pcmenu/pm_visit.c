/* The native PC menu: rooms not to save in during part of a visit.  See pm_visit.h. */
#include "pm_visit.h"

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
