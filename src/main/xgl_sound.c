#include "common.h"
#include "shared.h"
#include "main/xgl_2.h"

/* used before their definitions below; declared so the use and the
 * definition agree (clang rejects the implicit int declaration) */
void xglSoundEffectStopID();

/*
 * Returns the SPU-DMA busy bit of RssdWork; a nonzero wait first spins until
 * it clears (main:0x002409b0).  Same prototype as src/ov01/snd.h.
 */
extern int SsdSpuDmaCompleted(int wait);
extern void xglSoundSequenceNormal3(int channel, int volume, int time);
extern void xglSoundSequenceFadeOut2(int channel, int time);
extern void xglSoundSequenceStop2(int channel);
void xglMakeSePacket(short command, ...);
void SsdPlayEffectParam(int effect_id, int source_id, int volume, int pan);

void xglSoundWaitDma(void)
{
    SsdSpuDmaCompleted(0);
}

struct SoundWork;
extern struct SoundWork SoundWork;
int SsdGetResultValue(int *value);
void SsdStopEffectFileID(int file_id);
void SsdStopSequence(int sequence);
void SsdDisposeWaveBank(int wave_bank);
extern int SsdAddWaveData(void *data, int size, int wave);

int xglSoundSendSwd(void *swd, int bank)
{
    int result;
    unsigned short *e;

    if (bank < 0) {
        e = (unsigned short *)((char *)&SoundWork - 4 - (bank << 2));
        if (e[1] != 0xFFFF) {
            SsdStopSequence(e[1]);
            do {
            } while (SsdGetResultValue(&result) < 0);
        }
    } else {
        e = (unsigned short *)((char *)&SoundWork + 0x20 + (bank << 2));
        if (e[1] != 0xFFFF) {
            SsdStopEffectFileID(e[1]);
            do {
            } while (SsdGetResultValue(&result) < 0);
        }
    }
    if (e[0] != 0xFFFF) {
        SsdDisposeWaveBank(e[0]);
        do {
        } while (SsdGetResultValue(&result) < 0);
    }
    result = 0xFFFF;
    if (swd != 0) {
        SsdAddWaveData(swd, 0, 0);
        do {
        } while (SsdGetResultValue(&result) < 0);
        if (result < 0) {
            result = 0xFFFF;
        }
    }
    e[0] = result;
    return 0;   /* ov01's battle voices log it and look at the SPU's memory when it is below 0: the PS2 left the last
                   SsdGetResultValue's (at least 0) */
}

int SsdAddSequenceData(void *smd);
void SsdDisposeSequence(int sequence);
void xsg_music_heard(const void *smd); /* the PC port's music player (port/runtime/pcmenu/pm_music.c) */
void xsg_inspect_sound(int music, int bank, const void *data, int handle); /* its inspector (port/runtime/inspect.cpp) */
void xsg_mods_music_sent(const void *smd); /* a mod's WAV of the piece (port/runtime/mods_sound.c) */

int xglSoundSendSmd2(void *smd, int bank)
{
    int result;
    unsigned short *e = (unsigned short *)((char *)&SoundWork + (bank << 2));

    if (e[1] != 0xFFFF) {
        SsdStopSequence(e[1]);
        do {
        } while (SsdGetResultValue(&result) < 0);
        SsdDisposeSequence(e[1]);
        do {
        } while (SsdGetResultValue(&result) < 0);
    }
    result = 0xFFFF;
    if (smd != 0) {
        xsg_mods_music_sent(smd);
        SsdAddSequenceData(smd);
        do {
        } while (SsdGetResultValue(&result) < 0);
        if (result < 0) {
            result = 0xFFFF;
        } else {
            xsg_music_heard(smd);
        }
    }
    e[1] = result;
    xsg_inspect_sound(1, bank, smd, result);
}

int xglSoundSendSmd2(void *smd, int bank);

void xglSoundSendSmd(void *smd)
{
    xglSoundSendSmd2(smd, 0);
}

