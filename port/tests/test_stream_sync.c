/*
 * Checks of port/runtime/stream_sync.c (cmake target test_stream_sync): a made-up voice with
 * music under it is played while the game's clock runs evenly, stalls, runs slow, fast, and
 * in jerks; how far the sound is from the picture is measured in the output itself.
 *
 * The third voice carries the time: a faint slow sawtooth, so that every sample that comes
 * out tells which moment of the stream it is.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "stream_sync.h"

#define RATE 48000
static double SAW = 16384; /* the time's sawtooth (samples); longer for fast stretches */
static double SWING;       /* how far a sample may be off the time asked for (samples): no edge so near */
static int fails;
#define CHECK(c, ...)                                                                             \
    do {                                                                                          \
        printf("%s ", (c) ? "ok:  " : "FAIL:");                                                   \
        printf(__VA_ARGS__);                                                                      \
        printf("\n");                                                                             \
        fails += !(c);                                                                            \
    } while (0)

static double at, limit; /* stream time read so far, and where the data ends for now */

static void sample(double t, int16_t s[4])
{
    const double x = t / RATE;
    const double ph = 2 * M_PI * (130 * x + 6 * sin(2 * M_PI * 0.7 * x)); /* the pitch glides */
    const double loud = 0.5 + 0.5 * sin(2 * M_PI * 3.1 * x);              /* syllables */
    double v = 0;
    for (int h = 1; h <= 12; h++)
        v += sin(h * ph) / h;
    const double m = sin(2 * M_PI * 220 * x) + sin(2 * M_PI * 277.2 * x) + sin(2 * M_PI * 329.6 * x);
    s[0] = (int16_t)(5000 * loud * v + 1200 * m);
    s[1] = (int16_t)(5000 * loud * v - 700 * m);
    s[2] = (int16_t)lrint(fmod(t, SAW) / SAW * 1200 - 600);
    s[3] = 0;
}

static int read_some(int16_t (*dst)[4], int n, uint32_t rate)
{
    int i = 0;
    for (; i < n && at < limit; i++) {
        sample(at, dst[i]);
        at += rate / 65536.0;
    }
    return i;
}

/* The stream time an output sample carries, near `near`.  NAN: silence; UNSURE: so close to the
 * sawtooth's edge that a crossfade may mix both of its ends. */
#define UNSURE 1e9
static double heard(const int16_t s[4], double near)
{
    const double edge = fmod(near + SAW, SAW);
    if (!s[0] && !s[1] && !s[2])
        return NAN;
    if (edge < 0.08 * RATE + SWING || edge > SAW - 0.08 * RATE - SWING)
        return UNSURE;
    return near - edge + (s[2] + 600) / 1200.0 * SAW;
}

typedef struct {
    double worst, mean;   /* ms, early > 0 */
    double silent;        /* share of the time */
    double click;         /* the largest step in the voice, against the largest it has by itself */
    unsigned splices;
} result;

/* `game` gives the picture's stream time at real time t (s); measured from t0 to t1. */
static result play(double (*game)(double), int (*quiet)(double), double t0, double t1, double speed)
{
    static int16_t out[480][4];
    result r = {0};
    double prev = 0, sum = 0;
    int n = 0, all = 0, quiet_n = 0;
    at = 0;
    limit = 1e18;
    stream_sync_start(read_some);
    const unsigned before = stream_sync_stats()->splices;
    for (double t = 0; t < t1; t += 0.005) {
        stream_sync_render(out, 240, game(t) * RATE, speed, quiet ? quiet(t) : STREAM_HEARD);
        for (int i = 0; i < 240; i++) {
            const double now = t + i / (double)RATE, want = game(now) * RATE;
            const double step = fabs(out[i][0] - prev);
            prev = out[i][0];
            if (now < t0)
                continue;
            all++;
            if (step > r.click)
                r.click = step;
            const double h = heard(out[i], want);
            if (isnan(h)) {
                quiet_n++;
                continue;
            }
            if (h == UNSURE)
                continue;
            const double e = (h - want) / RATE * 1000;
            n++;
            sum += e;
            if (fabs(e) > fabs(r.worst))
                r.worst = e;
        }
    }
    r.splices = stream_sync_stats()->splices - before;
    r.mean = n ? sum / n : 0;
    r.silent = (double)quiet_n / all;
    /* the steepest step of the source */
    double most = 0, p = 0;
    for (int i = 0; i < 4 * RATE; i++) {
        int16_t s[4];
        sample(i, s);
        if (i && fabs(s[0] - p) > most)
            most = fabs(s[0] - p);
        p = s[0];
    }
    r.click /= most;
    return r;
}

