/*
 * The sound driver's own state, as iop_sound.c and iop_sound_log.c look at it (never write
 * it).  Layouts of src/audio: SsdVagWork (ssd_vag.c), RssdIopStreamWork (rssdstrm.c),
 * SsdEffectTrack / SsdEffectSequence (ssd_sec.c), SsdVoice / SsdChannel (ssd_chan.c).
 */
#ifndef XSG_IOP_SOUND_VIEW_H
#define XSG_IOP_SOUND_VIEW_H

#include <stdint.h>

typedef struct {
    unsigned char flags, status, buffer_selector, dma_channel, mode;
    signed char channel_count, dma_channel_index;
    unsigned char process_state[4];
    int master_volume[4];
    unsigned char transfer_state[4];
    void *buffers[2];
    int buffer_bytes, half_buffer_bytes, transfer_stride;
    void *callback, *callback_arg, *transfer_source;
    unsigned char total_blocks, half_blocks, completed_blocks, buffer_index;
} SsdVagWorkView;
typedef struct { signed char capacity; unsigned char count; } RssdRingView;
typedef struct {
    short format;
    unsigned char active, drain_count;
    int chunk_size;
    RssdRingView *ring;
} RssdChannelView;
typedef struct {
    short initialized;
    unsigned char mode, channel_count;
    int chunk_size;
    RssdChannelView pcm, vag[4];
} RssdStreamView;

typedef struct SsdChannelView SsdChannelView;
typedef struct {
    unsigned char index, core, voice, state, other[0xf4];
    void *next;
    SsdChannelView *channel; /* the note's owner: an effect's track, a piece of music's part */
} SsdVoiceView;
typedef struct {
    short flags;             /* 0x8000: playing */
    unsigned short effects;
    unsigned char index, channel_index, voice_index, other_007, priority, loop_depth;
    unsigned short bank_id;
    unsigned effect_id;      /* bank << 16 | number */
    int mode;                /* the caller's "source": which of several same sounds */
    unsigned timestamp;
    unsigned char *begin, *stream, *jump;
    SsdChannelView *channel;
    unsigned char other_028[0x18];
    int velocity;            /* 16.16; an effect's own volume to begin with */
    unsigned char other_044[0x6c];
} SsdTrackView;
typedef struct {
    unsigned magic;          /* 'sseq' */
    void *next, *data;
    SsdTrackView *tracks;    /* track n plays on voice n */
    void *label_chunk, *device, *metadata;
    int file_id;
    short flags, active_tracks;
    unsigned short bank_id;
    unsigned char track_count;
} SsdSequenceView;
typedef struct {
    unsigned flags;
    signed char function_error, warning, sequence_error, other_007;
    int error_detail;
    unsigned char other_00c[0x158 - 0xc];
    unsigned ticks;
    unsigned char other_15c[0x10];
    SsdSequenceView *effect_sequence;
    unsigned char other_170[0x26c - 0x170];
    SsdVoiceView voices[48];
} SsdWorkView;

#define SSD_SEQ_MAGIC 0x71657373u
#define SSD_EFFECT_TRACKS 44

_Static_assert(sizeof(void *) != 4 || __builtin_offsetof(SsdVagWorkView, completed_blocks) == 66, "SsdVagWork");
_Static_assert(sizeof(void *) != 4 || __builtin_offsetof(RssdStreamView, vag) == 20, "RssdIopStreamWork");
_Static_assert(sizeof(void *) != 4 || sizeof(SsdVoiceView) == 0x100, "SsdVoice");
_Static_assert(sizeof(void *) != 4 || sizeof(SsdTrackView) == 0xb0, "SsdEffectTrack");
_Static_assert(sizeof(void *) != 4 || __builtin_offsetof(SsdWorkView, effect_sequence) == 0x16c, "SsdWork");

extern SsdVagWorkView ssdiop_SsdVagStrWork;
extern RssdStreamView ssdiop_RssdStrWork;
extern SsdWorkView ssdiop_SsdWork;

/* The effect track a voice (0..47) sounds for; NULL: music, a stream, nothing. */
static inline SsdTrackView *ssd_voice_track(int n)
{
    const SsdSequenceView *q = ssdiop_SsdWork.effect_sequence;
    if (n >= SSD_EFFECT_TRACKS || !q || q->magic != SSD_SEQ_MAGIC || q->track_count != SSD_EFFECT_TRACKS)
        return 0;
    return ssdiop_SsdWork.voices[n].channel == q->tracks[n].channel ? &q->tracks[n] : 0;
}

/* iop_sound_log.c: [debug] sound_log */
void snd_log_init(int level);
void snd_log_exec(void *packet, const char *how); /* runs one command and tells what came of it */
void snd_log_keyon(int core, int voice, uint32_t ssa, uint16_t pitch);
void snd_log_voices(void);                        /* after every stretch of the mix */
/* iop_sound.c: seconds of sound rendered so far */
double snd_time(void);

#endif
