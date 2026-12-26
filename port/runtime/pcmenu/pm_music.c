/* The music player, game side.  See pm_music.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../xsg_rt.h"
#include "pm_common.h"
#include "pm_music.h"
#include "pm_save.h"
#include "pm_theater.h"

/* the game's (src/main/xgl_sound.c, ssd_2.c) */
extern unsigned char SoundWork[];      /* 8 channels of {u16 waves, u16 sequence} first; 0xffff: none */
extern int xglSoundSendSwd(void *swd, int bank);
extern int xglSoundSendSmd2(void *smd, int bank);
extern void xglSoundSequenceNormal2(int channel, int volume);
extern void xglSoundSequenceFadeOut2(int channel, int time);
extern void SsdPauseSequence(int sequence, int time);
extern void SsdResumeSequence(int sequence, int volume, int time);
extern int SsdSpuDmaCompleted(int wait);
extern int xglCdGetFileSize(const char *name);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
/* iop_sound.c */
extern int xsg_sound_seq(int id, int *volume, int *rounds);
extern void xsg_sound_level(int out[2]);
extern double snd_time(void);

#define CHANNELS 8
#define NONE 0xffff
#define FADE_TIME 2000          /* as long as the end of a battle fades its music (ov01/snd.c SND_MU_FADE_TIME) */
#define SMD_MAX (64 << 10)

/* In the order the story first plays them.  map: the place of savemap.bin it plays in, for `where`; ev: the scene of the
   Theater that comes after the place it plays in, so a save that has seen it has heard it (pm_theater.c scenes[]). */
static const struct {
    const char *title, *where;
    short map, ev;
    const char *smd, *swd;
} pieces[] = {
    {N_("U.M.N. Mode"), N_("The U.M.N."), -1, 1410, "data\\sound\\smd\\Umnmode.SMD", "data\\sound\\smd\\Umnmode.SWD"},
    {N_("Battle"), N_("Battles"), -1, 1410, "data\\yamamoto\\snd\\smd\\BATTLE1.SMD", "data\\yamamoto\\snd\\smd\\BATTLE1.SWD"},
    {N_("Victory"), N_("The end of a battle"), -1, 1410, "data\\yamamoto\\snd\\smd\\JINGLE1.SMD", "data\\yamamoto\\snd\\smd\\BATTLE1.SWD"},
    {N_("Boss Battle"), N_("Battles with bosses"), -1, 2000, "data\\yamamoto\\snd\\smd\\BATTLE2.SMD", "data\\yamamoto\\snd\\smd\\BATTLE2.SWD"},
    {N_("Victory over a Boss"), N_("The end of a boss battle"), -1, 2000, "data\\yamamoto\\snd\\smd\\JINGLE2.SMD",
     "data\\yamamoto\\snd\\smd\\BATTLE2.SWD"},
    {N_("Escape!"), N_("Woglinde"), 3, 1410, "data\\sound\\smd\\ENV_VOK3.SMD", "data\\sound\\sed\\ENV_VOK3.SWD"},
    {N_("Escape!"), N_("Elsa"), 1, 2310, "data\\sound\\smd\\ENV_ELS02B.SMD", "data\\sound\\sed\\ENV_ELS02B.SWD"},
    {N_("Escape!"), N_("Kukai"), 2, 3160, "data\\sound\\smd\\ENV_KUK03B.SMD", "data\\sound\\sed\\ENV_KUK03B.SWD"},
    /* the headers' titles, 「ネピリムの歌声」 and 「天の車」, in the Latin letters the menus' font has */
    {N_("Nephilim no Utagoe"), N_("Song of Nephilim"), 908, 3550, "data\\sound\\smd\\ENV_UTA02.SMD", "data\\sound\\sed\\ENV_UTA02.SWD"},
    {N_("Ten no Kuruma"), N_("Proto Merkabah"), 1403, 3583, "data\\sound\\smd\\ENV_GNK02.SMD", "data\\sound\\sed\\ENV_GNK02.SWD"},
    {N_("Last Battle"), N_("The last battle"), -1, 3583, "data\\yamamoto\\snd\\smd\\BATTLE3.SMD", "data\\yamamoto\\snd\\smd\\BATTLE3.SWD"},
};
#define N ((int)(sizeof pieces / sizeof pieces[0]))
_Static_assert(N <= PM_MUSIC_PIECES, "the music player's snapshot is too small");

