/*
 * The native PC menu: the music player, beside the Theater (pm_theater.h), from the title screen.
 *
 * What the disc has: the pieces the sound driver plays from notes, each a sequence (.smd) and the waves it plays (.swd).
 * Most of the rooms' sequences are sounds of the place, not music; those that are music name themselves in their
 * header (title, game, composer: "Escape!", "Yasunori Mitsuda").  The battles' pieces are OV01's (snd.c dataSndMuLoad):
 * BATTLE1..3 and the jingles that end a fight, played with the battle's waves.  A scene's music is mixed into its voice
 * stream or its film and stays the Theater's.
 *
 * A piece plays here as the game plays it: on a channel of the game's own (SoundWork) the game does not use at the
 * title, from its beginning, round and round where it goes round.  What played before is paused while the player plays
 * and goes on, where it was, when the player stops or the page is left.
 *
 * In the save folder, music/notes.txt: the pieces heard in a game since this exists ("heard 6c331da0", the checksum of
 * the sequence's header), how long a round of each took ("length 6c331da0 93480"), and the switch ("all 1").  Saves made
 * before it count too: a piece is heard once the story is past where it plays (a scene of the Theater seen).
 */
#ifndef XSG_PM_MUSIC_H
#define XSG_PM_MUSIC_H

#include "pm.h"

#define PM_MUSIC_PIECES 16

typedef struct {
    int32_t open;               /* it can be played: heard, or the switch is on; else nothing below is filled in */
    int32_t heard;
    int32_t loops;              /* 1 it goes round until it is stopped, 0 it ends, -1 not known until it has played */
    int32_t length_ms;          /* a round of it, the last time one was heard whole; 0: not known yet */
    char title[PM_NAME];        /* "Escape!", or what the game plays it for, where its header has no title for it */
    char where[PM_NAME];        /* where the game plays it: "Woglinde", "Boss battles" */
    char by[PM_NAME];           /* its composer, as its header has it; "" where it has none */
} PmMusicPiece;

typedef struct {
    int32_t n, n_heard, all;
    int32_t current;            /* the piece that plays or is paused (index); -1: none */
    int32_t paused;
    uint32_t ended;             /* counts the pieces that came to their end here, by themselves or faded out: the UI goes on */
    int32_t elapsed_ms;         /* of the current piece, since it began */
    int32_t round;              /* 1, 2, ...: the round it is in */
    int32_t fade_after;         /* the rounds after which it fades out; 0: never */
    int32_t fading;
    int32_t level[2];           /* the mix's loudest sample since the last snapshot, 0..32767, left and right */
    PmMusicPiece pieces[PM_MUSIC_PIECES];
} PmMusic;

enum {
    /* arg0: a piece (index), from its beginning; arg1: the rounds after which it fades out, 0 never.  Denied: not heard
       yet, or the sound driver cannot take it. */
    PM_MUSIC_PLAY = PM_OP(PM_PAGE_MUSIC, 1),
    /* arg0: 1 pause it, 0 go on */
    PM_MUSIC_PAUSE = PM_OP(PM_PAGE_MUSIC, 2),
    /* nothing plays here any more: what played before goes on */
    PM_MUSIC_STOP = PM_OP(PM_PAGE_MUSIC, 3),
    /* arg0: 1 every piece can be played, 0 only those heard.  Kept. */
    PM_MUSIC_ALL = PM_OP(PM_PAGE_MUSIC, 4),
    /* arg0: the rounds after which the current piece fades out, 0 never */
    PM_MUSIC_FADE = PM_OP(PM_PAGE_MUSIC, 5),
};

#ifndef __cplusplus
void pm_music_publish(PmMusic *out);
int pm_music_cmd(const PmCmd *c, PmReply *r);
void pm_music_open(void);       /* after pm_theater_open(): it knows which scenes were seen */
void pm_music_close(void);
int pm_music_work(void);        /* every vblank while the page is open; 1: there is something new */
#endif

#endif
