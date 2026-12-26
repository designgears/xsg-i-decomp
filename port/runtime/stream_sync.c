/*
 * A stream's sound in step with the picture: see stream_sync.h.
 *
 * What was read waits in a buffer that keeps a little of the past, so that a splice can go
 * back as well as forward.  Both ways are the same operation: find the distance d, near the
 * error, at which the waveform ahead resembles the one about to be played best, and cross
 * over to it within 10 ms.
 */
#pragma GCC optimize("O2")
#include <math.h>
#include <string.h>

#include "stream_sync.h"

#define RATE 48000
#define MS (RATE / 1000)
#define CAP (1 << 17)
#define PAST (1000 * MS)      /* kept behind the reading point: fast-forward reads up to (speed - 1) x the
                                 device's lag ahead of the picture, gone back to when it ends */
#define OVERLAP (10 * MS)     /* a splice's crossfade */
#define SPLICE_MAX (30 * MS)
#define SPLICE_MIN (2 * MS)
#define SPLICE_SLACK (8 * MS) /* how far off the error a splice may land, for a better match */
#define NEAR (12 * MS)        /* no splice within this */
#define EARLY_MAX (150 * MS)
#define LATE_MAX (250 * MS)
#define FADE_OUT (5 * MS)
#define FADE_IN (10 * MS)
#define LOOK (5 * MS)         /* between two decisions */
#define TRIM 0.004
#define QUIET 24              /* a peak below this (-62 dB) is silence: lengthen or shorten it freely */
#define GRAIN (30 * MS)       /* fast-forward: a grain, its crossfade included */
#define SKIM 5.0              /* faster than this, words are lost anyway: longer grains, half as loud */

/* ---- the picture's clock ---------------------------------------------- */
#define QUICK 24 /* vblanks to tell fast-forward by, or a game that is too slow: long enough for the 4
                    that may come at once after a hitch not to look like it */
#define PACE 12  /* the same, for the pace of fast-forward */
#define AHEAD 3  /* vblanks */
#define STALL 0.1 /* s: more than the game makes up for (kernel.c: 4 vblanks) */

double picture_clock_passed(const picture_clock_t *c)
{
    return c->n ? c->at[(c->n - 1) % PICTURE_VBLANKS] : 0;
}

double picture_clock_at(const picture_clock_t *c, double now)
{
    const double at = c->from + (now - c->since) * c->pace * RATE, most = picture_clock_passed(c) + AHEAD * RATE / 60.0;
    return at < most ? at : most;
}

/* Vblanks against real time over the last k, in game time. */
static double pace_over(const picture_clock_t *c, unsigned k)
{
    if (c->n <= k)
        return 1;
    const unsigned a = (c->n - 1 - k) % PICTURE_VBLANKS, b = (c->n - 1) % PICTURE_VBLANKS;
    const double t = c->t[b] - c->t[a], p = (c->at[b] - c->at[a]) / RATE;
    return t > p / 16 ? p / t : 16;
}

void picture_clock_vblank(picture_clock_t *c, double now, double step)
{
    const double at = picture_clock_passed(c) + step;
    const double gap = c->n ? now - c->t[(c->n - 1) % PICTURE_VBLANKS] : 0;
    if (gap > STALL) /* the game stood still; that time is lost, and says nothing about its pace */
        for (int i = 0; i < PICTURE_VBLANKS; i++)
            c->t[i] += gap - step / RATE;
    c->at[c->n % PICTURE_VBLANKS] = at;
    c->t[c->n % PICTURE_VBLANKS] = now;
    c->n++;
    /* told that it runs fast, 4 vblanks tell it: the sound follows from the start of fast-forward */
    const unsigned tell = c->hint ? 4 : QUICK;
    if (c->quick ? (c->n > 4 && pace_over(c, 4) < 1.12) || (c->hinted && !c->hint) : c->n > tell && pace_over(c, tell) > 1.3) {
        c->quick = !c->quick;
        c->hinted = c->quick && c->hint;
        c->quick_from = c->n - tell;
        if (!c->quick) { /* the fast vblanks say nothing about what comes now */
            const double t = c->t[(c->n - 5) % PICTURE_VBLANKS];
            c->at[0] = at - 4 * step;
            for (int i = 0; i < 4; i++)
                c->t[i] = t + (now - t) * i / 4, c->at[i] = at - (4 - i) * step;
            c->t[4] = now;
            c->at[4] = at;
            c->n = 5;
        }
    }
    /* a game that can keep up runs at real time: what differs is when single vblanks came */
    const double usual = step * 60 / RATE;
    if (c->quick)
        c->pace = pace_over(c, c->n - c->quick_from < PACE ? c->n - c->quick_from : PACE); /* only its fast vblanks */
    else if ((c->pace = c->n > QUICK ? pace_over(c, QUICK) : usual) > 0.9 * usual)
        c->pace = usual;
    c->from = at;
    c->since = now;
    for (unsigned k = 1; k < 8 && k < c->n; k++) {
        const unsigned i = (c->n - 1 - k) % PICTURE_VBLANKS;
        const double on = c->at[i] + (now - c->t[i]) * c->pace * RATE;
        if (on > c->from)
            c->from = on;
    }
    if (c->from > at + AHEAD * step)
        c->from = at + AHEAD * step;
}

