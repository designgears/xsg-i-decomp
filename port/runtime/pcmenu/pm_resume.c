/* The native PC menu: the place of an exact load, looked at once the room is set up.  See pm_resume.h. */
#include "pm_resume.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../xsg_rt.h"
#include "../xsg_lang.h"

extern unsigned char GameLoopState[];
extern void *jthreadResetFunc;
extern int SCRIPT_getCfTime(void);
extern int SCRIPT_getEventActiveFlag(void);
/* get.c: the highest floor of her walk-mesh part under the point, not above it by more than a metre; -1000 for none.
   Its attribute (game.c checkAttr reads the same at actor + 0x4e8). */
extern float Get_Height(const void *position, int map_index, int attr_mask);
extern int Get_Attr(const void *position, int map_index, int attr_mask);
/* init_uwamono_sys.c: the solid map unit the actor stands in, else -1; her walk step takes back any step that ends in
   one (look_at_player.c) */
extern int HitCheckMapUnit(void *actor);

enum { GL_ACTOR = 0x04, GL_KIND = 0x0C, GL_FLAGS = 0x10, GL_SCENE = 0x18 };
/* the actor (chr.h; look_at_player.c; init_uwamono_sys.c UwamonoCollisionActor) */
enum { A_POS = 0x10, A_PREV = 0x20, A_VEL = 0x30, A_ROT = 0x50, A_STATUS = 0x4D0, A_TRANSLATE_Y = 0x4DC,
       A_TARGET_ANGLE = 0x9E4, A_RADIUS = 0x9E8, A_TRANSLATE_STATE = 0xA40, A_SIZE = 0xA70 };

#define STOREY 0.5f         /* a floor this far from the saved height is another storey, or she is in the air */
#define NEAR_MAX 3.0f       /* farther than this from the saved place: the entrance instead (a crate is 2 m wide) */
#define WAIT_MAX 600        /* turns to wait for a quiet room; then nothing is done */

static struct {
    int armed, waited, entry_valid;
    unsigned scene;
    float pos[4], entry_pos[4], entry_rot[4];
} g;

static unsigned rdu32(const void *p) { unsigned v; memcpy(&v, p, 4); return v; }
static unsigned char *actor(void) { return (unsigned char *)(uintptr_t)rdu32(GameLoopState + GL_ACTOR); }

void pm_resume_arm(unsigned scene, const float pos[4], int entry_valid, const float entry_pos[4], const float entry_rot[4])
{
    memset(&g, 0, sizeof g);
    g.armed = 1;
    g.scene = scene;
    memcpy(g.pos, pos, sizeof g.pos);
    g.entry_valid = entry_valid;
    memcpy(g.entry_pos, entry_pos, sizeof g.entry_pos);
    memcpy(g.entry_rot, entry_rot, sizeof g.entry_rot);
}

/* The floor of her storey at (x, z) near height y, else -1000; a door's or a script's trigger, or a lift's floor, counts as
   none (she must not be put where the room is left at once, or where the floor moves). */
static float floor_at(float x, float y, float z)
{
    _Alignas(16) float p[4] = {x, y + 0.3f, z, 1.0f};
    const float h = Get_Height(p, 0, 0);
    if (h == -1000.0f || fabsf(h - y) > STOREY)
        return -1000.0f;
    p[1] = h;
    const int attr = Get_Attr(p, 0, 0);
    if ((attr & 0xE000) == 0x4000 || (!(attr & 0xE000) && (attr & 0x1F00)))
        return -1000.0f;
    return h;
}

/* A map unit where she would stand at p, with her own radius */
static int in_unit(const unsigned char *a, const float p[3])
{
    _Alignas(16) static unsigned char probe[A_SIZE];
    memcpy(probe + A_POS, p, 12);
    memcpy(probe + A_RADIUS, a + A_RADIUS, 4);
    return HitCheckMapUnit(probe) != -1;
}

static int free_at(const unsigned char *a, float x, float y, float z, float *h)
{
    *h = floor_at(x, y, z);
    if (*h == -1000.0f)
        return 0;
    const float p[3] = {x, *h, z};
    return !in_unit(a, p);
}

/* Floor all the way from the saved place to (x, z), no step up or down of more than a stair's: not through a wall or across
   a gap (map units on the way do not count; they are what she is being moved out of) */
