/*
 * The field's map, game side: the room's ground and what stands on it, for xsg-gpu's minimap (map_shared.h).
 *
 * Called by GameRadarDraw (game_radar.c) in every field frame, before anything of the radar's own.  The ground is the
 * collision the leader walks on (Undulate.c: her own direct header of CurrentColiHead's, ground()), which ends where the walls
 * are; it is copied when a room is entered, when a script gives her another part and when it turns one of its triggers on
 * or off.  Nothing here changes the game.
 */
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "areamap.h"
#include "gpu_ipc.h"
#include "map_shared.h"
#include "xsg_rt.h"

extern void *xsg_gpu_shm_base(void);       /* gpu_client.cpp */
extern int xsg_ui_modern(void);
extern int xsg_map_cross(void);             /* map_1.c */
extern int xsg_freecam_yaw(float *yaw);     /* freecam.c */
extern int WIN_checkActiveWindow(void);
extern int XTK_getWindowOwner(void);
extern unsigned char GameLoopState[], MapUnit[], *CurrentColiHead;
extern void MAP_updateUnitDoor();           /* init_map_door.c: a door's unit is updated by it */
extern char CfCameraDefine[];

/* GameLoopState (game.c): the leader, the field's flags, the camera's (game_camera.c) */
enum { GLS_PLAYER = 0x04, GLS_FLAGS = 0x10, GLS_CAMERA_MODE = 0xC0, GLS_CAMERA_FLAGS = 0xC1 };
/* GLS_FLAGS: a script moves the player (0x10000, 0x20000), somebody talks (0x8000) */
enum { NOT_HERS = 0x38000 };
/* the leader (look_at_player.c GCPlayer); PL_GROUND: the walk-mesh part she walks on (get.h data_header, Chr.setID) */
enum { PL_POSITION = 0x10, PL_FACING = 0x54, PL_GROUND = 0x4E0 };
/* the map's units (game.c MapUnitSlot, checkItemBox; init_map_door.h DoorUnit) */
enum { UNIT = 0x300, UNIT_UPDATE = 0x04, UNIT_POSITION = 0x10, UNIT_MODEL = 0x80, UNIT_USED = 0xA2, UNIT_SERIAL = 0xA4,
       UNIT_EXTENT = 0xB0, UNIT_REST = 0xC0, UNIT_SYMBOL_KIND = 0x1A0, DOOR_LINKED = 0x1A5, DOOR_TYPE = 0x1A7 };
enum { UNIT_SYMBOL = 0x10000, UNIT_CAN_OPEN = 0x08000000, UNIT_SAVE = 0x20000000, UNIT_SHOP = 0x40000000, UNIT_DOOR = 0x80000000u };
enum { SYMBOL_EVS = 8, SYMBOL_RETURN = 9 };
/* the people (game_radar.c RadarActor, chr.h Actor): in use, hidden (Chr.setVisible(0)), left off the radar, the talk handler's name */
enum { ACTOR = 0xA70, ACTORS = 64, ACT_POSITION = 0x10, ACT_IN_USE = 0x86, ACT_PARENT = 0x8FC, ACT_TALK = 0x9F4 };
enum { ACT_HIDDEN = 8, ACT_OFF_RADAR = 0x80 };
extern unsigned char actor[];
/* the ground (Undulate.c UnduColiHead, UnduDataHeader, UnduTriangle) */
enum { HEAD_DIRECT = 4, GROUND_COUNT = 0, GROUND_VERTICES = 4, GROUND_TRIANGLES = 12, GROUND_ATTRS = 16, GROUND = 20, TRI = 0x18,
       TRI_CORNER = 8 };

static MapShared *shared(void)
{
    char *base = xsg_gpu_shm_base();
    return base ? (MapShared *)(base + XSG_GPU_MAP_OFF) : 0;
}

