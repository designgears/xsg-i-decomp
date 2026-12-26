/*
 * The area map, game side: the rooms of the place the leader is in, laid out, for xsg-gpu (map_shared.h MapArea).
 *
 * Which rooms make a place, how they lie and which door leads where is areamap_table.h's (made from the scene scripts and the
 * rooms by .work/tools/map3/gen_map.py).  The rooms' shapes are their own: the ground of map\mc_<name>.id, read from the disc
 * one room a frame after the place changes, outlined and simplified here.  What the player knows of them (been there, doors used,
 * doors found shut) is kept here and stored in the save (pm_save.c PmSaveFile.trail).  Nothing here changes the game.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "areamap.h"
#include "gpu_ipc.h"
#include "map_shared.h"
#include "pcmenu/pm_common.h"
#include "pcmenu/pm_progress.h"
#include "pcmenu/pm_save.h"
#include "pcmenu/pm_shop.h"
#include "pcmenu/pm_shop_where.h"
#include "xsg_rt.h"

#include "areamap_table.h"
#include "areamap_holds.h"

extern void *xsg_gpu_shm_base(void);
extern int xglCdSync(void);
extern int xglCdGetFileSize(const char *path);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern char *MapGetName(int map_id);
extern int MenuScenarioNoGet(void);
extern int pmLogGoalScene(void);           /* the story log's next step: its scene, -1 none */
extern int xglFlagsGet(int bit, int count);
extern unsigned char GameLoopState[];

#define COUNT(a) ((int)(sizeof(a) / sizeof(a)[0]))
#define ROOMS COUNT(area_rooms)
#define DOORS COUNT(area_doors)
#define BIT(set, i) ((set)[(i) >> 3] >> ((i) & 7) & 1)
#define SET(set, i) ((set)[(i) >> 3] |= (unsigned char)(1u << ((i) & 7)))
#define CLEAR(set, i) ((set)[(i) >> 3] &= (unsigned char)~(1u << ((i) & 7)))

enum { GL_SCENE = 0x18, GL_ENTRANCE = 0x52 };
enum { TRAIL_VERSION = 1 };

/* what the player knows, by area_rooms[] / area_doors[] index; story: shut by a script for now (AREA_WHY_STORY) */
static unsigned char seen[(ROOMS + 7) / 8], used[(DOORS + 7) / 8], shut[(DOORS + 7) / 8], story[(DOORS + 7) / 8];
/* the area_holds[] entry (+1) of the script door seen holding each door shut, since the game was loaded (0: none seen) */
static short hold_of[DOORS];
static int last_room = -1, last_point = -1;

static MapArea area;
static int place = -1, index_of[AREA_ROOMS], doors_of[AREA_DOORS];   /* room[] -> area_rooms[], door[] -> area_doors[] */
static float strip_x[AREA_DOORS], strip_z[AREA_DOORS];                 /* door[]'s exit strip, in its room's own units */
static int dirty, counted;

static MapArea *shared(void)
{
    char *base = xsg_gpu_shm_base();
    return base ? &((MapShared *)(base + XSG_GPU_MAP_OFF))->area : 0;
}

