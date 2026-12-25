/*
 * The mouse's way to a clicked spot, person or door (port/docs/MOUSE.md, mouse.cpp): planned once per click, over the floor
 * the leader walks on (minimap.c ground(): her own part of the room's collision, Undulate.c), past what the game stops her
 * with (look_at_player.c HitCheckActor's pillars of people, init_uwamono_sys.c HitCheckMapUnit's circles and boxes: bodies,
 * crates, closed doors).  Where the straight line is free it is the way, as before; otherwise the shortest way between the
 * floor's inner corners and round what stands on it, kept off the walls by more than her width.  Nothing here moves her:
 * mouse.cpp steers the stick through these points.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "field_path.h"
#include "xsg_rt.h"

extern unsigned char MapUnit[], *xsg_ground(const unsigned char *player);   /* minimap.c */
extern char actor[];
extern int CheckActorExist(void *actor);
extern float D_004D7C34, D_004D7C38;    /* HitCheckActor: the least radius that counts, the most height apart */
extern float D_004D7ED0, D_004D7ED4;    /* HitCheckMapUnitAt: a unit's height counts so much over it, and this far under */

#define F32(p, off) (*(const float *)((const unsigned char *)(p) + (off)))
#define U16(p, off) (*(const unsigned short *)((const unsigned char *)(p) + (off)))
#define S16(p, off) (*(const short *)((const unsigned char *)(p) + (off)))
#define U32(p, off) (*(const unsigned *)((const unsigned char *)(p) + (off)))
#define PTR(p, off) (*(const unsigned char *const *)((const unsigned char *)(p) + (off)))

/* the ground (Undulate.c UnduDataHeader, UnduTriangle), the actors (act_1.h), the map's units (init_uwamono_sys.c) */
enum { GROUND_COUNT = 0x00, GROUND_VERTICES = 0x04, GROUND_TRIANGLES = 0x0C, GROUND_ATTRS = 0x10, TRI = 0x18, TRI_CORNER = 0x08,
       TRI_NEIGHBOUR = 0x10 };
enum { ACTORS = 64, ACTOR = 0xA70, ACT_POSITION = 0x10, ACT_RADIUS = 0x9E8, PL_FACING = 0x54 };
enum { UNITS = 64, UNIT = 0x300, UNIT_POSITION = 0x10, UNIT_BASIS = 0x80, UNIT_SIZE = 0xB0, UNIT_HEIGHT = 0xB4, UNIT_DEPTH = 0xB8,
       UNIT_SERIAL = 0xA4, UNIT_SHAPE = 0x1CD };
enum { UNIT_STOPS = 0x10000, UNIT_PASSED = 0x100000, DOOR_LINKED = 0x1A5, DOOR_TYPE = 0x1A7, DOOR_AUTO = 1 };
static const unsigned kUnitDoor = 0x80000000u;  /* init_map_door.c: a door, its other leaf, its kind (AutoDoorFunc: opens as she comes) */

enum { MAXT = 2048, MAXE = 4096, MAXCELLS = 16384, MAXENT = 16384, MAXN = 1024, MAXO = 96 };
enum { kBudget = 8000, kWide = 3000 };  /* ways between places one plan looks at, at most (about 1 us each): straight beyond,
                                           no hitch; of them for each of the wider ways */

static const float kWall = 0.30f;       /* off the walls on the way (her centre: the floor ends where she can stand) */
static const float kTight = 0.12f;      /* ... where that leaves no way (a narrow door) */
static const float kSlim = 0.04f;       /* ... and where that leaves none either (steps, a gap in a railing narrower than her) */
static const float kLine = 0.02f;       /* ... down to along the middle of one this narrow (steps 7 cm wide in MC_DYU04) */
static const float kSlimCost = 1.0f;    /* a place that near the rim counts as so much further: only the narrow part is taken so */
static const float kStraight = 0.10f;   /* the straight line: clear of the walls by this */
static const float kClear = 0.10f;      /* ... and of what stands there, beyond where it stops her */
static const float kSlope = 0.25f;      /* a way off a wall leaves it so steeply at least (1 in 4) */
static const float kSample = 0.15f;     /* the line looked at so often */
static const float kLayer = 1.2f;       /* walls further over or under are another floor's (a gallery) */

float xsg_path_last[1 + 2 * XSG_PATH_MAX];

static const unsigned char *g_tris, *g_verts, *g_attrs;
static int g_n;
static short g_next[MAXT][3];           /* the neighbour across each edge, -1 none or not walked on */

static struct { float x0, z0, x1, z1, y0, y1, nx, nz; int t; } g_edge[MAXE];      /* the floor's rim, inside on the left */
static int g_edges;
static float g_minx, g_minz, g_cell;
static int g_gw, g_gh, g_head[MAXCELLS];
static struct { int edge, next; } g_ent[MAXENT];
static int g_ents;

static struct { int round; float x, y, z, r, dx, dz, sx, sz, lo, hi; } g_ob[MAXO];   /* a pillar (round) or a box, for her
                                                                                      at heights lo to hi */
static int g_obs;
static unsigned short g_mark[MAXE], g_stamp;   /* clear_way(): the rim edges looked at for this way already */

static struct { float x, z, y, w, g, f; int t, from, state, tried; } g_node[MAXN];   /* w: how near the rim it may go; tried:
                                                                                     the settled ways to it looked at */
static int g_nodes;
static float g_door[MAXT][3];           /* edge_room(): the most room seen along each edge, and how many looks it took, kept */
static unsigned short g_seen[MAXT][3];  /* while the floor is the same (floor_key()) */
static unsigned g_door_key;
static unsigned char g_open[MAXT];      /* reachable(): the triangles she can get to in this pass, */
static unsigned char g_pass[MAXT];      /* ... the edges she gets through (bit k: edge k), */
static unsigned char g_near[MAXT];      /* ... corridor(): those along the way and round it */
static int g_budget;                    /* the ways between places a plan may still look at (free_way()) */

static int logging(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("XSG_MOUSE_LOG") != 0;
    return on;
}

static const unsigned char *tri(int i) { return g_tris + i * TRI; }
static const float *corner(int t, int k) { return (const float *)(g_verts + U16(tri(t), TRI_CORNER + 2 * (k % 3))); }
static unsigned attr(int t)
{
    const unsigned i = U16(tri(t), 0);
    return g_attrs ? U32(g_attrs, 8 * i) : i;
}
static int walkable(int t) { return !(attr(t) & 7); }        /* bits 0..2: walls by the room's mode (CheckWallAttr) */
static int trigger(int t)                                    /* a walk-in trigger that is on (game.c checkAttr): its number */
{
    const unsigned a = attr(t);
    return (a >> 8 & 0x1f) && !(a & 0xe000) ? (int)(a >> 8 & 0x1f) : 0;
}

