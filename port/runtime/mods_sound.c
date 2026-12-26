/*
 * Mods, game side: sounds as WAV files, and a check of films (port/docs/MODS.md, "Sound, music, voices and films").
 *
 * A WAV (16-bit PCM, any rate, mono or stereo) is turned into the disc's own format as the game opens the file, so
 * the game and its sound driver play it as they play the disc's: the scene's timing, the subtitles and the lips go by
 * the game as ever, the driver's volumes, panning, envelopes and fades apply as to the original.
 *
 *   files/sound/vda/s191000.wav     a voice stream (.vds stereo, .vdm mono): PS2 ADPCM at the rate the game plays
 *                                   the stream (xsg_mod_stream_pitch); shorter than the disc's, it is made as long
 *                                   with silence, so that whatever waits for its end waits as long.
 *   files/<bank file>/NN.wav        sound NN of the file's wave bank ("swdm"); B-NN.wav for the B-th bank of a
 *                                   file with several (yamamoto\snd\sed\*.bin), both counted from 0.  The bank
 *                                   keeps its size, because the game and the driver put it and what comes after it
 *                                   at fixed places; replacements that do not fit are made at a lower rate until
 *                                   they do (the log says so).  The sound's tuning is set from the WAV's rate, so it
 *                                   plays at the original's pitch at the rate port/tools/mods/xsg_sound.py wrote it.
 *   files/sound/smd/X.wav           a whole piece of music: the mixer plays it in place of X.SMD's notes
 *                                   (mods_music.c); made 48000 Hz stereo here as the game opens X.SMD.
 *
 * A loop comes from the WAV's smpl chunk, or from the mod's sound.txt ("sound/smd/X.SWD/03.wav = loop 100 4000",
 * frames; "= noloop" drops the WAV's).  A stream plays once, as on the disc.
 * Anything that cannot be taken is said in the log in plain words, and the disc's sound is played.
 *
 * A mod's film (.pss, port/tools/mods/xsg_film.py makes one from any video) is played as it is; a file that is no
 * film is not taken (xsg_mods_film_ok).
 */
#include "xsg_mods.h"
#include "xsg_mods_game.h"
#include "xsg_mods_sound.h"
#include "xsg_rt.h"

#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ---- the WAVs the mods have -------------------------------------------- */

typedef struct {
    char key[256];      /* the disc file it is for, lower case, '/' between parts, without .wav for a stream */
    int bank, sound;    /* a bank's sound, or -1 for a whole file */
    char rel[256];      /* under files/ as the mod has it */
    char path[1024];
    uint32_t sum;       /* for a whole file: the checksum of the piece of its name (piece_sum) */
    int summed;         /* 1: sum is known, -1: no piece has its name, 0: not looked yet */
} Wav;

static Wav *g_wav;
static int g_nwav;
static unsigned g_gen = 0;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_pitch;     /* the next stream's, 0: 0x1000 */

void xsg_mod_stream_pitch(int pitch) { g_pitch = pitch; }

static void norm(char *dst, size_t size, const char *src, size_t len)
{
    size_t n = 0;
    for (; n + 1 < size && n < len && src[n]; n++)
        dst[n] = src[n] == '\\' ? '/' : (char)tolower((unsigned char)src[n]);
    dst[n] = 0;
}

/* "03.wav", "03 Snare.wav", "1-03 boss.wav": bank and sound; 0 when the name is no number */
static int sound_name(const char *base, int *bank, int *sound)
{
    char *end;
    if (!isdigit((unsigned char)base[0]))
        return 0;
    long a = strtol(base, &end, 10);
    if (*end == '-' && isdigit((unsigned char)end[1])) {
        long b = strtol(end + 1, &end, 10);
        *bank = (int)a;
        *sound = (int)b;
    } else {
        *bank = 0;
        *sound = (int)a;
    }
    return (*end == '.' || *end == ' ' || *end == '_') && *bank < 256 && *sound < 256;
}

static void add_wav(void *ctx, const char *rel, const char *path)
{
    (void)ctx;
    const size_t n = strlen(rel);
    if (n < 5 || strcasecmp(rel + n - 4, ".wav"))
        return;
    Wav w;
    memset(&w, 0, sizeof w);
    snprintf(w.rel, sizeof w.rel, "%s", rel);
    snprintf(w.path, sizeof w.path, "%s", path);
    w.bank = w.sound = -1;
    const char *slash = NULL;
    for (const char *p = rel; *p; p++)
        if (*p == '/' || *p == '\\')
            slash = p;
    Wav *grown = realloc(g_wav, sizeof *g_wav * (size_t)(g_nwav + 2));
    if (!grown)
        return;
    g_wav = grown;
    norm(w.key, sizeof w.key, rel, n - 4);
    g_wav[g_nwav++] = w;
    if (slash && sound_name(slash + 1, &w.bank, &w.sound)) {
        norm(w.key, sizeof w.key, rel, (size_t)(slash - rel));
        g_wav[g_nwav++] = w;
    }
}

static void index_wavs(void)
{
    if (g_gen == xsg_mods_gen())
        return;
    g_gen = xsg_mods_gen();
    xsg_mods_music_forget();
    free(g_wav);
    g_wav = NULL;
    g_nwav = 0;
    xsg_mods_each(XSG_MOD_FILES, add_wav, NULL);
}

/* ---- sound.txt: loops ---------------------------------------------------- */

