/*
 * The IOP sound driver, run natively (Stage 10, port/docs/STAGE10_SOUND.md).
 *
 * The game's IOP sound modules SSD.IRX ("PS2_SuzukiSoundDriver") and
 * RSSD.IRX (its SIF RPC front end) are decompiled in src/audio as plain C.
 * The port compiles that C for the host as one relocatable object whose
 * symbols all get the prefix `ssdiop_` (CMake: iop_sound_driver.o, data
 * tables from gen_iop_sound_data.py), so the driver's names cannot clash
 * with the EE's, and its imports arrive here as ssdiop_<import>:
 *
 *   IOP kernel   threads, semaphores, sysmem, interrupts and the hard timer.
 *                Each IOP thread is a host pthread, but only one runs at a
 *                time: they all hold the "IOP lock" while running and drop it
 *                only while blocked (SleepThread, WaitSema, sceSifRpcLoop),
 *                like threads on the single IOP CPU.  Interrupt handlers run
 *                with the lock held, from the audio thread.
 *   libsd        sceSd* on the software SPU2 (spu2.c).
 *   SIF          the EE -> IOP server 0x900 (RssdSifRpcServer, called on the
 *                EE thread from iop.c's sceSifCallRpc), and IOP -> EE calls
 *                to server 0x901 (queued for the EE by iop.c).
 *
 * The audio thread is the IOP's clock: every 5 ms of real time it fires the
 * SPU2 DMA-completion interrupts, then renders the SPU2 in steps up to each
 * hard-timer expiry (the driver's 2 ms SsdMainInterruptProcess tick:
 * sequencer, envelopes, fades), as much as tops the output queue up (xsg-gpu's
 * ring, or ALSA, never blocking), and records XSG_WAV.  Streams (a cutscene's
 * voices, a movie's sound) have a clock of their own, the game's vblanks: see
 * "the picture's clock".  With sound_clock = game the whole IOP stays within
 * 8 vblanks of the EE.
 *
 * XSG_SOUND=0 falls back to the Stage 4 model (no driver, iop.c acks).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <math.h>
#include "xsg_settings.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "iop_sound_view.h"
#include "spu2.h"
#include "stream_sync.h"
#include "xsg_mods_sound.h"
#include "xsg_rt.h"

#define RATE 48000
#define SYSCLK 36864000u /* IOP sysclock, Hz */
#define CLK_PER_SAMPLE (SYSCLK / RATE)

void *xsg_alsa_open(unsigned rate, unsigned latency_us);
long xsg_alsa_write(void *pcm, const short *s, unsigned frames);
long xsg_alsa_avail(void *pcm);
/* gpu_client.cpp: the audio ring xsg-gpu plays (gpu_ipc.h GpuAudio) */
int xsg_audio_ring_open(unsigned rate);
long xsg_audio_ring_queued(void);
long xsg_audio_ring_write(const short *s, unsigned frames);
void xsg_iop_call_ee(unsigned rpc, unsigned command, const void *data, int size);

/* the driver (prefixed) */
int ssdiop_start(void);

static pthread_mutex_t L = PTHREAD_MUTEX_INITIALIZER;
static FILE *wav;
static pthread_mutex_t wav_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned long long wav_frames;
static void *pcm;
/* [renderer] gs = gpu: the mix goes to xsg-gpu's audio ring (played through SDL3 there);
 * live once xsg-gpu is up (it starts after the sound driver).  Otherwise ALSA here. */
static int use_ring, ring_live;
static volatile unsigned long long rendered;
static unsigned long long alsa_dropped, alsa_underruns;
static unsigned stream_blocks; /* 0xb5 data commands */
/* The loudest sample of each side since pm_music.c last asked (xsg_sound_level), before the master volume */
static volatile int level_peak[2];
/* [debug] sound_clock (§4 of STAGE10_SOUND.md): auto = real time, streams in step with the
 * picture; game = at most 8 vblanks ahead of the EE; real = everything in real time */
enum { CLOCK_AUTO, CLOCK_GAME, CLOCK_REAL };
static int sound_clock = CLOCK_AUTO;
static unsigned long long clock_waits; /* turns in which the game clock (or a game that stands still) kept the IOP back */
static int log_on;
static int started;

#define SLOG(...)                                                                                 \
    do {                                                                                          \
        if (log_on)                                                                               \
            xsg_logf(__VA_ARGS__);                                                                \
    } while (0)

double snd_time(void) { return rendered / (double)RATE; }

/* ---- IOP kernel: threads -------------------------------------------- */
#define MAXTH 16
typedef struct {
    unsigned attributes, option;
    int (*entry)(void *);
    int stackSize, priority;
    unsigned unmodeled_014;
} IopThreadParam;
static struct {
    int used, wakeups;
    int (*entry)(void *);
    pthread_t pt;
    pthread_cond_t cv;
} TH[MAXTH];
static __thread int cur_tid;

static void *th_main(void *p)
{
    int id = (int)(intptr_t)p;
    pthread_mutex_lock(&L);
    cur_tid = id;
    TH[id].entry(NULL);
    pthread_mutex_unlock(&L);
    return NULL;
}

int ssdiop_CreateThread(IopThreadParam *p)
{
    for (int i = 1; i < MAXTH; i++)
        if (!TH[i].used) {
            TH[i].used = 1;
            TH[i].entry = p->entry;
            TH[i].wakeups = 0;
            pthread_cond_init(&TH[i].cv, NULL);
            return i;
        }
    return -1;
}

int ssdiop_StartThread(int id, void *arg)
{
    (void)arg;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 256 * 1024);
    int r = pthread_create(&TH[id].pt, &a, th_main, (void *)(intptr_t)id);
    if (r) {
        xsg_logf("[sound] cannot start IOP thread %d (pthread_create: %d)\n", id, r);
#ifdef _WIN32
        void xsg_w32_vm_report(void);
        xsg_w32_vm_report();
#endif
    }
    pthread_attr_destroy(&a);
    return r ? -1 : 0;
}

int ssdiop_GetThreadId(void) { return cur_tid; }

int ssdiop_SleepThread(void)
{
    int id = cur_tid;
    if (id <= 0 || id >= MAXTH)
        return -1; /* not an IOP thread */
    while (TH[id].wakeups == 0)
        pthread_cond_wait(&TH[id].cv, &L);
    TH[id].wakeups--;
    return 0;
}

int ssdiop_WakeupThread(int id)
{
    if (id <= 0 || id >= MAXTH || !TH[id].used)
        return -1;
    TH[id].wakeups++;
    pthread_cond_signal(&TH[id].cv);
    return 0;
}
int ssdiop_iWakeupThread(int id) { return ssdiop_WakeupThread(id); }

/* ---- semaphores ----------------------------------------------------- */
typedef struct {
    unsigned attributes, option;
    int initial, max;
} IopSemaParam;
#define MAXSEM 16
static struct {
    int used, count, max;
    pthread_cond_t cv;
} SEM[MAXSEM];