static struct {
    unsigned char *smd;         /* read at the page's opening; NULL: not on this disc */
    unsigned sum;               /* its header's checksum: what heard / length notes name it by */
    int heard, loops, length_ms;
    char where[PM_NAME], by[PM_NAME];
} info[N];
static int all, notes_in;

/* What plays here, and what played before */
static struct {
    int i;                      /* the piece; -1: none */
    int ch;                     /* the game's channel it plays on */
    int paused, fading, fade_after, rounds;
    double elapsed, at;         /* seconds of it played; snd_time() when last counted */
    unsigned ended;
    int held[CHANNELS];         /* the volume + 1 of a piece of the game's, paused for this one; 0: none */
    int self;                   /* this sends a sequence: it is not the game's to note */
} now = {-1, -1};

static unsigned sw_waves(int ch) { return *(const unsigned short *)(SoundWork + 4 * ch); }
static unsigned sw_seq(int ch) { return *(const unsigned short *)(SoundWork + 4 * ch + 2); }
static unsigned rd32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }

/* ---- what is kept ------------------------------------------------------------------------------- */

static void note(const char *fmt, unsigned sum, int value)
{
    FILE *f = pm_save_side_file("music", "notes.txt", "ab");
    if (f) {
        fprintf(f, fmt, sum, value);
        fputc('\n', f);
        fclose(f);
    }
}

/* the heard pieces' checksums, also those of no piece here (every room's sounds): the disc is read later than a game
   notes them, so the list grows with whatever the game plays */
static unsigned *heard_sums;
static int n_heard_sums, heard_room;

static void keep_heard(unsigned sum)
{
    if (n_heard_sums == heard_room) {
        unsigned *more = realloc(heard_sums, sizeof *more * (size_t)(heard_room ? heard_room * 2 : 64));
        if (!more)
            return;
        heard_sums = more;
        heard_room = heard_room ? heard_room * 2 : 64;
    }
    heard_sums[n_heard_sums++] = sum;
}

static int was_heard(unsigned sum)
{
    for (int k = 0; k < n_heard_sums; k++)
        if (heard_sums[k] == sum)
            return 1;
    return 0;
}

static void notes_read(void)
{
    char line[64];
    FILE *f = pm_save_side_file("music", "notes.txt", "rb");
    unsigned sum;
    int value;

    notes_in = 1;
    all = n_heard_sums = 0;
    while (f && fgets(line, sizeof line, f)) {
        if (sscanf(line, "all %d", &value) == 1)
            all = value != 0;
        else if (sscanf(line, "heard %x", &sum) == 1 && !was_heard(sum))
            keep_heard(sum);
        else if (sscanf(line, "length %x %d", &sum, &value) == 2)
            for (int i = 0; i < N; i++)
                if (info[i].smd && info[i].sum == sum)
                    info[i].length_ms = value;
    }
    if (f)
        fclose(f);
}

/* xglSoundSendSmd2 (src/main/xgl_sound.c): the game has put a piece in place to play it */
void xsg_music_heard(const void *smd)
{
    const unsigned sum = rd32((const unsigned char *)smd + 4);

    if (now.self || memcmp(smd, "smdm", 4))
        return;
    if (!notes_in)
        notes_read();
    if (was_heard(sum))
        return;
    keep_heard(sum);
    note("heard %08x", sum, 0);
}

/* ---- the disc ------------------------------------------------------------------------------------ */

static unsigned char *disc_file(const char *name, int *size, int max)
{
    const int n = xglCdGetFileSize(name);
    unsigned char *b = n > 0 && n <= max ? malloc((size_t)n + 4096) : NULL; /* whole sectors are read */

    if (b && xglCdReadFile(name, b, 0, 1) <= 0) {
        free(b);
        b = NULL;
    }
    *size = b ? n : 0;
    return b;
}

/* The composer, the third of the header's names, where it is in letters the menus' font has */
static void composer(int i, int size)
{
    const unsigned char *p = info[i].smd + 0x2c, *end = info[i].smd + size;

    info[i].by[0] = 0;
    for (int k = 0; k < 2 && p < end; k++)
        p += strnlen((const char *)p, (size_t)(end - p)) + 1;
    for (int k = 0; p + k < end && p[k]; k++)
        if (p[k] < 0x20 || p[k] >= 0x7f || k >= PM_NAME - 1)
            return;
    if (p < end)
        snprintf(info[i].by, sizeof info[i].by, "%.*s", (int)strnlen((const char *)p, (size_t)(end - p)), (const char *)p);
}

