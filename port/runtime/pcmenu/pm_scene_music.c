/* The room's music that a scene goes on with.  A scene jumped to with flag 0x10000 (runtime.c jump_sub) keeps what
   the room plays: its sequences and their sound bank, read from the disc when the room was entered (res_get_path.c
   loadse, loadsmd).  A save made at that scene's start does not hold them, so the files' names are kept in it and
   read again when it is loaded. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../xsg_rt.h"
#include "../xsg_settings.h"
#include "pm_scene_music.h"

extern unsigned char SoundWork[];   /* xgl_sound.c: 8 channels {u16, u16 sequence}, then 32 banks {u16 waves, u16 effects} */
extern const char D_004C00A8[], D_004C00C0[], D_004C00D8[];    /* res_get_path.c's paths: a bank's waves, its effects; a sequence */
extern int xglCdGetFileSize(const char *name);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern void xglSoundSendEffect(void *swd, void *sed, int bank);
extern int xglSoundSendSmd2(void *smd, int bank);
extern void xglSoundSequenceNormal2(int channel, int volume);
extern int xsg_sound_seq(int id, int *volume, int *rounds);   /* iop_sound.c */

#define CHANNELS 8
#define BANK 3                  /* the room's sound bank (loadse) */
#define NONE 0xffff
#define PREFIX "ENV_"

static unsigned short sw_seq(int ch) { return *(const unsigned short *)(SoundWork + 4 * ch + 2); }
static unsigned short sw_waves(int b) { return *(const unsigned short *)(SoundWork + 0x20 + 4 * b); }

/* What was sent, and the driver's handle it got: a name counts only while that handle is still there */
static struct { char name[16]; unsigned short handle; } seq[CHANNELS], bank;
static PmSaveMusic due;         /* a loaded scene save's, until its scene is jumped to */
static unsigned char *kept[1 + CHANNELS];  /* what was sent last time: the driver may still read it */

static void named(char *to, const char *name)
{
    snprintf(to, 16, "%s", name);
}

void xsg_scene_music_bank(const char *name)
{
    named(bank.name, name);
    bank.handle = sw_waves(BANK);
}

void xsg_scene_music_seq(int channel, const char *name)
{
    if (channel < 0 || channel >= CHANNELS)
        return;
    named(seq[channel].name, name);
    seq[channel].handle = sw_seq(channel);
    if (xsg_cfg_on("debug.scene_probe"))
        xsg_logf("[save] probe: %s sent to channel %d\n", name, channel);
}

/* "ENV_VOK3" as "VOK3", if it fits */
static int shorten(char *to, int size, const char *name)
{
    const size_t n = strlen(PREFIX);
    if (strncmp(name, PREFIX, n) || strlen(name + n) >= (size_t)size)
        return 0;
    memcpy(to, name + n, strlen(name + n) + 1);
    return 1;
}

void pm_scene_music_keep(PmSaveMusic *m)
{
    int n = 0, volume, rounds;

    memset(m, 0, sizeof *m);
    for (int ch = 0; ch < CHANNELS && n < 2; ch++) {
        const unsigned short h = sw_seq(ch);
        if (h == NONE || h != seq[ch].handle || !seq[ch].name[0] || !xsg_sound_seq(h, &volume, &rounds))
            continue;
        if (!shorten(m->seq[n], (int)sizeof m->seq[n], seq[ch].name)) {
            xsg_logf("[save] scene music: %s on channel %d has no name a save can hold\n", seq[ch].name, ch);
            continue;
        }
        m->ch[n] = (unsigned char)ch;
        m->volume[n++] = (unsigned char)(volume < 0 ? 0 : volume > 0x7f ? 0x7f : volume);
    }
    if (n && bank.name[0] && sw_waves(BANK) == bank.handle && bank.handle != NONE)
        shorten(m->bank, (int)sizeof m->bank, bank.name);
}

void pm_scene_music_log(unsigned scene)
{
    char line[256] = "";
    int volume, rounds, n = 0;

    for (int ch = 0; ch < CHANNELS; ch++) {
        const unsigned short h = sw_seq(ch);
        if (h != NONE && xsg_sound_seq(h, &volume, &rounds))
            n += snprintf(line + n, sizeof line - (size_t)n, " %d:%s/%d", ch, h == seq[ch].handle ? seq[ch].name : "?", volume);
        if (n >= (int)sizeof line)
            break;
    }
    xsg_logf("[save] probe %#x plays:%s\n", scene, line[0] ? line : " nothing");
}

void pm_scene_music_later(const PmSaveMusic *m)
{
    due = *m;
}

static unsigned char *disc(const char *format, const char *name, int *size)
{
    char path[256], full[32];
    snprintf(full, sizeof full, PREFIX "%s", name);
    snprintf(path, sizeof path, format, full);
    const int n = xglCdGetFileSize(path);
    unsigned char *b = n > 0 && n <= (16 << 20) ? malloc((size_t)n + 4096) : NULL;    /* whole sectors are read */
    if (b && xglCdReadFile(path, b, 0, 1) <= 0) {
        free(b);
        b = NULL;
    }
    if (!b)
        xsg_logf("[save] scene music: %s could not be read\n", path);
    *size = b ? n : 0;
    return b;
}

int pm_scene_music_again(void)
{
    PmSaveMusic m = due;
    int size, any = 0;

    memset(&due, 0, sizeof due);
    if (!m.seq[0][0])
        return 0;
    if (m.bank[0]) {
        unsigned char *swd = disc(D_004C00A8, m.bank, &size), *sed = swd ? disc(D_004C00C0, m.bank, &size) : NULL;
        if (sed) {
            xglSoundSendEffect(swd, sed, BANK);    /* waits until the waves are in sound memory */
            snprintf(bank.name, sizeof bank.name, PREFIX "%s", m.bank);
            bank.handle = sw_waves(BANK);
            free(kept[0]);
            kept[0] = sed;
        } else {
            free(sed);
        }
        free(swd);
    }
    for (int i = 0; i < 2 && m.seq[i][0]; i++) {
        const int ch = m.ch[i] & (CHANNELS - 1);
        unsigned char *smd = disc(D_004C00D8, m.seq[i], &size);
        if (!smd)
            continue;
        xglSoundSendSmd2(smd, ch);
        free(kept[1 + ch]);
        kept[1 + ch] = smd;
        if (sw_seq(ch) == NONE)
            continue;
        snprintf(seq[ch].name, sizeof seq[ch].name, PREFIX "%s", m.seq[i]);
        seq[ch].handle = sw_seq(ch);
        xglSoundSequenceNormal2(ch, m.volume[i]);
        any = 1;
        xsg_logf("[save] scene music: " PREFIX "%s again on channel %d, volume %d\n", m.seq[i], ch, m.volume[i]);
    }
    return any;
}