/*
 * SoundWork (main:0x004a8140), ELF symbol size 0x8a4:
 * - +0x000..0x01f: 8 per-channel entries of 4 bytes; the high halfword of
 *   each entry is the active RSSD sequence handle, read at absolute offset
 *   2 + channel * 4 (xglSoundSequenceNormal3 main:0x00226198,
 *   xglSoundSequenceStop2 main:0x00226298); the low halfword of each entry
 *   is not read by either function.
 * - +0x020..0x09f: 32 per-bank entries of 4 bytes; the low halfword of each
 *   entry is the active direct-play effect handle, read at absolute offset
 *   0x20 + bank * 4 (xglSoundEffectStopDirect main:0x00226720), and the
 *   high halfword is the active file-ID effect handle, read at absolute
 *   offset 0x22 + bank * 4 (xglSoundEffectStopBank main:0x00226770);
 *   0x20 + 32 * 4 == 0xa0, the next field's offset.
 * - +0x0a0: the number of SE packets queued in packet_buffer.
 * - +0x0a4..0x8a3: the queued SE packets, 0x800 bytes (xglSendSePacket
 *   main:0x00227000 passes its address to SsdSendFuncPacket and clears it
 *   with memset); 0xa4 + 0x800 == 0x8a4, the full symbol size.
 */
typedef struct SoundChannelEntry {
    unsigned short _unmodeled_00;
    unsigned short sequence;
} SoundChannelEntry;

typedef struct SoundEffectBankEntry {
    unsigned short handle;
    unsigned short file_handle;
} SoundEffectBankEntry;

struct SoundWork {
    SoundChannelEntry channels[8];
    SoundEffectBankEntry effect_banks[32];
    int packet_count;
    unsigned char packet_buffer[0x800];
};

int SsdGetResultValue(int *value);

void SsdStopEffectFileID(int file_id);

int SsdAddEffectData(void *sed);
void SsdDisposeEffectData(int effect_bank);

int xglSoundSendSed(void *sed, int bank)
{
    int result;
    SoundEffectBankEntry *entry = &SoundWork.effect_banks[bank];

    if (entry->file_handle != 0xFFFF) {
        SsdStopEffectFileID(entry->file_handle);
        while (SsdGetResultValue(&result) < 0);
        SsdDisposeEffectData(entry->file_handle);
        while (SsdGetResultValue(&result) < 0);
    }
    result = 0xFFFF;
    if (sed == 0) goto end;
    SsdAddEffectData(sed);
    while (SsdGetResultValue(&result) < 0);
    if (result >= 0) goto end;
    result = 0xFFFF;
end:
    entry->file_handle = result;
    xsg_inspect_sound(0, bank, sed, result);
    return 0;   /* as xglSoundSendSwd */
}

extern const char SoundDataPath[];
extern const unsigned char ext_0[5];

int xglSoundLoadSwd(const char *file_name, void *buffer)
{
    char path[256];
    char *destination = path;
    const char *source = SoundDataPath;

    while (*source != '\0') {
        *destination = *source;
        destination++;
        source++;
    }
    source = file_name;
    while (*source != '\0') {
        *destination = *source;
        destination++;
        source++;
    }
    source = (const char *) ext_0;
    for (;;) {
        *destination = (unsigned char) *source;
        if (((int) (signed char) *destination << 24) == 0) {
            break;
        }
        source++;
        destination++;
    }
    return xglCdReadFile(path, buffer, 0, 0);
}

extern int xglSoundSendSwd(void *swd, int bank);
int xglSoundSendSed(void *sed, int bank);

void xglSoundSendEffect(void *swd, void *sed, int bank)
{
    xglSoundSendSwd(swd, bank);
    do {

    } while (SsdSpuDmaCompleted(0) != 0);
    xglSoundSendSed(sed, bank);
}

extern const char SoundEffectPath[5];
extern const unsigned char ext_1[5];

void xglSoundLoadEffect(const char *name, void *address, int bank)
{
    char path[256];
    char *destination;
    const char *source;
    char *dst;
    const char *src;
    char c;

    if (name == 0 || address == 0) {
        xglSoundSendSwd(0, bank);
        xglSoundSendSed(0, bank);
        return;
    }
    destination = path;
    src = SoundEffectPath;
    while (*src != '\0') {
        *destination = *src;
        destination++;
        src++;
    }
    *destination = (unsigned char) *name;
    src = name;
    while (((int) (signed char) *destination << 24) != 0) {
        src++;
        destination++;
        *destination = (unsigned char) *src;
    }
    if (xglSoundLoadSwd(path, address) > 0) {
        xglSoundSendSwd(address, bank);
        do {
        } while (SsdSpuDmaCompleted(0) != 0);
    }
    dst = path;
    source = SoundDataPath;
    while (*source != '\0') {
        *dst = *source;
        dst++;
        source++;
    }
    source = SoundEffectPath;
    while (*source != '\0') {
        *dst = *source;
        dst++;
        source++;
    }
    source = name;
    while (*source != '\0') {
        *dst = *source;
        dst++;
        source++;
    }
    source = (const char *) ext_1;
    for (;;) {
        *dst = (unsigned char) *source;
        if (((int) (signed char) *dst << 24) == 0) {
            break;
        }
        source++;
        dst++;
    }
    if (xglCdReadFile(path, address, 0, 0) > 0) {
        xglSoundSendSed(address, bank);
    }
}