int ssdiop_CreateSema(IopSemaParam *p)
{
    for (int i = 1; i < MAXSEM; i++)
        if (!SEM[i].used) {
            SEM[i].used = 1;
            SEM[i].count = p->initial;
            SEM[i].max = p->max;
            pthread_cond_init(&SEM[i].cv, NULL);
            return i;
        }
    return -1;
}

int ssdiop_WaitSema(int id)
{
    if (id <= 0 || id >= MAXSEM)
        return -1;
    while (SEM[id].count <= 0)
        pthread_cond_wait(&SEM[id].cv, &L);
    SEM[id].count--;
    return 0;
}

int ssdiop_SignalSema(int id)
{
    if (id <= 0 || id >= MAXSEM)
        return -1;
    if (SEM[id].count < SEM[id].max || SEM[id].max <= 0)
        SEM[id].count++;
    pthread_cond_broadcast(&SEM[id].cv);
    return 0;
}
int ssdiop_iSignalSema(int id) { return ssdiop_SignalSema(id); }

/* ---- interrupts, sysmem, misc ---------------------------------------- */
int ssdiop_CpuDisableIntr(void) { return 0; }
int ssdiop_CpuEnableIntr(void) { return 0; }
int ssdiop_DisableIntr(int irq, int *old) { (void)irq; if (old) *old = 0; return 0; }
int ssdiop_EnableIntr(int irq) { (void)irq; return 0; }

void *ssdiop_AllocSysMemory(int mode, int size, void *addr)
{
    (void)mode; (void)addr;
    void *p = NULL;
#ifdef _WIN32
    if (!(p = _aligned_malloc(size > 0 ? (size_t)size : 1, 64)))
        return NULL;
#else
    if (posix_memalign(&p, 64, size > 0 ? (size_t)size : 1))
        return NULL;
#endif
    memset(p, 0, size > 0 ? (size_t)size : 1);
    return p;
}
#ifdef _WIN32
int ssdiop_FreeSysMemory(void *p) { _aligned_free(p); return 0; }
#else
int ssdiop_FreeSysMemory(void *p) { free(p); return 0; }
#endif
int ssdiop_QueryMaxFreeMemSize(void) { return 0x100000; }
int ssdiop_RegisterLibraryEntries(void *lib) { (void)lib; return 0; }
unsigned ssdiop_ssd_entry[8]; /* SSD's export table (SsdStart only) */

int ssdiop_printf(const char *fmt, ...)
{
    if (!log_on)
        return 0;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    xsg_logf("[ssd] %s", buf);
    return 0;
}
int ssdiop_Kprintf(const char *fmt, ...)
{
    if (!log_on)
        return 0;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    xsg_logf("[ssd] %s", buf);
    return 0;
}
int ssdiop_sprintf(char *dst, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vsprintf(dst, fmt, ap);
    va_end(ap);
    return r;
}

/* ---- hard timer ----------------------------------------------------- */
typedef struct { unsigned low, high; } IopSysClock;
static struct {
    int running;
    unsigned interval; /* sysclocks */
    unsigned (*handler)(void *);
    void *arg;
    long long remaining; /* sysclocks to the next expiry */
    unsigned long long count;
} T;

void ssdiop_USec2SysClock(unsigned us, IopSysClock *c)
{
    unsigned long long v = (unsigned long long)us * SYSCLK / 1000000u;
    c->low = (unsigned)v;
    c->high = (unsigned)(v >> 32);
}
int ssdiop_AllocHardTimer(int src, int size, int prescale) { (void)src; (void)size; (void)prescale; return 1; }
int ssdiop_SetTimerHandler(int t, unsigned interval, unsigned (*fn)(void *), void *arg)
{
    (void)t;
    T.interval = interval;
    T.handler = fn;
    T.arg = arg;
    T.remaining = interval;
    return 0;
}
int ssdiop_SetupHardTimer(int t, int src, int mode, int prescale) { (void)t; (void)src; (void)mode; (void)prescale; return 0; }
int ssdiop_StartHardTimer(int t) { (void)t; T.running = 1; return 0; }
int ssdiop_StopHardTimer(int t) { (void)t; T.running = 0; return 0; }
unsigned ssdiop_GetTimerCounter(int t) { (void)t; return (unsigned)(T.interval - T.remaining); }

/* ---- libsd ---------------------------------------------------------- */
typedef struct {
    int core, mode;
    short depth_l, depth_r;
    int delay, feedback;
} SdEffectAttr;
static SdEffectAttr effect[2];
static int (*trans_handler[2])(int, void *);
static void *trans_arg[2];
static int trans_pending[2];
static int (*spu2_handler)(int, void *);
static void *spu2_handler_arg;

/* ---- the picture's clock ---------------------------------------------
 * Music and effects play in real time.  A stream (a cutscene's voices and music, a movie's
 * sound) runs beside pictures that are counted in vblanks, so it goes by the game's time
 * (stream_sync.h): samples of a PS2's sound, 800.8 to a vblank of its 59.94 Hz; 800 in a
 * movie, whose pictures mpeg.c times by 60. */
int xsg_mpeg_playing(void); /* mpeg.c */
extern const unsigned xsg_mpeg_first_held; /* mpeg.c: vblanks a movie's first picture stays */
int xsg_fight_fast(void);   /* fight_pace.c */
static pthread_mutex_t clock_lock = PTHREAD_MUTEX_INITIALIZER;
static picture_clock_t picture = {.pace = 1};
/* [game] turbo_sound: under fast-forward a scene's or movie's sound, or all of it, runs with the picture at its
 * pitch (the stream time stretched, the driver's clock faster), or nothing does (the stream in step up to 2.1x) */
enum { TURBO_SCENES, TURBO_ALWAYS, TURBO_NEVER };
static volatile int turbo_sound = TURBO_SCENES;
#define TEMPO_MAX 4.0 /* the driver's clock (music, effects) no faster: beyond that it is a jangle */
static volatile int fast_hint; /* the game's vblank period is short (kernel.c) */
static int ring_target_ms = 40; /* [audio] latency: queued in xsg-gpu's ring (its device buffer comes on top) */

static double seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

/* kernel.c: the game's vblanks come faster than 60 a second (fast-forward, a higher game speed). */
void xsg_sound_fast(int on) { fast_hint = on; }

/* Every vblank, on the EE thread (iop.c xsg_iop_poll). */
void xsg_sound_vblank(void)
{
    static unsigned gen = ~0u;
    const unsigned g = __atomic_load_n(&xsg_cfg_gen, __ATOMIC_ACQUIRE);
    if (g != gen) {
        gen = g;
        const char *t = xsg_cfg("game.turbo_sound"), *l = xsg_cfg("audio.latency");
        turbo_sound = t && !strcmp(t, "always") ? TURBO_ALWAYS : t && !strcmp(t, "never") ? TURBO_NEVER : TURBO_SCENES;
        ring_target_ms = l && !strcmp(l, "low") ? 20 : l && !strcmp(l, "high") ? 80 : 40;
    }
    const double now = seconds();
    pthread_mutex_lock(&clock_lock);
    picture.hint = fast_hint && turbo_sound != TURBO_NEVER;
    picture_clock_vblank(&picture, now, xsg_mpeg_playing() ? 800 : 800.8);
    pthread_mutex_unlock(&clock_lock);
}

