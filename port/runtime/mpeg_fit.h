/* A film picture of any size fitted into the one the game takes (mpeg_fit.c). */
#ifndef XSG_MPEG_FIT_H
#define XSG_MPEG_FIT_H

#include <stdint.h>

/* The game's film picture: its upload chain and GS area hold 0x380 macroblocks, shown as a 4:3 picture. */
#define XSG_MPEG_W 512
#define XSG_MPEG_H 448

/* src: w*h RGBA shown at an:ad; dst: XSG_MPEG_W*XSG_MPEG_H RGBA, the picture at its own shape in the middle of
   the 4:3 frame (black bars where it is wider or narrower), each pixel the average of the source pixels it covers. */
void xsg_mpeg_fit(const uint8_t *src, int w, int h, int an, int ad, uint8_t *dst);

#endif