extern const char SoundSequencePath[5];
extern const unsigned char ext_2_004DC350[5];
void xglSoundSequenceNormal2(int channel, int volume);

void xglSoundLoadRequestSmd(const char *name, void *address)
{
    char path[256];
    char *destination;
    const char *source;
    char *dst;
    const char *src;

    if (name == 0 || address == 0) {
        xglSoundSendSwd(0, -1);
        xglSoundSendSmd2(0, 0);
        return;
    }
    destination = path;
    src = SoundSequencePath;
    while (*src != '\0') {
        *destination = *src;
        destination++;
        src++;
    }
    *destination = (unsigned char) *name;
    src = name;
    while (((int) (signed char) *destination << 24) != 0) {
        src++;
        destination++;
        *destination = (unsigned char) *src;
    }
    if (xglSoundLoadSwd(path, address) > 0) {
        xglSoundSendSwd(address, -1);
        do {
        } while (SsdSpuDmaCompleted(0) != 0);
    }
    dst = path;
    source = SoundDataPath;
    while (*source != '\0') {
        *dst = *source;
        dst++;
        source++;
    }
    source = SoundSequencePath;
    while (*source != '\0') {
        *dst = *source;
        dst++;
        source++;
    }
    source = name;
    while (*source != '\0') {
        *dst = *source;
        dst++;
        source++;
    }
    source = (const char *) ext_2_004DC350;
    for (;;) {
        *dst = (unsigned char) *source;
        if (((int) (signed char) *dst << 24) == 0) {
            break;
        }
        source++;
        dst++;
    }
    if (xglCdReadFile(path, address, 0, 0) > 0) {
        xglSoundSendSmd2(address, 0);
    }
    xglSoundSequenceNormal2(0, 0x7F);
}

extern struct SoundWork SoundWork;

void SsdStartSequence(int sequence, int start, int loop);
void xglSoundSequenceNormal3(int channel, int volume, int time)
{
    int result;

    SsdStartSequence(SoundWork.channels[channel].sequence,
                      (volume < 0x80) ? volume : 0x7F,
                      (int) (((unsigned int) time >> 31) + time) >> 1);
    do {

    } while (SsdGetResultValue(&result) < 0);
}

void xglSoundSequenceNormal2(int channel, int volume)
{
    xglSoundSequenceNormal3(channel, volume, 0);
}

void xglSoundSequenceNormal(int volume)
{
    xglSoundSequenceNormal3(0, volume, 0);
}

void SsdPauseSequence(int sequence, int time);

void xglSoundSequenceFadeOut2(int channel, int time)
{
    int result;
    unsigned short handle;

    handle = SoundWork.channels[channel].sequence;
    result = handle;
    if (handle != 0xFFFF) {
        SsdPauseSequence(handle, (int) (time + ((unsigned int) time >> 31)) >> 1);
        do {

        } while (SsdGetResultValue(&result) < 0);
    }
}

void xglSoundSequenceFadeOut(int time)
{
    xglSoundSequenceFadeOut2(0, time);
}

void SsdStopSequence(int sequence);

void xglSoundSequenceStop2(int channel)
{
    int result;
    unsigned short handle;

    handle = SoundWork.channels[channel].sequence;
    result = handle;
    if (handle != 0xFFFF) {
        SsdStopSequence(handle);
        do {

        } while (SsdGetResultValue(&result) < 0);
    }
}

void xglSoundSequenceStop(void)
{
    xglSoundSequenceStop2(0);
}

void SsdPlayEffectNormal(int effect_id, int source_id);