/* The loop sound.txt gives the WAV: 1 a loop, 0 "noloop", -1 nothing said */
static int txt_loop(const Wav *w, long *start, long *end)
{
    const size_t pl = strlen(w->path), rl = strlen(w->rel);
    if (pl < rl + 7)
        return -1;
    char file[1100];
    snprintf(file, sizeof file, "%.*ssound.txt", (int)(pl - rl - 6), w->path);   /* <mod>/files/<rel> */
    FILE *f = xsg_mods_fopen(file, "rb");
    if (!f)
        return -1;
    char want[256], line[600], name[256];
    norm(want, sizeof want, w->rel, sizeof want);
    int r = -1, n = 0;
    while (r < 0 && fgets(line, sizeof line, f)) {
        n++;
        char *eq = strrchr(line, '=');
        if (line[0] == '#' || !eq)
            continue;
        char *a = line, *b = eq;
        while (*a == ' ' || *a == '\t')
            a++;
        while (b > a && (b[-1] == ' ' || b[-1] == '\t'))
            b--;
        norm(name, sizeof name, a, (size_t)(b - a));
        if (strcmp(name, want))
            continue;
        long s = 0, e = -1;
        char word[16] = "";
        const int got = sscanf(eq + 1, " %15s %ld %ld", word, &s, &e);
        if (!strcasecmp(word, "noloop"))
            r = 0;
        else if (!strcasecmp(word, "loop") && got >= 2 && s >= 0 && (got < 3 || e > s)) {
            *start = s;
            *end = got >= 3 ? e : -1;
            r = 1;
        } else
            xsg_logf("[mods] %s, line %d: \"loop START END\" (in frames of the WAV) or \"noloop\" after the '='; the line is left out\n",
                     file, n);
    }
    fclose(f);
    return r;
}

/* ---- WAV --------------------------------------------------------------- */

typedef struct {
    int16_t *s;         /* interleaved */
    long frames;
    int channels;
    double rate;
    long loop_start, loop_end;  /* frames, end past the loop's last; -1: none */
} Pcm;

static uint32_t le32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* 0, or what is wrong with it in plain words into why */
static int read_wav(const Wav *w, Pcm *pcm, char *why, size_t wsize)
{
    memset(pcm, 0, sizeof *pcm);
    pcm->loop_start = pcm->loop_end = -1;
    FILE *f = xsg_mods_fopen(w->path, "rb");
    long size = -1;
    if (f && fseek(f, 0, SEEK_END) == 0)
        size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET)) {
        snprintf(why, wsize, "it cannot be read");
        if (f)
            fclose(f);
        return -1;
    }
    unsigned char *d = malloc((size_t)size + 1);
    if (!d || fread(d, 1, (size_t)size, f) != (size_t)size) {
        snprintf(why, wsize, "it cannot be read");
        fclose(f);
        free(d);
        return -1;
    }
    fclose(f);
    int ok = 0, fmt = 0, bits = 0;
    const unsigned char *data = NULL;
    long dlen = 0;
    if (size < 12 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4))
        snprintf(why, wsize, "it is no WAV file (RIFF WAVE)");
    else {
        long p = 12;
        while (p + 8 <= size) {
            const unsigned char *c = d + p;
            long n = (long)le32(c + 4);
            if (n > size - p - 8)
                n = size - p - 8;       /* written while recording: the sizes may be wrong */
            if (!memcmp(c, "fmt ", 4) && n >= 16) {
                fmt = le16(c + 8);
                pcm->channels = le16(c + 10);
                pcm->rate = le32(c + 12);
                bits = le16(c + 22);
                if (fmt == 0xfffe && n >= 40)
                    fmt = le16(c + 32);  /* WAVE_FORMAT_EXTENSIBLE: the sub-format's tag */
            } else if (!memcmp(c, "data", 4)) {
                data = c + 8;
                dlen = n;
            } else if (!memcmp(c, "smpl", 4) && n >= 36 + 24 && le32(c + 8 + 28) > 0) {
                pcm->loop_start = (long)le32(c + 8 + 36 + 8);
                pcm->loop_end = (long)le32(c + 8 + 36 + 12) + 1;    /* the smpl chunk's end is the loop's last frame */
            }
            p += 8 + n + (n & 1);
        }
        if (!fmt)
            snprintf(why, wsize, "it has no format (fmt) chunk");
        else if (fmt != 1)
            snprintf(why, wsize, "it is not PCM but format %d%s; the game takes 16-bit PCM", fmt,
                     fmt == 3 ? " (floating point)" : fmt == 2 || fmt == 0x11 ? " (ADPCM)" : "");
        else if (bits != 16)
            snprintf(why, wsize, "it is %d-bit; the game takes 16-bit PCM", bits);
        else if (pcm->channels < 1 || pcm->channels > 2)
            snprintf(why, wsize, "it has %d channels; the game takes mono or stereo", pcm->channels);
        else if (pcm->rate < 4000 || pcm->rate > 192000)
            snprintf(why, wsize, "its rate is %.0f Hz; the game takes 4000 to 192000", pcm->rate);
        else if (!data || dlen < 2 * pcm->channels)
            snprintf(why, wsize, "it holds no sound (no data chunk)");
        else
            ok = 1;
    }
    if (ok) {
        pcm->frames = dlen / (2 * pcm->channels);
        pcm->s = malloc((size_t)pcm->frames * (size_t)pcm->channels * 2);
        if (!pcm->s) {
            snprintf(why, wsize, "it is too large to hold in memory");
            ok = 0;
        } else
            for (long i = 0; i < pcm->frames * pcm->channels; i++)
                pcm->s[i] = (int16_t)le16(data + 2 * i);
    }
    free(d);
    if (!ok)
        return -1;
    long ts, te;
    const int t = txt_loop(w, &ts, &te);
    if (t == 0)
        pcm->loop_start = pcm->loop_end = -1;
    else if (t > 0) {
        pcm->loop_start = ts;
        pcm->loop_end = te;
    }
    if (pcm->loop_end < 0 || pcm->loop_end > pcm->frames)
        pcm->loop_end = pcm->loop_start >= 0 ? pcm->frames : -1;
    if (pcm->loop_start >= pcm->loop_end)
        pcm->loop_start = pcm->loop_end = -1;
    return 0;
}