/* The game's time now; pace: against real time; quick: clearly faster than that. */
static double game_time(double *pace, int *quick)
{
    const double now = seconds();
    pthread_mutex_lock(&clock_lock);
    const double at = picture_clock_at(&picture, now);
    if (pace)
        *pace = picture.pace;
    if (quick)
        *quick = picture.quick;
    pthread_mutex_unlock(&clock_lock);
    return at;
}

/* The game's time at its last vblank: what the EE has certainly done. */
static double game_passed(void)
{
    pthread_mutex_lock(&clock_lock);
    const double at = picture_clock_passed(&picture);
    pthread_mutex_unlock(&clock_lock);
    return at;
}

/* ---- streams ---------------------------------------------------------
 * A VAG stream is fed by the EE once per game frame (xglSoundStreamMain / xglMpeg2Play: one
 * 4 KiB block when RSSD's ring has room).  The SPU plays it from a 2 x 1 KiB buffer per
 * channel; the SPU2 IRQ at each 1 KiB (IRQA) DMAs the next block from SSD's double buffer,
 * and every `half_blocks` IRQs SsdVagStreamSpuTransfer calls RSSD's callback, which refills
 * that half from the ring.  An empty ring there means silence, and two in a row tell the EE
 * the stream has ended (0x0a).
 *
 * The stream's voices are read (spu2_stream_read) at the pace of the picture's clock, and
 * stream_sync.c makes sound of them that is heard when its picture is seen.  To make up for
 * the way to the ear they are read a little ahead of a PS2, so a refill may come before the
 * EE has had its turn.  Such an IRQ is held until there is data, or until the time a PS2
 * would have taken it: whatever it finds then, a PS2 would have found.  Meanwhile the voices
 * read on, up to the block the IRQ is to fill. */
#define DEVICE_LAG (RATE / 50)  /* 20 ms from the ring to the ear */
#define PICTURE_LAG (RATE / 30) /* 33 ms from a vblank to its picture on the screen */
int xsg_eg_earlier(void);       /* eg_next.cpp: by how many ms the new renderer shows it earlier than that */
#define KIB (1024 / 16 * 28)    /* samples in a block's 1 KiB */
#define FOLLOW_PACE 2.1         /* turbo_sound = never: faster than this, silence, in step */
#define SKIM_MAX 16.0           /* faster than this a grain in a second of the scene is no sound at all: silence */
static struct {
    double start;   /* the game's time its beginning belongs to */
    double lead;    /* heard this much earlier than on a PS2 (stream time) */
    double at;      /* stream time read so far */
    int first;      /* its first refill is still to come */
    int held, left; /* an IRQ is held: samples the voices may still read */
    double held_at;
    unsigned irqs, starved, holds; /* starved: refills that found an active stream's ring empty */
} st;
static double play_time = -1e9; /* the game's time at the last "play" (0xb3) */
/* The game stands still (pcmenu/pm_system.c): 1 stops streams, 2 everything. */
static volatile int stopped;
/* The scene's or movie's own pause screen: the stream stands still, but the vblanks go on. */
static int paused;
static double paused_at;

/* The stream's time by the vblanks that have passed. */
static double stream_passed(void) { return (paused ? paused_at : game_passed()) - st.start; }

static int refill_irq(void)
{
    const SsdVagWorkView *v = &ssdiop_SsdVagStrWork;
    return v->completed_blocks == 0 || v->completed_blocks == v->half_blocks;
}

static int stream_running(void) { return (ssdiop_SsdVagStrWork.flags & 0x20) != 0; }

/* Nothing in RSSD's ring for one of the stream's channels. */
static int ring_empty(void)
{
    const RssdStreamView *r = &ssdiop_RssdStrWork;
    const int n = !r->initialized ? 0 : r->mode == 3 ? 1 : r->mode == 2 ? r->channel_count : 0;
    for (int i = 0; i < n && i < 4; i++)
        if (r->vag[i].ring && r->vag[i].ring->count == 0)
            return 1;
    return 0;
}

static void deliver_irq(int core)
{
    if (refill_irq() && ssdiop_RssdStrWork.vag[0].active && ring_empty())
        st.starved++;
    if (spu2_handler)
        spu2_handler(1 << core, spu2_handler_arg);
}

/* DMAs complete at once; their interrupts wait for a moment when the driver can take them. */
static int dma_interrupt(int ch)
{
    if (!trans_pending[ch])
        return 0;
    trans_pending[ch] = 0;
    if (trans_handler[ch])
        trans_handler[ch](ch, trans_arg[ch]);
    return 1;
}

static void on_irq(int core)
{
    st.irqs++;
    if (core == 1 && stream_running() && refill_irq() && sound_clock == CLOCK_AUTO) {
        const int movie = xsg_mpeg_playing(), empty = ring_empty(), first = st.first;
        const double samples = 4096.0 / (spu2_get_param(0x0200 | 20 << 1 | 1) + 1e-9);
        if (first) {
            st.first = 0;
            SLOG("[snd] stream first refill: %s\n", empty ? "empty" : "data");
            /* A PS2 takes this one some 2 ms after "play".  A scene's first block comes at the end of
             * that frame, too late for it: its sound begins with the refill after that.  This EE is
             * faster; the sound waits then. */
            if (!movie) {
                if (!empty)
                    st.start += 2 * KIB * samples;
                deliver_irq(core);
                return;
            }
        }
        /* (a movie sends its first block right after "play") */
        const double due = st.at + (first && movie ? 2 * 800 : 0);
        if (empty && stream_passed() < due) {
            st.held = 1;
            st.held_at = due;
            st.left = (int)((KIB - 100) * samples);
            st.holds++;
            return;
        }
    }
    deliver_irq(core);
}

/* What the driver has to do before the stream's voices can read on. */
static void stream_service(void)
{
    if (st.held && (!stream_running() || !ring_empty() || stream_passed() >= st.held_at)) {
        st.held = 0;
        if (stream_running())
            deliver_irq(1);
    }
    for (int i = 0; i < 8 && dma_interrupt(1); i++) {}
}

/* A new stream's voices were keyed on while the old one was being read (the DMA that keys them is
 * taken in stream_service): stream_begin would empty the buffer stream_sync.c is filling under it,
 * so it waits until that read is over (stream_mix). */
static int reading, begin_owed;