static float side(const float *a, const float *b, float x, float z) { return (b[0] - a[0]) * (z - a[2]) - (b[2] - a[2]) * (x - a[0]); }
static int over(int t, float x, float z)
{
    const float s0 = side(corner(t, 0), corner(t, 1), x, z), s1 = side(corner(t, 1), corner(t, 2), x, z),
                s2 = side(corner(t, 2), corner(t, 0), x, z);
    return (s0 >= -1e-6f && s1 >= -1e-6f && s2 >= -1e-6f) || (s0 <= 1e-6f && s1 <= 1e-6f && s2 <= 1e-6f);
}
static float height(int t, float x, float z)
{
    const float *a = corner(t, 0), *b = corner(t, 1), *c = corner(t, 2), area = side(a, b, c[0], c[2]);
    if (fabsf(area) < 1e-6f)
        return a[1];
    return a[1] + (b[1] - a[1]) * side(c, a, x, z) / area + (c[1] - a[1]) * side(a, b, x, z) / area;
}
static int same(const float *a, const float *b) { return fabsf(a[0] - b[0]) < 0.01f && fabsf(a[1] - b[1]) < 0.05f && fabsf(a[2] - b[2]) < 0.01f; }

/* The floor walked on under (x, z): of those one over the other the one nearest to y.  -1 none */
static int locate(float x, float y, float z)
{
    int t, best = -1;
    float off = 1e9f;
    for (t = 0; t < g_n; t++)
        if (walkable(t) && over(t, x, z) && fabsf(height(t, x, z) - y) < off)
            off = fabsf(height(t, x, z) - y), best = t;
    return best;
}

/* The rim of the floor, and a grid over it to find what of it is near; 0 where that is more than the tables here hold */
static int rim(void)
{
    float maxx = -1e9f, maxz = -1e9f;
    int t, k, e;

    g_edges = g_ents = 0;
    g_minx = g_minz = 1e9f;
    for (t = 0; t < g_n; t++)
        for (k = 0; k < 3; k++) {
            const short o = S16(tri(t), TRI_NEIGHBOUR + 2 * k);
            const float *a = corner(t, k), *b = corner(t, k + 1);
            int n = o >= 0 && o % TRI == 0 && o / TRI < g_n ? o / TRI : -1;
            /* a neighbour shares the edge, and is walked on */
            if (n >= 0 && !(walkable(n) && ((same(corner(n, 0), a) || same(corner(n, 1), a) || same(corner(n, 2), a)) &&
                                            (same(corner(n, 0), b) || same(corner(n, 1), b) || same(corner(n, 2), b)))))
                n = -1;
            g_next[t][k] = (short)n;
            if (!walkable(t))
                continue;
            g_minx = fminf(g_minx, a[0]), g_minz = fminf(g_minz, a[2]), maxx = fmaxf(maxx, a[0]), maxz = fmaxf(maxz, a[2]);
            if (n < 0) {
                const float *c = corner(t, k + 2), *p = a, *q = b;
                float dx, dz, len;
                if (side(a, b, c[0], c[2]) < 0)
                    p = b, q = a;
                dx = q[0] - p[0], dz = q[2] - p[2], len = sqrtf(dx * dx + dz * dz);
                if (len < 1e-4f)
                    continue;
                if (g_edges == MAXE)
                    return 0;
                g_edge[g_edges].x0 = p[0], g_edge[g_edges].z0 = p[2], g_edge[g_edges].x1 = q[0], g_edge[g_edges].z1 = q[2];
                g_edge[g_edges].y0 = p[1], g_edge[g_edges].y1 = q[1], g_edge[g_edges].nx = -dz / len, g_edge[g_edges].nz = dx / len;
                g_edge[g_edges].t = t;
                g_edges++;
            }
        }
    if (maxx < g_minx)
        return 0;               /* nothing of it walked on: no grid to make */
    g_cell = 2.0f;
    while ((int)((maxx - g_minx) / g_cell + 1) * (int)((maxz - g_minz) / g_cell + 1) > MAXCELLS)
        g_cell *= 1.5f;
    g_gw = (int)((maxx - g_minx) / g_cell) + 1, g_gh = (int)((maxz - g_minz) / g_cell) + 1;
    for (k = 0; k < g_gw * g_gh; k++)
        g_head[k] = -1;
    for (e = 0; e < g_edges; e++) {
        const int x0 = (int)((fminf(g_edge[e].x0, g_edge[e].x1) - g_minx) / g_cell), x1 = (int)((fmaxf(g_edge[e].x0, g_edge[e].x1) - g_minx) / g_cell);
        const int z0 = (int)((fminf(g_edge[e].z0, g_edge[e].z1) - g_minz) / g_cell), z1 = (int)((fmaxf(g_edge[e].z0, g_edge[e].z1) - g_minz) / g_cell);
        int i, j;
        for (i = x0; i <= x1; i++)
            for (j = z0; j <= z1; j++) {
                if (g_ents == MAXENT)
                    return 0;
                g_ent[g_ents].edge = e, g_ent[g_ents].next = g_head[j * g_gw + i];
                g_head[j * g_gw + i] = g_ents++;
            }
    }
    return 1;
}

/* How far (px, pz) is from rim edge e, and its height there in *y (a step's side goes up with the step) */
static float to_edge(int e, float px, float pz, float *y)
{
    const float x0 = g_edge[e].x0, z0 = g_edge[e].z0, dx = g_edge[e].x1 - x0, dz = g_edge[e].z1 - z0, n = dx * dx + dz * dz;
    const float k = n > 0 ? fmaxf(0.0f, fminf(1.0f, ((px - x0) * dx + (pz - z0) * dz) / n)) : 0;
    *y = g_edge[e].y0 + (g_edge[e].y1 - g_edge[e].y0) * k;
    return hypotf(px - x0 - k * dx, pz - z0 - k * dz);
}

/* How far (x, z) at height y is from the rim of its floor, looked for up to `most` */
static float room(float x, float y, float z, float most)
{
    const int i0 = (int)floorf((x - most - g_minx) / g_cell), i1 = (int)floorf((x + most - g_minx) / g_cell);
    const int j0 = (int)floorf((z - most - g_minz) / g_cell), j1 = (int)floorf((z + most - g_minz) / g_cell);
    float best = most;
    int i, j, k;
    for (i = i0 < 0 ? 0 : i0; i <= i1 && i < g_gw; i++)
        for (j = j0 < 0 ? 0 : j0; j <= j1 && j < g_gh; j++)
            for (k = g_head[j * g_gw + i]; k >= 0; k = g_ent[k].next) {
                float ey;
                const float d = to_edge(g_ent[k].edge, x, z, &ey);
                if (fabsf(ey - y) < kLayer)
                    best = fminf(best, d);
            }
    return best;
}

/* How far (x, z) is outside what stands there (negative: in it) */
static float apart(int o, float x, float z)
{
    if (g_ob[o].round)
        return hypotf(x - g_ob[o].x, z - g_ob[o].z) - g_ob[o].r;
    {
        const float u = (x - g_ob[o].x) * g_ob[o].dx + (z - g_ob[o].z) * g_ob[o].dz;
        const float v = (z - g_ob[o].z) * g_ob[o].dx - (x - g_ob[o].x) * g_ob[o].dz;
        const float qx = fabsf(u) - g_ob[o].sx, qz = fabsf(v) - g_ob[o].sz;
        return hypotf(fmaxf(qx, 0.0f), fmaxf(qz, 0.0f)) + fminf(fmaxf(qx, qz), 0.0f);
    }
}
static float clearance(float x, float y, float z)
{
    float best = 1e9f;
    int o;
    for (o = 0; o < g_obs; o++)
        if (y >= g_ob[o].lo && y <= g_ob[o].hi)
            best = fminf(best, apart(o, x, z));
    return best;
}