/* ---- the sound ---------------------------------------------------------- */
static struct {
    stream_read_fn read;
    int16_t buf[CAP][4];
    int r, w;     /* reading point, end of what was read */
    double at;    /* stream time at w */
    double rate;  /* stream time per sample in the buffer */
    int heard;
    float gain;   /* 0..1, on its way to `heard` */
    int cross, d; /* a splice under way: samples left, and its distance */
    int xtail;    /* a grain begins: samples left of its crossfade from `tail` */
    int16_t tail[OVERLAP][4]; /* what would have followed the last grain */
    int fast;     /* the last grains were time stretched */
    float top;    /* the gain when heard */
    int rest;     /* samples to play before the next splice */
    int gap;      /* samples of silence to put in */
    stream_sync_stats_t st;
} S;

void stream_sync_start(stream_read_fn read)
{
    const stream_sync_stats_t st = S.st;
    memset(&S, 0, sizeof S);
    S.read = read;
    S.rate = 1;
    S.top = 1;
    S.st = st;
    S.st.silent = 1;
}

double stream_sync_at(void) { return S.at - (S.w - S.r) * S.rate; }
const stream_sync_stats_t *stream_sync_stats(void) { return &S.st; }

/* At least n samples ahead of the reading point, if the driver has them; how many there are. */
static int ahead(int n)
{
    while (S.w - S.r < n) {
        int k = S.r + n - S.w;
        if (S.w + k > CAP) {
            const int from = S.r > PAST ? S.r - PAST : 0;
            memmove(S.buf, S.buf + from, (size_t)(S.w - from) * sizeof S.buf[0]);
            S.r -= from;
            S.w -= from;
        }
        if (S.w + k > CAP)
            k = CAP - S.w;
        const uint32_t rate = (uint32_t)(S.rate * 65536 + 0.5);
        const int got = k > 0 ? S.read(S.buf + S.w, k, rate) : 0;
        S.w += got;
        S.at += got * (rate / 65536.0);
        if (got < k || !got)
            break;
    }
    return S.w - S.r;
}

/* Leaves out up to `time` of the stream unheard; returns whether all of it was there. */
static int skip(double time)
{
    while (time >= 1) {
        const int n = time / S.rate < CAP / 2 ? (int)(time / S.rate) : CAP / 2;
        const int got = ahead(n), k = got < n ? got : n;
        if (n < 1)
            break;
        S.r += k;
        time -= k * S.rate;
        S.st.left_out += k;
        if (k < n)
            return 0;
    }
    return 1;
}

static int mono(int i) { return S.buf[i][0] + S.buf[i][1] + S.buf[i][2] + S.buf[i][3]; }

/* How many of the n samples from i on are silence. */
static int silence(int i, int n)
{
    for (int k = 0; k < n; k++)
        for (int c = 0; c < 4; c++)
            if (S.buf[i + k][c] > QUIET || S.buf[i + k][c] < -QUIET)
                return k;
    return n;
}

/* Likeness (-1..1) of the waveform at the reading point and at a distance d. */
static float likeness(int d, int step)
{
    float xy = 0, xx = 1, yy = 1;
    for (int j = 0; j < OVERLAP; j += step) {
        const float x = (float)mono(S.r + j), y = (float)mono(S.r + d + j);
        xy += x * y;
        xx += x * x;
        yy += y * y;
    }
    return xy / sqrtf(xx * yy);
}