void xglSoundEffectNormalDirect(int effect_id)
{
    unsigned short handle = SoundWork.effect_banks[effect_id >> 16].handle;
    int source_id;

    if (handle == 0xFFFF) {
        return;
    }

    source_id = 0;
    if (effect_id > 0 && (effect_id < 4 || effect_id == 5)) {
        source_id = xglSRand() & 0x7FFF;
    }

    SsdPlayEffectNormal(((unsigned int) handle << 16)
                            + (effect_id & 0xFFFF),
                        source_id);
}

void xglSoundEffectNormalID(int soundEffectId, int pitch)
{
    int bank = soundEffectId >> 16;
    unsigned short handle = SoundWork.effect_banks[bank].handle;

    if (handle == 0xFFFF) {
        return;
    }

    if ((pitch == 0) && (soundEffectId > 0)
     && ((soundEffectId < 4) || (soundEffectId == 5))) {
        pitch = xglSRand() & 0x7FFF;
    }

    xglMakeSePacket(112,
                    ((int) handle << 16) + (soundEffectId & 0xFFFF),
                    pitch);
}

void xglSoundEffectParamDirect(int soundEffectId, int volume, int pan)
{
    int bank = soundEffectId >> 16;
    unsigned short handle = SoundWork.effect_banks[bank].handle;

    if (handle != 0xFFFF) {
        int effect_id = (int) ((unsigned int) handle << 16)
                      + (soundEffectId & 0xFFFF);
        int clamped_volume = volume < 0x80 ? volume : 0x7F;

        SsdPlayEffectParam(effect_id, clamped_volume, pan, 0);
    }
}

void xglSoundEffectParamID(int soundEffectId, int volume, int pan, int pitch)
{
    int bank = soundEffectId >> 16;
    unsigned short handle = SoundWork.effect_banks[bank].handle;

    if (handle != 0xFFFF) {
        int effect_id = (int) ((unsigned int) handle << 16)
                      + (soundEffectId & 0xFFFF);
        int clamped_volume = volume < 0x80 ? volume : 0x7F;

        xglMakeSePacket(113, effect_id, clamped_volume, pan, pitch);
    }
}

extern void *GameLoopState[];
extern int F2I(float value);
extern float atan2f(float y, float x);
extern float sqrtf(float x);

void xglSoundEffectPosID(int soundEffectId, float *pos, int direct, int pitch)
{
    float d[3];
    float dist;
    float ang;
    int pan;
    int volume;

    d[0] = pos[0] - ((float *)GameLoopState[1])[4];
    d[1] = pos[1] - ((float *)GameLoopState[1])[5];
    d[2] = pos[2] - ((float *)GameLoopState[1])[6];
    dist = __builtin_sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (dist > 6.0f) {
        xglSoundEffectStopID(soundEffectId, pitch);
        return;
    }
    dist = (dist * dist) / 13.0f;
    if (dist < 1.0f) {
        dist = 1.0f;
    }
    ang = atan2f(d[0], d[2]);
    ang += 1.5707964f;
    while (ang > 3.14159265f) {
        ang -= 6.2831853f;
    }
    if (ang < 0.0f) {
        ang = -ang;
    }
    pan = F2I((ang * 127.0f) / 3.14159265f);
    volume = 0x319C / F2I(dist * 100.0f);
    if (direct == 0) {
        xglSoundEffectParamID(soundEffectId, volume, pan, pitch);
    } else {
        xglMakeSePacket(0x7C, ((int)SoundWork.effect_banks[soundEffectId >> 16].handle << 16) + (soundEffectId & 0xFFFF), volume, pan, pitch);
    }
}

void SsdStopEffect(int effect_id, int source_id);

void xglSoundEffectStopDirect(int soundEffectId)
{
    int bank = soundEffectId >> 16;
    unsigned short handle = SoundWork.effect_banks[bank].handle;
    int source = soundEffectId & 0xFFFF;

    if (handle != 0xFFFF) {
        SsdStopEffect((handle << 16) + source, 0);
    }
}

void xglSoundEffectStopBank(int bank)
{
    unsigned short handle = SoundWork.effect_banks[bank].file_handle;

    if (handle != 0xFFFF) {
        SsdStopEffectFileID(handle);
    }
}

void xglMakeSePacket(short command, ...);

void xglSoundEffectStopID(int soundEffectId, int source)
{
    int bank = soundEffectId >> 16;
    unsigned short handle = SoundWork.effect_banks[bank].handle;

    if (handle != 0xFFFF) {
        xglMakeSePacket(121,
                        ((int) handle << 16) + (soundEffectId & 0xFFFF),
                        source);
    }
}