static double even(double t) { return t; }
static double ps2(double t) { return t * 1.001; }
static double late_start(double t) { return t + 0.03; }
static double slow75(double t) { return 0.75 * t; }
static double slow45(double t) { return floor(t * 45) / 60; }   /* a vblank every 22 ms, seen as steps */
static double fast2(double t) { return 2 * t; }
static double hitch(double t) { return t < 3 ? t : t < 3.06 ? 3 : t; }          /* 60 ms, then caught up */
static double stall(double t) { return t < 3 ? t : t < 3.4 ? 3 : t - 0.4; }      /* 400 ms lost for good */
static double turbo(double t) { return t < 2 ? t : t < 4 ? 2 + 3 * (t - 2) : t + 4; }
static int turbo_quiet(double t) { return t >= 2.05 && t < 4 ? STREAM_FOLLOW : STREAM_HEARD; }
static int held(double t) { return t >= 3 && t < 3.4 ? STREAM_HOLD : STREAM_HEARD; }

/* ---- with the vblanks as the game brings them ----
 * due(n): when vblank n should come (s); every second one may come late, never early. */
typedef struct { double worst, mean, silent, back; unsigned splices; } course;
static double jitter(int n) { return 0.0007 * ((n * 7919) % 101) / 101; }
static int (*hint_of)(int); /* fast-forward told by the game (picture_clock_t hint): stretched, not silent */
static course run_game(double (*due)(int), double t0, double t1)
{
    static int16_t out[480][4];
    static picture_clock_t c;
    course r = {0};
    int n = 0, count = 0, all = 0, was_quick = 0;
    double sum = 0, over = -1;
    memset(&c, 0, sizeof c);
    c.pace = 1;
    at = 0;
    limit = 1e18;
    stream_sync_start(read_some);
    unsigned counted = stream_sync_stats()->splices;
    for (double t = 0; t < t1; t += 0.005) {
        while (due(n) + jitter(n) <= t) {
            c.hint = hint_of && hint_of(n);
            picture_clock_vblank(&c, due(n) + jitter(n), 800), n++;
        }
        if (was_quick && !c.quick)
            over = t;
        was_quick = c.quick;
        stream_sync_render(out, 240, picture_clock_at(&c, t), c.pace,
                           c.quick && hint_of ? STREAM_FAST : c.quick && c.pace > 2.1 ? STREAM_FOLLOW : STREAM_HEARD);
        if (t < t0) {
            counted = stream_sync_stats()->splices;
            continue;
        }
        /* where the picture is: the vblanks that should have come by now, even if they are late */
        int k = n;
        while (due(k) <= t)
            k++;
        const double want = (k - 1 + fmin(1, (t - due(k - 1)) / (due(k) - due(k - 1)))) * 800 + 800;
        for (int i = 0; i < 240; i += 16) {
            const double h = heard(out[i], want + i);
            all++;
            if (isnan(h)) {
                r.silent++;
                continue;
            }
            if (h == UNSURE)
                continue;
            const double e = (h - want - i) / RATE * 1000;
            sum += e;
            count++;
            if (fabs(e) > fabs(r.worst))
                r.worst = e;
        }
    }
    r.mean = count ? sum / count : 0;
    r.silent /= all;
    r.splices = stream_sync_stats()->splices - counted;
    r.back = over;
    return r;
}
static double v_even(int n) { return n / 60.0; }
static double v_pairs(int n) { return (n + (n & 1)) / 60.0; }            /* a frame's work takes both vblanks */
static double v_uneven(int n) { return n / 60.0 + (n % 2 ? 0.011 : 0) + (n % 7 == 3 ? 0.004 : 0); }
/* a busy PC: three frames in ten late, by up to 40 ms, and made up for */
static double v_busy(int n)
{
    double t = 0;
    for (int k = n > 8 ? n - 8 : 0; k <= n; k++) {
        const unsigned h = (unsigned)(k / 2) * 2654435761u >> 16;
        t = fmax(t, k / 60.0 + (h % 10 < 3 ? (h / 10 % 6) * 0.008 : 0));
    }
    return t;
}
static double v_45(int n) { return n / 45.0; }
static double v_45_pairs(int n) { return (n + (n & 1)) / 45.0; }
static double v_hitch(int n) { return n >= 180 && n < 184 ? 184 / 60.0 : n / 60.0; }  /* 67 ms, made up for */
static double v_stall(int n) { return n < 180 ? n / 60.0 : n / 60.0 + 0.5; }          /* 0.5 s lost */
static double v_fast(int n) { return n < 120 ? n / 60.0 : n < 480 ? 2 + (n - 120) / 180.0 : 4 + (n - 480) / 60.0; }
static double v_fast8(int n) { return n < 120 ? n / 60.0 : n < 1080 ? 2 + (n - 120) / 480.0 : 4 + (n - 1080) / 60.0; }
static double v_twice(int n) { return n / 120.0; }
static double v_fast4(int n) { return n < 120 ? n / 60.0 : n < 600 ? 2 + (n - 120) / 240.0 : 4 + (n - 600) / 60.0; }
static int h_fast(int n) { return n >= 120 && n < 480; }
static int h_fast4(int n) { return n >= 120 && n < 600; }
static int h_fast8(int n) { return n >= 120 && n < 1080; }

