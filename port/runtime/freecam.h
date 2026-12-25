/* The third-person camera and what stops it (freecam.c, freecam_walls.cpp). */
#ifndef XSG_FREECAM_H
#define XSG_FREECAM_H

#ifdef __cplusplus
extern "C" {
#endif

int xsg_freecam_on(void);               /* it has the picture */
int xsg_freecam_yaw(float *yaw);        /* ... and its direction */
int xsg_freecam_walk(float x, float y, float *yaw);     /* look_at_player.c: the direction the stick goes by */

int xsg_walls_ready(void);
void xsg_walls_frame(const float *around, float reach);
void xsg_walls_done(void);
int xsg_walls_same(void);
void xsg_walls_unit(const void *model, const float (*place)[4]);
float xsg_walls_sweep(const float *from, const float *dir, float len, float r, int clear, int *what);
float xsg_walls_up(const float *from, float len, float r, float above);
int xsg_walls_any(const float *from, const float *dir, float len, int clear, int *hint);
int xsg_walls_count(void);
int xsg_walls_open(void);               /* the place is under the open sky: nothing to be seen is right there */
const void *xsg_walls_patch(const void **place);    /* freecam_patch.cpp's walls for the room, or 0 */
void xsg_walls_kept(int show);
void xsg_walls_again(void);
void xsg_walls_dump(void *file);

#ifdef __cplusplus
}
#endif
#endif