/* A splice of about -e; 0 when there is no room for one. */
static int splice(double e)
{
    int lo, hi, best = 0;
    float top = -2;
    if (e > 0) {
        lo = (int)fmax(-SPLICE_MAX, fmax(-S.r, -e - SPLICE_SLACK));
        hi = (int)fmin(-SPLICE_MIN, -e + SPLICE_SLACK);
        if (ahead(OVERLAP) < OVERLAP)
            return 0;
    } else {
        lo = (int)fmax(SPLICE_MIN, fmin(-e - SPLICE_SLACK, SPLICE_MAX - 2 * SPLICE_SLACK));
        hi = (int)fmin(SPLICE_MAX, -e + SPLICE_SLACK);
        const int room = ahead(hi + OVERLAP) - OVERLAP;
        if (hi > room)
            hi = room;
    }
    if (e > 0 && hi < lo + 2 * SPLICE_SLACK)
        hi = lo + 2 * SPLICE_SLACK < -SPLICE_MIN ? lo + 2 * SPLICE_SLACK : -SPLICE_MIN;
    if (hi < lo)
        return 0;
    for (int d = lo; d <= hi; d += 4) {
        const float l = likeness(d, 4) - 0.05f * fabsf((float)(e + d)) / SPLICE_SLACK;
        if (l > top)
            top = l, best = d;
    }
    top = -2;
    for (int d = best - 3 > lo ? best - 3 : lo, end = best + 3 < hi ? best + 3 : hi; d <= end; d++) {
        const float l = likeness(d, 2);
        if (l > top)
            top = l, best = d;
    }
    S.cross = OVERLAP;
    S.d = best;
    /* no slower than half speed, no faster than 2.5 times, however far off */
    S.rest = best < 0 ? -2 * best - OVERLAP : best * 2 / 3 - OVERLAP;
    if (S.rest < 4 * MS)
        S.rest = 4 * MS;
    S.st.splices++;
    *(best < 0 ? &S.st.repeated : &S.st.left_out) += best < 0 ? -best : best;
    return 1;
}

/* Likeness (-1..1) of what would have followed the last grain and the waveform at r + o. */
static float likeness_tail(int o, int step)
{
    float xy = 0, xx = 1, yy = 1;
    for (int j = 0; j < OVERLAP; j += step) {
        const float x = (float)(S.tail[j][0] + S.tail[j][1] + S.tail[j][2] + S.tail[j][3]), y = (float)mono(S.r + o + j);
        xy += x * y;
        xx += x * x;
        yy += y * y;
    }
    return xy / sqrtf(xx * yy);
}

static int grain_len(double speed) { return speed <= SKIM ? GRAIN : speed < 10 ? (int)(GRAIN * speed / SKIM) : 2 * GRAIN; }

/* The next grain at `speed`, e (> 0: early) at its start.  It begins about (speed - 1) * grain / 2 on,
 * less e, so that its middle is heard with its picture; 0 when there is no data for it yet. */
static int grain(double e, double speed)
{
    const int g = grain_len(speed);
    if (ahead(OVERLAP) < OVERLAP)
        return 0;
    memcpy(S.tail, S.buf + S.r, sizeof S.tail);
    const int r0 = S.r;
    const double at0 = stream_sync_at();
    int from = (int)floor(-e + (speed - 1) * g / 2) - SPLICE_SLACK;
    if (from < -S.r)
        from = -S.r;
    if (from <= 0)
        S.r += from;
    int hi = from > 0 && !skip(from) ? -1 : ahead(2 * SPLICE_SLACK + OVERLAP) - OVERLAP, best = 0;
    if (hi < 0) { /* the driver has nothing further yet: what was to follow is played, and fades out if nothing comes */
        if (S.r >= OVERLAP) {
            S.r -= OVERLAP;
            memcpy(S.buf + S.r, S.tail, sizeof S.tail);
        }
        S.rest = OVERLAP;
        return 0;
    }
    if (hi > 2 * SPLICE_SLACK)
        hi = 2 * SPLICE_SLACK;
    float top = -2;
    for (int o = 0; o <= hi; o += 4) {
        const float l = likeness_tail(o, 4) - 0.05f * fabsf((float)(o - SPLICE_SLACK)) / SPLICE_SLACK;
        if (l > top)
            top = l, best = o;
    }
    top = -2;
    for (int o = best > 3 ? best - 3 : 0, end = best + 3 < hi ? best + 3 : hi; o <= end; o++) {
        const float l = likeness_tail(o, 2);
        if (l > top)
            top = l, best = o;
    }
    S.r += best;
    S.xtail = OVERLAP;
    S.rest = g - OVERLAP;
    S.st.grains++;
    const double moved = stream_sync_at() - at0;
    if (moved < 0)
        S.st.repeated -= moved;
    else if (from > 0) /* (skip counted what it left out) */
        S.st.left_out += best;
    else
        S.st.left_out += S.r - r0;
    return 1;
}

