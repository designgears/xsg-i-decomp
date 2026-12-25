/*
 * Where the third-person camera is for a direction: freecam.c for the game's pictures, xsg-gpu for those in between.
 *
 * Its rotation is RotY(yaw) RotX(pitch) as xgl_camera.c xglCameraViewTravel makes it; it looks along its own -z, and
 * stands at point + rotation * (0, 0, dist).  pitch below 0: it looks down.
 */
#ifndef XSG_FREECAM_LOOK_H
#define XSG_FREECAM_LOOK_H

#include <math.h>

/* Near her it looks over her head.  size: hers, 1 is Shion's */
static inline float xsg_look_lift(float dist, float size)
{
    const float near_ = 1.0f - dist / (1.9f * size);
    return near_ <= 0 ? 0 : (near_ > 1 ? 1 : near_) * 0.75f * size;
}

/* Camera to world: three axes (right, up, back) and the place, a row each */
static inline void xsg_look_place(const float point[3], float yaw, float pitch, float dist, float lift, float world[4][4])
{
    const float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
    world[0][0] = cy,      world[0][1] = 0,   world[0][2] = -sy,     world[0][3] = 0;
    world[1][0] = sy * sp, world[1][1] = cp,  world[1][2] = cy * sp, world[1][3] = 0;
    world[2][0] = sy * cp, world[2][1] = -sp, world[2][2] = cy * cp, world[2][3] = 0;
    world[3][0] = point[0] + world[2][0] * dist;
    world[3][1] = point[1] + world[2][1] * dist + lift;
    world[3][2] = point[2] + world[2][2] * dist;
    world[3][3] = 1;
}

#endif