static void put(HudHead *dst, const HudHead *src, unsigned size)
{
    const unsigned s = dst->seq;
    __atomic_store_n(&dst->seq, s + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    memcpy(dst + 1, src + 1, size - sizeof *dst);
    dst->frame = xsg_frame;
    __atomic_store_n(&dst->seq, s + 2, __ATOMIC_RELEASE);
}

static unsigned u16at(const unsigned char *p, int off) { unsigned short v; memcpy(&v, p + off, 2); return v; }
static unsigned u32at(const unsigned char *p, int off) { unsigned v; memcpy(&v, p + off, 4); return v; }
static unsigned char *ptrat(const unsigned char *p, int off) { unsigned char *v; memcpy(&v, p + off, 4); return v; }
static float f32at(const unsigned char *p, int off) { float v; memcpy(&v, p + off, 4); return v; }

/* The room's ground: its header, 0 none (a room without collision of the usual kind).  Her own part of it (head[1] parts, one
   after the other), as the game walks her (get.c): a room's script can give her another (cf2180's shutter up adds its back),
   and the first lacks that floor.  The first while hers is not one of this room's. */
static unsigned char *ground(const unsigned char *player)
{
    const unsigned char *head = CurrentColiHead;
    unsigned char *g, *mine = ptrat(player, PL_GROUND);
    if (!head || (head[0] & 0x7f) != 2 || !head[1])
        return 0;
    g = ptrat(head, HEAD_DIRECT);
    if (g && mine > g && mine < g + head[1] * GROUND && (mine - g) % GROUND == 0)
        g = mine;
    return g && u16at(g, GROUND_COUNT) && ptrat(g, GROUND_VERTICES) && ptrat(g, GROUND_TRIANGLES) ? g : 0;
}
/* field_path.c: the mouse's way goes over the same */
unsigned char *xsg_ground(const unsigned char *player) { return ground(player); }

static unsigned attr_of(const unsigned char *g, const unsigned char *t)
{
    const unsigned char *table = ptrat(g, GROUND_ATTRS);
    const unsigned i = u16at(t, 0);
    return table ? u32at(table, (int)(8 * i)) : i;
}

/* What makes this room's ground what it is: where it lies, its size, its corners, and the triggers' attributes */
static unsigned fingerprint(const unsigned char *g)
{
    const unsigned char *tris = ptrat(g, GROUND_TRIANGLES), *verts = ptrat(g, GROUND_VERTICES);
    const unsigned n = u16at(g, GROUND_COUNT);
    unsigned h = 2166136261u, i;
#define MIX(v) (h = (h ^ (unsigned)(v)) * 16777619u)
    MIX((unsigned)(uintptr_t)g), MIX((unsigned)(uintptr_t)verts), MIX(n);
    MIX(u32at(verts, (int)u16at(tris, TRI_CORNER))), MIX(u32at(verts, (int)u16at(tris + (n - 1) * TRI, TRI_CORNER) + 8));
    for (i = 0; i < n; i++)
        MIX(attr_of(g, tris + i * TRI));
#undef MIX
    return h;
}

/* which of the ground's triggers (attribute bits 0x1f00: n, entered(n - 1)) are there, and which are on (0xe000 clear) */
static void triggers(const unsigned char *g, unsigned *active, unsigned *present)
{
    const unsigned char *tris = ptrat(g, GROUND_TRIANGLES);
    const unsigned n = u16at(g, GROUND_COUNT);
    *active = *present = 0;
    for (unsigned i = 0; i < n; i++) {
        const unsigned a = attr_of(g, tris + i * TRI), t = a >> 8 & 0x1f;
        if (t) {
            *present |= 1u << (t - 1);
            *active |= (a & 0xe000) ? 0 : 1u << (t - 1);
        }
    }
}

static MapPlan plan;
static MapNow now;
static unsigned last_print;

static void publish_plan(MapShared *sh, const unsigned char *g, unsigned print)
{
    const unsigned char *tris = ptrat(g, GROUND_TRIANGLES), *verts = ptrat(g, GROUND_VERTICES);
    unsigned n = u16at(g, GROUND_COUNT), i, k;

    if (n > MAP_TRIS) {
        xsg_logf("[minimap] %u triangles of ground, %u shown\n", n, (unsigned)MAP_TRIS);
        n = MAP_TRIS;
    }
    for (i = 0; i < n; i++) {
        const unsigned char *t = tris + i * TRI;
        MapTri *m = &plan.tri[i];
        for (k = 0; k < 3; k++) {
            const unsigned char *v = verts + u16at(t, TRI_CORNER + 2 * (int)k);
            m->x[k] = f32at(v, 0), m->y[k] = f32at(v, 4), m->z[k] = f32at(v, 8);
        }
        m->attr = (int32_t)(attr_of(g, t) & 0xffff);
    }
    plan.n = (int32_t)n;
    plan.room++;
    last_print = print;
    put(&sh->plan.h, &plan.h, (unsigned)(offsetof(MapPlan, tri) + n * sizeof(MapTri)));
}

static int is_door(const unsigned char *u)
{
    return (u32at(u, 0) & UNIT_DOOR) && ptrat(u, UNIT_UPDATE) == (unsigned char *)MAP_updateUnitDoor && ptrat(u, UNIT_MODEL);
}

/* A door's leaf: where it rests, which way it spans, and its door's type and state.  The second leaf of a pair (type 3) moves
   with the first (whose DOOR_LINKED it is), which says how the pair opens. */
static void door(const unsigned char *u, int i, int at)
{
    const unsigned char *model = ptrat(u, UNIT_MODEL), *lead = u;
    for (int k = 0; k < 64 && u[DOOR_TYPE] == 3; k++)
        if (is_door(MapUnit + k * UNIT) && MapUnit[k * UNIT + DOOR_LINKED] == i)
            lead = MapUnit + k * UNIT;
    now.mark[at].x = f32at(u, UNIT_REST), now.mark[at].y = f32at(u, UNIT_REST + 4), now.mark[at].z = f32at(u, UNIT_REST + 8);
    now.mark[at].turn = atan2f(f32at(model, 8), f32at(model, 0));     /* the leaf's own x, across the way through */
    now.mark[at].size = f32at(u, UNIT_EXTENT);
    now.mark[at].state = lead[DOOR_TYPE] | (lead[UNIT_USED] ? MAP_DOOR_OPEN : 0);
}

/* areamap.c: a door only a script opens (type 2) stands closed within reach of (x, z), so the exit there waits on the story: its
   map unit's serial (the scripts' number for it, areamap_holds.h), -1 none */
int xsg_minimap_held_door(float x, float z, float reach)
{
    for (int i = 0; i < 64; i++) {
        const unsigned char *u = MapUnit + i * UNIT;
        if ((short)u16at(u, UNIT_SERIAL) == -1 || !is_door(u) || u[DOOR_TYPE] != 2 || u[UNIT_USED])
            continue;
        const float dx = f32at(u, UNIT_REST) - x, dz = f32at(u, UNIT_REST + 8) - z;
        if (dx * dx + dz * dz <= reach * reach)
            return (short)u16at(u, UNIT_SERIAL);
    }
    return -1;
}

static void marks(void)
{
    int i;
    now.n = 0;
    for (i = 0; i < 64 && now.n < MAP_MARKS; i++) {
        const unsigned char *u = MapUnit + i * UNIT;
        const unsigned flags = u32at(u, 0);
        const short symbol = (short)u16at(u, UNIT_SYMBOL_KIND);
        int kind = 0;
        if ((short)u16at(u, UNIT_SERIAL) == -1)
            continue;
        if ((flags & UNIT_SYMBOL) && (flags & UNIT_SAVE))
            kind = MAP_MARK_SAVE;
        else if ((flags & UNIT_SYMBOL) && (flags & UNIT_SHOP))
            kind = MAP_MARK_SHOP;
        else if ((flags & UNIT_SYMBOL) && (symbol == SYMBOL_EVS || symbol == SYMBOL_RETURN))
            kind = symbol == SYMBOL_EVS ? MAP_MARK_EVS : MAP_MARK_RETURN;
        else if ((flags & UNIT_CAN_OPEN) && !u[UNIT_USED])
            kind = MAP_MARK_CHEST;      /* (xsg-gpu shows them only when asked to: [display] minimap_chests) */
        else if (is_door(u))
            kind = MAP_MARK_DOOR;
        if (!kind)
            continue;
        now.mark[now.n].kind = kind;
        now.mark[now.n].x = f32at(u, UNIT_POSITION);
        now.mark[now.n].y = f32at(u, UNIT_POSITION + 4);
        now.mark[now.n].z = f32at(u, UNIT_POSITION + 8);
        now.mark[now.n].turn = now.mark[now.n].size = 0;
        now.mark[now.n].state = 0;
        if (kind == MAP_MARK_DOOR)
            door(u, i, now.n);
        now.n++;
    }
}

/* somebody the radar shows (game_radar.c CheckActorExist, RadarPublish) */
static int person(const unsigned char *a, const unsigned char *player)
{
    return a != player && (short)u16at(a, ACT_IN_USE) > 0 && !ptrat(a, ACT_PARENT) && !(u32at(a, 0) & (ACT_HIDDEN | ACT_OFF_RADAR));
}

/* The shops people keep: a mark on the person, where they are and only while the script has them in the room.  A counter's own
   talk point is hidden: its mark goes on the person nearest it (cf2051's stands behind it), else on the counter. */
static void keepers(const unsigned char *player)
{
    int i, j, k;
    if (!xsg_areamap_keeper(0))
        return;
    for (i = 0; i < ACTORS && now.n < MAP_MARKS; i++) {
        const unsigned char *a = actor + i * ACTOR, *at = a;
        const char *talk = (const char *)ptrat(a, ACT_TALK);
        float best = 1.5f, x, z;
        if ((short)u16at(a, ACT_IN_USE) <= 0 || ptrat(a, ACT_PARENT) || !talk || !xsg_areamap_keeper(talk))
            continue;
        if (u32at(a, 0) & ACT_HIDDEN) {
            for (j = 0; j < ACTORS; j++) {
                const unsigned char *b = actor + j * ACTOR;
                const float d = hypotf(f32at(b, ACT_POSITION) - f32at(a, ACT_POSITION), f32at(b, ACT_POSITION + 8) - f32at(a, ACT_POSITION + 8));
                if (d < best && person(b, player))
                    best = d, at = b;
            }
        } else if (!person(a, player)) {
            continue;
        }
        x = f32at(at, ACT_POSITION), z = f32at(at, ACT_POSITION + 8);
        for (k = 0; k < now.n && !(now.mark[k].state == MAP_MARK_PERSON && now.mark[k].x == x && now.mark[k].z == z); k++)
            ;
        if (k < now.n)
            continue;                   /* cf2050's keeper and the counter in front: one mark */
        now.mark[now.n].kind = MAP_MARK_SHOP;
        now.mark[now.n].x = x, now.mark[now.n].y = f32at(at, ACT_POSITION + 4), now.mark[now.n].z = z;
        now.mark[now.n].turn = now.mark[now.n].size = 0;
        now.mark[now.n++].state = MAP_MARK_PERSON;
    }
}

/* game_radar.c GameRadarDraw: once a field frame */
void xsg_minimap_frame(void)
{
    MapShared *sh = shared();
    const unsigned char *player = ptrat(GameLoopState, GLS_PLAYER);
    const unsigned char *g;
    unsigned print, active, present;
    float yaw;

    if (!sh || !xsg_ui_modern() || !player || !(g = ground(player)))
        return;
    triggers(g, &active, &present);
    xsg_areamap_frame(active, present);      /* where the player has been counts in scenes too */
    /* the player's to walk: no script, talk, window or scene camera has the leader */
    if ((u32at(GameLoopState, GLS_FLAGS) & NOT_HERS) || WIN_checkActiveWindow() || XTK_getWindowOwner() ||
        GameLoopState[GLS_CAMERA_MODE] == 0xff || (GameLoopState[GLS_CAMERA_FLAGS] & 8))
        return;
    print = fingerprint(g);
    if (print != last_print || !plan.room)
        publish_plan(sh, g, print);
    now.shown = 0x80 - xsg_map_cross();
    now.room = plan.room;
    now.x = f32at(player, PL_POSITION), now.y = f32at(player, PL_POSITION + 4), now.z = f32at(player, PL_POSITION + 8);
    now.facing = f32at(player, PL_FACING);
    /* the stick's directions go by it: the third-person camera's, else the room's (look_at_player.c) */
    now.yaw = xsg_freecam_yaw(&yaw) ? yaw : f32at((const unsigned char *)CfCameraDefine, 0x34);
    marks();
    keepers(player);
    put(&sh->now.h, &now.h, (unsigned)(offsetof(MapNow, mark) + (unsigned)now.n * sizeof now.mark[0]));
}

_Static_assert(XSG_GPU_HUD_OFF + sizeof(HudShared) <= XSG_GPU_MAP_OFF && XSG_GPU_MAP_OFF + sizeof(MapShared) <= XSG_GPU_HDR,
               "the map lies in the header page, after the HUD");