/* Along the floor from (ax, az) in triangle t straight to (bx, bz): 1 if it gets there (*end: the triangle there), 0 where the
   floor ends, a wall or (when `trig` is not -1) a walk-in trigger other than trig and trig2 is in the way (*got: how far of
   the way it came) */
static int walk(int t, float ax, float az, float bx, float bz, int trig, int trig2, int *end, float *got)
{
    const float dx = bx - ax, dz = bz - az;
    float at = 0;
    int from = -1, n;

    *got = 0;
    for (n = 0; n < 1024; n++) {
        /* which way round the triangle goes: only the edges the line leaves it by count (from on its rim, inward, is no way out);
           a triangle of no area (MC_KAS17 has them between two others) has no inside, any edge but the one come by */
        const float turn = side(corner(t, 0), corner(t, 1), corner(t, 2)[0], corner(t, 2)[2]);
        float out = 2;
        int k, edge = -1, next;
        if (over(t, bx, bz)) {
            *end = t, *got = 1;
            return 1;
        }
        for (k = 0; k < 3; k++) {
            const float *a = corner(t, k), *b = corner(t, k + 1);
            const float ex = b[0] - a[0], ez = b[2] - a[2], den = dx * ez - dz * ex;
            float along, on;
            if (fabsf(den) < 1e-9f || (fabsf(turn) > 1e-6f && turn * den <= 0) || (from >= 0 && g_next[t][k] == from))
                continue;
            along = ((a[0] - ax) * ez - (a[2] - az) * ex) / den;
            on = ((a[0] - ax) * dz - (a[2] - az) * dx) / den;
            if (on < -1e-4f || on > 1.0001f || along < at - 1e-5f)
                continue;
            if (along < out)
                out = along, edge = k;
        }
        if (edge < 0 || out >= 1) {
            *end = t, *got = edge < 0 ? at : 1;
            return edge >= 0;
        }
        at = out, *got = at, *end = t;
        next = g_next[t][edge];
        if (next < 0 || (trig != -1 && trigger(next) && trigger(next) != trig && trigger(next) != trig2))
            return 0;
        from = t, t = next;
    }
    return 0;
}

/* How far (px, pz) is from the segment a b, and how near two segments come (0 crossing) */
static float pt_seg(float px, float pz, float ax, float az, float bx, float bz)
{
    const float ex = bx - ax, ez = bz - az, ll = ex * ex + ez * ez;
    const float f = ll > 1e-12f ? fminf(1, fmaxf(0, ((px - ax) * ex + (pz - az) * ez) / ll)) : 0;
    return hypotf(ax + ex * f - px, az + ez * f - pz);
}
static float seg_seg(float ax, float az, float bx, float bz, float cx, float cz, float dx, float dz)
{
    const float s1 = (bx - ax) * (cz - az) - (bz - az) * (cx - ax), s2 = (bx - ax) * (dz - az) - (bz - az) * (dx - ax);
    const float s3 = (dx - cx) * (az - cz) - (dz - cz) * (ax - cx), s4 = (dx - cx) * (bz - cz) - (dz - cz) * (bx - cx);
    if (((s1 < 0 && s2 > 0) || (s1 > 0 && s2 < 0)) && ((s3 < 0 && s4 > 0) || (s3 > 0 && s4 < 0)))
        return 0;
    return fminf(fminf(pt_seg(cx, cz, ax, az, bx, bz), pt_seg(dx, dz, ax, az, bx, bz)),
                 fminf(pt_seg(ax, az, cx, cz, dx, dz), pt_seg(bx, bz, cx, cz, dx, dz)));
}

/* From node a to node b: along the floor to b's own (not a floor over or under it), `wall` off the rim and clear of what
   stands there.  Near a node off the rim by less (where she stands, what was clicked) as near as that, growing away from it
   by `slope` a metre (a way that leaves a wall slantwise; 0: never nearer than the nearer end, the straight line along a wall).
   Looked at every kSample along it, but only against the rim edges and things that come that near the line at all */
static int clear_way(int a, int b, float wall, float wa, float wb, float slope, int trig, int trig2)
{
    const float ax = g_node[a].x, az = g_node[a].z, bx = g_node[b].x, bz = g_node[b].z, len = hypotf(bx - ax, bz - az);
    const float ya = g_node[a].y, yb = g_node[b].y;
    const int steps = (int)(len / kSample) + 1;
    const int i0 = (int)floorf((fminf(ax, bx) - wall - g_minx) / g_cell), i1 = (int)floorf((fmaxf(ax, bx) + wall - g_minx) / g_cell);
    const int j0 = (int)floorf((fminf(az, bz) - wall - g_minz) / g_cell), j1 = (int)floorf((fmaxf(az, bz) + wall - g_minz) / g_cell);
    float got, ca, cb;
    int end, i, j, k, o;

    if (!walk(g_node[a].t, ax, az, bx, bz, trig, trig2, &end, &got))
        return 0;
    if (end != g_node[b].t && fabsf(height(end, bx, bz) - yb) > 0.6f)
        return 0;
    if (++g_stamp == 0) {
        memset(g_mark, 0, sizeof g_mark);
        g_stamp = 1;
    }
    for (i = i0 < 0 ? 0 : i0; i <= i1 && i < g_gw; i++)
        for (j = j0 < 0 ? 0 : j0; j <= j1 && j < g_gh; j++) {
            if (pt_seg(g_minx + (i + 0.5f) * g_cell, g_minz + (j + 0.5f) * g_cell, ax, az, bx, bz) > wall + g_cell * 0.7072f)
                continue;
            for (k = g_head[j * g_gw + i]; k >= 0; k = g_ent[k].next) {
                const int e = g_ent[k].edge;
                int n;
                if (g_mark[e] == g_stamp)
                    continue;
                g_mark[e] = g_stamp;
                if (seg_seg(ax, az, bx, bz, g_edge[e].x0, g_edge[e].z0, g_edge[e].x1, g_edge[e].z1) >= wall - 1e-3f)
                    continue;
                for (n = 0; n <= steps; n++) {
                    const float f = (float)n / (float)steps, need = fminf(wall, fminf(wa + slope * f * len, wb + slope * (1 - f) * len));
                    float ey;
                    if (to_edge(e, ax + (bx - ax) * f, az + (bz - az) * f, &ey) < need - 1e-3f && fabsf(ey - (ya + (yb - ya) * f)) < kLayer)
                        return 0;
                }
            }
        }
    ca = clearance(ax, ya, az), cb = clearance(bx, yb, bz);
    for (o = 0; o < g_obs; o++) {
        if (g_ob[o].hi < fminf(ya, yb) || g_ob[o].lo > fmaxf(ya, yb) ||
            pt_seg(g_ob[o].x, g_ob[o].z, ax, az, bx, bz) - (g_ob[o].round ? g_ob[o].r : hypotf(g_ob[o].sx, g_ob[o].sz)) >= kClear)
            continue;
        for (i = 0; i <= steps; i++) {
            const float f = (float)i / (float)steps, y = ya + (yb - ya) * f;
            const float free_ = fminf(kClear, fminf(ca + slope * f * len, cb + slope * (1 - f) * len));
            if (y >= g_ob[o].lo && y <= g_ob[o].hi && apart(o, ax + (bx - ax) * f, az + (bz - az) * f) < free_ - 1e-3f)
                return 0;
        }
    }
    return 1;
}