static int floor_between(const float s[3], float x, float z)
{
    const float dx = x - s[0], dz = z - s[2];
    const int n = (int)(sqrtf(dx * dx + dz * dz) / 0.2f) + 1;
    float y = s[1];
    for (int i = 1; i <= n; ++i) {
        _Alignas(16) float p[4] = {s[0] + dx * (float)i / (float)n, y + 0.3f, s[2] + dz * (float)i / (float)n, 1.0f};
        const float h = Get_Height(p, 0, 0);
        if (h == -1000.0f || fabsf(h - y) > 0.3f)
            return 0;
        y = h;
    }
    return 1;
}

/* Free, and with free floor of the same height around it on at least three sides: not a sliver between two boxes */
static int can_walk_away(const unsigned char *a, float x, float y, float z)
{
    int ways = 0;
    for (int i = 0; i < 8; ++i) {
        const float t = (float)i * 0.785398f;
        float h;
        if (free_at(a, x + 0.75f * sinf(t), y, z + 0.75f * cosf(t), &h) && fabsf(h - y) < 0.4f)
            ++ways;
    }
    return ways >= 3;
}

static void put(unsigned char *a, const float p[3], const float *rot)
{
    unsigned short status;
    const float zero[4] = {0, 0, 0, 0};

    memcpy(a + A_POS, p, 12);
    memcpy(a + A_PREV, p, 12);
    memcpy(a + A_VEL, zero, 16);
    memcpy(a + A_TRANSLATE_Y, &p[1], 4);
    /* as Chr.setTranslate does (chr.c): her floor is looked up afresh, not followed from the old place */
    memcpy(&status, a + A_STATUS, 2);
    status |= 0x1000;
    memcpy(a + A_STATUS, &status, 2);
    if (a[A_TRANSLATE_STATE] & 1)
        a[A_TRANSLATE_STATE] = 2;
    if (rot) {
        memcpy(a + A_ROT, rot, 16);
        memcpy(a + A_TARGET_ANGLE, &rot[1], 4);   /* else she turns back at once */
    }
}

int pm_resume_tick(char *msg, int size)
{
    unsigned char *a = actor();
    unsigned kind, flags, scene;

    if (!g.armed)
        return 0;
    memcpy(&scene, GameLoopState + GL_SCENE, 4);
    if (scene != g.scene || ++g.waited > WAIT_MAX) {     /* the room was left first, or never got quiet */
        g.armed = 0;
        return 0;
    }
    kind = GameLoopState[GL_KIND] | GameLoopState[GL_KIND + 1] << 8;
    memcpy(&flags, GameLoopState + GL_FLAGS, 4);
    /* the room's script sets its lifts, units and her walk-mesh part in its first turns (as pm_save_safe waits for) */
    if (kind != 2 || !a || (flags & 0x90000000) || jthreadResetFunc || SCRIPT_getCfTime() < 10
        || SCRIPT_getEventActiveFlag())
        return 0;
    g.armed = 0;

    const float *s = g.pos;
    float h;
    const int boxed = in_unit(a, s), floor_ok = floor_at(s[0], s[1], s[2]) != -1000.0f;
    if (!boxed && floor_ok)
        return 0;
    for (float r = 0.25f; r <= NEAR_MAX + 0.01f; r += 0.25f) {
        for (int i = 0; i < 16; ++i) {
            const float t = (float)i * 0.392699f, x = s[0] + r * sinf(t), z = s[2] + r * cosf(t);
            if (free_at(a, x, s[1], z, &h) && can_walk_away(a, x, h, z) && floor_between(s, x, z)) {
                const float p[3] = {x, h, z};
                put(a, p, NULL);
                xsg_logf("[save] the saved place (%.2f %.2f %.2f) is %s since the save: moved %.2f m to (%.2f %.2f %.2f)\n",
                         s[0], s[1], s[2], boxed ? "in a map unit" : "off the floor", r, x, h, z);
                snprintf(msg, (size_t)size, "%s", _("The room has changed since the save: you were moved a step."));
                return 1;
            }
        }
    }
    if (!g.entry_valid) {
        xsg_logf("[save] the saved place (%.2f %.2f %.2f) is %s since the save, with no free floor near and no entrance "
                 "known: left as it is\n", s[0], s[1], s[2], boxed ? "in a map unit" : "off the floor");
        return 0;
    }
    put(a, g.entry_pos, g.entry_rot);
    xsg_logf("[save] the saved place (%.2f %.2f %.2f) is %s since the save: at the entrance (%.2f %.2f %.2f)\n",
             s[0], s[1], s[2], boxed ? "in a map unit" : "off the floor", g.entry_pos[0], g.entry_pos[1], g.entry_pos[2]);
    snprintf(msg, (size_t)size, "%s", _("The room has changed since the save: you are at its entrance."));
    return 1;
}