/* stream_sync.c reads the voices through this. */
static int stream_read(int16_t (*dst)[4], int n, uint32_t rate)
{
    int done = 0;
    reading = 1;
    while (done < n) {
        stream_service();
        if (begin_owed)
            break;
        int k = n - done < 56 ? n - done : 56; /* IRQs and DMAs in time for the next block */
        if (st.held && st.left < k)
            k = st.left;
        if (k <= 0)
            break;
        spu2_stream_read(dst + done, k, rate);
        st.at += k * (rate / 65536.0);
        if (st.held)
            st.left -= k;
        done += k;
    }
    reading = 0;
    return done;
}

static void stream_begin(void)
{
    const double now = game_passed();
    /* The driver arms the new stream's IRQ before it keys its voices on, and the old ones, still
     * releasing, may have read over it already: that IRQ, if held, is the new stream's, and goes to
     * the driver at the next stream_service (held_at 0), as a PS2 would take it.  Lost, the driver
     * would never arm it again and the stream would stand still. */
    const int held = st.held, left = st.left;
    memset(&st, 0, __builtin_offsetof(typeof(st), irqs));
    st.held = held;
    st.left = left;
    st.first = 1;
    /* on a PS2 the voices start about 3 ms after "play" */
    st.start = now - play_time < RATE / 10 ? play_time + 3 * RATE / 1000 : now;
    /* a movie's pictures begin that much later than "play" (mpeg.c) */
    if (xsg_mpeg_playing())
        st.start += xsg_mpeg_first_held * 800;
    /* A movie's first sound comes after both halves of the SPU's stream buffer, 75 ms after "play" and its
     * first picture, on a PS2 as well; its PTS have them at once.  So it is heard that much earlier.  (A
     * scene's voices keep the PS2's time: they were matched to its animation as they were heard there.) */
    st.lead = xsg_mpeg_playing() ? 2 * KIB * 4096.0 / (spu2_get_param(0x0200 | 20 << 1 | 1) + 1e-9) : 0;
    stream_sync_start(stream_read);
    spu2_stream_feed(NULL);
    SLOG("[snd] stream start t=%.3f f=%u pitch=%04x %s\n", snd_time(), xsg_frame, spu2_get_param(0x0200 | 20 << 1 | 1),
         xsg_mpeg_playing() ? "movie" : "scene");
}

/* START in a scene or a movie (script.c PauseSkipCheck, game_movie.c GameMpeg2Play).  A PS2 lets
 * what is queued run out, 0.3 s into the pause, and puts blocks of silence in afterwards
 * (xglSoundStreamMute), which is right to within a block of 75 ms. */
void xsg_sound_pause(int on)
{
    pthread_mutex_lock(&L);
    if (on && !paused)
        paused_at = game_passed();
    else if (!on && paused)
        st.start += game_passed() - paused_at;
    paused = on;
    pthread_mutex_unlock(&L);
}

/* pcmenu/pm_system.c; returns whether the sound stands still altogether. */
int xsg_sound_hold(int what)
{
    stopped = what;
    return what == 2;
}

/* pcmenu/pm_music.c: a piece of music the driver holds, by its sequence id (ssd_seq.c SsdGetSeqRounds) */
int ssdiop_SsdGetSeqRounds(int id, int *volume, int *rounds);
int xsg_sound_seq(int id, int *volume, int *rounds)
{
    *volume = 0;
    *rounds = -1;
    if (!started)
        return 0;
    pthread_mutex_lock(&L);
    const int playing = ssdiop_SsdGetSeqRounds(id, volume, rounds);
    pthread_mutex_unlock(&L);
    return playing;
}

/* pcmenu/pm_music.c: the loudest sample of each side, 0..32767, since the last call */
void xsg_sound_level(int out[2])
{
    out[0] = level_peak[0];
    out[1] = level_peak[1];
    level_peak[0] = level_peak[1] = 0;
}

/* ---- key ons ---------------------------------------------------------- */
static struct { double game, out; } keyed[2][24]; /* when, in the game's time and in the mix's */

/* XSG_SPU_TRACE=dir: each key on (the first 256) dumps the sample it plays,
 * from its start to the first loop-end block (at most 256 KiB), as
 * dir/kNNN_cC_vVV_pPPPP_aADDR.adpcm, and logs the time it happened. */
static const char *trace_dir;
static unsigned trace_n;
static void trace_keyon(int core, int voice, uint32_t ssa, uint16_t pitch)
{
    static uint8_t buf[256 * 1024];
    uint32_t n = 0;
    while (n < sizeof buf) {
        spu2_peek(ssa + n, buf + n, 16);
        n += 16;
        if (buf[n - 15] & 1)
            break;
    }
    char path[512];
    snprintf(path, sizeof path, "%s/k%03u_c%d_v%02d_p%04x_a%06x.adpcm", trace_dir, trace_n, core, voice,
             pitch, ssa);
    FILE *f = fopen(path, "wb");
    if (f) {
        fwrite(buf, 1, n, f);
        fclose(f);
    }
    xsg_logf("[sound] %7.2f keyon %u core %d voice %d ssa 0x%06x pitch 0x%04x (%u bytes)\n",
             rendered / (double)RATE, trace_n, core, voice, ssa, pitch, n);
    trace_n++;
}

static void on_keyon(int core, int voice, uint32_t ssa, uint16_t pitch)
{
    keyed[core][voice].game = game_time(NULL, NULL);
    keyed[core][voice].out = (double)rendered;
    if (core == 1 && voice >= 20 && ssa >= 0x6000 && ssa < 0x8000) { /* SsdInitVagStreamVoice */
        if (voice == 20 && reading)
            begin_owed = 1;
        else if (voice == 20)
            stream_begin();
        spu2_voice_outside(voice);
    } else {
        /* effects may sound on either core, and so may music; a piece a mod's WAV plays is not heard (mods_music.c) */
        const int n = core * 24 + voice;
        spu2_voice_class(core, voice, ssd_voice_track(n) ? SPU2_EFFECTS
                                      : xsg_mods_music_voice(ssdiop_SsdWork.voices[n].channel) ? SPU2_QUIET : SPU2_MUSIC);
    }
    if (log_on)
        snd_log_keyon(core, voice, ssa, pitch);
    if (trace_dir && trace_n < 256)
        trace_keyon(core, voice, ssa, pitch);
}

/* Fast-forward is over: effects that began during it and that the picture has left behind end. */
static void drop_late_effects(void)
{
    const double now = game_time(NULL, NULL);
    for (int c = 0; c < 2; c++)
        for (int v = 0; v < 24; v++) {
            const double late = (now - keyed[c][v].game) - (rendered - keyed[c][v].out);
            const int left = spu2_voice_left(c, v);
            if (late > RATE / 4 && left > 0 && left < late && ssd_voice_track(c * 24 + v)) {
                spu2_voice_fade(c, v);
                SLOG("[snd] late c%d v%d: %.0f ms behind the picture, %d ms left, faded\n", c, v, late * 1000 / RATE,
                     left * 1000 / RATE);
            }
        }
}

