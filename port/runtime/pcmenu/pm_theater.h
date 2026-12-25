/*
 * The native PC menu: the Theater, the story's scenes and films once more, from the title screen.
 *
 * What the game has: every scene of the story is a script of its own (data\scene\evNNNN.txt names the place, the people
 * and the films, and the event script behind it), which asks for nothing the player owns or has done.  When it ends it
 * sets its own story flag and jumps on, to the next scene, a room or a fight.  So the flags in a save say which scenes
 * were seen, and a scene started at the title, as "New game" starts the first one, plays as it does in the story.
 *
 * Nothing seen here can touch a game: there is none.  The title clears the game's state before a scene and again after
 * it (TitleGameInit), the scene is ended where it would jump into a room or a fight (runtime.c jump_sub), and no save of
 * any kind is made meanwhile (pm_save_safe).
 *
 * In the save folder, theater/: seen.txt, the numbers of the scenes played since this exists, and NNNN.rgb, a picture of
 * each: kept while an acted scene plays, taken out of a film on the disc when the list first shows it.
 */
#ifndef XSG_PM_THEATER_H
#define XSG_PM_THEATER_H

#include "pm.h"

#define PM_THEATER_SCENES 192
#define PM_THEATER_CHAPTERS 12
#define PM_THEATER_LINE 96

typedef struct {
    int32_t chapter;            /* index in chapters[] */
    int32_t open;               /* it can be played; else nothing below is filled in */
    int32_t seen;
    int32_t film;               /* a film off the disc, nothing acted: it has no texts of its own */
    uint32_t cast;              /* the party's members in it: bits of party ids */
    int32_t pic_w, pic_h;       /* its picture: RGB rows in dir "/" NNNN.rgb; 0: there is none (yet) */
    int32_t ev;                 /* NNNN */
    char area[PM_NAME], place[PM_NAME];     /* as the saves name them; "" where the game has no name */
    char line[PM_THEATER_LINE]; /* the first words said in it, or "" */
} PmTheaterScene;

typedef struct {
    int32_t n, seen;            /* how many of them seen */
    char area[PM_NAME], place[PM_NAME];     /* "Woglinde", "Escape": the game's own names; "" while none is open */
} PmTheaterChapter;

typedef struct {
    int32_t n, n_chapters, n_seen;
    int32_t all;                /* the switch: every scene can be played */
    int32_t at;                 /* the scene to stand on when the page opens (index) */
    char dir[512];              /* the folder of the pictures, UTF-8 */
    PmTheaterChapter chapters[PM_THEATER_CHAPTERS];
    PmTheaterScene scenes[PM_THEATER_SCENES];   /* in the order of the story */
} PmTheater;

enum {
    /* arg0: a scene (index), arg1: 1 the ones after it too, one after another.  The menu closes and it plays.
       Denied: not seen yet. */
    PM_THEATER_PLAY = PM_OP(PM_PAGE_THEATER, 1),
    /* arg0: 1 every scene can be played, 0 only those seen.  Kept. */
    PM_THEATER_ALL = PM_OP(PM_PAGE_THEATER, 2),
    /* arg0: a chapter: its names and pictures are read off the disc first */
    PM_THEATER_LOOK = PM_OP(PM_PAGE_THEATER, 3),
};

#ifndef __cplusplus
void pm_theater_publish(PmTheater *out);
int pm_theater_cmd(const PmCmd *c, PmReply *r);
void pm_theater_open(void);
void pm_theater_close(void);
int pm_theater_work(void);      /* every vblank while the page is open: reads a little more; 1: there is something new */
void pm_theater_tick(void);     /* every frame of the game loop: keeps a picture of the scene that plays */
int pm_theater_seen(int ev);    /* scene evNNNN was seen, in a save or here; after pm_theater_open() */
#endif

#endif