/* Fast-forward 2..12x, time stretched: how far from the picture, silent, the steps, and the pitch. */
static double factor;
static double faster(double t) { return factor * t; }
static int stretched(double t) { (void)t; return STREAM_FAST; }

/* The energy of x (n samples) from lo to hi Hz. */
static double band(const double *x, int n, double lo, double hi)
{
    double sum = 0;
    for (double f = lo; f <= hi; f += 0.5) {
        const double w = 2 * cos(2 * M_PI * f / RATE);
        double a = 0, b = 0;
        for (int i = 0; i < n; i++) {
            const double c = x[i] + w * a - b;
            b = a;
            a = c;
        }
        sum += a * a + b * b - w * a * b;
    }
    return sum;
}

static void stretches(void)
{
    static const double speeds[] = {2, 3, 4, 8, 12};
    for (unsigned k = 0; k < sizeof speeds / sizeof speeds[0]; k++) {
        factor = speeds[k];
        /* a grain (30 ms; 48 at 8x, 60 at 12x) is heard at real time while the picture runs `factor` times as fast:
           its start and end are (factor - 1) * grain / 2 off, its middle on time */
        const double grain = factor <= 5 ? 30 : factor < 10 ? 30 * factor / 5 : 60, swing = (factor - 1) * grain / 2;
        SAW = factor < 5 ? 16384 : 65536; /* the time it carries must not go round within that */
        SWING = swing * RATE / 1000;
        const result r = play(faster, stretched, 0.5, 4, factor);
        CHECK(fabs(r.worst) < swing + 10 && fabs(r.mean) < 2 + factor && r.silent < 0.002 && r.click < 1.3,
              "fast-forward %.0fx, stretched: off by %.1f ms of the stream at worst (%.1f ms of real time; mean %.1f), silent %.2f %%, steps %.2f",
              factor, r.worst, r.worst / factor, r.mean, r.silent * 100, r.click);
        /* the pitch: channel 0 less channel 1 is the music alone (a chord of 220, 277.2 and 329.6 Hz) */
        static int16_t out[240][4];
        static double m[RATE / 2];
        at = 0;
        limit = 1e18;
        stream_sync_start(read_some);
        int got = 0;
        for (double t = 0; got < RATE / 2; t += 0.005) {
            stream_sync_render(out, 240, faster(t) * RATE, factor, STREAM_FAST);
            for (int i = 0; i < 240 && got < RATE / 2; i++)
                if (t >= 1)
                    m[got++] = (out[i][0] - out[i][1]) / 1900.0;
        }
        if (getenv("DUMP_PITCH")) {
            char name[64];
            snprintf(name, sizeof name, "pitch%.0f.raw", factor);
            FILE *fp = fopen(name, "wb");
            fwrite(m, sizeof m[0], (size_t)got, fp);
            fclose(fp);
        }
        /* at its pitch near the chord's tones, not near them at `factor` times their pitch */
        static const double chord[] = {220, 277.2, 329.6};
        double kept = 0, raised = 0;
        for (int c = 0; c < 3; c++) {
            kept += band(m, got, chord[c] - 10, chord[c] + 10);
            raised += band(m, got, chord[c] * factor - 10 * factor, chord[c] * factor + 10 * factor) / factor;
        }
        CHECK(kept > 30 * raised, "   its pitch: the music's chord %.0f dB stronger at its pitch than at %.0f times it", 10 * log10(kept / raised), factor);
    }
    SAW = 16384;
    SWING = 0;
}