static void on_adma(int core)
{
    if (trans_handler[core])
        trans_handler[core](core, trans_arg[core]);
}

int ssdiop_sceSdInit(int flag)
{
    (void)flag;
    spu2_reset();
    spu2_set_irq_callback(on_irq);
    spu2_set_adma_callback(on_adma);
    spu2_set_keyon_callback(on_keyon);
    memset(effect, 0, sizeof effect);
    /* libsd's sceSdInit mixer defaults: core 0 voices and AutoDMA input into
     * its output, core 1 additionally takes core 0's output (dry) */
    spu2_set_param(0x0880, 0x0ff0);
    spu2_set_param(0x0881, 0x0ffc);
    return 0;
}
void ssdiop_sceSdSetParam(unsigned short e, unsigned short v) { spu2_set_param(e, v); }
unsigned short ssdiop_sceSdGetParam(unsigned short e) { return spu2_get_param(e); }
void ssdiop_sceSdSetSwitch(unsigned short e, unsigned v) { spu2_set_switch(e, v); }
unsigned ssdiop_sceSdGetSwitch(unsigned short e) { return spu2_get_switch(e); }
void ssdiop_sceSdSetAddr(unsigned short e, unsigned v) { spu2_set_addr(e, v); }
unsigned ssdiop_sceSdGetAddr(unsigned short e) { return spu2_get_addr(e); }
void ssdiop_sceSdSetCoreAttr(unsigned short e, unsigned short v) { spu2_set_core_attr(e, v); }
unsigned short ssdiop_sceSdGetCoreAttr(unsigned short e) { return (unsigned short)spu2_get_core_attr(e); }

int ssdiop_sceSdSetEffectAttr(int core, SdEffectAttr *a)
{
    core &= 1;
    int mode = a->mode & 0xff;
    effect[core] = *a;
    effect[core].mode = mode;
    spu2_set_effect(core, mode, a->depth_l, a->depth_r, a->delay, a->feedback);
    if (a->mode & 0x100)
        spu2_clear_effect_area(core, mode);
    SLOG("[ssd] effect core %d mode %d depth %d/%d delay %d feedback %d\n", core, mode, a->depth_l, a->depth_r, a->delay, a->feedback);
    return 0;
}
void ssdiop_sceSdGetEffectAttr(int core, SdEffectAttr *a) { *a = effect[core & 1]; }
int ssdiop_sceSdClearEffectWorkArea(int core, int channel, int mode)
{
    (void)channel;
    spu2_clear_effect_area(core & 1, mode & 0xff);
    return 0;
}

void *ssdiop_sceSdSetTransIntrHandler(int ch, int (*fn)(int, void *), void *arg)
{
    void *old = (void *)trans_handler[ch & 1];
    trans_handler[ch & 1] = fn;
    trans_arg[ch & 1] = arg;
    return old;
}
void *ssdiop_sceSdSetSpu2IntrHandler(int (*fn)(int, void *), void *arg)
{
    void *old = (void *)spu2_handler;
    spu2_handler = fn;
    spu2_handler_arg = arg;
    return old;
}

/* DMA completes at once; its interrupt follows (dma_interrupt). */
int ssdiop_sceSdVoiceTrans(short ch, unsigned short mode, void *iop, unsigned spu, unsigned size)
{
    ch &= 1;
    if ((mode & 3) == 2) /* stop */
        return 0;
    if (mode & 1)
        spu2_dma_read(spu, iop, size);
    else
        spu2_dma_write(spu, iop, size);
    trans_pending[ch] = 1;
    return (int)size;
}
unsigned ssdiop_sceSdVoiceTransStatus(short ch, short flag)
{
    (void)flag;
    (void)ch;
    return 1; /* the data is always already there */
}

int ssdiop_sceSdBlockTrans(short ch, unsigned short mode, void *iop, unsigned size)
{
    ch &= 1;
    if ((mode & 3) == 2) {
        spu2_adma_stop(ch);
        return 0;
    }
    spu2_adma_start(ch, iop, size, (mode & 0x10) != 0);
    return 0;
}
unsigned ssdiop_sceSdBlockTransStatus(short ch, short flag)
{
    (void)flag;
    return spu2_adma_status(ch & 1);
}

/* ---- SIF ------------------------------------------------------------ */
static void *(*rpc_fn)(int, void *, int);
static void *rpc_buf;
static pthread_cond_t rpc_cv = PTHREAD_COND_INITIALIZER;

int ssdiop_sceSifCheckInit(void) { return 1; }
void ssdiop_sceSifInit(void) {}
void ssdiop_sceSifInitRpc(int mode) { (void)mode; }
void ssdiop_sceSifSetRpcQueue(void *q, int tid) { (void)q; (void)tid; }
void ssdiop_sceSifRegisterRpc(void *srv, int id, void *(*fn)(int, void *, int), void *buf,
                              void *cf, void *cb, void *q)
{
    (void)srv; (void)cf; (void)cb; (void)q;
    if (id == 0x900) {
        rpc_fn = fn;
        rpc_buf = buf;
        pthread_cond_broadcast(&rpc_cv);
    }
}
void ssdiop_sceSifRpcLoop(void *q)
{
    (void)q;
    static pthread_cond_t never = PTHREAD_COND_INITIALIZER;
    for (;;) /* requests are served on the EE thread, see xsg_sound_rpc */
        pthread_cond_wait(&never, &L);
}
int ssdiop_sceSifBindRpc(void *client, int id, int mode)
{
    (void)mode;
    ((void **)client)[9] = (void *)(intptr_t)id; /* "server" (offset 36) non-null: bound */
    return 0;
}
int ssdiop_sceSifCheckStatRpc(void *client) { (void)client; return 0; }

/* IOP -> EE: queued for the EE (iop.c), the end callback runs right away
 * (the packet has been copied, as after the real SIF DMA). */
int ssdiop_sceSifCallRpc(void *client, int fno, int mode, void *send, int ssize, void *recv,
                         int rsize, void (*end)(void *), void *ep)
{
    (void)client; (void)mode; (void)recv; (void)rsize;
    SLOG("[ssd] IOP -> EE 0x901 cmd 0x%x (%d bytes)\n", fno, ssize);
    xsg_iop_call_ee(0x901, (unsigned)fno, send, ssize);
    if (end)
        end(ep);
    return 0;
}

/* ---- output: WAV and ALSA ------------------------------------------- */

