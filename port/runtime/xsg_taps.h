/*
 * Presses that come and go between two of the game's reads (port/docs/STAGE10_INPUT.md, "Short presses").
 *
 * xsg-gpu publishes a level (what is held now) once a picture, and the game reads it once a game frame: a tap of 2 to 4
 * frames, or one under a stalled picture, can begin and end between two publishes or two reads and never be seen.  So
 * xsg-gpu also counts the presses of each button (GpuPad downs, HudBack doing_downs and downs2), and the game turns them
 * back into a level here: each press is down for one read at least, two that came between the same reads are down, up,
 * down, and a held button is as long as it was held.  At most two are kept, so presses made while the game stood still
 * (a load) are not played back one after the other.
 */
#ifndef XSG_TAPS_H
#define XSG_TAPS_H

typedef struct {
    unsigned char seen[16], owed[16];   /* the counters at the last read; presses not shown yet */
    unsigned out;                       /* what the last read gave */
    int have;
} XsgTaps;

/* One read of N buttons (bit b counted in downs[b]): what the game is given for them */
static inline unsigned xsg_taps(XsgTaps *t, unsigned level, const volatile unsigned char *downs, int n)
{
    unsigned r = 0;
    int b;

    for (b = 0; b < n; b++) {
        const unsigned bit = 1u << b, d = downs[b];
        unsigned owed = t->owed[b] + (t->have ? (unsigned char)(d - t->seen[b]) : 0u);
        t->seen[b] = (unsigned char)d;
        if (owed > 2)
            owed = 2;
        if (owed && !(t->out & bit))
            r |= bit, owed--;           /* a press: down now */
        else if (!owed && (level & bit))
            r |= bit;                   /* held */
        /* else: up for one read, between two presses */
        t->owed[b] = (unsigned char)owed;
    }
    t->have = 1;
    t->out = r;
    return r;
}

#endif
