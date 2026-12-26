/*
 * A stream's sound in step with the picture (iop_sound.c, port/docs/STAGE10_SOUND.md).
 *
 * A cutscene's voices and music are one VAG stream that is started once and then runs beside
 * the scene, which is animated by vblanks.  On a PS2 both clocks are the console's.  Here the
 * game may run slower than real time (a slow PC, a hitch) or faster (fast-forward), so the
 * stream is read at the pace of the game's vblanks, and this turns what is read into sound:
 *
 *   within 12 ms     played as it is, its pitch trimmed by at most 0.4 % (7 cents)
 *   further off      a splice: a few milliseconds are repeated or left out where the waveform
 *                    matches (as in time stretching; the pitch stays), or silence is lengthened
 *   far too early    silent until the game has caught up
 *   far too late,    silent, but read on, so that it is in step the moment it is heard again
 *   or `quiet`
 *   STREAM_FAST      (fast-forward) time stretched: grains of some 30 ms, each joined where the
 *                    waveform matches best (WSOLA), the stream at its pitch and the middle of every
 *                    grain heard with its picture
 *
 * Times are in stream time: samples at 48 kHz since the stream's start, as a PS2 plays it.
 */
#ifndef XSG_STREAM_SYNC_H
#define XSG_STREAM_SYNC_H

#include <stdint.h>

/* ---- the picture's clock ----
 * The game's time, in samples, from its vblanks.  They come late (a frame that took longer
 * than its two vblanks brings the second one at once), but never early, so the clock runs on
 * from the earliest of the last few; when the game stands still it stops 3 vblanks on. */
#define PICTURE_VBLANKS 32
typedef struct {
    double at[PICTURE_VBLANKS], t[PICTURE_VBLANKS]; /* the last ones: game time, seconds */
    unsigned n;
    double from, since;   /* the game's time `from` at `since`, running at `pace` */
    double pace;          /* against real time (1: 48000 samples a second) */
    int quick;            /* the game runs clearly faster than that (fast-forward, an FPS limit of 120) */
    int hint;             /* the game says it runs fast (its vblank period is short): quick at once */
    int hinted;           /* quick came from the hint, and goes with it */
    unsigned quick_from;  /* n when it became quick */
} picture_clock_t;
void picture_clock_vblank(picture_clock_t *c, double now, double step); /* step: game time per vblank */
double picture_clock_at(const picture_clock_t *c, double now);
/* the game's time at its last vblank */
double picture_clock_passed(const picture_clock_t *c);

/* ---- the sound ---- */
/* Reads up to n raw samples of the stream's (at most 4) voices, each `rate` / 65536 of stream
 * time; fewer when the driver cannot go on yet. */
typedef int (*stream_read_fn)(int16_t (*dst)[4], int n, uint32_t rate);

enum { STREAM_HEARD, STREAM_FOLLOW, STREAM_HOLD, /* quiet: read on in step, or stand still */
       STREAM_FAST };                             /* heard, time stretched to `speed` */

void stream_sync_start(stream_read_fn read);

/* n samples for the mix.  want: the stream time the first one should have; speed: stream time
 * per sample from there on (1: real time); how: STREAM_*. */
void stream_sync_render(int16_t (*out)[4], int n, double want, double speed, int how);

/* The stream time of the next sample, and what was done so far. */
double stream_sync_at(void);
typedef struct {
    int silent;                /* now */
    unsigned splices, silences; /* splices; times it fell silent */
    unsigned grains;           /* time stretched */
    double repeated, left_out; /* samples */
} stream_sync_stats_t;
const stream_sync_stats_t *stream_sync_stats(void);

#endif