static void wav_header(void)
{
    unsigned data = (unsigned)(wav_frames * 4);
    unsigned char h[44];
    memcpy(h, "RIFF", 4);
    unsigned v = 36 + data;
    memcpy(h + 4, &v, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    v = 16; memcpy(h + 16, &v, 4);
    unsigned short s = 1; memcpy(h + 20, &s, 2);
    s = 2; memcpy(h + 22, &s, 2);
    v = RATE; memcpy(h + 24, &v, 4);
    v = RATE * 4; memcpy(h + 28, &v, 4);
    s = 4; memcpy(h + 32, &s, 2);
    s = 16; memcpy(h + 34, &s, 2);
    memcpy(h + 36, "data", 4);
    memcpy(h + 40, &data, 4);
    long pos = ftell(wav);
    fseek(wav, 0, SEEK_SET);
    fwrite(h, 1, 44, wav);
    fseek(wav, pos, SEEK_SET);
}

/* ALSA output while the IOP is held back (§4 of STAGE10_SOUND.md, game clock): the
 * device would run dry.  Instead of an xrun (a hard gap and a click), the queue is
 * kept at a floor with "filler": the last output sample decaying to zero
 * (~1 ms time constant), and the next real audio ramps in over 2 ms.  Every
 * time filler is needed the target queue grows by 20 ms (up to 200 ms), so
 * a game that stutters regularly is absorbed by the buffer; it shrinks back
 * by 1 ms a second.  Only the device sees this: XSG_WAV keeps IOP time. */
#define FADE_FRAMES 96
#define ALSA_BUF_MS 250
#define FILL_FLOOR_MS 20
static double target_ms = 60;
static int fade_in, in_gap;
static int16_t last_out[2];
static double fill_level[2];
static unsigned long long filled_frames, fill_events;

static void output_fill(int frames)
{
    static int16_t buf[2 * 2048];
    if (frames > 2048)
        frames = 2048;
    if (!in_gap) {
        fill_level[0] = last_out[0];
        fill_level[1] = last_out[1];
        in_gap = 1;
        fill_events++;
    }
    for (int i = 0; i < frames; i++) {
        fill_level[0] *= 0.98;
        fill_level[1] *= 0.98;
        buf[2 * i] = (int16_t)fill_level[0];
        buf[2 * i + 1] = (int16_t)fill_level[1];
    }

    xsg_alsa_write(pcm, buf, (unsigned)frames);
    filled_frames += frames;
    fade_in = FADE_FRAMES;
}

/* The player's volumes, Q15.  The master one comes last, after the recording. */
static volatile int master_want = 32768, class_gain[4] = {32768, 32768, 32768, 32768}; /* music, effects, voice, movie */
static void mix_gains(int fast)
{
    static volatile int quieter; /* fast-forward crowds the effects of N seconds into one */
    if (fast >= 0)
        quieter = fast;
    /* a movie's sound is a stream like a scene's voices, with its own volume */
    spu2_set_mix_gains(class_gain[0], quieter ? class_gain[1] / 2 : class_gain[1], class_gain[xsg_mpeg_playing() ? 3 : 2]);
}

static void output(int16_t *s, int frames, int deaf)
{
    static int master = 32768;
    int peak[2] = {level_peak[0], level_peak[1]};
    for (int i = 0; i < 2 * frames; i++) {
        const int v = s[i] < 0 ? -s[i] : s[i];
        if (v > peak[i & 1])
            peak[i & 1] = v;
    }
    level_peak[0] = peak[0];
    level_peak[1] = peak[1];
    pthread_mutex_lock(&wav_lock);
    if (wav) {
        static unsigned calls;
        fwrite(s, 4, frames, wav);
        wav_frames += frames;
        if (++calls % 256 == 0) { /* keep the header current (~0.5 s): killed runs stay readable */
            wav_header();
            fflush(wav);
        }
    }
    pthread_mutex_unlock(&wav_lock);
    for (int i = 0; i < frames && (master != 32768 || master_want != 32768); i++) {
        const int d = master_want - master; /* a change takes at most 10 ms */
        master += d > 68 ? 68 : d < -68 ? -68 : d;
        s[2 * i] = (int16_t)(s[2 * i] * master >> 15);
        s[2 * i + 1] = (int16_t)(s[2 * i + 1] * master >> 15);
    }
    if (deaf)
        return;
    if (ring_live) {
        long r = xsg_audio_ring_write(s, (unsigned)frames);
        if (r < frames)
            alsa_dropped += frames - r;
    } else if (pcm) {
        /* after a filled gap the device resumes from silence: ramp in over 2 ms */
        static int16_t ramp_buf[2 * 2048];
        if (fade_in > 0 && frames <= 2048) {
            for (int i = 0; i < frames; i++) {
                int g = fade_in > 0 ? (FADE_FRAMES - fade_in--) : FADE_FRAMES;
                ramp_buf[2 * i] = (int16_t)(s[2 * i] * g / FADE_FRAMES);
                ramp_buf[2 * i + 1] = (int16_t)(s[2 * i + 1] * g / FADE_FRAMES);
            }
            s = ramp_buf;
        }
        in_gap = 0;
        last_out[0] = s[2 * (frames - 1)];
        last_out[1] = s[2 * (frames - 1) + 1];
        long r = xsg_alsa_write(pcm, s, (unsigned)frames);
        if (r == -11)
            alsa_dropped += frames;
        else if (r < 0)
            alsa_dropped += frames;
        else if (r < frames)
            alsa_dropped += frames - r;
    }
}

static void wav_close(void)
{
    pthread_mutex_lock(&wav_lock);
    if (wav) {
        wav_header();
        fclose(wav);
        wav = NULL;
    }
    pthread_mutex_unlock(&wav_lock);
}

/* ---- the IOP clock -------------------------------------------------- */
static double tempo = 1; /* the driver's timer against real time (turbo_sound): sequences faster, at their pitch */
static void render(int frames, int16_t *out)
{
    const double per = CLK_PER_SAMPLE * tempo;
    while (frames > 0) {
        int n = frames;
        if (T.running && T.handler) {
            long long until = (long long)ceil(T.remaining / per);
            if (until < 1)
                until = 1;
            if (until < n)
                n = (int)until;
        }
        spu2_render(out, n);
        xsg_mods_music_mix(out, n, class_gain[0]);
        out += 2 * n;
        frames -= n;
        if (T.running && T.handler) {
            T.remaining -= (long long)(n * per + 0.5);
            if (T.remaining <= 0) {
                unsigned next = T.handler(T.arg);
                T.count++;
                if (next)
                    T.interval = next;
                if (!next)
                    T.running = 0;
                T.remaining += T.interval;
                if (T.remaining <= 0)
                    T.remaining = T.interval;
            }
        }
    }
}

#define CHUNK 2048
/* The stream's part of the next `frames` samples; queued: what is heard before them (-1: no device). */
static void stream_mix(int frames, long queued)
{
    static int16_t src[CHUNK][4];
    static unsigned long long told;
    double pace, want = stream_sync_at(), speed = 1;
    int quick, quiet = stopped || paused ? STREAM_HOLD : STREAM_HEARD;
    if (!spu2_stream_on())
        return;
    const double game = game_time(&pace, &quick) - st.start + st.lead;   /* (the IRQs' holds keep the PS2's time) */
    if (sound_clock == CLOCK_AUTO) {
        speed = pace;
        static int skim_off; /* (back at 12x, so that it does not flicker) */
        if (!quiet && quick && turbo_sound != TURBO_NEVER)
            quiet = (skim_off = pace > (skim_off ? 12 : SKIM_MAX)) ? STREAM_FOLLOW : STREAM_FAST;
        else if (!quiet && quick && pace > FOLLOW_PACE)
            quiet = STREAM_FOLLOW;
        /* heard after the device's lag, so that much further on; silent, it is kept at the picture for when it slows down */
        want = game + (queued < 0 ? 0 : queued + DEVICE_LAG - PICTURE_LAG + RATE * xsg_eg_earlier() / 1000) *
                          (quiet == STREAM_FOLLOW && turbo_sound != TURBO_NEVER ? 1 : pace);
    }
    if (log_on && rendered - told >= RATE / 40) {
        const stream_sync_stats_t *s = stream_sync_stats();
        told = rendered;
        xsg_logf("[snd] sync t=%.4f f=%u game=%.1f want=%.1f at=%.1f pace=%.2f quiet=%d silent=%d splices=%u repeated=%.0f left_out=%.0f\n",
                 snd_time(), xsg_frame, game * 1000 / RATE, want * 1000 / RATE, stream_sync_at() * 1000 / RATE, pace, quiet,
                 s->silent, s->splices, s->repeated, s->left_out);
    }
    stream_sync_render(src, frames, want, speed, quiet);
    if (begin_owed) { /* what was read belongs to the stream that ended */
        begin_owed = 0;
        stream_begin();
        return;
    }
    spu2_stream_feed(src);
}

/* [debug] sound_nap: a sound thread late at every turn, as on a busy PC, so that what that does to
 * the stream can be seen at once (.work/tools/middle/stream_l1.sh) */
static long nap_more;

static void *audio_thread(void *p)
{
    (void)p;
    static int16_t buf[2 * CHUNK];
#ifdef _WIN32
    /* the mix has 40 ms to be late: on a busy PC that takes a turn before the game's own threads */
    __declspec(dllimport) void *__stdcall GetCurrentThread(void);
    __declspec(dllimport) int __stdcall SetThreadPriority(void *, int);
    SetThreadPriority(GetCurrentThread(), 2 /* THREAD_PRIORITY_HIGHEST */);
#endif
    double last = seconds(), taken = last, told = last;
    double budget = 0; /* no device: frames real time allows and that are not rendered yet */
    long expect = 0;   /* in the ring, if the device took nothing since */
    unsigned frame0 = xsg_frame;
    int was_quick = 0;
    for (;;) {
        /* The queue holds 40 ms; a turn every 5 is plenty.  A stream under fast-forward has to be
         * read more often than that, and with everything stopped there is nothing to do. */
        const long ns = (stopped == 2 ? 20000000 : was_quick && spu2_stream_on() ? 2000000 : 5000000) + nap_more;
        const struct timespec nap = {ns / 1000000000, ns % 1000000000};
        nanosleep(&nap, NULL);
        const double now = seconds();
        budget += (now - last) * RATE;
        if (budget > RATE / 10)
            budget = RATE / 10;
        last = now;
        /* Real time is the device's clock: render what tops its queue up to the target
         * (xsg-gpu's ring: SDL pulls it at the device's pace; ALSA: 60 ms, more after
         * gaps, see output_fill), so the two clocks stay locked without a drift nudge.
         * With no device, or one that takes nothing (none could be opened, it was unplugged),
         * count wall time: the game waits for sounds to end. */
        int frames, deaf = 0;
        long queued = -1;
        if (use_ring && !ring_live) {
            ring_live = xsg_audio_ring_open(RATE);
            taken = now;
        }
        if (ring_live) {
            queued = xsg_audio_ring_queued();
            if (queued < expect || queued == 0)
                taken = now;
            deaf = now - taken > 0.25;
        }
        if (ring_live && !deaf) {
            frames = (int)(RATE * ring_target_ms / 1000 - queued);
            budget = 0;
        } else if (pcm) {
            long avail = xsg_alsa_avail(pcm);
            if (avail < 0)
                alsa_underruns++; /* xrun: the next write recovers */
            queued = avail >= 0 ? (long)(RATE * ALSA_BUF_MS / 1000) - avail : 0;
            frames = (int)(RATE * target_ms / 1000 - queued);
            if (target_ms > 60)
                target_ms -= 0.005; /* 1 ms a second */
        } else {
            frames = (int)budget;
        }
        int gated = stopped == 2;
        /* sound_clock = game: the IOP must not run ahead of the EE's vblanks (800 samples
         * each, 8 vblanks of slack: a renderer hitch shorter than ~130 ms does not gap the
         * music).  When the game runs slow, so does all the sound, at the right pitch. */
        if (sound_clock == CLOCK_GAME) {
            long long allow = (long long)(xsg_frame - frame0 + 8) * (RATE / 60) - (long long)rendered;
            if (allow < frames) {
                frames = (int)allow;
                gated = 1;
            }
        }
        if (frames < 0 || stopped == 2)
            frames = 0;
        if (frames > CHUNK)
            frames = CHUNK;
        int quick;
        double pace;
        game_time(&pace, &quick);
        quick = quick && !xsg_fight_fast();     /* game.battle_speed: its effects stay as they are */
        const int scene = spu2_stream_on() || xsg_mpeg_playing();
        tempo = quick && (turbo_sound == TURBO_ALWAYS || (turbo_sound == TURBO_SCENES && scene)) ? fmin(fmax(pace, 1), TEMPO_MAX) : 1;
        static int was_movie;
        if (xsg_mpeg_playing() != was_movie) { /* the movie's volume, or the voices' */
            was_movie = !was_movie;
            mix_gains(-1);
        }
        pthread_mutex_lock(&L);
        dma_interrupt(0);
        dma_interrupt(1);
        if (quick != was_quick) {
            if (!quick)
                drop_late_effects();
            was_quick = quick;
            mix_gains(quick);
            SLOG("[snd] the game runs %s, t=%.3f f=%u pace %.2f tempo %.2f\n", quick ? "fast" : "at its pace again", snd_time(), xsg_frame, pace, tempo);
        }
        if (frames) {
            stream_mix(frames, deaf ? -1 : queued);
            render(frames, buf);
            spu2_stream_feed(NULL);
            if (log_on)
                snd_log_voices();
        }
        pthread_mutex_unlock(&L);
        if (gated)
            clock_waits++;
        if (deaf || (!ring_live && !pcm))
            budget -= frames;
        rendered += frames;
        if (frames)
            output(buf, frames, deaf);
        expect = queued + (deaf ? 0 : frames);
        /* the IOP is behind real time and the device is about to run dry */
        if (pcm && !ring_live && gated && queued >= 0 && queued + frames < RATE * FILL_FLOOR_MS / 1000) {
            output_fill(RATE * FILL_FLOOR_MS / 1000 - (int)(queued + frames));
            target_ms = target_ms + 20 > 200 ? 200 : target_ms + 20;
        }
        if (log_on && now - told >= 5) {
            const stream_sync_stats_t *s = stream_sync_stats();
            told = now;
            xsg_logf("[sound] %.1f s rendered, %d voices active, %u keyons, timer ticks %llu, "
                     "stream: %u data blocks, %u IRQs, %u starved refills, %u held, %u splices, silent %u times; clock waits %llu; "
                     "dropped %llu frames, ALSA %llu underruns, gap fill %llu frames in %llu gaps (target %.0f ms)\n",
                     rendered / (double)RATE, spu2_active_voices(), spu2_keyons(), T.count,
                     stream_blocks, st.irqs, st.starved, st.holds, s->splices, s->silences,
                     clock_waits, alsa_dropped, alsa_underruns, filled_frames, fill_events, target_ms);
            if (log_on >= 2) { /* XSG_SOUND_LOG=2: every voice that is on */
                pthread_mutex_lock(&L);
                for (int c = 0; c < 2; c++)
                    for (int v = 0; v < 24; v++) {
                        spu2_voice_info_t vi;
                        if (spu2_voice_info(c, v, &vi))
                            xsg_logf("[sound]   c%d v%02d ph %d env %04x pitch %04x adsr %04x/%04x vol %6d/%6d "
                                     "ssa %06x lsa %06x nax %06x%s%s%s\n",
                                     c, v, vi.phase, vi.env, vi.pitch, vi.adsr1, vi.adsr2, vi.vol_l, vi.vol_r,
                                     vi.ssa, vi.lsa, vi.nax, vi.noise ? " NOISE" : "", vi.pmod ? " PMOD" : "",
                                     vi.wet ? " wet" : "");
                    }
                pthread_mutex_unlock(&L);
            }
        }
    }
    return NULL;
}

/* ---- entry points (iop.c) ------------------------------------------- */
/* In-game menu (kernel.c, per vblank when changed): audio on/off and the
 * master / music / effects / voice / movie volumes in percent. */
void xsg_sound_set_volume(int on, const int vol[5])
{
    int q[5];
    for (int i = 0; i < 5; i++) {
        int v = vol[i] < 0 ? 0 : vol[i] > 100 ? 100 : vol[i];
        /* a perceptual curve: percent squared (50 % = -12 dB) */
        q[i] = v * v * 32768 / 10000;
    }
    if (!on)
        q[0] = 0;
    master_want = q[0];
    for (int i = 0; i < 4; i++)
        class_gain[i] = q[i + 1];
    mix_gains(-1);
    xsg_logf("[settings] audio %s, volume master %d music %d effects %d voice %d movie %d (Q15 %d/%d/%d/%d/%d)\n",
             on ? "on" : "muted", vol[0], vol[1], vol[2], vol[3], vol[4], q[0], q[1], q[2], q[3], q[4]);
}

int xsg_sound_enabled(void)
{
    const char *e = xsg_cfg("audio.sound_driver");
    return !(e && atoi(e) == 0);
}

/* The EE waits for sound memory to be written (iop.c xsg_iop_yield).  The data is there: its
 * interrupt comes now, not with the audio thread's next turn (a field's sounds are 17 DMAs). */
int xsg_sound_dma_done(void)
{
    if (!started)
        return 0;
    pthread_mutex_lock(&L);
    const int any = dma_interrupt(0) | dma_interrupt(1);
    pthread_mutex_unlock(&L);
    return any;
}

/* sceSifLoadModule("...RSSD.IRX"): run the module's start(), then the IOP clock */
void xsg_sound_start(void)
{
    if (started || !xsg_sound_enabled())
        return;
    started = 1;
    const char *e = xsg_cfg("debug.sound_log");
    log_on = e ? atoi(e) : 0;
    snd_log_init(log_on);
    trace_dir = xsg_cfg("debug.spu_trace");
    const char *nm = xsg_cfg("debug.sound_nap");
    nap_more = nm ? atol(nm) * 1000000 : 0;
    const char *ck = xsg_cfg("debug.sound_clock");
    sound_clock = ck && !strcmp(ck, "game") ? CLOCK_GAME : ck && !strcmp(ck, "real") ? CLOCK_REAL : CLOCK_AUTO;
    const char *w = xsg_cfg("debug.wav");
    if (w && *w) {
        wav = fopen(w, "wb");
        if (wav) {
            wav_header();
            atexit(wav_close);
            xsg_logf("[sound] recording the mix to %s (48 kHz stereo s16)\n", w);
        }
    }
    {
        const char *gs = xsg_cfg("renderer.gs"), *en = xsg_cfg("audio.enabled");
        const int enabled = !(en && atoi(en) == 0);
        use_ring = enabled && gs && (!strcmp(gs, "gpu") || !strcmp(gs, "both"));
    }
    if (!use_ring)
        pcm = xsg_alsa_open(RATE, ALSA_BUF_MS * 1000);
    xsg_logf("[sound] starting the IOP sound driver (output: %s)\n", use_ring ? "xsg-gpu" : pcm ? "ALSA" : "none");
    pthread_mutex_lock(&L);
    ssdiop_sceSdInit(0);
    ssdiop_start();
    xsg_logf("[sound] driver threads started; waiting for its RPC server\n");
    while (!rpc_fn)
        pthread_cond_wait(&rpc_cv, &L);
    pthread_mutex_unlock(&L);
    pthread_t t;
    pthread_create(&t, NULL, audio_thread, NULL);
    pthread_detach(t);
    xsg_logf("[sound] IOP sound driver (src/audio) running on the software SPU2\n");
}

/* EE -> IOP server 0x900 */
int xsg_sound_rpc(unsigned fno, const void *send, int ssize, void *recv, int rsize)
{
    if (!started)
        return -1;
    if (fno == 0xb5)
        stream_blocks++;
    pthread_mutex_lock(&L);
    if (fno == 0xb3)
        play_time = game_passed();
    if (ssize > 0x10020)
        ssize = 0x10020;
    if (send && ssize > 0)
        memcpy(rpc_buf, send, ssize);
    void *r = rpc_buf;
    if (!log_on) {
        r = rpc_fn((int)fno, rpc_buf, ssize);
    } else if (fno == 4) { /* a frame's effects, as RssdSifRpcServer runs them */
        const int n = ((const int *)rpc_buf)[5];
        for (int i = 1; i <= n && 32 * (i + 1) <= ssize; i++)
            snd_log_exec((char *)rpc_buf + 32 * i, " batch");
    } else {
        snd_log_exec(rpc_buf, "");
    }
    if (recv && rsize > 0 && r)
        memcpy(recv, r, rsize);
    pthread_mutex_unlock(&L);
    return 0;
}