/*
 * xglSoundEffectCheckID below is the only caller of SsdCheckPlayEffect in
 * this TU and loads a single combined (handle << 16) + source value into
 * $a0 before the call, leaving $a1 untouched; declared here with the one
 * argument this call site sets.
 */
#ifdef PORT_HOST
int SsdCheckPlayEffect(int effect_id, int source_id);
#else
int SsdCheckPlayEffect(int effect_id);
#endif
int SsdCheckPlayEffectAll(void);

#ifdef PORT_HOST
/* PS2: one declared param; callers pass a second (source) in $a1, which
 * reaches SsdCheckPlayEffect untouched */
int xglSoundEffectCheckID(int soundEffectId, int source)
#else
int xglSoundEffectCheckID(int soundEffectId)
#endif
{
    int result;
    int bank;
    unsigned short handle;

    result = 0;
    if (soundEffectId < 0) {
        result = SsdCheckPlayEffectAll();
    } else {
        bank = soundEffectId >> 16;
        handle = SoundWork.effect_banks[bank].handle;
        if (handle != 0xFFFF) {
#ifdef PORT_HOST
            SsdCheckPlayEffect((handle << 16) + (soundEffectId & 0xFFFF), source);
#else
            SsdCheckPlayEffect((handle << 16) + (soundEffectId & 0xFFFF));
#endif
        }
    }
    do {

    } while (SsdGetResultValue(&result) < 0);
    return result;
}

/*
 * The PCM/VAG stream-open helpers below and xglSoundStreamStop/
 * xglSoundStreamMain (still INCLUDE_ASM, main:0x00226b00 and
 * main:0x00226d60) reuse SoundWork.effect_banks[16]..[31] (0x40 bytes at
 * absolute offset 0x60) as the currently open CD stream's scratch state:
 * the leading bytes are the ring parameter xglCdStreamOpen/
 * xglCdStreamReadRing (still INCLUDE_ASM, main/tu092 src/main/xgl_cd.c)
 * fill in, and the trailing bytes are read back by xglSoundStreamStop/
 * xglSoundStreamMain as the open stream's kind and buffer-segment index.
 * Only the fields the functions below touch are modeled.
 */
typedef struct SoundStreamState {
    unsigned char unmodeled_00[0x1c];
    int segment_size;            /* +0x1c: bytes per streaming segment, always 0x1000 */
    unsigned char unmodeled_20[0x0c];
    int read_position;           /* +0x2c: cleared when a stream is (re)opened */
    unsigned char type;          /* +0x30: 0 none, 1 pcm, 2 vag stereo, 3 vag multi */
    unsigned char unmodeled_31[2];
    unsigned char segment_index; /* +0x33: cleared when a stream is (re)opened */
} SoundStreamState;

int xglCdStreamOpen(SoundStreamState *stream, int size);
void xglCdStreamReadRing(SoundStreamState *stream, int bytes);
void SsdInitPcmStream(int channel, int volume);
void SsdPlayPcmStream(int channel, int loop);

void xglSoundStreamOpenPcm(int stream, int source)
{
    SoundStreamState *state;
    int result;

    if (stream == 0) {
        state = (SoundStreamState *) &SoundWork.effect_banks[16];
        if ((source != 0) && (xglCdStreamOpen(state, source) >= 0)) {
            state->segment_size = 0x1000;
            xglCdStreamReadRing(state, 0x2000);
            state->read_position = 0;
            SsdInitPcmStream(0x1000, 4);
            do {

            } while (SsdGetResultValue(&result) < 0);
            SsdPlayPcmStream(0x7F, 0);
            do {

            } while (SsdGetResultValue(&result) < 0);
            state->segment_index = 0;
            state->type = 1;
        }
    }
}

void SsdInitVagStreamStereo(int channel, int volume);
void SsdPlayVagStream(int channel, int start, int loop);

/* port/runtime/mods_sound.c: a mod's WAV for the stream is made at the rate it is played at */
extern void xsg_mod_stream_pitch(int pitch);