/* mono or stereo as wanted */
static void to_channels(Pcm *p, int ch)
{
    if (p->channels == ch)
        return;
    int16_t *s = malloc((size_t)p->frames * (size_t)ch * 2);
    if (!s)
        return;
    for (long i = 0; i < p->frames; i++)
        if (ch == 1)
            s[i] = (int16_t)((p->s[2 * i] + p->s[2 * i + 1]) / 2);
        else
            s[2 * i] = s[2 * i + 1] = p->s[i];
    free(p->s);
    p->s = s;
    p->channels = ch;
}

/* ---- in parallel ------------------------------------------------------- */

/* A long WAV is made while the game loads the room, and waits for it: a few threads share the work.  fn(ctx, i) for
 * i = 0..n-1; what comes out does not depend on how many threads there are. */
#define WORKERS 8
typedef struct { void (*fn)(void *ctx, long i); void *ctx; long n, next; } Work;
static void *work(void *arg)
{
    Work *w = arg;
    for (long i; (i = __atomic_fetch_add(&w->next, 1, __ATOMIC_RELAXED)) < w->n;)
        w->fn(w->ctx, i);
    return NULL;
}
static void in_parallel(long n, void (*fn)(void *, long), void *ctx)
{
    Work w = {fn, ctx, n, 0};
    pthread_t t[WORKERS - 1];
    int k = 0;
    while (k < WORKERS - 1 && k + 1 < n && !pthread_create(&t[k], NULL, work, &w))
        k++;
    work(&w);
    while (k > 0)
        pthread_join(t[--k], NULL);
}

/* ---- the rate --------------------------------------------------------- */

/* A windowed sinc (Blackman), its cut a little under the lower of the two Nyquists; the table holds PH steps to an
 * input sample. */