static int add_node(float x, float z, float y, int t)
{
    if (g_nodes >= MAXN || t < 0)
        return -1;
    g_node[g_nodes].x = x, g_node[g_nodes].z = z, g_node[g_nodes].y = y, g_node[g_nodes].t = t, g_node[g_nodes].w = 1e9f;
    g_node[g_nodes].g = 1e9f, g_node[g_nodes].from = -1, g_node[g_nodes].state = 0;
    return g_nodes++;
}

/* The floor as it is now, corners and what is walked on (the game turns walls and triggers on and off): FNV-1a */
static unsigned floor_key(void)
{
    unsigned h = 2166136261u ^ (unsigned)g_n;
    int t, k, i;
    for (t = 0; t < g_n; t++) {
        const unsigned a = attr(t);
        for (k = 0; k < 3; k++)
            for (i = 0; i < 12; i++)
                h = (h ^ ((const unsigned char *)corner(t, k))[i]) * 16777619u;
        for (i = 0; i < 4; i++)
            h = (h ^ (a >> (8 * i) & 0xff)) * 16777619u;
    }
    return h;
}

/* Whether triangle t's edge k (to a neighbour walked on) has `want` of room somewhere along it, looked at every 0.1 m from
   its middle out (most have it there) as far as needed, what was seen kept while the floor is the same */
static int edge_room(int t, int k, float want)
{
    const float *a = corner(t, k), *b = corner(t, k + 1);
    const int n = (int)(hypotf(b[0] - a[0], b[2] - a[2]) / 0.1f) + 1;
    for (; g_door[t][k] < want && g_seen[t][k] <= n; g_seen[t][k]++) {
        const int i = g_seen[t][k];
        const float f = (float)(n / 2 + (i & 1 ? (i + 1) / 2 : -(i / 2))) / (float)n;
        g_door[t][k] = fmaxf(g_door[t][k], room(a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f, a[2] + (b[2] - a[2]) * f, kWall));
    }
    return g_door[t][k] >= want;
}

/* The triangles she can get to from triangle `from` through edges with `wall` of room somewhere along them (any within
   near_a of her and near_b of the goal, where a way from or to them may be narrower), not over a walk-in trigger other
   than trig and trig2 (clear_way's rules, what stands there left out).  Only places on those are looked at: in the search
   a place cut off is looked at once for every place settled, and a big floor's search took 100 ms by them */
static void reachable(int from, float wall, const float *at, float near_a, float gx, float gz, float near_b, int trig, int trig2)
{
    static short queue[MAXT];
    int head = 0, tail = 0, k;
    memset(g_open, 0, sizeof g_open);
    memset(g_pass, 0, sizeof g_pass);
    queue[tail++] = (short)from, g_open[from] = 1;
    while (head < tail) {
        const int t = queue[head++];
        for (k = 0; k < 3; k++) {
            const int n = g_next[t][k];
            const float *a = corner(t, k), *b = corner(t, k + 1);
            if (n < 0 || (trigger(n) && trigger(n) != trig && trigger(n) != trig2))
                continue;
            if (!edge_room(t, k, wall - 0.05f) && pt_seg(at[0], at[2], a[0], a[2], b[0], b[2]) > near_a &&
                pt_seg(gx, gz, a[0], a[2], b[0], b[2]) > near_b)
                continue;       /* 0.05: the most between two looks */
            g_pass[t] |= (unsigned char)(1 << k);
            if (!g_open[n])
                g_open[n] = 1, queue[tail++] = (short)n;
        }
    }
}

/* The shortest way through the triangles she gets to (reachable()) from `from` to `goal`, by the middles of the edges
   between them, and the triangles two steps round it (g_near): the places there are looked at first, as on a big floor
   looking at all of them takes too long.  0: none */
static int corridor(int from, int goal, const float *at, float gx, float gz)
{
    static short back[MAXT], list[MAXT];
    static float cost[MAXT], px[MAXT], pz[MAXT];
    static unsigned char done[MAXT];
    int t, k, i, open = 0, m = 0, r, first = 0;
    for (t = 0; t < g_n; t++)
        cost[t] = 1e9f, done[t] = 0, back[t] = -1, g_near[t] = 0;
    cost[from] = 0, px[from] = at[0], pz[from] = at[2], list[open++] = (short)from;
    for (;;) {
        int u = -1, at_ = -1;
        float best = 1e9f;
        for (i = 0; i < open; i++) {
            const float f = cost[list[i]] + hypotf(gx - px[list[i]], gz - pz[list[i]]);
            if (f < best)
                best = f, at_ = i;
        }
        if (at_ < 0)
            return 0;
        u = list[at_], list[at_] = list[--open], done[u] = 1;
        if (u == goal)
            break;
        for (k = 0; k < 3; k++) {
            const int v = g_next[u][k];
            const float *a = corner(u, k), *b = corner(u, k + 1);
            const float mx = (a[0] + b[0]) / 2, mz = (a[2] + b[2]) / 2, c = cost[u] + hypotf(mx - px[u], mz - pz[u]);
            if (v < 0 || done[v] || !(g_pass[u] >> k & 1) || c >= cost[v])
                continue;
            if (cost[v] >= 1e9f)
                list[open++] = (short)v;
            cost[v] = c, px[v] = mx, pz[v] = mz, back[v] = (short)u;
        }
    }
    for (t = goal; t >= 0; t = back[t])
        g_near[t] = 1, list[m++] = (short)t;
    for (r = 0; r < 2; r++) {
        const int end = m;
        for (i = first; i < end; i++)
            for (k = 0; k < 3; k++) {
                const int v = g_next[list[i]][k];
                if (v >= 0 && g_open[v] && !g_near[v])
                    g_near[v] = 1, list[m++] = (short)v;
            }
        first = end;
    }
    return 1;
}

/* A place on a triangle she can get to */
static int add_place(float x, float z, float y, int t)
{
    return t >= 0 && g_open[t] ? add_node(x, z, y, t) : -1;
}

/* A place `wall` off the rim near (x, z), reached from triangle t, kept if it is that far off it and clear */
static void place(int t, float sx, float sz, float x, float z, float wall)
{
    float got;
    int end;
    if (walk(t, sx, sz, x, z, -1, 0, &end, &got) && room(x, height(end, x, z), z, wall) >= wall * 0.9f && clearance(x, height(end, x, z), z) >= kClear)
        add_place(x, z, height(end, x, z), end);
}

/* The places to go round by: the floor's inner corners (where the rim turns away from the inside), and round what stands
   there */
