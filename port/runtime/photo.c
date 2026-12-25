/*
 * Photo mode, game side (port/gpu/ui/photo.cpp draws it).  While it is open the game stands still in pcmenu/pm_system.c's hold, as under
 * the system screen; here it is let go for one step when the player asks (GpuSettings.photo_step), and the renderer is told which actors
 * are the party, so that it can leave them out of the picture.  Nothing here changes the game.
 */
#include <stdint.h>

#include "gpu_ipc.h"
#include "hud_shared.h"
#include "xsg_rt.h"

extern void *xsg_gpu_shm_base(void);       /* gpu_client.cpp */
extern HudShared *xsg_hud_shared(void);     /* hud.c */
extern unsigned xsg_eg_steps_at(void);      /* eg_next.cpp */
extern unsigned char GameLoopState[];
extern char actor[];                        /* act_1.h, 64 of 0xa70 bytes */
typedef struct ObjectTask ObjectTask;
extern int unitTblGet(int side, ObjectTask ***table);

/* an actor (act_2.h): what it holds; a battle unit's actor (battle_init.c xsgUnitActor) */
enum { ACTORS = 64, ACT_SIZE = 0xa70, ACT_CHILDREN = 0x900, UNIT_ACTOR = 0x14, GLS_PLAYER = 0x04 };

static GpuSettings *settings(void)
{
    char *base = xsg_gpu_shm_base();
    return base ? (GpuSettings *)(base + XSG_GPU_SETTINGS_OFF) : NULL;
}

static int index_of(const char *a)
{
    const long off = (long)(a - actor);
    return a && off >= 0 && off < ACTORS * ACT_SIZE && off % ACT_SIZE == 0 ? (int)(off / ACT_SIZE) : -1;
}

/* the actor and what it holds (a weapon, a staff) */
static void add(uint32_t mask[2], const char *a)
{
    int i = index_of(a), k, n;
    if (i < 0)
        return;
    mask[i >> 5] |= 1u << (i & 31);
    n = *(const int *)(a + ACT_CHILDREN);
    for (k = 0; k < n && k < 7; k++) {
        const int c = index_of(*(char *const *)(a + ACT_CHILDREN + 4 + 4 * k));
        if (c >= 0)
            mask[c >> 5] |= 1u << (c & 31);
    }
}

/* The leader in the field; in a fight the party's units (their table is good while the fight's HUD is fresh) */
static void party(GpuSettings *s)
{
    uint32_t mask[2] = {0, 0};
    const HudShared *hud = xsg_hud_shared();
    const char *lead = *(char **)(GameLoopState + GLS_PLAYER);
    add(mask, lead);
    if (hud && hud->battle.h.frame && xsg_frame - hud->battle.h.frame <= 4) {
        ObjectTask **tbl;
        const int n = unitTblGet(0, &tbl);
        int i;
        for (i = 0; i < n && i < HUD_PARTY; i++)
            if (tbl[i])
                add(mask, *(char **)((char *)tbl[i] + UNIT_ACTOR));
    }
    __atomic_store_n(&s->photo_party[0], mask[0], __ATOMIC_RELAXED);
    __atomic_store_n(&s->photo_party[1], mask[1], __ATOMIC_RELAXED);
    __atomic_store_n(&s->photo_leader, (uint32_t)(index_of(lead) + 1), __ATOMIC_RELEASE);
}

/* Once per vblank and once per held tick, with GpuSettings.hold.  1: the game is to go on now (one step was asked for and has not come). */
int xsg_photo_step(unsigned hold)
{
    static unsigned seen, from, left;
    GpuSettings *s = settings();
    unsigned want;

    if (!s)
        return 0;
    want = __atomic_load_n(&s->photo_step, __ATOMIC_ACQUIRE);
    party(s);       /* (every vblank: photo mode reads it from the moment it opens, before the game stands) */
    if (!(hold & XSG_GPU_HOLD_PHOTO)) {
        seen = want, left = 0;
        return 0;
    }
    if (left) {
        /* (a scene that sends no steps goes on for a few vblanks at most) */
        if (xsg_eg_steps_at() == from && --left)
            return 1;
        left = 0;
    } else if (want != seen && hold == XSG_GPU_HOLD_PHOTO) {
        seen = want, from = xsg_eg_steps_at(), left = 8;
        return 1;
    }
    return 0;
}
