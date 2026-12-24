/*
 * [debug] sound_log: every sound the game asks for, and what the driver made of it
 * (port/tools/agent/soundlog.py reads this).
 *
 *   1  requests with their outcome, the notes of effects and streams
 *   2  also requests that stop nothing, status queries, the notes of music
 *
 *   [snd] req 12 t=3.456 f=1234 cmd=70 id=01d40004 args=0,0,0 -> tracks 24..25
 *   [snd] key 12 t=3.460 c1 v0 pitch=0c00 vol=1234/1200 ssa=012340
 *   [snd] end 12 t=3.700 c1 v0 ms=240 peak=5210
 *
 * t: seconds of sound rendered, f: the game's vblank.  A key / end line names the request its
 * voice sounds for ("music" or "stream" otherwise); peak is the loudest sample it added to the
 * mix.  "mute": the effect's data has volume 0 (the game's banks are full of such placeholders).
 */
#include <stdio.h>
#include <string.h>

#include "iop_sound_view.h"
#include "spu2.h"
#include "xsg_rt.h"

void ssdiop_RssdExecFunc(void *packet);

typedef struct {
    short command, error;
    int param, value, data_size;
    int arg[4];
} packet_t;

static int level;
static unsigned requests;
static unsigned owner[SSD_EFFECT_TRACKS]; /* the request a track plays */
static struct { int on; double since; char who[12]; } voice[48];

void snd_log_init(int l)
{
    level = l;
    spu2_meter(l > 0);
}

static int tracks_of(unsigned id, int mode, int whole_bank)
{
    const SsdSequenceView *q = ssdiop_SsdWork.effect_sequence;
    int n = 0;
    for (int i = 0; q && i < SSD_EFFECT_TRACKS; i++)
        n += (q->tracks[i].flags & 0x8000) &&
             (whole_bank ? q->tracks[i].effect_id >> 16 == id : q->tracks[i].effect_id == id) &&
             (!mode || q->tracks[i].mode == mode);
    return n;
}

/* A play request's tracks: started this tick for this effect. */
static void played(char *out, size_t size, unsigned id, int mode)
{
    const SsdSequenceView *q = ssdiop_SsdWork.effect_sequence;
    int first = -1, last = -1, mute = 1;
    for (int i = 0; q && i < SSD_EFFECT_TRACKS; i++)
        if ((q->tracks[i].flags & 0x8000) && q->tracks[i].effect_id == id && q->tracks[i].mode == mode &&
            q->tracks[i].timestamp == ssdiop_SsdWork.ticks) {
            const SsdTrackView *t = &q->tracks[i];
            owner[i] = requests;
            mute &= !t->velocity || (t->begin && t->begin[0] == 0xe0 && t->begin[1] == 0); /* SsdSeqVolumeAbsolute */
            first = first < 0 ? i : first;
            last = i;
        }
    if (first < 0)
        snprintf(out, size, "nothing");
    else
        snprintf(out, size, "tracks %d..%d%s", first, last, mute ? " mute" : "");
}

void snd_log_exec(void *packet, const char *how)
{
    packet_t *p = packet;
    const int cmd = (unsigned short)p->command;
    const int query = cmd == 0xb7 || cmd == 0xb8 || cmd == 0xbe || (cmd >= 0x80 && cmd <= 0x82) || cmd == 0x40;
    const int data = cmd == 0xb5 || cmd == 0xb6 || cmd == 0x21;
    const packet_t was = *p;
    char out[48] = "ok";
    int stopping = -1, updated = 0;
    if (cmd == 0x79 || cmd == 0x7e)
        stopping = tracks_of((unsigned)p->arg[0], p->arg[cmd == 0x79 ? 1 : 2], 0);
    else if (cmd == 0x7a || cmd == 0x7f)
        stopping = tracks_of((unsigned)p->arg[0], 0, 1);
    else if (cmd == 0x7c)
        updated = tracks_of((unsigned)p->arg[0], p->arg[3], 0);
    requests++;
    ssdiop_RssdExecFunc(packet);
    if (ssdiop_SsdWork.function_error)
        snprintf(out, sizeof out, "error %d (%x)", ssdiop_SsdWork.function_error, ssdiop_SsdWork.error_detail);
    else if (cmd == 0x70)
        played(out, sizeof out, (unsigned)was.arg[0], was.arg[1]);
    else if (cmd == 0x71 || (cmd == 0x7c && !updated))
        played(out, sizeof out, (unsigned)was.arg[0], was.arg[3]);
    else if (cmd == 0x7c)
        snprintf(out, sizeof out, "moved %d", updated);
    else if (stopping >= 0)
        snprintf(out, sizeof out, "stops %d", stopping);
    else if (query || (cmd >= 0x20 && cmd < 0x70))
        snprintf(out, sizeof out, "value %x", p->value);
    if (level < 2 && (query || data || !stopping || updated))
        return;
    xsg_logf("[snd] req %u t=%.3f f=%u cmd=%02x id=%08x args=%d,%d,%d size=%d%s -> %s\n", requests, snd_time(),
             xsg_frame, cmd, was.arg[0], was.arg[1], was.arg[2], was.arg[3], was.data_size, how, out);
}

void snd_log_keyon(int core, int v, uint32_t ssa, uint16_t pitch)
{
    const int n = core * 24 + v;
    const SsdTrackView *t = ssd_voice_track(n);
    const double now = snd_time();
    if (voice[n].on && (level > 1 || voice[n].who[0] != 'm'))
        xsg_logf("[snd] end %s t=%.3f c%d v%d ms=%.0f peak=%d cut\n", voice[n].who, now, core, v,
                 (now - voice[n].since) * 1000, spu2_voice_peak(core, v));
    voice[n].on = 1;
    voice[n].since = now;
    if (t)
        snprintf(voice[n].who, sizeof voice[n].who, "%u", owner[n]);
    else
        strcpy(voice[n].who, core == 1 && v >= 20 && ssa >= 0x6000 && ssa < 0x8000 ? "stream" : "music");
    spu2_voice_peak(core, v);
    if (level > 1 || voice[n].who[0] != 'm') {
        spu2_voice_info_t i;
        spu2_voice_info(core, v, &i);
        xsg_logf("[snd] key %s t=%.3f c%d v%d pitch=%04x vol=%d/%d adsr=%04x/%04x ssa=%06x%s\n", voice[n].who, now, core, v,
                 pitch, i.vol_l, i.vol_r, i.adsr1, i.adsr2, ssa, i.wet ? " wet" : "");
    }
}

void snd_log_voices(void)
{
    for (int n = 0; n < 48; n++) {
        spu2_voice_info_t i;
        if (!voice[n].on || spu2_voice_info(n / 24, n % 24, &i))
            continue;
        voice[n].on = 0;
        if (level > 1 || voice[n].who[0] != 'm')
            xsg_logf("[snd] end %s t=%.3f c%d v%d ms=%.0f peak=%d\n", voice[n].who, snd_time(), n / 24, n % 24,
                     (snd_time() - voice[n].since) * 1000, spu2_voice_peak(n / 24, n % 24));
    }
}