static void publish(void)
{
    MapArea *dst = shared();
    const unsigned s = dst ? dst->h.seq : 0;
    if (!dst)
        return;
    __atomic_store_n(&dst->h.seq, s + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    memcpy((char *)dst + sizeof dst->h, (char *)&area + sizeof area.h, sizeof area - sizeof area.h);
    dst->h.frame = xsg_frame;
    __atomic_store_n(&dst->h.seq, s + 2, __ATOMIC_RELEASE);
}

static int room_of_scene(int scene)
{
    for (int i = 0; i < COUNT(area_scenes); i++)
        if (area_scenes[i].scene == scene)
            return area_scenes[i].room;
    return -1;
}

static int local(int room)
{
    for (int i = 0; i < area.n; i++)
        if (index_of[i] == room)
            return i;
    return -1;
}

/* ---- a room's shape ----------------------------------------------------------------------------------------------- */

static unsigned u16at(const unsigned char *p, unsigned off) { unsigned short v; memcpy(&v, p + off, 2); return v; }
static unsigned u32at(const unsigned char *p, unsigned off) { unsigned v; memcpy(&v, p + off, 4); return v; }
static float f32at(const unsigned char *p, unsigned off) { float v; memcpy(&v, p + off, 4); return v; }

typedef struct { float x, z; } P2;

/* where a point of room r lies on its sheet, in eighths */
static P2 place_pt(int r, float x, float z)
{
    for (int t = 0; t < area_rooms[r].turn; t++) {
        const float k = x;
        x = -z, z = k;
    }
    return (P2){x * 8 + area_rooms[r].x, z * 8 + area_rooms[r].z};
}

static AreaPt pt16(P2 p) { return (AreaPt){(int16_t)lroundf(p.x), (int16_t)lroundf(p.z)}; }

/* a door of this room leads out through its trigger: the strip beyond it is not the room's ground */
static int exit_trigger(int r, int trigger)
{
    for (int d = 0; d < DOORS; d++)
        if (area_doors[d].room == r && area_doors[d].trigger == trigger)
            return 1;
    return 0;
}

typedef struct { unsigned a, b; int count, next; } Edge;   /* from corner a to b, as its triangle runs; next: a's next edge */

/* A table of keys to indices, open addressing: a room's corners and edges are found at once, not by searching */
typedef struct { unsigned long long *key; int *val; unsigned mask; } Table;

static int table_new(Table *t, int items)
{
    unsigned cap = 64;
    while (cap < (unsigned)items * 2)
        cap <<= 1;
    t->mask = cap - 1;
    t->key = malloc(sizeof *t->key * cap);
    t->val = malloc(sizeof *t->val * cap);
    if (t->val)
        memset(t->val, 0xff, sizeof *t->val * cap);
    return t->key && t->val;
}

/* the value of key; none yet: add gets it */
static int table_get(Table *t, unsigned long long key, int add)
{
    unsigned i = (unsigned)((key * 0x9E3779B97F4A7C15ull) >> 32) & t->mask;
    while (t->val[i] >= 0 && t->key[i] != key)
        i = (i + 1) & t->mask;
    if (t->val[i] < 0)
        t->key[i] = key, t->val[i] = add;
    return t->val[i];
}

/* corners are the same where their positions are, to a sixty-fourth of a unit */
static unsigned long long corner_key(float x, float y, float z)
{
#define Q(v) ((unsigned long long)(lroundf((v) * 64) & 0x1fffff))
    return Q(x) | Q(y) << 21 | Q(z) << 42;
#undef Q
}

/* Douglas-Peucker over pts[a..b] (inclusive), keeping the corners that stray more than tol */
static void simplify(const P2 *p, int a, int b, float tol, unsigned char *keep)
{
    float best = 0;
    int at = -1;
    const float dx = p[b].x - p[a].x, dz = p[b].z - p[a].z, len = sqrtf(dx * dx + dz * dz);
    for (int i = a + 1; i < b; i++) {
        const float d = len > 1e-3f ? fabsf((p[i].x - p[a].x) * dz - (p[i].z - p[a].z) * dx) / len
                                    : sqrtf((p[i].x - p[a].x) * (p[i].x - p[a].x) + (p[i].z - p[a].z) * (p[i].z - p[a].z));
        if (d > best)
            best = d, at = i;
    }
    if (at >= 0 && best > tol) {
        keep[at] = 1;
        simplify(p, a, at, tol, keep);
        simplify(p, at, b, tol, keep);
    }
}

static float loop_area(const AreaPt *p, int n)
{
    float s = 0;
    for (int i = 0; i < n; i++)
        s += (float)p[i].x * p[(i + 1) % n].z - (float)p[(i + 1) % n].x * p[i].z;
    return s * 0.5f;
}

/* Of the room's walk-mesh parts (f[1] of them, one after the other from the first; a script's Chr.setID n gives her part n),
   the one with the most floor: cf2180's back, open once its shutter is up, is only in its second.  The same as
   gen_map.py's coli(), which laid the rooms out. */
static unsigned biggest_part(const unsigned char *f, int size)
{
    unsigned best = u32at(f, 4);
    float best_floor = -1;
    for (unsigned k = 0; k < f[1]; k++) {
        const unsigned direct = u32at(f, 4) + 20 * k;
        if (direct + 20 > (unsigned)size)
            break;
        const unsigned verts = u32at(f, direct + 4), tris = u32at(f, direct + 12);
        float floor = 0;
        for (unsigned i = 0, n = u16at(f, direct); i < n; i++) {
            float x[3], z[3];
            for (int j = 0; j < 3; j++) {
                const unsigned v = verts + u16at(f, tris + i * 0x18 + 8 + 2 * (unsigned)j);
                x[j] = f32at(f, v), z[j] = f32at(f, v + 8);
            }
            floor += fabsf((x[1] - x[0]) * (z[2] - z[0]) - (x[2] - x[0]) * (z[1] - z[0]));
        }
        if (floor > best_floor * 1.0001f)
            best_floor = floor, best = direct;
    }
    return best;
}

/* the room's ground from its file (the pointers in it are offsets from its start): outlines into area.loop / pt */
static void outline(int k, const unsigned char *f, int size)
{
    const int r = index_of[k];
    const unsigned direct = biggest_part(f, size), verts = u32at(f, direct + 4), tris = u32at(f, direct + 12), table = u32at(f, direct + 16);
    const int n = (int)u16at(f, direct);
    AreaRoom *room = &area.room[k];
    float *cx = malloc(sizeof(float) * 3 * (size_t)n * 2);
    int *first = malloc(sizeof(int) * 3 * (size_t)n);   /* a corner's first edge */
    Edge *e = malloc(sizeof(Edge) * 3 * (size_t)n);
    P2 *line = malloc(sizeof(P2) * (3 * (size_t)n + 1));
    unsigned char *keep = malloc(3 * (size_t)n + 1), *done = calloc(3 * (size_t)n, 1);
    Table corners_t = {0}, edges_t = {0};
    int corners = 0, edges = 0, best = -1;
    float best_area = 0;

    room->loop = area.loops, room->loops = 0;
    room->x0 = room->z0 = 32767, room->x1 = room->z1 = -32768;
    if (!cx || !first || !e || !line || !keep || !done || !table_new(&corners_t, 3 * n) || !table_new(&edges_t, 3 * n) ||
        direct + 20 > (unsigned)size)
        goto out;
    float *cz = cx + 3 * n;
    /* the edges only one triangle has are where the ground ends */
    for (int i = 0; i < n; i++) {
        const unsigned t = tris + (unsigned)i * 0x18;
        const unsigned attr = table ? u32at(f, table + 8 * u16at(f, t)) : 0;
        int c[3];
        if ((attr >> 8 & 0x1f) && exit_trigger(r, (int)(attr >> 8 & 0x1f) - 1))
            continue;
        for (int j = 0; j < 3; j++) {
            const unsigned v = verts + u16at(f, t + 8 + 2 * (unsigned)j);
            const float x = f32at(f, v), z = f32at(f, v + 8);
            c[j] = table_get(&corners_t, corner_key(x, f32at(f, v + 4), z), corners);
            if (c[j] == corners)
                cx[corners] = x, cz[corners] = z, first[corners++] = -1;
        }
        for (int j = 0; j < 3; j++) {
            const unsigned a = (unsigned)c[j], b = (unsigned)c[(j + 1) % 3];
            const int m = table_get(&edges_t, a < b ? (unsigned long long)a << 32 | b : (unsigned long long)b << 32 | a, edges);
            if (m == edges)
                e[edges++] = (Edge){a, b, 0, -1};
            e[m].count++;
        }
    }
    for (int m = 0; m < edges; m++)     /* the boundary edges that leave each corner, in a list */
        if (e[m].count == 1)
            e[m].next = first[e[m].a], first[e[m].a] = m;
    /* chain them into loops, simplify each to a clean shape */
    for (int s = 0; s < edges; s++) {
        int len = 0, at = s;
        unsigned end;
        if (e[s].count != 1 || done[s])
            continue;
        end = e[s].a;
        line[len++] = place_pt(r, cx[e[s].a], cz[e[s].a]);
        while (at >= 0 && !done[at]) {
            const unsigned to = e[at].b;
            done[at] = 1;
            line[len++] = place_pt(r, cx[to], cz[to]);
            end = to;
            at = first[end];
            while (at >= 0 && done[at])
                at = e[at].next;
        }
        if (len < 4)
            continue;
        memset(keep, 0, (size_t)len);
        keep[0] = keep[len - 1] = 1;
        simplify(line, 0, len - 1, 0.18f * 8, keep);   /* a fifth of a unit: steps and kinks go, corners stay */
        int m = 0;
        AreaPt *out = &area.pt[area.pts];
        for (int i = 0; i < len - 1 && area.pts + m < AREA_PTS; i++)
            if (keep[i])
                out[m++] = pt16(line[i]);
        if (m < 3 || area.loops >= AREA_LOOPS || fabsf(loop_area(out, m)) < 64 * 0.6f)
            continue;
        area.loop[area.loops] = (AreaLoop){area.pts, m};
        if (fabsf(loop_area(out, m)) > best_area)
            best_area = fabsf(loop_area(out, m)), best = area.loops;
        for (int i = 0; i < m; i++) {
            room->x0 = out[i].x < room->x0 ? out[i].x : room->x0, room->x1 = out[i].x > room->x1 ? out[i].x : room->x1;
            room->z0 = out[i].z < room->z0 ? out[i].z : room->z0, room->z1 = out[i].z > room->z1 ? out[i].z : room->z1;
        }
        area.pts += m;
        area.loops++, room->loops++;
    }
    if (best >= 0) {    /* the name in the middle of its biggest ground, or on a point of it if that is a ring */
        const AreaLoop *l = &area.loop[best];
        float sx = 0, sz = 0;
        for (int i = 0; i < l->n; i++)
            sx += area.pt[l->pt + i].x, sz += area.pt[l->pt + i].z;
        room->label = (AreaPt){(int16_t)(sx / l->n), (int16_t)(sz / l->n)};
    }
out:
    free(cx), free(first), free(e), free(line), free(keep), free(done);
    free(corners_t.key), free(corners_t.val), free(edges_t.key), free(edges_t.val);
}

/* the door's place: the exit strip of its trigger, or the landing of a ladder or lift (the way back's entrance) */
static void doors_from(int k, const unsigned char *f, int size)
{
    const int r = index_of[k];
    const unsigned direct = biggest_part(f, size), verts = u32at(f, direct + 4), tris = u32at(f, direct + 12), table = u32at(f, direct + 16);
    const int n = (int)u16at(f, direct), groups = f[3];

    for (int d = 0; d < DOORS && area.doors < AREA_DOORS; d++) {
        const int to = local(area_doors[d].to);
        float sx = 0, sz = 0, rx = 0, rz = 0;
        int in = 0, out = 0;
        if (area_doors[d].room != r || to < 0)
            continue;
        if (area_doors[d].trigger >= 0) {
            for (int i = 0; i < n; i++) {
                const unsigned t = tris + (unsigned)i * 0x18;
                const unsigned attr = table ? u32at(f, table + 8 * u16at(f, t)) : 0;
                const int mine = (int)(attr >> 8 & 0x1f) == area_doors[d].trigger + 1;
                for (int j = 0; j < 3; j++) {
                    const unsigned v = verts + u16at(f, t + 8 + 2 * (unsigned)j);
                    if (mine)
                        sx += f32at(f, v), sz += f32at(f, v + 8), in++;
                    else
                        rx += f32at(f, v), rz += f32at(f, v + 8), out++;
                }
            }
            if (!in || !out)
                continue;
            sx /= (float)in, sz /= (float)in, rx /= (float)out, rz /= (float)out;
        } else {
            /* the landing here: the entrance the way back comes in by */
            int e = -1;
            for (int b = 0; b < DOORS && e < 0; b++)
                if (area_doors[b].room == area_doors[d].to && area_doors[b].to == r)
                    e = area_doors[b].entrance;
            if (e < 0 || groups < 2 || (int)u16at(f, u32at(f, 12) + 8 + 2) <= e)
                continue;
            const unsigned at = u32at(f, u32at(f, 12) + 8 + 4) + 16 * (unsigned)e;
            sx = f32at(f, at), sz = f32at(f, at + 8);
            rx = sx - sinf(f32at(f, at + 12)), rz = sz - cosf(f32at(f, at + 12));
        }
        const P2 a = place_pt(r, sx, sz), b = place_pt(r, rx, rz);
        const float dx = a.x - b.x, dz = a.z - b.z, len = sqrtf(dx * dx + dz * dz);
        AreaDoor *o = &area.door[area.doors];
        o->room = (int16_t)k, o->to = (int16_t)to, o->at = pt16(a);
        o->dx = (int16_t)(len > 0 ? dx / len * 1024 : 0), o->dz = (int16_t)(len > 0 ? dz / len * 1024 : 0);
        o->kind = (int16_t)area_doors[d].kind;
        o->trigger = area_doors[d].trigger;
        strip_x[area.doors] = sx, strip_z[area.doors] = sz;
        doors_of[area.doors++] = d;
    }
}

static void name_of(int k, const char *map)
{
    char a[PM_NAME], p[PM_NAME], file[16];
    int id = -1;
    snprintf(file, sizeof file, "MC_%s", map);
    for (int i = 0; i < 0x71e && id < 0; i++) {
        const char *s = MapGetName(i);
        if (s && !strcmp(s, file))
            id = i;
    }
    pm_save_place(file, id, a, p);
    snprintf(area.room[k].name, AREA_NAME, "%s", p);
    if (a[0] && !area.area[0])
        snprintf(area.area, AREA_NAME, "%s", a);
}

/* one room more of the place: 1 when one was read */
static int read_next(void)
{
    char path[48];
    unsigned char *f;
    int size, got, k = area.ready;
    if (k >= area.n || xglCdSync())
        return 0;
    /* the archive's names are matched as they are written: MC_ELS01.id */
    snprintf(path, sizeof path, "data\\map\\MC_%s.id", area_rooms[index_of[k]].name);
    size = xglCdGetFileSize(path);
    f = size > 24 ? malloc(((unsigned)size + 2047u) & ~2047u) : 0;
    got = f ? xglCdReadFile(path, f, 0, 1) : 0;
    if (got > 0 && (f[0] & 0x7f) == 2 && f[1]) {
        outline(k, f, size);
        doors_from(k, f, size);
    } else {
        xsg_logf("[areamap] %s: cannot read (size %d, read %d, kind %d)\n", path, size, got, f && got > 0 ? f[0] : -1);
    }
    free(f);
    name_of(k, area_rooms[index_of[k]].name);
    area.ready++;
    return 1;
}

static void begin(int p)
{
    memset(&area, 0, sizeof area);
    place = p;
    area.place = p;
    area.here = area.goal = area.goal_door = -1;
    for (int i = 0; i < ROOMS && area.n < AREA_ROOMS; i++)
        if (area_rooms[i].place == p) {
            index_of[area.n] = i;
            area.room[area.n].sheet = area_rooms[i].sheet;
            area.sheets = area_rooms[i].sheet + 1 > area.sheets ? area_rooms[i].sheet + 1 : area.sheets;
            area.n++;
        }
    for (int i = 0; i < COUNT(area_marks); i++) {
        const int k = local(area_marks[i].room);
        if (k >= 0 && area.marks < AREA_MARKS)
            area.mark[area.marks++] = (AreaMark){(int16_t)k, area_marks[i].kind, pt16(place_pt(area_marks[i].room, area_marks[i].x / 8.0f, area_marks[i].z / 8.0f))};
    }
}

/* ---- what the player knows ---------------------------------------------------------------------------------------- */

/* a room holding a Segment Address's prize not yet opened, with no other way in: the door to it is the sealed one */
static int sealed(int k)
{
    int ways = 0;
    if (area.room[k].segment <= 0 || (area.room[k].segment_state & AREA_SEG_OPENED))
        return 0;
    for (int i = 0; i < area.doors; i++)
        ways += area.door[i].room == k;
    return ways == 1;
}

/* the scene's init makes area_holds[h]'s door one only scripts open, by the story's flags now */
static int hold_on(int h)
{
    const int v = area_holds[h].flag ? xglFlagsGet(area_holds[h].flag, 1) : 0;
    return !area_holds[h].flag || (area_holds[h].eq ? v == area_holds[h].value : v != area_holds[h].value);
}

/* the area_holds[] entry of the script door holding door d shut, -1 not known: the one seen there, else (a room not entered since
   the load) the one reason all doors its scenes make shut now have; none when the exit's own flag test is what holds it */
static int hold_by(int d)
{
    int h = hold_of[d] - 1;
    if (h >= 0)
        return h;
    for (int i = 0; i < COUNT(area_scenes); i++) {
        if (area_scenes[i].room != area_doors[d].room)
            continue;
        for (int c = 0; c < COUNT(area_conds); c++)
            if (area_conds[c].scene == area_scenes[i].scene && area_conds[c].trigger == area_doors[d].trigger)
                return -1;
        for (int k = 0; k < COUNT(area_holds); k++)
            if (area_holds[k].scene == area_scenes[i].scene && hold_on(k)) {
                if (h >= 0 && (area_holds[k].why != area_holds[h].why || area_holds[k].arg != area_holds[h].arg))
                    return -1;
                h = k;
            }
    }
    return h;
}

/* why door[i] (area_doors[d]) is held shut: what its script door opens with; a key item's name once the party has it */
static int why_held(int i, int d)
{
    const int h = hold_by(d);
    if (h < 0)
        return AREA_WHY_STORY;
    if (area_holds[h].why == AREA_WHY_KEY && area.keys < AREA_KEYS) {
        const int packed = PM_PACK(PM_CAT_KEY, area_holds[h].arg);
        AreaFind *k = &area.key[area.keys++];
        k->room = i;
        k->name[0] = 0;
        if (pm_owned(packed) > 0) {
            char name[PM_NAME];
            pm_name(name, sizeof name, packed);
            pm_key_text(name);
            snprintf(k->name, AREA_FIND_NAME, "%.31s", name);
        }
    }
    return area_holds[h].why;
}

static void know(void)
{
    area.keys = 0;
    for (int k = 0; k < area.n; k++) {
        const int r = index_of[k];
        area.room[k].state = BIT(seen, r) ? AREA_SEEN : 0;
    }
    for (int i = 0; i < area.doors; i++) {
        const int d = doors_of[i];
        AreaDoor *o = &area.door[i];
        o->state = (int16_t)((BIT(used, d) ? AREA_DOOR_USED : 0) | (BIT(shut, d) || BIT(story, d) ? AREA_DOOR_LOCKED : 0));
        o->why = (int16_t)(BIT(story, d) ? why_held(i, d) : 0);
        if (!(o->state & AREA_DOOR_USED) && sealed(o->to))
            o->state |= AREA_DOOR_LOCKED, o->why = AREA_WHY_SEGMENT;
        if (area.room[o->room].state & AREA_SEEN)
            area.room[o->to].state |= AREA_KNOWN;
    }
    if (area.here >= 0)
        area.room[area.here].state |= AREA_HERE;
}

/* the story's next step: its room, and the first door out of here on the shortest way there */
static void goal(void)
{
    const int scene = pmLogGoalScene(), r = scene >= 0 ? room_of_scene(scene) : -1;
    int from[AREA_ROOMS], q[AREA_ROOMS], head = 0, tail = 0;
    area.goal = r >= 0 ? local(r) : -1;
    area.goal_door = -1;
    if (area.goal < 0 || area.here < 0 || area.goal == area.here)
        goto out;
    for (int i = 0; i < area.n; i++)
        from[i] = -1;
    from[area.here] = -2;
    q[tail++] = area.here;
    while (head < tail && from[area.goal] == -1)
        for (int k = q[head++], i = 0; i < area.doors; i++)
            if (area.door[i].room == k && from[area.door[i].to] == -1 && !(area.door[i].state & AREA_DOOR_LOCKED))
                from[area.door[i].to] = i, q[tail++] = area.door[i].to;
    for (int k = area.goal; from[k] >= 0; k = area.door[from[k]].room)
        area.goal_door = from[k];
out:
    if (area.goal >= 0)
        area.room[area.goal].state |= AREA_GOAL;
}

/* The shop a room's scenes open now, 0: none.  Of its scenes' rows (pm_shop_where.h) the one of the latest point that has come:
   a room's later scene (cf0521 after cf0520) changes its shop with the story, its earlier one does not */
static int shop_now(const short *scenes, int n)
{
    int shop = 0, from = -1;

    for (int i = 0; i < COUNT(shop_scenes); i++)
        for (int k = 0; k < n; k++)
            if (shop_scenes[i].scene == scenes[k] && shop_scenes[i].from > from && (!shop_scenes[i].from || xglFlagsGet(shop_scenes[i].from, 1)))
                shop = shop_scenes[i].shop, from = shop_scenes[i].from;
    return shop;
}

/* What the shop in room k (local) sells now, for its card: names a line each, as many as fit */
static void shop_of(int k, int shop)
{
    char name[16][PM_NAME];
    int things;
    const int ok = shop && area.shops < AREA_SHOPS ? pm_shop_stock_names(shop, name, 16, &things) : -1;
    AreaShop *s = &area.shop[area.shops];

    if (ok < 0)
        return;
    s->room = (int16_t)k;
    s->things = (int16_t)(ok ? things : -1);
    s->names[0] = 0;
    for (int i = 0, at = 0; ok && i < things && i < 16; i++) {
        const int len = (int)strlen(name[i]);
        if (at + len + 2 > AREA_SHOP_TEXT)
            break;
        memcpy(s->names + at, name[i], (size_t)len);
        at += len;
        s->names[at++] = '\n';
        s->names[at] = 0;
    }
    area.shops++;
}

static void count(void)
{
    area.finds = 0;
    area.shops = 0;
    for (int k = 0; k < area.n; k++) {
        short scenes[16];
        int n = 0, state;
        for (int i = 0; i < COUNT(area_scenes) && n < 16; i++)
            if (area_scenes[i].room == index_of[k])
                scenes[n++] = area_scenes[i].scene;
        pm_progress_room(scenes, n, &area.room[k].found, &area.room[k].left, &area.room[k].lost);
        char name[AREA_FINDS][PM_NAME];
        for (int i = 0, got = area.room[k].left ? pm_progress_room_left(scenes, n, name, AREA_FINDS - area.finds) : 0; i < got; i++, area.finds++) {
            area.find[area.finds].room = k;
            snprintf(area.find[area.finds].name, AREA_FIND_NAME, "%.31s", name[i]);
        }
        area.room[k].segment = (int16_t)pm_progress_room_segment(scenes, n, &state);
        area.room[k].segment_state = (int16_t)((state & PM_SEG_ADDRESS ? AREA_SEG_ADDRESS : 0) | (state & PM_SEG_DECODER ? AREA_SEG_DECODER : 0) |
                                               (state & PM_SEG_OPENED ? AREA_SEG_OPENED : 0));
        area.room[k].decoder = (int16_t)pm_progress_room_decoder(scenes, n, &state);
        area.room[k].decoder_state = (int16_t)((state & PM_SEG_ADDRESS ? AREA_SEG_ADDRESS : 0) | (state & PM_SEG_DECODER ? AREA_SEG_DECODER : 0) |
                                               (state & PM_SEG_OPENED ? AREA_SEG_OPENED : 0));
        if (BIT(seen, index_of[k]))     /* what a shop sells is told once the party has been in its room */
            shop_of(k, shop_now(scenes, n));
    }
}

/* minimap.c: once a field frame.  active: bit t set when trigger t (index) of this room's ground is on */
int xsg_areamap_keeper(const char *talk)
{
    const unsigned scene = *(const unsigned *)(GameLoopState + GL_SCENE);
    for (int i = 0; i < COUNT(area_keepers); i++)
        if (area_keepers[i].scene == (int)(scene & 0xffff) && !(scene & 0xF0000000u) && (!talk || !strcmp(area_keepers[i].talk, talk)))
            return 1;
    return 0;
}

void xsg_areamap_frame(unsigned active, unsigned present)
{
    const unsigned scene = *(const unsigned *)(GameLoopState + GL_SCENE);
    const int r = scene & 0xF0000000u ? -1 : room_of_scene((int)(scene & 0xffff)), point = MenuScenarioNoGet();
    int changed = 0;

    if (point < last_point) {   /* a new game: what was known is the old one's (a load sets the point first) */
        memset(seen, 0, sizeof seen), memset(used, 0, sizeof used), memset(shut, 0, sizeof shut), memset(story, 0, sizeof story);
        memset(hold_of, 0, sizeof hold_of);
        last_room = -1;
        changed = 1;
    }
    last_point = point;
    if (r < 0)
        return;
    if (area_rooms[r].place != place)
        begin(area_rooms[r].place), changed = 1;
    if (r != last_room) {
        short entrance;
        memcpy(&entrance, GameLoopState + GL_ENTRANCE, 2);
        for (int d = 0; d < DOORS && last_room >= 0; d++)
            if (area_doors[d].room == last_room && area_doors[d].to == r && area_doors[d].entrance == entrance)
                SET(used, d);
        SET(seen, r);
        last_room = r;
        changed = 1;
    }
    for (int d = 0; d < DOORS; d++)     /* a door's trigger that is off where the trigger is: shut */
        if (area_doors[d].room == r && area_doors[d].trigger >= 0 && area_doors[d].trigger < 32 && (present >> area_doors[d].trigger & 1)) {
            const int off = !(active >> area_doors[d].trigger & 1);
            if (off != BIT(shut, d))
                off ? SET(shut, d) : CLEAR(shut, d), changed = 1;
        }
    /* shut by a script for now: a door only scripts open stands shut on the exit (its trigger off, or still on behind a door
       whose scene made it one by a story flag that says so now: cf3120's west door), or the exit's flag test fails here */
    for (int i = 0; i < area.doors && area.here >= 0 && index_of[area.here] == r; i++) {
        const int d = doors_of[i], t = area_doors[d].trigger;
        int held, serial = -1, hold = -1;
        if (area_doors[d].room != r || t < 0 || t >= 32 || !(present >> t & 1))
            continue;
        serial = xsg_minimap_held_door(strip_x[i], strip_z[i], 3.0f);
        for (int k = 0; k < COUNT(area_holds) && serial >= 0; k++)
            if (area_holds[k].scene == (int)(scene & 0xffff) && area_holds[k].serial == serial)
                hold = k;
        held = serial >= 0 && (BIT(shut, d) || (hold >= 0 && area_holds[hold].flag && hold_on(hold)));
        if (hold + 1 != hold_of[d])
            hold_of[d] = (short)(hold + 1), changed = 1;
        for (int c = 0; c < COUNT(area_conds); c++)
            if (area_conds[c].scene == (int)(scene & 0xffff) && area_conds[c].trigger == t) {
                const int v = xglFlagsGet(area_conds[c].flag, area_conds[c].width);
                held |= area_conds[c].eq ? v != area_conds[c].value : v == area_conds[c].value;
            }
        if (held != BIT(story, d))
            held ? SET(story, d) : CLEAR(story, d), changed = 1;
    }
    changed |= read_next();
    area.here = local(r);
    area.here_x = (int16_t)area_rooms[r].x, area.here_z = (int16_t)area_rooms[r].z, area.here_turn = area_rooms[r].turn;
    if (++counted >= 30 || changed) {   /* what was taken shows within half a second */
        counted = 0;
        count();
        dirty = 1;
    }
    if (dirty || changed) {
        know();
        goal();
        publish();
        dirty = 0;
    }
}

/* ---- the save ----------------------------------------------------------------------------------------------------- */

void xsg_areamap_store(unsigned char *trail, int size)
{
    memset(trail, 0, (size_t)size);
    if (size < 1 + (int)(sizeof seen + sizeof used + sizeof shut))
        return;
    trail[0] = TRAIL_VERSION;
    memcpy(trail + 1, seen, sizeof seen);
    memcpy(trail + 1 + sizeof seen, used, sizeof used);
    memcpy(trail + 1 + sizeof seen + sizeof used, shut, sizeof shut);
}

/* a save without a trail (older, or from a PS2 card): the rooms whose finds were taken were seen */
void xsg_areamap_restore(const unsigned char *trail, int size, int point)
{
    memset(seen, 0, sizeof seen), memset(used, 0, sizeof used), memset(shut, 0, sizeof shut), memset(story, 0, sizeof story);
    memset(hold_of, 0, sizeof hold_of);
    if (trail[0] == TRAIL_VERSION && size >= 1 + (int)(sizeof seen + sizeof used + sizeof shut)) {
        memcpy(seen, trail + 1, sizeof seen);
        memcpy(used, trail + 1 + sizeof seen, sizeof used);
        memcpy(shut, trail + 1 + sizeof seen + sizeof used, sizeof shut);
    } else {
        for (int r = 0; r < ROOMS; r++) {
            short scenes[16];
            int n = 0, found, left, lost;
            for (int i = 0; i < COUNT(area_scenes) && n < 16; i++)
                if (area_scenes[i].room == r)
                    scenes[n++] = area_scenes[i].scene;
            pm_progress_room(scenes, n, &found, &left, &lost);
            if (found)
                SET(seen, r);
        }
    }
    last_point = point;
    last_room = -1;
    place = -1;
}

void xsg_areamap_store_story(unsigned char *bits, int size)
{
    memset(bits, 0, (size_t)size);
    if (size >= (int)sizeof story)
        memcpy(bits, story, sizeof story);
}

void xsg_areamap_restore_story(const unsigned char *bits, int size)
{
    memset(story, 0, sizeof story);
    if (size >= (int)sizeof story)
        memcpy(story, bits, sizeof story);
}