static void corners(float wall)
{
    int e, f, o, k;
    for (e = 0; e < g_edges; e++) {
        const float bx = g_edge[e].x1, bz = g_edge[e].z1;
        for (f = 0; f < g_edges; f++) {
            float ex, ez, fx, fz, nx, nz, n, c, cx, cz;
            if (f == e || fabsf(g_edge[f].x0 - bx) > 0.01f || fabsf(g_edge[f].z0 - bz) > 0.01f || fabsf(g_edge[f].y0 - g_edge[e].y1) > 0.05f)
                continue;
            ex = bx - g_edge[e].x0, ez = bz - g_edge[e].z0, fx = g_edge[f].x1 - bx, fz = g_edge[f].z1 - bz;
            if (ex * fz - ez * fx >= -1e-6f)
                break;                  /* it turns toward the inside: a corner of the room, not one to go round */
            nx = g_edge[e].nx + g_edge[f].nx, nz = g_edge[e].nz + g_edge[f].nz, n = hypotf(nx, nz);
            if (n < 1e-4f)
                break;
            nx /= n, nz /= n;
            c = fmaxf(0.35f, nx * g_edge[e].nx + nz * g_edge[e].nz);
            {
                const float *a = corner(g_edge[e].t, 0), *b = corner(g_edge[e].t, 1), *d = corner(g_edge[e].t, 2);
                cx = (a[0] + b[0] + d[0]) / 3, cz = (a[2] + b[2] + d[2]) / 3;
            }
            place(g_edge[e].t, bx + (cx - bx) * 0.001f, bz + (cz - bz) * 0.001f, bx + nx * wall * 1.15f / c, bz + nz * wall * 1.15f / c, wall);
            break;
        }
    }
    for (o = 0; o < g_obs; o++)
        for (k = 0; k < (g_ob[o].round ? 8 : 4); k++) {
            float x, z;
            int t;
            if (g_ob[o].round) {
                const float r = (g_ob[o].r + kClear + 0.05f) / cosf(3.1415927f / 8), a = (float)k * 3.1415927f / 4;
                x = g_ob[o].x + r * sinf(a), z = g_ob[o].z + r * cosf(a);
            } else {
                const float u = (k & 1 ? 1 : -1) * (g_ob[o].sx + kClear + 0.07f), v = (k & 2 ? 1 : -1) * (g_ob[o].sz + kClear + 0.07f);
                x = g_ob[o].x + u * g_ob[o].dx - v * g_ob[o].dz, z = g_ob[o].z + u * g_ob[o].dz + v * g_ob[o].dx;
            }
            t = locate(x, g_ob[o].y, z);
            if (t >= 0 && room(x, height(t, x, z), z, wall) >= wall * 0.9f && clearance(x, height(t, x, z), z) >= kClear)
                add_place(x, z, height(t, x, z), t);
        }
}

/* Places along the floor's narrow parts: the middles of the edges between two triangles walked on, where the rim is nearer
   than kTight but not nearer than `wall`; each as near the rim as it is */
static void narrows(float wall)
{
    int t, k;
    for (t = 0; t < g_n; t++)
        for (k = 0; k < 3; k++) {
            const float *a = corner(t, k), *b = corner(t, k + 1);
            const float x = (a[0] + b[0]) / 2, y = (a[1] + b[1]) / 2, z = (a[2] + b[2]) / 2, r = room(x, y, z, kTight);
            if (g_next[t][k] > t && walkable(t) && r < kTight && r >= wall && clearance(x, y, z) >= kClear && add_place(x, z, y, t) >= 0)
                g_node[g_nodes - 1].w = r;
        }
}

/* How far she stands outside obstacle o, where it stops her (1e9 at another height) */
static float clearance_of(int o, const float *at)
{
    return at[1] >= g_ob[o].lo && at[1] <= g_ob[o].hi ? apart(o, at[0], at[2]) : 1e9f;
}

/* Unit i is a door that opens by itself as she comes near (AutoDoorStanbyFunc), or the other leaf of one */
static int auto_door(int i)
{
    const unsigned char *u = MapUnit + i * UNIT;
    int j;
    if (!(U32(u, 0) & kUnitDoor))
        return 0;
    if ((signed char)u[DOOR_TYPE] == DOOR_AUTO)
        return 1;
    for (j = 0; j < UNITS; j++)
        if (S16(MapUnit + j * UNIT, UNIT_SERIAL) != -1 && (U32(MapUnit + j * UNIT, 0) & kUnitDoor) &&
            (signed char)MapUnit[j * UNIT + DOOR_LINKED] == i && (signed char)MapUnit[j * UNIT + DOOR_TYPE] == DOOR_AUTO)
            return 1;
    return 0;
}

/* What stops her: people (HitCheckActor), and the map's units that stop her (HitCheckMapUnit), at the heights where they do
   (her way may go up or down to them), not what was clicked, what she is in already nor a door that opens as she comes;
   `blocked`: something ahead of her the game's data does not show */
static void standing(const unsigned char *player, const float *at, int skip_actor, int skip_unit, int blocked)
{
    const float mine = F32(player, ACT_RADIUS) > 0.05f ? F32(player, ACT_RADIUS) : 0.3f;
    int i;

    g_obs = 0;
    for (i = 0; i < ACTORS && g_obs < MAXO; i++) {
        char *a = actor + i * ACTOR;
        if ((const unsigned char *)a == player || i == skip_actor || !CheckActorExist(a) || F32(a, ACT_RADIUS) < D_004D7C34)
            continue;
        g_ob[g_obs].round = 1, g_ob[g_obs].x = F32(a, ACT_POSITION), g_ob[g_obs].z = F32(a, ACT_POSITION + 8);
        g_ob[g_obs].r = mine + F32(a, ACT_RADIUS);
        g_ob[g_obs].y = F32(a, ACT_POSITION + 4), g_ob[g_obs].lo = F32(a, ACT_POSITION + 4) - D_004D7C38, g_ob[g_obs].hi = F32(a, ACT_POSITION + 4) + D_004D7C38;
        if (clearance_of(g_obs, at) > 0)
            g_obs++;
    }
    for (i = 0; i < UNITS && g_obs < MAXO; i++) {
        const unsigned char *u = MapUnit + i * UNIT;
        const int shape = (signed char)u[UNIT_SHAPE];
        if (S16(u, UNIT_SERIAL) == -1 || i == skip_unit || !(U32(u, 0) & UNIT_STOPS) || (U32(u, 0) & UNIT_PASSED) ||
            (shape != 1 && shape != 2) || auto_door(i))
            continue;
        g_ob[g_obs].x = F32(u, UNIT_POSITION), g_ob[g_obs].z = F32(u, UNIT_POSITION + 8);
        g_ob[g_obs].y = F32(u, UNIT_POSITION + 4), g_ob[g_obs].lo = F32(u, UNIT_POSITION + 4) - D_004D7ED4, g_ob[g_obs].hi = F32(u, UNIT_POSITION + 4) + F32(u, UNIT_HEIGHT) * D_004D7ED0;
        if (shape == 1) {
            g_ob[g_obs].round = 1, g_ob[g_obs].r = mine + F32(u, UNIT_SIZE);
        } else {        /* HitCheckBox: along its basis' x by size x, across by size z, both widened by 1.5 times her radius */
            const float *dir = (const float *)PTR(u, UNIT_BASIS);
            const float n = dir ? hypotf(dir[0], dir[2]) : 0;
            if (n < 1e-4f)
                continue;
            g_ob[g_obs].round = 0, g_ob[g_obs].dx = dir[0] / n, g_ob[g_obs].dz = dir[2] / n;
            g_ob[g_obs].sx = F32(u, UNIT_SIZE) + 1.5f * mine, g_ob[g_obs].sz = F32(u, UNIT_DEPTH) + 1.5f * mine;
        }
        if (clearance_of(g_obs, at) > 0)
            g_obs++;
    }
    if (blocked && g_obs < MAXO) {
        const float f = F32(player, PL_FACING);
        g_ob[g_obs].round = 1, g_ob[g_obs].r = mine + 0.3f;
        g_ob[g_obs].x = at[0] + sinf(f) * (mine + 0.4f), g_ob[g_obs].z = at[2] + cosf(f) * (mine + 0.4f);
        g_ob[g_obs].y = at[1], g_ob[g_obs].lo = at[1] - kLayer, g_ob[g_obs].hi = at[1] + kLayer;
        g_obs++;
    }
}