void pm_music_open(void)
{
    char place[PM_NAME];

    for (int i = 0; i < N; i++) {
        int size;
        if (!info[i].smd) {
            info[i].smd = disc_file(pieces[i].smd, &size, SMD_MAX);
            if (info[i].smd && (size < 0x40 || memcmp(info[i].smd, "smdm", 4))) {
                free(info[i].smd);
                info[i].smd = NULL;
            }
            if (!info[i].smd) {
                xsg_logf("[music] %s is not on this disc\n", pieces[i].smd);
                continue;
            }
            info[i].sum = rd32(info[i].smd + 4);
            info[i].loops = -1;
            composer(i, size);
        }
        snprintf(info[i].where, sizeof info[i].where, "%s", _(pieces[i].where));
        if (pieces[i].map >= 0) {   /* the game's own name for the place, where the saves have one */
            pm_save_place(NULL, pieces[i].map, info[i].where, place);
            pm_place(info[i].where);
            if (!info[i].where[0])
                snprintf(info[i].where, sizeof info[i].where, "%s", _(pieces[i].where));
        }
    }
    notes_read();
    for (int i = 0; i < N; i++)
        info[i].heard = info[i].smd && (was_heard(info[i].sum) || pm_theater_seen(pieces[i].ev));
}

/* ---- playing -------------------------------------------------------------------------------------- */

static void unload(void)
{
    if (now.ch < 0)
        return;
    now.self = 1;
    xglSoundSendSmd2(0, now.ch);
    now.self = 0;
    xglSoundSendSwd(0, -1 - now.ch);
    now.i = -1;
    now.paused = now.fading = 0;
}

/* The game's pieces paused for this one go on, where they were */
static void give_back(void)
{
    unload();
    for (int ch = 0; ch < CHANNELS; ch++)
        if (now.held[ch]) {
            SsdResumeSequence((int)sw_seq(ch), now.held[ch] - 1, 0);
            now.held[ch] = 0;
        }
    now.ch = -1;
}

/* A channel the game has nothing on, the last one first (the field and the battles use the first ones); the pieces the
   game plays meanwhile are paused */
static int take_channel(void)
{
    if (now.ch >= 0)
        return 1;
    for (int ch = CHANNELS - 1; ch >= 0 && now.ch < 0; ch--)
        if (sw_waves(ch) == NONE && sw_seq(ch) == NONE)
            now.ch = ch;
    if (now.ch < 0)
        return 0;
    for (int ch = 0; ch < CHANNELS; ch++) {
        int volume, rounds;
        if (ch != now.ch && sw_seq(ch) != NONE && xsg_sound_seq((int)sw_seq(ch), &volume, &rounds)) {
            now.held[ch] = volume + 1;
            SsdPauseSequence((int)sw_seq(ch), 0);
        }
    }
    return 1;
}

static int play(int i, int fade_after, PmReply *r)
{
    int size;
    unsigned char *swd;

    if (!take_channel())
        return pm_deny(r, "The sound driver has no room for music now.");
    unload();
    swd = disc_file(pieces[i].swd, &size, 8 << 20);
    if (!swd)
        return pm_deny(r, "This piece could not be read from the disc.");
    xglSoundSendSwd(swd, -1 - now.ch);
    while (SsdSpuDmaCompleted(0)) /* the waves are in sound memory: the buffer is free again */
        ;
    free(swd);
    now.self = 1;
    if (sw_waves(now.ch) != NONE)
        xglSoundSendSmd2(info[i].smd, now.ch);
    now.self = 0;
    if (sw_waves(now.ch) == NONE || sw_seq(now.ch) == NONE) {
        unload();
        xsg_logf("[music] %s: the sound driver took no %s\n", pieces[i].smd, sw_waves(now.ch) == NONE ? "waves" : "sequence");
        return pm_deny(r, "The sound driver could not take this piece.");
    }
    xglSoundSequenceNormal2(now.ch, 0x7f);
    now.i = i;
    now.paused = now.fading = now.rounds = 0;
    now.fade_after = fade_after;
    now.elapsed = 0;
    now.at = snd_time();
    xsg_logf("[music] %d %s on channel %d (sequence %u), fade after %d rounds (0: none)\n", i, pieces[i].smd, now.ch,
             sw_seq(now.ch), fade_after);
    return PM_OK;
}

