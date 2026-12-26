/*
 * The fight's areas for its units' models and motion packs (src/ov01/data_unit_org_get.c), larger than the PS2's.
 *
 * The PS2 lays them out one after another from 0x1000000 (OV01 mdlAdrTbl, motAdrTbl): a model area of 0x180000 bytes for
 * each of the party's three, 0x100000 for each of the enemies' three, 0x1e000 for the party's third weapon; then the
 * motion packs, 0x40000 for each of the party, 0x32000 for each enemy and 0x10000 for one all share, and right after them
 * the music and the sound banks.  A unit's model fills its area from the bottom and its weapons fill it from the top; its
 * motion pack likewise, the motions of its weapons from the top.  Nothing checks that they fit, and on the disc eleven
 * enemies have a model or a motion pack larger than their area (boss_021's model is 0x192000 bytes, boss_016's motions
 * 0x6e000; .work/tools/oldbugs/fights.py lists them and the fights they are in).  What runs over lands in the next
 * unit's area, or past the last one in the music: a model breaks or the fight stops.
 *
 * Here every area has room for the largest file of its kind on the disc, and more for a mod's.  The first model area
 * stays at 0x1000000: the field leaves its leader's model there, and the fight takes it over (dataLeaderChk); with the
 * others gone from there it has its room as well.  The rest lie in the program's own memory, which the port's DMA and
 * the renderer read as they read RAM (gs_bridge.cpp Ptr).  Pages are only taken as the files fill them.
 */
#include <stdint.h>

#include "xsg_battle_room.h"
#include "xsg_rt.h"

static unsigned char mdl_room[5][XSG_BATTLE_MDL_AREA] __attribute__((aligned(4096)));
static unsigned char wpn_room[XSG_BATTLE_SHARED_AREA] __attribute__((aligned(4096)));
static unsigned char mot_room[6][XSG_BATTLE_MOT_AREA] __attribute__((aligned(4096)));
static unsigned char mot_shared[XSG_BATTLE_SHARED_AREA] __attribute__((aligned(4096)));

unsigned xsg_battle_mdl_area(int i)
{
    if (i == 0)
        return 0x1000000u;
    return (unsigned)(uintptr_t)(i < 6 ? mdl_room[i - 1] : wpn_room);
}

unsigned xsg_battle_mot_area(int i)
{
    return (unsigned)(uintptr_t)(i < 6 ? mot_room[i] : mot_shared);
}

void xsg_battle_room_check(const char *what, const char *name, unsigned lo, unsigned bytes, unsigned area,
                           unsigned area_bytes)
{
    if (lo < area || lo + bytes > area + area_bytes)
        xsg_logf("[battle] %s %s (0x%x bytes at 0x%08x) does not fit its area 0x%08x-0x%08x\n", what, name, bytes, lo,
                 area, area + area_bytes);
}