/* From node u to node v: the way between them is free (clear_way, as near the rim as the nodes let it); `ends`: how steeply a
   way from her or to the goal leaves the rim (clear_way's slope; 0 on a strip she can't get to the middle of soon); from one
   narrow place to the next it stays as narrow */
static int free_way(int u, int v, float wall, float ends, int trig, int trig2)
{
    if (g_budget-- <= 0)
        return 0;
    return clear_way(u, v, wall, fminf(wall, g_node[u].w), fminf(wall, g_node[v].w),
                     u == 0 || v == 1 ? ends : g_node[u].w <= kSlim && g_node[v].w <= kSlim ? 0 : kSlope, trig, trig2);
}

/* What going from u to v counts: its length, more to a place near the rim; over 40 m not a way */
static float step(int u, int v)
{
    return hypotf(g_node[v].x - g_node[u].x, g_node[v].z - g_node[u].z) + (g_node[v].w <= kSlim ? kSlimCost : 0);
}

static int by_cost(const void *a, const void *b)
{
    const float d = ((const float *)a)[0] - ((const float *)b)[0];
    return d < 0 ? -1 : d > 0;
}

/* A* over the nodes (0 where she is, 1 the goal).  Lazy: a node takes the best way to it unlooked at and only the one
   taken first is looked at, when it comes up; where that is not free, the best free one from those settled (each tried
   with it once).  With the ways between every two places looked at, a big floor (cf2070: 500 places) took 100 ms */
static int search(float wall, float ends, int trig, int trig2, int near)
{
    static int settled[MAXN], live[MAXN];
    static float tries[MAXN][2];
    int i, j, n = 0, lives = 0;
    for (i = 0; i < g_nodes; i++) {     /* the places in it (live): on triangles she gets to, along the corridor if `near` */
        g_node[i].g = 1e9f, g_node[i].from = -1, g_node[i].state = g_open[g_node[i].t] && (!near || g_near[g_node[i].t]) ? 0 : 3;
        g_node[i].tried = 0;
        if (g_node[i].state == 0 || i == 0)
            live[lives++] = i;
    }
    g_node[0].g = 0, g_node[0].f = hypotf(g_node[1].x - g_node[0].x, g_node[1].z - g_node[0].z), g_node[0].state = 1;
    for (;;) {
        int u = -1, v;
        for (j = 0; j < lives; j++)
            if (g_node[i = live[j]].state == 1 && (u < 0 || g_node[i].f < g_node[u].f))
                u = i;
        if (u < 0 || g_budget <= 0)
            return 0;
        if (u && !free_way(g_node[u].from, u, wall, ends, trig, trig2)) {
            int k = 0, c;
            for (i = g_node[u].tried; i < n; i++)
                if ((c = settled[i]) != g_node[u].from && step(c, u) <= 40)
                    tries[k][0] = g_node[c].g + step(c, u), tries[k++][1] = (float)c;
            qsort(tries, (size_t)k, sizeof tries[0], by_cost);
            g_node[u].g = 1e9f, g_node[u].from = -1, g_node[u].state = 0, g_node[u].tried = n;
            for (i = 0; i < k; i++)
                if (free_way(c = (int)tries[i][1], u, wall, ends, trig, trig2)) {
                    g_node[u].g = tries[i][0], g_node[u].from = c;
                    break;
                }
            if (g_node[u].from < 0)
                continue;   /* none yet: again when a place settled later offers a way */
        }
        g_node[u].state = 2, settled[n++] = u;
        if (u == 1)
            return 1;
        for (j = 1; j < lives; j++) {
            const float d = step(u, v = live[j]);
            if (g_node[v].state >= 2 || d > 40 || g_node[u].g + d >= g_node[v].g)
                continue;
            g_node[v].g = g_node[u].g + d, g_node[v].from = u, g_node[v].state = 1;
            g_node[v].f = g_node[v].g + hypotf(g_node[1].x - g_node[v].x, g_node[1].z - g_node[v].z);
        }
    }
}

static int emit(int to, float (*pts)[3])
{
    int chain[MAXN], n = 0, i, k;
    for (i = to; i > 0 && n < MAXN; i = g_node[i].from)
        chain[n++] = i;
    for (k = 0; k < n && k < XSG_PATH_MAX; k++)
        pts[k][0] = g_node[chain[n - 1 - k]].x, pts[k][1] = g_node[chain[n - 1 - k]].z;
    return k;
}

/* How near each corner of the way she may turn to the next point (mouse.cpp steers so): the most of kCut where the line
   from there to the next point is as free as a straight way, else the least (she comes no nearer by the stick) */
static void cut_short(const float *at, float (*pts)[3], int n)
{
    static const float kCut[] = {0.45f, 0.3f};
    float ys[XSG_PATH_MAX], y = at[1];
    int ts[XSG_PATH_MAX], k, c;
    for (k = 0; k < n; k++) {       /* each point's floor, going on from hers (of floors one over the other, the one she comes on) */
        ts[k] = locate(pts[k][0], y, pts[k][1]);
        ys[k] = y = ts[k] >= 0 ? height(ts[k], pts[k][0], pts[k][1]) : y;
    }
    for (k = 0; k < n; k++) {
        const float px = k ? pts[k - 1][0] : at[0], pz = k ? pts[k - 1][1] : at[2], py = k ? ys[k - 1] : at[1];
        const float len = hypotf(px - pts[k][0], pz - pts[k][1]);
        pts[k][2] = 0.15f;
        if (k == n - 1 || len < 1e-3f || ts[k] < 0 || ts[k + 1] < 0 || g_nodes + 2 > MAXN)
            continue;
        for (c = 0; c < 2; c++) {
            const float s = fminf(kCut[c], len) / len, x = pts[k][0] + (px - pts[k][0]) * s, z = pts[k][1] + (pz - pts[k][1]) * s;
            const int t = locate(x, ys[k] + (py - ys[k]) * s, z), mark = g_nodes;
            int a, b, free_ = 0;
            if (t < 0)
                continue;
            a = add_node(x, z, height(t, x, z), t), b = add_node(pts[k + 1][0], pts[k + 1][1], ys[k + 1], ts[k + 1]);
            free_ = clear_way(a, b, kStraight, fminf(room(x, g_node[a].y, z, kStraight), kStraight),
                              fminf(room(g_node[b].x, g_node[b].y, g_node[b].z, kStraight), kStraight), 0, -1, 0);
            g_nodes = mark;
            if (free_) {
                pts[k][2] = kCut[c];
                break;
            }
        }
    }
}