void xglSoundStreamOpenVagStereoParam(int stream, int source, int pitch, int volume)
{
    SoundStreamState *state;
    int result;

    if (stream == 0) {
        state = (SoundStreamState *) &SoundWork.effect_banks[16];
        xsg_mod_stream_pitch(pitch);
        if ((source != 0) && (xglCdStreamOpen(state, source) >= 0)) {
            state->segment_size = 0x1000;
            xglCdStreamReadRing(state, 0x2000);
            state->read_position = 0;
            SsdInitVagStreamStereo(0x1000, 4);
            do {

            } while (SsdGetResultValue(&result) < 0);
            SsdPlayVagStream((volume < 0x80) ? volume : 0x7F, 0, pitch);
            do {

            } while (SsdGetResultValue(&result) < 0);
            state->segment_index = 0;
            state->type = 2;
        }
    }
}

void xglSoundStreamOpenVagStereoParam(int stream, int source, int pitch, int volume);

void xglSoundStreamOpenVagStereo(int stream, int source)
{
    xglSoundStreamOpenVagStereoParam(stream, source, 0x1000, 0x7F);
}

void SsdInitVagStreamMono(int channel, int volume, int pan);
void SsdSetVagStreamPanpot(int channel, int panpot, int duration);

void xglSoundStreamOpenVagMultiParam(int stream, int source, int pitch, int volume, int pan)
{
    SoundStreamState *state;
    int result;

    if (stream == 0) {
        state = (SoundStreamState *) &SoundWork.effect_banks[16];
        xsg_mod_stream_pitch(pitch);
        if ((source != 0) && (xglCdStreamOpen(state, source) >= 0)) {
            state->segment_size = 0x1000;
            xglCdStreamReadRing(state, 0x2000);
            state->read_position = 0;
            SsdInitVagStreamMono(0x1000, 1, 4);
            do {

            } while (SsdGetResultValue(&result) < 0);
            SsdSetVagStreamPanpot(stream, pan, 0);
            do {

            } while (SsdGetResultValue(&result) < 0);
            SsdPlayVagStream((volume < 0x80) ? volume : 0x7F, 0, pitch);
            do {

            } while (SsdGetResultValue(&result) < 0);
            state->segment_index = 0;
            state->type = 3;
        }
    }
}

void xglSoundStreamOpenVagMultiParam(int stream, int source, int pitch, int volume, int pan);

void xglSoundStreamOpenVagMulti(int stream, int source)
{
    xglSoundStreamOpenVagMultiParam(stream, source, 0x1000, 0x7F, 0x40);
}

typedef struct CdStreamParam CdStreamParam;
extern int xglCdStreamClose(CdStreamParam *stream);
void SsdDisposePcmStream(void);
void SsdStopPcmStream(int channel);
int SsdGetPcmStreamStatus(void);
void SsdGetVagStreamStatusStereo(void);
void SsdDisposeVagStream(void);
void SsdStopVagStream(int channel);

void xglSoundStreamStop(int stream)
{
    SoundStreamState *state;
    int result;
    unsigned char type;

    if (stream != 0) {
        return;
    }

    state = (SoundStreamState *) &SoundWork.effect_banks[16];
    xglCdStreamClose((CdStreamParam *) state);
    type = state->type;
    switch (type) {
    case 0:
        break;
    case 1:
        SsdGetPcmStreamStatus();
        do {
        } while (SsdGetResultValue(&result) < 0);
        if ((unsigned char) result != 0) {
            SsdStopPcmStream(0);
            SsdDisposePcmStream();
        }
        break;
    case 2:
        SsdGetVagStreamStatusStereo();
        do {
        } while (SsdGetResultValue(&result) < 0);
        if ((unsigned char) result != 0) {
            SsdStopVagStream(0);
            SsdDisposeVagStream();
        }
        break;
    case 3:
        SsdStopVagStream(0);
        do {
        } while (SsdGetResultValue(&result) < 0);
        SsdDisposeVagStream();
        do {
        } while (SsdGetResultValue(&result) < 0);
        break;
    }
    state->type = 0;
}

void SsdGetVagStreamStatusStereo(void);
void SsdSetVagStreamDataStereo(int channel, int address, int size);

void xglSoundStreamMute(void)
{
    int result;
    int base;
    unsigned char *position;
    int remaining;

    base = (int) WorkEnd;
    SsdGetVagStreamStatusStereo();
    remaining = 0xFFF;
    position = (unsigned char *) base + 0xFFF;
    do {
        remaining -= 1;
        *position = 0;
        position -= 1;
    } while (remaining >= 0);
    do {

    } while (SsdGetResultValue(&result) < 0);
    if (result >= 0x100) {
        do {
            SsdSetVagStreamDataStereo(0, base, 0x1000);
            result -= 0x100;
        } while (result >= 0x100);
    }
}