static void keep_length(int i, double seconds)
{
    const int ms = (int)(seconds * 1000 + 0.5);
    if (ms <= 0 || ms == info[i].length_ms)
        return;
    info[i].length_ms = ms;
    note("length %08x %d", info[i].sum, ms);
}

int pm_music_work(void)
{
    int volume, rounds, playing;
    const int i = now.i;

    if (i < 0)
        return 0;
    if (now.paused)
        return 1;
    now.elapsed += snd_time() - now.at;
    now.at = snd_time();
    playing = xsg_sound_seq((int)sw_seq(now.ch), &volume, &rounds);
    if (rounds >= 0) {
        info[i].loops = 1;
        if (rounds > now.rounds && now.rounds == 0 && !now.fading)
            keep_length(i, now.elapsed);    /* the first round: from the beginning to where it goes round */
        if (rounds != now.rounds)
            xsg_logf("[music] %d: round %d begins at %.1f s\n", i, rounds + 1, now.elapsed);
        now.rounds = rounds;
        if (now.fade_after > 0 && rounds >= now.fade_after && !now.fading) {
            xglSoundSequenceFadeOut2(now.ch, FADE_TIME);
            now.fading = 1;
        }
    }
    if (!playing) {
        if (rounds < 0 && !now.fading) {
            info[i].loops = 0;
            keep_length(i, now.elapsed);
        }
        xsg_logf("[music] %d ended after %.1f s, %d rounds%s\n", i, now.elapsed, now.rounds, now.fading ? ", faded out" : "");
        unload();
        now.ended++;
    }
    return 1;
}

void pm_music_close(void)
{
    give_back();
}

void pm_music_publish(PmMusic *out)
{
    out->n = N;
    out->all = all;
    out->current = now.i;
    out->paused = now.paused;
    out->ended = now.ended;
    out->elapsed_ms = (int)(now.elapsed * 1000);
    out->round = now.rounds + 1;
    out->fade_after = now.fade_after;
    out->fading = now.fading;
    xsg_sound_level(out->level);
    for (int i = 0; i < N; i++) {
        PmMusicPiece *p = &out->pieces[i];
        p->heard = info[i].heard;
        p->open = info[i].smd && (all || info[i].heard);
        out->n_heard += p->heard;
        if (!p->open)
            continue;
        memcpy(p->where, info[i].where, sizeof p->where);
        snprintf(p->title, sizeof p->title, "%s", _(pieces[i].title));
        memcpy(p->by, info[i].by, sizeof p->by);
        p->loops = info[i].loops;
        p->length_ms = info[i].length_ms;
    }
}

int pm_music_cmd(const PmCmd *c, PmReply *r)
{
    const int i = c->arg[0];

    switch (c->op) {
    case PM_MUSIC_PLAY:
        if (i < 0 || i >= N)
            return pm_bad(r, "music: no such piece");
        if (!info[i].smd)
            return pm_deny(r, "This piece is not on this disc.");
        if (!all && !info[i].heard)
            return pm_deny(r, "You have not heard this piece yet.");
        return play(i, c->arg[1] > 0 ? c->arg[1] : 0, r);
    case PM_MUSIC_PAUSE:
        if (now.i < 0 || now.paused == (i != 0))
            return PM_OK;
        if (i) {
            SsdPauseSequence((int)sw_seq(now.ch), 0);
        } else {
            SsdResumeSequence((int)sw_seq(now.ch), 0x7f, 0);
            now.fading = 0;     /* back at its full volume: the fade comes again */
            now.at = snd_time();
        }
        now.paused = i != 0;
        return PM_OK;
    case PM_MUSIC_STOP:
        give_back();
        return PM_OK;
    case PM_MUSIC_ALL:
        all = i != 0;
        note("all %d", (unsigned)all, 0);
        return PM_OK;
    case PM_MUSIC_FADE:
        now.fade_after = i > 0 ? i : 0;
        return PM_OK;
    }
    return pm_bad(r, "music op");
}