/* The nearest place of her floor to (x, z) (of the triangles marked in `only`, 0 all), pushed off its rim toward the middle
   of its triangle */
static int nearest(float x, float z, float y, float wall, const unsigned char *only, float *ox, float *oz)
{
    float best = 1e9f;
    int t, k, at = -1;
    for (t = 0; t < g_n; t++) {
        float d = 0, px = x, pz = z;
        if (!walkable(t) || (only && !only[t]))
            continue;
        if (!over(t, x, z)) {
            d = 1e9f;
            for (k = 0; k < 3; k++) {
                const float *a = corner(t, k), *b = corner(t, k + 1), ex = b[0] - a[0], ez = b[2] - a[2], n = ex * ex + ez * ez;
                const float s = n > 0 ? fmaxf(0.0f, fminf(1.0f, ((x - a[0]) * ex + (z - a[2]) * ez) / n)) : 0;
                const float qx = a[0] + s * ex, qz = a[2] + s * ez;
                if (hypotf(x - qx, z - qz) < d)
                    d = hypotf(x - qx, z - qz), px = qx, pz = qz;
            }
        }
        d += 0.01f * fabsf(height(t, px, pz) - y);
        if (d < best) {
            const float *a = corner(t, 0), *b = corner(t, 1), *c = corner(t, 2);
            const float cx = (a[0] + b[0] + c[0]) / 3, cz = (a[2] + b[2] + c[2]) / 3, m = hypotf(cx - px, cz - pz);
            const float s = m > 1e-4f ? fminf(wall, m * 0.9f) / m : 0;
            best = d, at = t, *ox = px + (cx - px) * s, *oz = pz + (cz - pz) * s;
        }
    }
    return at >= 0 ? locate(*ox, height(at, *ox, *oz), *oz) : -1;
}

/* Her floor (minimap.c ground()) for the functions here; 0 none known */
static int floor_of(const unsigned char *player)
{
    const unsigned char *ground = xsg_ground(player);
    if (!ground || U16(ground, GROUND_COUNT) > MAXT || !PTR(ground, GROUND_TRIANGLES) || !PTR(ground, GROUND_VERTICES))
        return 0;
    g_n = U16(ground, GROUND_COUNT), g_tris = PTR(ground, GROUND_TRIANGLES), g_verts = PTR(ground, GROUND_VERTICES);
    g_attrs = PTR(ground, GROUND_ATTRS);
    return 1;
}

int xsg_path_hit(const void *player, const float *a, const float *b, float *out)
{
    const float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    float best = 2;
    int t;
    if (!floor_of((const unsigned char *)player))
        return 0;
    for (t = 0; t < g_n; t++) {     /* Moeller-Trumbore, the segment's nearest crossing of a floor walked on */
        const float *p = corner(t, 0), *q = corner(t, 1), *r = corner(t, 2);
        const float e1[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]}, e2[3] = {r[0] - p[0], r[1] - p[1], r[2] - p[2]};
        const float h[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
        const float det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
        float s[3], qv[3], u, v, k;
        if (!walkable(t) || fabsf(det) < 1e-9f)
            continue;
        s[0] = a[0] - p[0], s[1] = a[1] - p[1], s[2] = a[2] - p[2];
        u = (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]) / det;
        if (u < 0 || u > 1)
            continue;
        qv[0] = s[1] * e1[2] - s[2] * e1[1], qv[1] = s[2] * e1[0] - s[0] * e1[2], qv[2] = s[0] * e1[1] - s[1] * e1[0];
        v = (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]) / det;
        k = (e2[0] * qv[0] + e2[1] * qv[1] + e2[2] * qv[2]) / det;
        if (v >= 0 && u + v <= 1 && k >= 0 && k < best)
            best = k;
    }
    if (best > 1)
        return 0;
    out[0] = a[0] + d[0] * best, out[1] = a[1] + d[1] * best, out[2] = a[2] + d[2] * best;
    return 1;
}