/* CD stream ring fields used by this TU; see the owner, main/tu092. */
typedef struct SoundRingStatus {
    unsigned char unmodeled_00[8];
    unsigned char state;
    unsigned char unmodeled_09[23];
    unsigned char *buffer;
    int capacity;
    int write_position;
    int read_position;
} SoundRingStatus;

static int stream_check(int stream_flags, SoundRingStatus *ring)
{
    int request = stream_flags >> 8;
    int remaining;
    unsigned char *destination;
    int result = 0;

    if (request != 0) {
        if (ring->state != 0) {
            if (ring->state < 6) {
                remaining = 4095;
                destination = &ring->buffer[ring->write_position];
                do {
                    remaining--;
                    *destination = 0;
                    destination++;
                } while (remaining >= 0);
                ring->write_position =
                    (ring->write_position + 4096) % ring->capacity;
                ring->state++;
            } else if (ring->read_position == ring->write_position) {
                /* The IOP's ring holds 4 blocks; the original stops at 3 free, which it always sees on
                 * the way to 4 when frames come faster than blocks.  Under fast-forward two refills can
                 * fall between two frames, and a stream that waited for 3 would stay open for ever. */
                return request >= 3 ? -1 : 0;
            }
        }
        result = 1;
    }
    return result;
}

typedef struct SoundStreamMainState {
    unsigned char unmodeled_00[0x2c];
    int read_position;
    unsigned char type;
    unsigned char unmodeled_31[2];
    unsigned char segment_index;
    int playback_buffer;
} SoundStreamMainState;
extern unsigned char count_3;
extern char anim_4_004DC358[4];
extern char D_004DC360[];
extern void xglFontDebugPrintf(int x, int y, const char *format, ...);
void SsdGetVagStreamStatusAll(void);
int SsdGetResultParam(int *param);
void SsdSetPcmStreamData(int address, int size);
void SsdSetVagStreamDataMono(int channel, int address, int size);

int xglSoundStreamMain(void)
{
    SoundStreamMainState *state = (SoundStreamMainState *) &SoundWork.effect_banks[16];
    int param[8];
    int result;
    int ret;

    if (state->type != 0) {
        count_3++;
        xglFontDebugPrintf(0xF4, 8, D_004DC360, anim_4_004DC358[(count_3 >> 3) & 3]);
    }
    ret = -1;
    switch (state->type) {
    case 0:
        break;
    case 1:
        SsdGetPcmStreamStatus();
        do {
        } while (SsdGetResultValue(&result) < 0);
        ret = stream_check(result, (SoundRingStatus *) state);
        if (ret == -1) {
            xglSoundStreamStop(0);
        } else if (ret == 1) {
            SsdSetPcmStreamData(state->playback_buffer + (state->segment_index << 12), 0x1000);
            state->read_position = state->segment_index << 12;
            state->segment_index = (state->segment_index + 1) & 3;
        }
        break;
    case 2:
        SsdGetVagStreamStatusStereo();
        do {
        } while (SsdGetResultValue(&result) < 0);
        ret = stream_check(result, (SoundRingStatus *) state);
        if (ret == -1) {
            xglSoundStreamStop(0);
        } else if (ret == 1) {
            SsdSetVagStreamDataStereo(0, state->playback_buffer + (state->segment_index << 12), 0x1000);
            state->read_position = state->segment_index << 12;
            state->segment_index = (state->segment_index + 1) & 3;
        }
        break;
    case 3:
        SsdGetVagStreamStatusAll();
        do {
        } while (SsdGetResultParam(param) < 0);
        result = param[4];
        ret = stream_check(result, (SoundRingStatus *) state);
        if (ret == -1) {
            xglSoundStreamStop(0);
        } else if (ret == 1) {
            SsdSetVagStreamDataMono(0, state->playback_buffer + (state->segment_index << 12), 0x1000);
            state->read_position = state->segment_index << 12;
            state->segment_index = (state->segment_index + 1) & 3;
        }
        break;
    }
    return ret;
}

typedef struct SePacket {
    short command;
    unsigned char unmodeled_02[14];
    int arguments[4];
} SePacket;

typedef struct SoundArgumentSlot {
    int value;
    int upper;
} SoundArgumentSlot;