static void games(void)
{
    static const struct { const char *what; double (*due)(int); double t0, off; unsigned splices; } g[] = {
        {"vblanks on time", v_even, 0.3, 3, 0},
        {"vblanks in pairs", v_pairs, 0.5, 20, 0},
        {"uneven vblanks", v_uneven, 0.5, 20, 0},
        {"many vblanks up to 40 ms late", v_busy, 0.5, 55, 6},
        {"45 a second", v_45, 1, 24, 260},
        {"45 a second in pairs", v_45_pairs, 1, 40, 260},
        {"a hitch of 67 ms", v_hitch, 1, 75, 8},
        {"0.2 s after a stall of 0.5 s", v_stall, 3.7, 13, 1},
        {"0.8 s after a stall of 0.5 s", v_stall, 4.3, 5, 0},
        {"fast-forward 3x, from 0.1 s after it", v_fast, 4.1, 5, 1},
        {"fast-forward 8x, from 0.1 s after it", v_fast8, 4.1, 10, 1},
        {"an FPS limit of 120", v_twice, 1, 35, 1000},
    };
    for (unsigned i = 0; i < sizeof g / sizeof g[0]; i++) {
        const course r = run_game(g[i].due, g[i].t0, 12);
        CHECK(fabs(r.worst) < g[i].off && r.splices <= g[i].splices && r.silent < 0.02,
              "%s: off by %.1f ms at worst (mean %.1f), %u splices, silent %.1f %%", g[i].what, r.worst, r.mean, r.splices, r.silent * 100);
        if (r.back > 0)
            CHECK(r.back < 4.09, "   known to be over after %.0f ms", (r.back - 4) * 1000);
    }
    /* told by the game (its vblank period), stretched: heard throughout, in step, and back at once */
    static const struct { const char *what; double (*due)(int); int (*hint)(int); double t0, t1, off; } h[] = {
        {"fast-forward 3x told, stretched, from 30 ms into it", v_fast, h_fast, 2.03, 3.99, 45},
        {"fast-forward 4x told, stretched, from 30 ms into it", v_fast4, h_fast4, 2.03, 3.99, 55},
        {"fast-forward 8x told, stretched, from 30 ms into it", v_fast8, h_fast8, 2.03, 3.99, 190},
        {"   and the whole of it, before, during and after", v_fast, h_fast, 0.3, 12, 45},
        {"fast-forward 3x told, from 0.1 s after it", v_fast, h_fast, 4.1, 12, 13},
        {"fast-forward 8x told, from 0.1 s after it", v_fast8, h_fast8, 4.1, 12, 13},
    };
    for (unsigned i = 0; i < sizeof h / sizeof h[0]; i++) {
        hint_of = h[i].hint;
        SAW = h[i].off > 150 ? 65536 : 16384;
        SWING = h[i].off * RATE / 1000;
        const course r = run_game(h[i].due, h[i].t0, h[i].t1);
        hint_of = NULL;
        SAW = 16384;
        SWING = 0;
        CHECK(fabs(r.worst) < h[i].off && r.silent < 0.002, "%s: off by %.1f ms at worst (mean %.1f), silent %.2f %%", h[i].what, r.worst,
              r.mean, r.silent * 100);
        if (r.back > 0)
            CHECK(r.back < 4.02, "   known to be over after %.0f ms", (r.back - 4) * 1000);
    }
}