#define PH 256
#define PART 32768      /* frames a job makes */
typedef struct { const Pcm *p; const float *k; int16_t *out; long n; double ratio; int half; } Resample;
static void resample_part(void *ctx, long part)
{
    const Resample *r = ctx;
    const Pcm *p = r->p;
    const int half = r->half, taps = 2 * half;
    const float *k = r->k;
    const long end = (part + 1) * PART < r->n ? (part + 1) * PART : r->n;
    for (long o = part * PART; o < end; o++) {
        const double x = o / r->ratio;
        const long c = (long)floor(x);
        const double frac = x - c;
        for (int ch = 0; ch < p->channels; ch++) {
            double acc = 0;
            for (int j = -half + 1; j <= half; j++) {
                const long i = c + j;
                if (i < 0 || i >= p->frames)
                    continue;
                const double at = (j - frac + half) * PH;
                const int a = (int)at;
                const double w = a >= taps * PH ? k[taps * PH] : k[a] + (k[a + 1] - k[a]) * (at - a);
                acc += w * p->s[i * p->channels + ch];
            }
            const long v = lrint(acc);
            r->out[o * p->channels + ch] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
}
static int resample(Pcm *p, double rate)
{
    if (fabs(rate - p->rate) < 1e-6 * rate)
        return 0;
    const double ratio = rate / p->rate, cut = (ratio < 1 ? ratio : 1) * 0.92;
    const int half = (int)ceil(12 / cut);
    const int taps = 2 * half;
    float *k = malloc(sizeof *k * (size_t)(taps * PH + 1));
    const long n = (long)floor(p->frames * ratio);
    int16_t *out = malloc((size_t)(n > 0 ? n : 1) * (size_t)p->channels * 2);
    if (!k || !out) {
        free(k);
        free(out);
        return -1;
    }
    for (int i = 0; i <= taps * PH; i++) {
        const double t = (double)i / PH - half, x = M_PI * cut * t;
        const double sinc = fabs(x) < 1e-9 ? 1 : sin(x) / x;
        const double win = 0.42 + 0.5 * cos(M_PI * t / half) + 0.08 * cos(2 * M_PI * t / half);
        k[i] = (float)(cut * sinc * win);
    }
    Resample r = {p, k, out, n, ratio, half};
    in_parallel((n + PART - 1) / PART, resample_part, &r);
    free(k);
    free(p->s);
    p->s = out;
    if (p->loop_start >= 0) {
        p->loop_start = lrint(p->loop_start * ratio);
        p->loop_end = lrint(p->loop_end * ratio);
        if (p->loop_end > n)
            p->loop_end = n;
        if (p->loop_start >= p->loop_end)
            p->loop_start = p->loop_end = -1;
    }
    p->frames = n;
    p->rate = rate;
    return 0;
}

/* ---- PS2 ADPCM (as port/runtime/spu2.c decode_block reads it) ------------ */

static const int adpcm_f[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};

typedef struct { int s1, s2; } Enc;

static int clamp16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

/* One block of 28 samples (x, step apart) into out[16]: the filter (of the first `filters`) and shift with the least error. */
static void encode_block(Enc *e, const int16_t *x, int step, int filters, int flags, unsigned char *out)
{
    long long best_err = -1;
    int best_f = 0, best_sh = 0;
    signed char best_nib[28], nib[28];
    Enc best_state = *e;
    for (int f = 0; f < filters; f++) {
        /* the shift from the largest residual of the exact prediction */
        int p1 = e->s1, p2 = e->s2, peak = 0;
        for (int i = 0; i < 28; i++) {
            const int s = x[i * step];
            const int r = s - ((p1 * adpcm_f[f][0] + p2 * adpcm_f[f][1] + 32) >> 6);
            if (abs(r) > peak)
                peak = abs(r);
            p2 = p1;
            p1 = s;
        }
        int sh = 12;
        while (sh > 0 && (peak >> (12 - sh)) > 7)
            sh--;
        for (int s0 = sh; s0 >= sh - 1 && s0 >= 0; s0--) {
            Enc st = *e;
            long long err = 0;
            for (int i = 0; i < 28; i++) {
                const int pred = (st.s1 * adpcm_f[f][0] + st.s2 * adpcm_f[f][1] + 32) >> 6;
                const int unit = 1 << (12 - s0), r = x[i * step] - pred;
                int q = r >= 0 ? (r + unit / 2) / unit : -((-r + unit / 2) / unit);
                q = q > 7 ? 7 : q < -8 ? -8 : q;
                const int d = clamp16((((int16_t)(q * 4096)) >> s0) + pred);
                err += (long long)(d - x[i * step]) * (d - x[i * step]);
                nib[i] = (signed char)q;
                st.s2 = st.s1;
                st.s1 = d;
            }
            if (best_err < 0 || err < best_err) {
                best_err = err;
                best_f = f;
                best_sh = s0;
                memcpy(best_nib, nib, sizeof nib);
                best_state = st;
            }
        }
    }
    *e = best_state;
    out[0] = (unsigned char)(best_f << 4 | best_sh);
    out[1] = (unsigned char)flags;
    for (int i = 0; i < 14; i++)
        out[2 + i] = (unsigned char)((best_nib[2 * i] & 15) | (best_nib[2 * i + 1] & 15) << 4);
}

/* The block after a sound's end, as the disc's sounds have it */
static const unsigned char adpcm_tail[16] = {0x00, 0x07, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77,
                                             0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77};

/* ---- voice streams ------------------------------------------------------ */

/* One side's blocks [part * SPAN, ...): so that the parts can be made side by side, each starts from the sound before it
 * instead of from what the last part's blocks decode to.  That difference dies away under filter 1 (0 and 1 are the ones
 * a part's first block may take); the others could make more of it. */
#define SPAN 2048
typedef struct { const Pcm *p; unsigned char *out; long end, parts; int ch; } Stream;
static unsigned char *stream_block(unsigned char *out, int ch, int c, long b)
{
    return ch == 2 ? out + (b / 64) * 0x800 + c * 0x400 + (b % 64) * 16 : out + b * 16;
}
static void stream_part(void *ctx, long job)
{
    const Stream *s = ctx;
    const int c = (int)(job / s->parts);
    const long first = job % s->parts * SPAN;
    const long before = (first - 1) * 28;       /* the first block's first frame */
    Enc e = {0, 0};
    if (first && before <= s->p->frames)
        e.s1 = s->p->s[(before - 1) * s->ch + c], e.s2 = s->p->s[(before - 2) * s->ch + c];
    int16_t blk[28];
    for (long b = first ? first : 1; b < first + SPAN && b <= s->end; b++) {    /* (block 0 is silent) */
        for (int i = 0; i < 28; i++) {
            const long at = (b - 1) * 28 + i;
            blk[i] = at < s->p->frames ? s->p->s[at * s->ch + c] : 0;
        }
        encode_block(&e, blk, 1, b == first ? 2 : 5, b == s->end ? 1 : 0, stream_block(s->out, s->ch, c, b));
    }
}

/* .vds: stereo, the two sides in turns of 0x400 bytes; .vdm: mono.  Each side as the disc's: a silent block, the
 * sound, the last block marked as the end, the block after the end, silence to a whole turn. */
static int make_stream(const char *path, const Wav *w, int stereo, unsigned char **data, uint32_t *size)
{
    Pcm p;
    char why[200];
    if (read_wav(w, &p, why, sizeof why)) {
        xsg_logf("[mods] %s: %s: %s; the disc's is played\n", path, w->path, why);
        return 0;
    }
    const int ch_in = p.channels;
    const double rate_in = p.rate, secs_in = p.frames / p.rate;
    const double rate = 48000.0 * (g_pitch > 0 ? g_pitch : 0x1000) / 0x1000;
    g_pitch = 0;
    to_channels(&p, stereo ? 2 : 1);
    if (p.channels != (stereo ? 2 : 1) || resample(&p, rate)) {
        xsg_logf("[mods] %s: %s is too large to hold in memory; the disc's is played\n", path, w->path);
        free(p.s);
        return 0;
    }
    const int ch = stereo ? 2 : 1;
    /* blocks of one side: the disc's length, if that is longer */
    uint32_t disc_size = 0;
    unsigned char *disc = xsg_disc_file(path, &disc_size);
    free(disc);
    const long disc_blocks = (long)disc_size / 16 / ch;
    const long sound = (p.frames + 27) / 28;
    long blocks = 1 + sound + 1;                    /* the silent first, the sound, the tail */
    if (blocks < disc_blocks)
        blocks = disc_blocks;
    const long turn = stereo ? 64 : 128;            /* 0x400 bytes a side, or 0x800 */
    blocks = (blocks + turn - 1) / turn * turn;
    const size_t bytes = (size_t)blocks * 16 * (size_t)ch;
    unsigned char *out = calloc(1, bytes);
    if (!out || bytes > 0x7fffffff) {
        xsg_logf("[mods] %s: %s is too large to hold in memory; the disc's is played\n", path, w->path);
        free(out);
        free(p.s);
        return 0;
    }
    const long end = sound > disc_blocks - 2 ? sound : disc_blocks - 2;   /* the block that ends it */
    Stream st = {&p, out, end, end / SPAN + 1, ch};
    in_parallel(st.parts * ch, stream_part, &st);
    for (int c = 0; c < ch; c++)
        if (end + 1 < blocks)
            memcpy(stream_block(out, ch, c, end + 1), adpcm_tail, 16);
    free(p.s);
    char made[96] = "";
    if (fabs(rate - rate_in) > 0.5)
        snprintf(made, sizeof made, ", made %.0f Hz", rate);
    const double secs = (double)blocks * 28 / rate, longer = secs_in - (double)disc_blocks * 28 / rate;
    char len[120] = "";
    if (disc_blocks && longer < -0.05)
        snprintf(len, sizeof len, "; %.2f s shorter than the disc's: silence after it", -longer);
    else if (disc_blocks && longer > 0.05)
        snprintf(len, sizeof len, "; %.2f s longer than the disc's", longer);
    xsg_logf("[mods] %s <- %s (WAV %.0f Hz %s, %.2f s%s; a stream of %.2f s%s)\n", path, w->path, rate_in,
             ch_in == 2 ? "stereo" : "mono", secs_in, made, secs, len);
    *data = out;
    *size = (uint32_t)bytes;
    return 1;
}

/* ---- wave banks ----------------------------------------------------------- */

/* A bank's sound as the disc's are: one-shot a silent block, the sound (its first block marked as the loop's start,
 * its last as the end), the block after the end; looped a silent block, the sound up to the loop, the loop (its
 * first block marked as the loop's start, the last as the end that goes back to it).  A loop starts on a block:
 * silence before the sound moves it there (under 0.6 ms), and lasts whole blocks (rounded, from its start again). */
static unsigned char *encode_sound(const Pcm *p, uint32_t *bytes, uint32_t *loop_at)
{
    const int looped = p->loop_start >= 0;
    long pad = 0, lead = p->frames, nloop = 0;
    if (looped) {
        pad = (28 - p->loop_start % 28) % 28;
        lead = p->loop_start;
        nloop = ((p->loop_end - p->loop_start) + 14) / 28;
        if (nloop < 1)
            nloop = 1;
    }
    const long before = looped ? (pad + lead) / 28 : (lead + 27) / 28;
    const long blocks = 1 + before + (looped ? nloop : 1);
    unsigned char *out = calloc((size_t)blocks, 16);
    if (!out)
        return NULL;
    Enc e = {0, 0};
    int16_t blk[28];
    long b = 1;
    for (long i = 0; i < before; i++, b++) {
        for (int j = 0; j < 28; j++) {
            const long at = i * 28 + j - pad;
            blk[j] = at >= 0 && at < p->frames ? p->s[at] : 0;
        }
        const int last = !looped && i == before - 1;
        encode_block(&e, blk, 1, 5, looped ? 2 : (i == 0 ? 4 : 0) | (last ? 1 : 0), out + b * 16);
    }
    if (looped) {
        *loop_at = (uint32_t)b * 16;
        const long len = p->loop_end - p->loop_start;
        for (long i = 0; i < nloop; i++, b++) {
            for (int j = 0; j < 28; j++)
                blk[j] = p->s[p->loop_start + (i * 28 + j) % len];
            encode_block(&e, blk, 1, 5, i == 0 ? 6 | (nloop == 1 ? 1 : 0) : i == nloop - 1 ? 3 : 2, out + b * 16);
        }
    } else {
        *loop_at = 16;
        memcpy(out + b * 16, adpcm_tail, 16);
        b++;
    }
    *bytes = (uint32_t)b * 16;
    return out;
}

typedef struct {
    const Wav *w;
    Pcm pcm;
    unsigned char *adpcm;
    uint32_t bytes, loop_at;
    double rate_in;
    int ch_in, fitted;
} Rep;

typedef struct { uint32_t off, end; } Span;

static int by_off(const void *a, const void *b)
{
    const uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

/* The tuning for a rate: 1/256 semitones from 48000 Hz (ssd_chan.c voice->note, xsg_sound.py) */
static int note_for(double rate) { return (int)lrint(3072.0 * log2(rate / 48000.0)); }
static double rate_for(int note) { return floor(48000.0 * pow(2.0, note / 3072.0) + 0.5); }

/* The bank at b (of n bytes) with the sounds of reps put in; 0 when it is left as it is */
static int patch_bank(const char *path, int bankno, unsigned char *b, uint32_t n, Rep *reps, int nreps)
{
    char where[300];
    if (bankno)
        snprintf(where, sizeof where, "%s, bank %d", path, bankno);
    else
        snprintf(where, sizeof where, "%s", path);
    const uint32_t body_size = le32(b + 0x24), body = le32(b + 0x28);
    const int count = b[0x14];
    uint32_t table = 0;
    if (n < 0x40 || body > n || body_size > n - body) {
        xsg_logf("[mods] %s: the bank is damaged; the disc's sounds are played\n", where);
        return 0;
    }
    for (uint32_t c = 0x40; c + 16 <= body;) {
        const uint16_t type = le16(b + c), len = le16(b + c + 2);
        if (type == 3)
            table = c + 16;
        if (type == 0 || len < 16)
            break;
        c += len;
    }
    if (!table || table + (uint32_t)count * 32 > body) {
        xsg_logf("[mods] %s: the bank is not as the game's are; the disc's sounds are played\n", where);
        return 0;
    }
    uint32_t offs[256];
    for (int i = 0; i < count; i++)
        offs[i] = le32(b + table + 32 * i);
    for (int r = 0; r < nreps; r++)
        if (reps[r].w->sound >= count) {
            xsg_logf("[mods] %s: %s: the bank has %d sounds, 0 to %d; it is left out\n", where, reps[r].w->path, count,
                     count - 1);
            reps[r].w = NULL;
        }
    /* the bank's pieces: from each sound's start to the next one's */
    uint32_t sorted[257];
    int ns = 0;
    for (int i = 0; i < count; i++)
        sorted[ns++] = offs[i];
    qsort(sorted, (size_t)ns, sizeof sorted[0], by_off);
    Span span[256];
    int nsp = 0;
    for (int i = 0; i < ns; i++)
        if ((!nsp || sorted[i] != span[nsp - 1].off) && sorted[i] <= body_size)
            span[nsp++].off = sorted[i];
    for (int i = 0; i < nsp; i++)
        span[i].end = i + 1 < nsp ? span[i + 1].off : body_size;
    int replaced[256] = {0};    /* rep + 1 per piece */
    for (int r = 0; r < nreps; r++) {
        if (!reps[r].w)
            continue;
        for (int i = 0; i < nsp; i++)
            if (span[i].off == offs[reps[r].w->sound]) {
                if (replaced[i])
                    xsg_logf("[mods] %s: %s and %s are for the same sound; the first is taken\n", where,
                             reps[replaced[i] - 1].w->path, reps[r].w->path);
                else
                    replaced[i] = r + 1;
            }
    }
    /* what stays, and what the new ones may have; made at a lower rate until they fit */
    uint32_t kept = 0, want = 0;
    for (int tries = 0;; tries++) {
        want = kept = 0;
        for (int i = 0; i < nsp; i++)     /* a new one that could not be made small enough leaves the disc's in its place */
            if (!replaced[i] || !reps[replaced[i] - 1].adpcm)
                kept += span[i].end - span[i].off;
        for (int r = 0; r < nreps; r++)
            if (reps[r].w && reps[r].adpcm)
                want += reps[r].bytes;
        if (kept + want <= body_size)
            break;
        const double f = (double)(body_size - kept) / want * 0.97;
        int any = 0;
        for (int r = 0; r < nreps; r++) {
            if (!reps[r].w || !reps[r].adpcm)
                continue;
            const double to = reps[r].pcm.rate * f;
            free(reps[r].adpcm);
            reps[r].adpcm = NULL;
            reps[r].fitted = 1;
            if (to >= 4000 && tries < 4 && !resample(&reps[r].pcm, to)) {
                reps[r].adpcm = encode_sound(&reps[r].pcm, &reps[r].bytes, &reps[r].loop_at);
                any |= reps[r].adpcm != NULL;
            }
            if (!reps[r].adpcm)
                xsg_logf("[mods] %s: %s is too long for the room the bank has; the disc's sound is played\n", where, reps[r].w->path);
        }
        if (!any) {
            xsg_logf("[mods] %s: its new sounds need %u bytes, and the bank has room for %u beside the others; the disc's sounds are played\n",
                     where, want, body_size > kept ? body_size - kept : 0);
            return 0;
        }
    }
    /* the bank anew: the pieces in their order, the new ones in their places, silence after them */
    unsigned char *nb = calloc(1, body_size);
    if (!nb)
        return 0;
    uint32_t at = 0, moved[256];
    for (int i = 0; i < nsp; i++) {
        moved[i] = at;
        const Rep *r = replaced[i] ? &reps[replaced[i] - 1] : NULL;
        if (r && r->adpcm) {
            memcpy(nb + at, r->adpcm, r->bytes);
            at += r->bytes;
        } else {
            memcpy(nb + at, b + body + span[i].off, span[i].end - span[i].off);
            at += span[i].end - span[i].off;
        }
    }
    memcpy(b + body, nb, body_size);
    free(nb);
    for (int s = 0; s < count; s++) {
        unsigned char *e = b + table + 32 * s;
        for (int i = 0; i < nsp; i++) {
            if (span[i].off != offs[s])
                continue;
            const uint32_t o = moved[i];
            e[0] = (unsigned char)o, e[1] = (unsigned char)(o >> 8), e[2] = (unsigned char)(o >> 16), e[3] = (unsigned char)(o >> 24);
            const Rep *r = replaced[i] ? &reps[replaced[i] - 1] : NULL;
            if (!r || !r->adpcm)
                break;
            const uint32_t lp = r->loop_at / 8 << 16;   /* as the disc's: in units of 8 bytes, the upper half */
            e[4] = (unsigned char)lp, e[5] = (unsigned char)(lp >> 8), e[6] = (unsigned char)(lp >> 16), e[7] = (unsigned char)(lp >> 24);
            const short old = (short)le16(e + 10);
            const int note = fabs(r->pcm.rate - rate_for(old)) < 0.5 ? old : note_for(r->pcm.rate);
            e[10] = (unsigned char)note, e[11] = (unsigned char)(note >> 8);
            break;
        }
    }
    for (int r = 0; r < nreps; r++) {
        const Rep *p = &reps[r];
        if (!p->w || !p->adpcm)
            continue;
        char made[64] = "";
        if (fabs(p->pcm.rate - p->rate_in) > 0.5)
            snprintf(made, sizeof made, ", made %.0f Hz%s", p->pcm.rate, p->fitted ? " to fit in the bank" : "");
        char name[17];
        memcpy(name, b + table + 32 * p->w->sound + 16, 16);
        name[16] = 0;
        xsg_logf("[mods] %s: sound %d (%s) <- %s (WAV %.0f Hz %s, %.2f s%s, %s)\n", where, p->w->sound, name,
                 p->w->path, p->rate_in, p->ch_in == 2 ? "stereo, as mono" : "mono", p->pcm.frames / p->pcm.rate, made,
                 p->pcm.loop_start >= 0 ? "looped" : "once");
    }
    return 1;
}

/* the banks of the file: one at its start, or several in a container (16-byte steps) */
static int find_banks(const unsigned char *d, uint32_t n, uint32_t *at, int max)
{
    int k = 0;
    for (uint32_t p = 0; p + 0x60 <= n && k < max; p += 16) {
        if (memcmp(d + p, "swdm", 4))
            continue;
        const uint32_t len = le32(d + p + 8);
        if (len < 0x60 || len > n - p)
            continue;
        at[k++] = p;
        p += (len - 16) & ~15u;
    }
    return k;
}

static int make_banks(const char *path, const char *key, unsigned char **data, uint32_t *size)
{
    char rel[300], mod[1100];
    uint32_t n = 0;
    unsigned char *d = NULL;
    snprintf(rel, sizeof rel, "files/%s", path);
    if (xsg_mods_find(rel, mod, sizeof mod)) {     /* the mod's own bank, with its sounds put in */
        FILE *f = xsg_mods_fopen(mod, "rb");
        long len = -1;
        if (f && !fseek(f, 0, SEEK_END))
            len = ftell(f);
        if (len > 0 && len < 0x7fffffff && !fseek(f, 0, SEEK_SET) && (d = malloc((size_t)len)) &&
            fread(d, 1, (size_t)len, f) == (size_t)len)
            n = (uint32_t)len;
        if (f)
            fclose(f);
    } else
        d = xsg_disc_file(path, &n);
    if (!d || !n) {
        free(d);
        return 0;
    }
    uint32_t at[64];
    const int nb = find_banks(d, n, at, 64);
    int done = 0;
    for (int bank = 0; bank < 256; bank++) {
        static Rep reps[256];   /* (g_lock) */
        int nr = 0;
        for (int i = 0; i < g_nwav && nr < 256; i++) {
            const Wav *w = &g_wav[i];
            if (w->bank != bank || strcmp(w->key, key))
                continue;
            int seen = 0;   /* a later mod's file for the same sound */
            for (int j = 0; j < nr; j++)
                seen |= reps[j].w->sound == w->sound;
            if (seen)
                continue;
            if (bank >= nb) {
                xsg_logf("[mods] %s: %s is for bank %d, and the file has %d (0 to %d); it is left out\n", path, w->path,
                         bank, nb, nb - 1);
                continue;
            }
            Rep *r = &reps[nr];
            memset(r, 0, sizeof *r);
            char why[200];
            if (read_wav(w, &r->pcm, why, sizeof why)) {
                xsg_logf("[mods] %s: %s: %s; the disc's sound is played\n", path, w->path, why);
                continue;
            }
            r->w = w;
            r->rate_in = r->pcm.rate;
            r->ch_in = r->pcm.channels;
            to_channels(&r->pcm, 1);
            if (r->pcm.rate > 48000 && resample(&r->pcm, 48000))   /* the sound chip's own rate */
                xsg_logf("[mods] %s: %s is too large to hold in memory; the disc's sound is played\n", path, w->path);
            else if (!(r->adpcm = encode_sound(&r->pcm, &r->bytes, &r->loop_at)))
                xsg_logf("[mods] %s: %s is too large to hold in memory; the disc's sound is played\n", path, w->path);
            if (r->adpcm)
                nr++;
            else
                free(r->pcm.s);
        }
        if (nr) {
            const uint32_t end = bank + 1 < nb ? at[bank + 1] : n;
            done |= patch_bank(path, nb > 1 ? bank : 0, d + at[bank], end - at[bank], reps, nr);
        }
        for (int r = 0; r < nr; r++) {
            free(reps[r].pcm.s);
            free(reps[r].adpcm);
        }
    }
    if (!done) {
        free(d);
        return 0;
    }
    *data = d;
    *size = n;
    return 1;
}

/* ---- music ----------------------------------------------------------------------------------------------- */

/* files/sound/smd/X.wav for sound\\smd\\X.SMD: made 48000 Hz stereo and handed to mods_music.c, which plays it in
 * place of the piece's notes.  A field takes its piece out of the scene's archive, not from the .SMD file
 * (res_get_path.c), so a WAV is matched to the piece the game sends the driver (xglSoundSendSmd2) by the header's
 * checksum of the disc's (or the mod's) .SMD of its name.  The piece itself is sent as ever: it still runs. */
static void piece_sum(Wav *w)
{
    char rel[300], mod[1100], disc[300];
    unsigned char head[8], *d = NULL;
    uint32_t n = 0;
    w->summed = -1;
    snprintf(rel, sizeof rel, "files/%s.smd", w->key);
    if (xsg_mods_find(rel, mod, sizeof mod)) {
        FILE *f = xsg_mods_fopen(mod, "rb");
        if (f && fread(head, 1, 8, f) == 8 && (d = malloc(8))) {
            memcpy(d, head, 8);
            n = 8;
        }
        if (f)
            fclose(f);
    } else {
        snprintf(disc, sizeof disc, "%s.smd", w->key);
        for (char *c = disc; *c; c++)
            if (*c == '/')
                *c = '\\';
        d = xsg_disc_file(disc, &n);
    }
    if (d && n >= 8 && !memcmp(d, "smdm", 4)) {
        w->sum = le32(d + 4);
        w->summed = 1;
    }
    free(d);
}

static void music_piece(const Wav *w)
{
    if (xsg_mods_music_has(w->sum, w->path))
        return;
    Pcm pcm;
    char why[200];
    if (read_wav(w, &pcm, why, sizeof why)) {
        xsg_logf("[mods] %s.smd: %s: %s; the piece's own notes are played\n", w->key, w->path, why);
        return;
    }
    const double rate_in = pcm.rate;
    const int ch_in = pcm.channels;
    to_channels(&pcm, 2);
    if (pcm.channels != 2 || (pcm.rate != 48000 && resample(&pcm, 48000))) {
        xsg_logf("[mods] %s.smd: %s is too large to hold in memory; the piece's own notes are played\n", w->key, w->path);
        free(pcm.s);
        return;
    }
    char loop[80] = "once";
    if (pcm.loop_start >= 0)
        snprintf(loop, sizeof loop, "looped from %.2f s to %.2f s", pcm.loop_start / 48000.0, pcm.loop_end / 48000.0);
    if (!xsg_mods_music_add(w->sum, w->path, pcm.s, pcm.frames, pcm.loop_start, pcm.loop_end))
        xsg_logf("[mods] %s.smd: %s waits: the pieces held are all playing; its own notes are played\n", w->key, w->path);
    else
        xsg_logf("[mods] %s.smd: its music <- %s (WAV %.0f Hz %s, %.2f s, %s), played in place of its notes\n", w->key,
                 w->path, rate_in, ch_in == 1 ? "mono" : "stereo", pcm.frames / 48000.0, loop);
}

void xsg_mods_music_sent(const void *smd)
{
    const unsigned char *h = smd;
    if (!h || !xsg_mods_active() || memcmp(h, "smdm", 4))
        return;
    const uint32_t sum = le32(h + 4);
    pthread_mutex_lock(&g_lock);
    index_wavs();
    for (int i = 0; i < g_nwav; i++) {
        Wav *w = &g_wav[i];
        if (w->bank >= 0)
            continue;
        if (!w->summed)
            piece_sum(w);
        if (w->summed > 0 && w->sum == sum) {
            music_piece(w);
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
}

int xsg_mods_sound_file(const char *path, unsigned char **data, uint32_t *size, const char **wav)
{
    static char from[1024];
    pthread_mutex_lock(&g_lock);
    index_wavs();
    int r = 0;
    if (g_nwav) {
        char key[256];
        norm(key, sizeof key, path, strlen(path));
        const char *dot = strrchr(key, '.');
        const int stream = dot && (!strcmp(dot, ".vds") || !strcmp(dot, ".vdm"));
        for (int i = 0; i < g_nwav && stream && !r; i++)
            if (g_wav[i].bank < 0 && !strncmp(g_wav[i].key, key, (size_t)(dot - key)) && !g_wav[i].key[dot - key] &&
                snprintf(from, sizeof from, "%s", g_wav[i].path) > 0)
                r = make_stream(path, &g_wav[i], dot[3] == 's', data, size);
        int banks = 0;
        for (int i = 0; i < g_nwav && !r && !banks; i++)
            if ((banks = g_wav[i].bank >= 0 && !strcmp(g_wav[i].key, key)))
                snprintf(from, sizeof from, "%s", g_wav[i].path);
        if (banks)
            r = make_banks(path, key, data, size);
    }
    g_pitch = 0;
    *wav = from;
    pthread_mutex_unlock(&g_lock);
    return r;
}

/* ---- films ------------------------------------------------------------------------------------------------- */

/* A film of any size is taken (mpeg_fit.c); a file that is no film at all is not. */
int xsg_mods_film_ok(const char *path, const char *file, FILE *f)
{
    const size_t n = strlen(path), room = 0x10000;
    if (n < 4 || strcasecmp(path + n - 4, ".pss"))
        return 1;
    unsigned char *head = malloc(room);
    if (!head)
        return 1;
    const size_t got = fread(head, 1, room, f);
    fseek(f, 0, SEEK_SET);
    int video = 0;
    for (size_t i = 0; i + 4 <= got && !video; i++)
        video = head[i] == 0 && head[i + 1] == 0 && head[i + 2] == 1 && head[i + 3] == 0xb3;
    free(head);
    if (!video)
        xsg_logf("[mods] %s: %s has no MPEG video at its start, so it is no film the game can play "
                 "(port/tools/mods/xsg_film.py makes one); the disc's is played\n", path, file);
    return video;
}