typedef char *SoundArgumentList;
#define SOUND_ARGUMENT_START(ap, last) \
    ((ap) = (SoundArgumentList) __builtin_next_arg(last) - \
            (8 - __builtin_args_info(2)) * 8)

void xglMakeSePacket(short command, ...)
{
    /* The 0x800-byte queue holds 64 fixed-size SE packets. */
    typedef struct SoundPacketWork {
        SoundChannelEntry channels[8];
        SoundEffectBankEntry effect_banks[32];
        int packet_count;
        SePacket packets[64];
    } SoundPacketWork;

    SoundPacketWork *queue = (SoundPacketWork *) &SoundWork;
    SoundArgumentList args;
    struct SoundWork *work = &SoundWork;
    SePacket *packet;
    SoundArgumentSlot *arguments;
    SoundArgumentSlot *slot;
    int remaining;

#ifdef PORT_HOST
    /* The PS2 reads the variadic words from its 8-byte register save slots;
     * on i386 they are 4 bytes apart, so every argument after the first was
     * garbage: a stop (mode = its source) never matched the effect it meant
     * to stop, and looping sounds (the battle results' EXP tally) never
     * ended. */
    (void)args; (void)arguments; (void)slot; (void)remaining;
    if (work->packet_count < 65) {
        __builtin_va_list ap;
        int i;
        __builtin_va_start(ap, command);
        packet = &queue->packets[work->packet_count];
        packet->command = command;
        for (i = 0; i < 4; i++)
            packet->arguments[i] = __builtin_va_arg(ap, int);
        __builtin_va_end(ap);
        SoundWork.packet_count++;
    }
#else
    if (work->packet_count < 65) {
        SOUND_ARGUMENT_START(args, command);
        packet = &queue->packets[work->packet_count];
        arguments = (SoundArgumentSlot *) args;
        queue->packets[work->packet_count].command = command;
        remaining = 3;
        do {
            slot = arguments;
            arguments++;
            packet->arguments[3 - remaining] = slot->value;
            remaining--;
        } while (remaining >= 0);
        SoundWork.packet_count++;
    }
#endif
}

void SsdSendFuncPacket(void *packets, int count);
extern void *memset(void *destination, int value, unsigned int count);

void xglSendSePacket(void)
{
    SsdSendFuncPacket(SoundWork.packet_buffer, SoundWork.packet_count);
    SoundWork.packet_count = 0;
    memset(SoundWork.packet_buffer, 0, 0x800U);
}

typedef struct SoundPlaybackState {
    SoundRingStatus ring;
    unsigned char type;
    unsigned char unmodeled_31[2];
    unsigned char segment_index;
    unsigned char *playback_buffer;
} SoundPlaybackState;

void xglCdStreamParamInit(void *state);

void xglSoundReset(void)
{
    SoundPlaybackState *state;
    int bank;

    for (bank = 0; bank < 8; bank++) {
        xglSoundSendSwd(0, -1 - bank);
        ((int (*)(void *, int)) xglSoundSendSmd2)(0, bank);
    }
    for (bank = 0; bank < 16; bank++) {
        xglSoundSendEffect(0, 0, bank);
    }
    state = (SoundPlaybackState *) &SoundWork.effect_banks[16];
    state->type = 0;
    xglCdStreamParamInit(state);
    state->ring.buffer = state->playback_buffer;
    state->ring.capacity = 0x4000;
    SoundWork.packet_count = 0;
    memset(SoundWork.packet_buffer, 0, 0x800U);
}

extern unsigned char StreamBuffer[];
void SsdInit(int size);

void xglSoundInitial(void)
{
    SoundChannelEntry *channel;
    SoundPlaybackState *state;
    int result;
    int index;

    SsdInit(0x20000);
    do {
    } while (SsdGetResultValue(&result) < 0);

    channel = SoundWork.channels;
    state = (SoundPlaybackState *) &SoundWork.effect_banks[16];
    state->playback_buffer = StreamBuffer;
    index = 7;
    do {
        index--;
        /* xglSoundSendSwd uses this low halfword for a sequence wave bank. */
        channel->_unmodeled_00 = 0xFFFF;
        channel->sequence = 0xFFFF;
        channel++;
    } while (index >= 0);

    index = 0;
    do {
        SoundWork.effect_banks[index].handle = 0xFFFF;
        SoundWork.effect_banks[index].file_handle = 0xFFFF;
        index++;
    } while (index < 16);
    xglSoundReset();
}