int main(void)
{
    games();
    stretches();
    result r = play(even, 0, 0.1, 20, 1);
    CHECK(fabs(r.worst) < 1.5 && r.silent < 0.001 && r.click < 1.05 && !r.splices,
          "in step: off by %.2f ms at worst, steps %.2f, %u splices", r.worst, r.click, r.splices);
    r = play(ps2, 0, 0.1, 60, 1.001);
    CHECK(fabs(r.worst) < 1.5 && !r.splices, "60 Hz against 59.94: off by %.2f ms at worst over a minute", r.worst);
    r = play(late_start, 0, 0.1, 5, 1);
    CHECK(fabs(r.worst) < 1.5, "a stream picked up in the middle: off by %.2f ms at worst after 0.1 s", r.worst);
    r = play(slow75, 0, 1, 20, 0.75);
    CHECK(fabs(r.worst) < 23 && r.silent < 0.01 && r.click < 1.2, "a game at 75 %%: off by %.1f ms at worst (mean %.1f), silent %.1f %%, steps %.2f",
          r.worst, r.mean, r.silent * 100, r.click);
    r = play(slow45, 0, 1, 20, 0.75);
    CHECK(fabs(r.worst) < 45 && r.silent < 0.01 && r.click < 1.2, "45 vblanks a second: off by %.1f ms at worst (mean %.1f), silent %.1f %%, steps %.2f",
          r.worst, r.mean, r.silent * 100, r.click);
    r = play(fast2, 0, 1, 10, 2);
    CHECK(fabs(r.worst) < 32 && r.silent < 0.01, "a game at 200 %%: off by %.1f ms at worst (mean %.1f), silent %.1f %%, steps %.2f",
          r.worst, r.mean, r.silent * 100, r.click);
    r = play(hitch, 0, 3.3, 10, 1);
    CHECK(fabs(r.worst) < 13 && r.click < 1.2, "a hitch of 60 ms: off by %.1f ms at worst 0.3 s later", r.worst);
    r = play(stall, 0, 4.0, 10, 1);
    CHECK(fabs(r.worst) < 13 && r.silent < 0.01, "a stall of 0.4 s: off by %.1f ms at worst 0.6 s later", r.worst);
    r = play(turbo, turbo_quiet, 4.015, 10, 1);
    CHECK(fabs(r.worst) < 1.5 && r.silent < 0.01, "fast-forward 3x for 2 s: off by %.2f ms at worst from 15 ms after it", r.worst);
    r = play(stall, held, 3.42, 10, 1);
    CHECK(fabs(r.worst) < 13, "held for 0.4 s: off by %.2f ms at worst 20 ms after it", r.worst);
    printf("%s (%d failure%s)\n", fails ? "FAILED" : "all passed", fails, fails == 1 ? "" : "s");
    return fails != 0;
}
