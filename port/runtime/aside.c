/*
 * Who stands beside the 4:3 picture.  A few cutscenes switch a figure on or off in the middle of a shot, a step outside
 * the picture they were made for; in a wider one it appears out of nothing or is gone.  Each such place is a line here:
 * the scene, the figure, where the camera is during that shot, and what becomes of the figure until the camera is
 * elsewhere.  Only while the picture is wider than 4:3.  Nothing of it stays with the figure, except that one which is
 * THERE is switched on for good, some seconds before its script does it.
 */
#include <string.h>

#include "xsg_rt.h"

extern float xsg_widescreen_cull(void);         /* settings.c */
extern char xsg_room_scene[16];                 /* rooms.c */
extern volatile int xsg_wide_fill;              /* sky_hull.cpp */
extern void *xglStudioSelectGetActiveCamera(int studio);

#define F32(p, off) (*(float *)((char *)(p) + (off)))
#define U32(p, off) (*(unsigned *)((char *)(p) + (off)))
#define PTR(p, off) (*(char **)((char *)(p) + (off)))

/* act_2.h Actor; the camera's place */
enum { ACT_POSITION = 0x10, ACT_GLOBAL = 0x70, ACT_TYPE = 0x86, ACT_JOINTS = 0x824, ACT_CHILD_COUNT = 0x900, ACT_CHILDREN = 0x904, CAM_POSITION = 0xD0 };
enum { HIDDEN = 8, NOT_DRAWN = 0x1008, NEW_POSE = 0x2000, CHILDREN = 7 };

enum What {
    STAYS,      /* it has just left the 4:3 picture and is switched off: it stays as it was */
    THERE,      /* it is switched on before the picture gets to it: it is there from the start */
    NOT_YET     /* it is switched on beside the picture for a moment: not in this shot */
};
static const struct Aside {
    const char *scene;
    short type;
    float z0, z1;               /* the figure's place, where there are several of the type */
    float from[3], to[3];       /* the camera's */
    enum What what;
} kAside[] = {
    /* chaos at the bar, Tony beside him, the captain at his table */
    {"ev2300", 3, -99, 99, {3.3f, 1.2f, -4.9f}, {4.1f, 1.5f, -2.8f}, STAYS},
    {"ev2300", 277, -99, 99, {3.3f, 1.2f, -4.9f}, {4.1f, 1.5f, -2.8f}, STAYS},
    {"ev2300", 275, -99, 99, {3.3f, 1.2f, -4.9f}, {4.1f, 1.5f, -2.8f}, THERE},
    /* a soldier walks by: of him the 4:3 picture has one shoulder, for the last quarter of a second */
    {"ev1080", 526, 18.3f, 18.5f, {-13.7f, 0.8f, 19.0f}, {-11.2f, 1.2f, 19.4f}, NOT_YET},
};
enum { COUNT = sizeof kAside / sizeof *kAside };

/* The pose is in the model, which keeps it as long as nobody sets a new one; the place is the first joint's matrix */
static struct { float place[1 + CHILDREN][16]; int has; } was[COUNT] __attribute__((aligned(16)));
static struct { char *actor; unsigned flags[1 + CHILDREN]; char *joints[1 + CHILDREN]; float global[4]; int line, held; } now;

static int within(const float *p, const float *lo, const float *hi)
{
    return p[0] > lo[0] && p[1] > lo[1] && p[2] > lo[2] && p[0] < hi[0] && p[1] < hi[1] && p[2] < hi[2];
}
/* 0 is the actor itself */
static char *part(char *actor, int i)
{
    return !i ? actor : i <= (int)U32(actor, ACT_CHILD_COUNT) ? PTR(actor, ACT_CHILDREN + 4 * (i - 1)) : 0;
}

/* act_2.c ACT_modelDraw: 1: not to be drawn */
int xsg_aside(char *actor)
{
    const int hidden = (U32(actor, 0) & NOT_DRAWN) != 0;
    const short type = *(short *)(actor + ACT_TYPE);
    const char *camera;
    int i, k;

    now.actor = 0;
    for (i = 0; i < COUNT; i++) {
        const struct Aside *a = &kAside[i];
        if (a->type != type || strcmp(a->scene, xsg_room_scene) || F32(actor, ACT_POSITION + 8) < a->z0 || F32(actor, ACT_POSITION + 8) > a->z1)
            continue;
        camera = xglStudioSelectGetActiveCamera(0);
        if (!camera || !xsg_wide_fill || xsg_widescreen_cull() <= 1.0f || !within((const float *)(camera + CAM_POSITION), a->from, a->to)) {
            was[i].has = 0;
            continue;
        }
        if (a->what == NOT_YET)
            return 1;
        if (a->what == THERE) {
            U32(actor, 0) &= ~(unsigned)HIDDEN;
            return 0;
        }
        if (hidden && !was[i].has)
            return 0;
        now.actor = actor, now.line = i, now.held = hidden;
        if (!hidden)
            return 0;
        memcpy(now.global, actor + ACT_GLOBAL, sizeof now.global);
        for (k = 0; k <= CHILDREN; k++) {
            char *const p = part(actor, k);
            if (!p)
                continue;
            now.flags[k] = U32(p, 0), now.joints[k] = PTR(p, ACT_JOINTS);
            U32(p, 0) &= ~(unsigned)(k ? NEW_POSE : NEW_POSE | NOT_DRAWN);
            PTR(p, ACT_JOINTS) = (char *)was[i].place[k];
        }
        return 0;
    }
    return 0;
}
/* ... it has been */
void xsg_aside_end(char *actor)
{
    int k;

    if (now.actor != actor)
        return;
    now.actor = 0;
    for (k = 0; k <= CHILDREN; k++) {
        char *const p = part(actor, k);
        if (!p)
            continue;
        if (now.held)
            U32(p, 0) = now.flags[k], PTR(p, ACT_JOINTS) = now.joints[k];
        else if (PTR(p, ACT_JOINTS))
            memcpy(was[now.line].place[k], PTR(p, ACT_JOINTS), sizeof was[0].place[k]);
    }
    if (now.held)
        memcpy(actor + ACT_GLOBAL, now.global, sizeof now.global);
    was[now.line].has = 1;
}
