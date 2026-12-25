/* [debug] disc_race (disc_race.c): what the drawing code marks as drawn from game memory, when the check is on */
#ifndef XSG_DISC_RACE_H
#define XSG_DISC_RACE_H

#ifdef __cplusplus
extern "C" {
#endif

enum { RACE_MESH = 1, RACE_SET = 2, RACE_DMA = 4 };

extern int xsg_race_on;
void xsg_race_drawn(const void *p, unsigned n, int what);

#ifdef __cplusplus
}
#endif

#endif