/* k samples out, with the gain on its way up or down. */
static void put(int16_t (*out)[4], int k)
{
    const float to = S.heard ? S.top : 0.f, up = S.gain < to ? 1.f / FADE_IN : -1.f / FADE_OUT;
    const int moving = S.gain != to;
    for (int j = 0; j < k; j++, S.r++) {
        float s[4];
        for (int c = 0; c < 4; c++)
            s[c] = S.buf[S.r][c];
        if (S.xtail) {
            const float x = 1.f - (float)S.xtail / OVERLAP;
            for (int c = 0; c < 4; c++)
                s[c] = S.tail[OVERLAP - S.xtail][c] + (s[c] - S.tail[OVERLAP - S.xtail][c]) * x;
            S.xtail--;
        }
        if (S.cross) {
            const float x = 1.f - (float)S.cross / OVERLAP;
            for (int c = 0; c < 4; c++)
                s[c] += (S.buf[S.r + S.d][c] - s[c]) * x;
            if (!--S.cross)
                S.r += S.d;
        }
        if (moving) {
            S.gain = up > 0 ? fminf(to, S.gain + up) : fmaxf(to, S.gain + up);
            for (int c = 0; c < 4; c++)
                s[c] *= S.gain;
        }
        for (int c = 0; c < 4; c++)
            out[j][c] = (int16_t)s[c];
    }
}

void stream_sync_render(int16_t (*out)[4], int n, double want, double speed, int how)
{
    const int quiet = how == STREAM_FAST ? STREAM_HEARD : how, fast = how == STREAM_FAST;
    /* how far a grain's start and end are off its picture */
    const double swing = fast ? (speed - 1) * grain_len(speed) : 0;
    S.top = fast && speed > SKIM ? 0.5f : 1.f;
    memset(out, 0, (size_t)n * sizeof *out);
    for (int i = 0; i < n;) {
        const double e = stream_sync_at() - (want + i * speed); /* > 0: early */
        int k = n - i;
        if (!S.heard && S.gain <= 0) { /* silent */
            if (quiet == STREAM_HOLD)
                break;
            if (quiet == STREAM_FOLLOW) {
                skip(-e + k * speed);
                break;
            }
            if (e > MS && S.fast && !fast) { /* fast-forward has ended: back to the picture, what was skimmed is still here */
                const int back = e < S.r ? (int)e : S.r;
                S.r -= back;
                S.st.repeated += back;
                S.fast = 0;
                continue;
            }
            if (e > MS) {
                const double wait = e / (speed > 0.1 ? speed : 0.1);
                i += wait < k ? (int)wait + 1 : k;
                continue;
            }
            if ((e < -MS && !skip(-e)) || ahead(OVERLAP) < OVERLAP)
                break;
            S.heard = 1;
            S.st.silent = 0;
        }
        if (S.gap > 0) { /* silence lengthened */
            if (k > S.gap)
                k = S.gap;
            S.gap -= k;
            i += k;
            continue;
        }
        if (S.fast && !fast && S.heard && !S.cross && !S.xtail) { /* back to real time: one more grain, onto the picture */
            S.fast = 0;
            if (grain(e, 1))
                continue;
        }
        if (S.cross || S.xtail) {
            const int left = S.cross ? S.cross : S.xtail;
            if (k > left)
                k = left;
        } else {
            if (k > LOOK)
                k = LOOK;
            S.rate = fast ? 1 : fmin(1 + TRIM, fmax(1 - TRIM, speed - e / (4 * RATE)));
            const int there = ahead(k + FADE_OUT); /* before the end is reached, fade */
            if (S.heard && (quiet || e > EARLY_MAX + swing || e < -LATE_MAX - swing || there < k + FADE_OUT)) {
                S.heard = 0;
                S.st.silent = 1;
                S.st.silences++;
            }
            if (!S.heard) {
                const int left = (int)(S.gain * FADE_OUT) + 1;
                if (k > left)
                    k = left;
                if (k > there) { /* nothing left to fade */
                    k = there;
                    if (!k)
                        S.gain = 0;
                }
            } else if (fast) {
                if (!S.fast) /* the first grain at once */
                    S.fast = 1, S.rest = 0;
                if (S.rest <= 0 && grain(e, speed))
                    continue;
            } else if (e > NEAR || e < -NEAR) {
                const int q = silence(S.r, there);
                if (q == there && e > 0) {
                    S.gap = e < 100 * MS ? (int)e : 100 * MS;
                    S.st.repeated += S.gap;
                    continue;
                }
                if (e < 0 && q == there) {
                    const int m = silence(S.r, ahead((int)fmin(-e, SPLICE_MAX) + LOOK)) - LOOK;
                    if (m > 0) {
                        S.r += m;
                        S.st.left_out += m;
                        continue;
                    }
                }
                if (S.rest <= 0 && splice(e))
                    continue;
            }
        }
        if (k > 0) {
            put(out + i, k);
            S.rest -= k;
            i += k;
        }
    }
}
