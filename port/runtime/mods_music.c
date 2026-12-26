/*
 * Mods: a piece of music as one WAV (port/docs/MODS.md, "Sound, music, voices and films").
 *
 * The game's music is sequences, notes the sound driver plays on a bank's sounds (sound\smd\X.SMD).  A mod's
 * files/sound/smd/X.wav is played by the mixer in place of X's notes.  The sequence still runs, so whatever the game
 * waits for or is signalled by keeps its time; only its voices are not heard (iop_sound.c on_keyon, SPU2_QUIET).  The
 * WAV is mixed in at the sequence's loudness (its master volume, which the game fades and pauses by, times its
 * output volume) and the player's music volume.  It starts when the sequence starts, goes round its loop (smpl
 * chunk or sound.txt) for as long as the sequence plays, and stands while the sequence stands; without a loop it
 * plays once.
 *
 * mods_sound.c makes the WAV (48000 Hz stereo) when the game opens X.SMD; it is found again by the checksum in the
 * piece's header (as pcmenu/pm_music.c names pieces), since a piece goes to the driver again from memory later (the
 * field's after a fight).  At most MAX_PIECES are held, 11.5 MB a minute each; the one not heard for the longest
 * goes first, and a piece no longer held plays its own notes again.
 */
#include "xsg_mods_sound.h"
#include "xsg_rt.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PIECES 3
#define MAX_PLAYING 4   /* sequences at once: the music, and now and then a second piece over it */

typedef struct {
    uint32_t sum;
    char wav[256];          /* which WAV it was made from: a changed mod makes it anew */
    int16_t *pcm;           /* 48000 Hz stereo */
    long frames, loop_start, loop_end;
    unsigned long long heard;
} Piece;

typedef struct {
    const void *data;       /* the sequence's music data in the driver: which sequence it is */
    long pos;
    int gain;               /* Q15, the last chunk's: a change is ramped over a chunk */
    int seen;
} Playing;

static Piece g_piece[MAX_PIECES];
static Playing g_play[MAX_PLAYING];
static volatile int g_pieces;    /* how many are held: nothing to do without */
static unsigned long long g_mixed;
static pthread_mutex_t g_mlock = PTHREAD_MUTEX_INITIALIZER;

/* the sound driver (src/audio/ssd/ssd_seq.c), its symbols prefixed */
int ssdiop_SsdGetSeqMix(int n, const void **data, int *playing, int *gain);
const void *ssdiop_SsdChannelSeqData(const void *channel);

static uint32_t sum_of(const void *data)
{
    const unsigned char *p = data;
    return p[4] | p[5] << 8 | p[6] << 16 | (uint32_t)p[7] << 24;
}

static Piece *find(uint32_t sum)
{
    for (int i = 0; i < MAX_PIECES; i++)
        if (g_piece[i].pcm && g_piece[i].sum == sum)
            return &g_piece[i];
    return NULL;
}

static Playing *playing_of(const void *data)
{
    for (int i = 0; i < MAX_PLAYING; i++)
        if (g_play[i].data == data)
            return &g_play[i];
    return NULL;
}

int xsg_mods_music_has(uint32_t sum, const char *wav)
{
    pthread_mutex_lock(&g_mlock);
    const Piece *p = find(sum);
    const int r = p && !strncmp(p->wav, wav, sizeof p->wav - 1);
    pthread_mutex_unlock(&g_mlock);
    return r;
}

static int sounding(const Piece *p)
{
    for (int i = 0; i < MAX_PLAYING; i++)
        if (g_play[i].data && sum_of(g_play[i].data) == p->sum)
            return 1;
    return 0;
}

