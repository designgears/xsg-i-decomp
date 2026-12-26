/*
 * [display] cutscene_shape: the shape a cutscene (an ev scene, the field loop running, no fight) is drawn in by the new engine, black
 * beside it.  Chosen once a picture, at its step (eg_next.cpp), and kept for the next one: the game culls with it (settings.c
 * xsg_widescreen_cull) and the engine draws that picture at it (EgStep.shape), so the two never disagree.  The bars slide in and out
 * over half a second.  Only narrower than the picture would be: a shape as wide as the window or wider is the window's.
 */
#include <string.h>

extern char xsg_room_scene[16];                 /* rooms.c */
extern unsigned xsg_gpu_wide_w(void);           /* gpu_client.cpp: the window's picture, in the GS's pixels */
extern int xsg_game_kind(void);                 /* game.c: what the field loop does, 0 outside it */
extern const char *xsg_cfg(const char *key);    /* settings.c */
extern int xsg_eg_on(void);                     /* eg_game.cpp: the new engine draws (only it takes steps) */
extern volatile unsigned xsg_frame;             /* xsg_rt.h */

enum { SLIDE = 30, BETWEEN = 10 };              /* vblanks: the bars come in or go; a scene's room going to the next one's */
static unsigned g_shape, g_to, g_at, g_between;
static float g_in;                              /* 0..1: how far the bars have come in */

/* The width in the GS's pixels the picture being built is drawn at; 0: the window's */
unsigned xsg_scene_shape(void) { return xsg_eg_on() ? g_shape : 0; }

/* 1: a cutscene is playing (an ev scene, the field loop running, no fight): the new engine's depth of field is for these (eg_post.cpp) */
int xsg_scene_cutscene(void)
{
    const int kind = xsg_game_kind();
    return !strncmp(xsg_room_scene, "ev", 2) && kind >= 1 && kind <= 3;
}

/* The cutscene's shape now, 0: none */
static unsigned wanted(unsigned wide, int kind)
{
    static const struct { const char *name; unsigned w; } kShapes[] = {
        /* 512 + both sides, as xsg-gpu widens the 4:3 frame to a window of that shape (picture_shape.cpp) */
        {"4:3", 512}, {"16:10", 616}, {"16:9", 684}, {"21:9", 896},
    };
    const char *v = xsg_cfg("display.cutscene_shape");
    unsigned i;

    if (!v || strncmp(xsg_room_scene, "ev", 2) || kind < 1 || kind > 3)    /* 1 its menu, 2 the field, 3 a scene in it; 5 a fight */
        return 0;
    /* within 3 % of the window's (21:9 on a 3440 x 1440 screen): the window's, not two hairlines of black */
    for (i = 0; i < sizeof kShapes / sizeof *kShapes; i++)
        if (!strcmp(v, kShapes[i].name))
            return kShapes[i].w * 103 < wide * 100 ? kShapes[i].w : 0;
    return 0;
}

/* A picture's step is sent: the next one's.  The bars slide in and out rather than cut the picture where a scene fades or dissolves
   from the field's last one. */
void xsg_scene_shape_next(void)
{
    const unsigned wide = xsg_gpu_wide_w(), dt = xsg_frame - g_at < 8 ? xsg_frame - g_at : 8;
    const int kind = xsg_game_kind();
    unsigned to;
    float k;

    g_at = xsg_frame;
    if (!kind && g_between < BETWEEN) {         /* out of the field loop: one scene's room to the next one's, or the title */
        g_between += dt;
        return;
    }
    if (kind)
        g_between = 0;
    if ((to = wanted(wide, kind)))
        g_to = to;
    g_in += (to ? 1.0f : -1.0f) * (float)dt / SLIDE;
    g_in = g_in < 0 ? 0 : g_in > 1 ? 1 : g_in;
    k = g_in * g_in * (3 - 2 * g_in);
    g_shape = k > 0 && g_to < wide ? (unsigned)((float)wide - (float)(wide - g_to) * k + 0.5f) : 0;
}