int xsg_path_plan(const void *player_, float x, float y, float z, int skip_actor, int skip_unit, int blocked, float (*pts)[3], int *straight)
{
    const unsigned char *player = (const unsigned char *)player_;
    const float *at = (const float *)(player + ACT_POSITION);
    float gx = x, gz = z, wa, wb, got;
    int from, goal, trig, trig2, pass, end, n = 0, o, cut = 0;
    struct timespec t0, t1;

    clock_gettime(CLOCK_MONOTONIC, &t0);
    *straight = 1;
    pts[0][0] = x, pts[0][1] = z, pts[0][2] = 0;
    xsg_path_last[0] = 1, xsg_path_last[1] = x, xsg_path_last[2] = z;
    if (!floor_of(player) || !rim())
        return 1;               /* no floor known, or one too big for the tables here: straight, as before */
    from = locate(at[0], at[1], at[2]);
    if (from < 0)
        return 1;
    standing(player, at, skip_actor, skip_unit, blocked);
    if (floor_key() != g_door_key) {
        g_door_key = floor_key();
        for (o = 0; o < g_n; o++)
            g_door[o][0] = g_door[o][1] = g_door[o][2] = 0, g_seen[o][0] = g_seen[o][1] = g_seen[o][2] = 0;
    }
    g_budget = kBudget;
    for (o = 0; o < g_obs; o++)         /* clicked into something that stands there: to its edge */
        if (y >= g_ob[o].lo && y <= g_ob[o].hi && apart(o, gx, gz) < kClear) {
            if (g_ob[o].round) {
                const float d = hypotf(gx - g_ob[o].x, gz - g_ob[o].z), r = g_ob[o].r + kClear + 0.05f;
                if (d > 1e-3f)
                    gx = g_ob[o].x + (gx - g_ob[o].x) * r / d, gz = g_ob[o].z + (gz - g_ob[o].z) * r / d;
            } else {
                const float u = (gx - g_ob[o].x) * g_ob[o].dx + (gz - g_ob[o].z) * g_ob[o].dz;
                const float v = (gz - g_ob[o].z) * g_ob[o].dx - (gx - g_ob[o].x) * g_ob[o].dz;
                const float pu = g_ob[o].sx - fabsf(u), pv = g_ob[o].sz - fabsf(v);
                const float nu = pu < pv ? (u < 0 ? -1 : 1) * (g_ob[o].sx + kClear + 0.05f) : u;
                const float nv = pu < pv ? v : (v < 0 ? -1 : 1) * (g_ob[o].sz + kClear + 0.05f);
                gx = g_ob[o].x + nu * g_ob[o].dx - nv * g_ob[o].dz, gz = g_ob[o].z + nu * g_ob[o].dz + nv * g_ob[o].dx;
            }
        }
    goal = locate(gx, y, gz);
    g_nodes = 0;
    add_node(at[0], at[2], at[1], from);
    wa = room(at[0], at[1], at[2], kWall);
    if (goal >= 0) {
        add_node(gx, gz, height(goal, gx, gz), goal);
        wb = room(gx, g_node[1].y, gz, kWall);
        /* the straight line, where it is free: as before */
        if (gx == x && gz == z && clear_way(0, 1, kStraight, fminf(wa, kStraight), fminf(wb, kStraight), 0, -1, 0)) {
            if (logging())
                xsg_logf("[mouse] way: straight to %.2f,%.2f\n", x, z);
            return 1;
        }
    }
    *straight = 0;
    trig = trigger(from);
    trig2 = goal >= 0 ? trigger(goal) : 0;
    if (goal < 0) {     /* not on her floor (over a railing, on another floor): the nearest place of hers */
        float nx, nz;
        goal = nearest(gx, gz, y, kWall, 0, &nx, &nz);
        gx = nx, gz = nz, trig2 = goal >= 0 ? trigger(goal) : 0;
    }
    for (pass = 0; pass < 3 && goal >= 0 && !n; pass++) {
        const float wall = pass == 0 ? kWall : pass == 1 ? kTight : kSlim;
        int found;
        g_nodes = 0;
        add_node(at[0], at[2], at[1], from);
        add_node(gx, gz, height(goal, gx, gz), goal);
        g_node[0].w = wa, g_node[1].w = room(gx, g_node[1].y, gz, wall);
        if (pass < 2)   /* how narrow a way may be: off the rim by wall, nearer only as it leaves her or comes to the goal */
            reachable(from, wall, at, (wall - fminf(wall, wa)) / kSlope, gx, gz, (wall - fminf(wall, g_node[1].w)) / kSlope, trig, trig2);
        else            /* ... by kLine on a narrow part, as near as she or the goal is all the way from or to them */
            reachable(from, fminf(kLine, fminf(wa, g_node[1].w)), at, 0, gx, gz, 0, trig, trig2);
        if (pass < 2 && !g_open[goal])
            continue;   /* not this way: the last pass looks for the places she gets to all the same */
        if (pass == 2 && !g_open[goal]) {       /* cut off from her (another floor, a lift): to her place nearest to it */
            float nx, nz;
            const int t = nearest(gx, gz, y, kWall, g_open, &nx, &nz);
            if (t >= 0 && g_open[t]) {
                gx = nx, gz = nz, goal = t, trig2 = trigger(t), cut = 1;
                g_node[1].x = gx, g_node[1].z = gz, g_node[1].y = height(t, gx, gz), g_node[1].t = t;
                g_node[1].w = room(gx, g_node[1].y, gz, wall);
            }
        }
        corners(pass ? kTight : kWall);
        if (pass == 2) {        /* the narrow parts: their corners nearer, and along them */
            const int slim = g_nodes;
            corners(kSlim);
            narrows(kLine);
            for (o = slim; o < g_nodes; o++)
                g_node[o].w = fminf(g_node[o].w, kSlim);
        }
        if (pass < 2) {         /* a wider way: along the corridor only, and not for long (a narrow door on it: the next pass) */
            const int left = g_budget, cap = left < kWide ? left : kWide;
            g_budget = cap;
            found = corridor(from, goal, at, gx, gz) && search(wall, kSlope, trig, trig2, 1);
            g_budget = left - (cap - g_budget);
        } else                  /* along the corridor first, then all she gets to */
            found = (g_open[goal] && corridor(from, goal, at, gx, gz) && search(wall, 0, trig, trig2, 1)) || search(wall, 0, trig, trig2, 0);
        if (found)
            n = emit(1, pts);
        else if (pass == 2 && (g_nodes == MAXN || g_budget <= 0)) {    /* more corners than the table holds, or too long looking: straight */
            if (logging())
                xsg_logf("[mouse] way: %s, straight to %.2f,%.2f\n", g_budget <= 0 ? "too many ways looked at" : "too many places", x, z);
            *straight = 1;
            return 1;
        }
    }
    if (n && cut && hypotf(pts[n - 1][0] - at[0], pts[n - 1][1] - at[2]) < 0.35f)
        n = 0;  /* as near as she gets already */
    else if (!n) {      /* nowhere near: as far as she gets toward it, of the places reached */
        int best = 0, i, reached = 0;
        for (i = 1; i < g_nodes; i++) {
            reached += g_node[i].state == 2;
            if (g_node[i].state == 2 && hypotf(g_node[i].x - x, g_node[i].z - z) < hypotf(g_node[best].x - x, g_node[best].z - z))
                best = i;
        }
        /* ... or straight on until the floor ends */
        if (walk(from, at[0], at[2], x, z, trig, trig, &end, &got) || got > 0) {
            const float sx = at[0] + (x - at[0]) * got * 0.95f, sz = at[2] + (z - at[2]) * got * 0.95f;
            if (hypotf(sx - x, sz - z) < hypotf(g_node[best].x - x, g_node[best].z - z) - 0.3f) {
                pts[0][0] = sx, pts[0][1] = sz, pts[0][2] = 0, n = 1, best = -1;
            }
        }
        if (best > 0)
            n = emit(best, pts);
        else if (!best && !reached) {   /* no place of hers reached at all: where she stands is not as the mesh has it (two
                                           floors laid over each other, KUK07): straight, as before, the game's steps know */
            if (logging())
                xsg_logf("[mouse] way: none out of where she stands, straight to %.2f,%.2f\n", x, z);
            *straight = 1;
            return 1;
        }
        if (n && hypotf(pts[n - 1][0] - at[0], pts[n - 1][1] - at[2]) < 0.35f)
            n = 0;
    }
    cut_short(at, pts, n);
    xsg_path_last[0] = (float)n;
    for (o = 0; o < n; o++)
        xsg_path_last[1 + 2 * o] = pts[o][0], xsg_path_last[2 + 2 * o] = pts[o][1];
    if (logging()) {
        clock_gettime(CLOCK_MONOTONIC, &t1);
        xsg_logf("[mouse] way to %.2f,%.2f: %d points, %d nodes, %d things in the way, %d rim edges, %.2f ms:", x, z, n, g_nodes, g_obs,
                 g_edges, (double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-6);
        for (o = 0; o < n; o++)
            xsg_logf(" %.2f,%.2f", pts[o][0], pts[o][1]);
        xsg_logf("\n");
        for (o = 0; o < g_obs; o++)
            xsg_logf("[mouse]   in the way: %s at %.2f,%.2f size %.2f,%.2f\n", g_ob[o].round ? "round" : "box", g_ob[o].x, g_ob[o].z,
                     g_ob[o].round ? g_ob[o].r : g_ob[o].sx, g_ob[o].sz);
        xsg_logf("[mouse]   triggers: hers %d, the goal's %d\n", trig, trig2);
    }
    return n;
}