int xsg_mods_music_add(uint32_t sum, const char *wav, int16_t *pcm, long frames, long loop_start, long loop_end)
{
    pthread_mutex_lock(&g_mlock);
    Piece *p = find(sum);           /* made anew (its mod changed), or a free place, or the one not heard longest */
    for (int i = 0; i < MAX_PIECES && !p; i++)
        if (!g_piece[i].pcm)
            p = &g_piece[i];
    if (!p)
        for (int i = 0; i < MAX_PIECES; i++)
            if (!sounding(&g_piece[i]) && (!p || g_piece[i].heard < p->heard))
                p = &g_piece[i];
    if (p) {
        int16_t *old = p->pcm;
        if (!old)
            g_pieces++;
        p->sum = sum;
        snprintf(p->wav, sizeof p->wav, "%s", wav);
        p->pcm = pcm;
        p->frames = frames;
        p->loop_start = loop_start;
        p->loop_end = loop_end;
        p->heard = g_mixed;
        free(old);
    }
    pthread_mutex_unlock(&g_mlock);
    if (!p)
        free(pcm);
    return p != NULL;
}

void xsg_mods_music_forget(void)
{
    pthread_mutex_lock(&g_mlock);
    for (int i = 0; i < MAX_PIECES; i++) {
        free(g_piece[i].pcm);
        g_piece[i].pcm = NULL;
    }
    g_pieces = 0;
    pthread_mutex_unlock(&g_mlock);
}

/* The driver (ssd_musc.c SsdStartSequence): a piece starts from its beginning. */
void ssdiop_xsg_mods_seq_start(void *data)
{
    if (!g_pieces)
        return;
    pthread_mutex_lock(&g_mlock);
    Playing *pl = playing_of(data);
    if (pl)
        pl->pos = 0;
    pthread_mutex_unlock(&g_mlock);
}

int xsg_mods_music_voice(const void *channel)
{
    if (!g_pieces || !channel)
        return 0;
    pthread_mutex_lock(&g_mlock);
    const void *data = ssdiop_SsdChannelSeqData(channel);
    const int r = data && find(sum_of(data));
    pthread_mutex_unlock(&g_mlock);
    return r;
}

static int16_t clamp16(int v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

void xsg_mods_music_mix(int16_t *out, int frames, int music_gain)
{
    if (!g_pieces || frames <= 0)
        return;
    pthread_mutex_lock(&g_mlock);
    for (int i = 0; i < MAX_PLAYING; i++)
        g_play[i].seen = 0;
    const void *data;
    int playing, gain;
    for (int k = 0; ssdiop_SsdGetSeqMix(k, &data, &playing, &gain); k++) {
        Piece *p = data ? find(sum_of(data)) : NULL;
        if (!p)
            continue;
        Playing *pl = playing_of(data);
        if (!pl)
            pl = playing_of(NULL);
        if (!pl)
            continue;
        if (pl->data != data) {     /* a sequence that started before its WAV was made comes in from here */
            pl->data = data;
            pl->pos = 0;
            pl->gain = 0;
        }
        pl->seen = 1;
        if (!playing)
            continue;
        p->heard = g_mixed;
        const int to = (int)((long long)gain * 2 * music_gain >> 15), from = pl->gain;
        pl->gain = to;
        long pos = pl->pos;
        for (int t = 0; t < frames; t++) {
            if (p->loop_start >= 0 && pos >= p->loop_end)
                pos = p->loop_start + (pos - p->loop_end);
            if (pos >= p->frames)
                break;      /* played once to its end */
            const int g = from + (int)((long long)(to - from) * t / frames);
            out[2 * t] = clamp16(out[2 * t] + (p->pcm[2 * pos] * g >> 15));
            out[2 * t + 1] = clamp16(out[2 * t + 1] + (p->pcm[2 * pos + 1] * g >> 15));
            pos++;
        }
        pl->pos = pos;
    }
    for (int i = 0; i < MAX_PLAYING; i++)
        if (!g_play[i].seen)
            g_play[i].data = NULL;
    g_mixed += (unsigned long long)frames;
    pthread_mutex_unlock(&g_mlock);
}
