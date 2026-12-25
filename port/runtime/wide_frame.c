/*
 * Shots whose room ends beside the 4:3 picture, and nothing was made there to be seen: they are shown narrower, black beside them,
 * rather than with scenery made up for them.  Each is a line: the scene, where the camera is during that shot, and the width it is
 * shown at.  The new renderer frames the picture so (EgStep.show, eg_next.cpp); only while the picture is wider than that.
 */
#include <string.h>

extern float xsg_widescreen_cull(void);         /* settings.c */
extern char xsg_room_scene[16];                 /* rooms.c */
extern volatile int xsg_wide_fill;              /* sky_hull.cpp */
extern void *xglStudioSelectGetActiveCamera(int studio);

enum { CAM_POSITION = 0xD0 };   /* the camera's place */

static const struct Frame {
    const char *scene;
    float from[3], to[3];       /* the camera's */
    unsigned show;              /* the width in the GS's pixels: 512 is 4:3, 683 16:9 */
} kFrame[] = {
    /* the hangar, the camera going down beside the Elsa: its back wall goes dark and ends at the right, also at 16:9 */
    {"ev2401", {8.4f, -0.5f, 21.8f}, {8.7f, 3.3f, 22.1f}, 588},
    /* the galley: nothing behind the open door at the right */
    {"ev2090", {1.4f, 1.4f, 2.5f}, {1.7f, 1.7f, 2.8f}, 588},
};

/* 0: the whole picture */
unsigned xsg_wide_show(void)
{
    const float wide = xsg_widescreen_cull() * 512.0f;
    const char *camera;
    const float *p;
    unsigned i;

    if (!xsg_wide_fill)
        return 0;
    for (i = 0; i < sizeof kFrame / sizeof *kFrame; i++) {
        const struct Frame *f = &kFrame[i];
        if (wide <= (float)f->show || strcmp(f->scene, xsg_room_scene) || !(camera = xglStudioSelectGetActiveCamera(0)))
            continue;
        p = (const float *)(camera + CAM_POSITION);
        if (p[0] > f->from[0] && p[1] > f->from[1] && p[2] > f->from[2] && p[0] < f->to[0] && p[1] < f->to[1] && p[2] < f->to[2])
            return f->show;
    }
    return 0;
}
