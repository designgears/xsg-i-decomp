/*
 * The native PC menu: the Log, what to do now in the story, side goals, and what can still be missed.  The PS2 has nothing like it.
 *
 * Worked out from the save's story point (MenuScenarioNoGet) and the scene scripts: which room starts the event that moves the
 * story on (pm_log_table.h; port/docs/spec/log.md says how).  It only shows things: nothing of the game's behaviour changes.
 * Nothing of the story is told before the player has met it: the goals that come later are not published at all.
 *
 * Two parts: the page (PmLog, published while the menu is open), and the line over the field (PmLogHud, outside the pages: the
 * game writes it, under its own seqlock, whenever it changes, and pcui draws it with no menu open).
 */
#ifndef XSG_PM_LOG_H
#define XSG_PM_LOG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The scene number (as GameLoopState's room, e.g. 320 for cf0320) the current goal of the story leads to; -1: none known, or
   no game is running.  For the map. */
int pmLogGoalScene(void);
/* For the crash report (crash.c): *point the story's point (-1 no game), and the title of its goal ("" none) */
const char *pmLogGoalTitle(int *point);

#ifdef __cplusplus
}
#endif

#include "pm.h"

#define PM_LOG_DONE 128
#define PM_LOG_SIDES 40
#define PM_LOG_PLACES 12
#define PM_LOG_PRIZES 64

typedef struct {
    int32_t area;               /* pm_progress's area (PmProgress.area[]), -1: none */
    int32_t scene;              /* where it leads, -1 */
    char title[PM_NAME];
    char text[PM_DESC];
} PmLogGoal;

enum { PM_SIDE_SEGMENT = 0,     /* a Segment Address found and not opened yet */
       PM_SIDE_MAIL,            /* emails that can still be answered */
       PM_SIDE_ERRAND,          /* someone wants something */
       PM_SIDE_GAME,            /* a minigame with prizes left */
       PM_SIDE_SIM,             /* finds left that only the simulator still has */
       PM_SIDE_FIGHT,           /* a fight the story does not need */
       PM_SIDE_SHOP };          /* gear only one shop sells, while it does or once that is over */
typedef struct {
    int32_t kind;               /* PM_SIDE_* */
    int32_t done;
    int32_t area;               /* -1 */
    int32_t ref;                /* PM_SIDE_SEGMENT: 1..18 (its place: PmItems.segment[]); PM_SIDE_GAME: PM_PROG_DRILL.., -1 */
    int32_t count;              /* emails waiting, prizes, finds or shop gear left; 0 */
    char title[PM_NAME];
    char text[PM_DESC];
} PmLogSide;

typedef struct {
    int32_t area;               /* index in PmProgress.area[] */
    int32_t here;
    int32_t left;               /* not found and within reach now (simulator included) */
    int32_t closing;            /* of these: gone for good once the current goal is reached */
    int32_t sim;                /* of these: only through the simulator */
    int32_t lost;               /* gone for good already */
} PmLogPlace;

/* A minigame's prize that is had only once and is not had yet: the page lists them under their game's side goal */
typedef struct {
    int32_t game;               /* PM_PROG_DRILL or PM_PROG_CASINO */
    int32_t later;              /* not to be had yet at this point of the story */
    char name[PM_NAME];
} PmLogPrize;

typedef struct {
    int32_t ready;
    int32_t has_goal;           /* 0: nothing to say (the story's end, or a stretch the table does not know) */
    PmLogGoal goal;
    int32_t closing;            /* finds and Segment Addresses gone for good once the current goal is reached */
    int32_t closing_mails;      /* emails that can no longer be answered then */
    int32_t closing_gear;       /* weapons and accessories no shop sells any more then, and nothing else gives */
    char closing_errand[PM_NAME];       /* a side goal that can no longer be finished then, "" */
    int32_t n_done;
    PmLogGoal done[PM_LOG_DONE];        /* the latest first */
    int32_t n_sides;
    PmLogSide side[PM_LOG_SIDES];       /* open ones first */
    int32_t n_places;
    PmLogPlace place[PM_LOG_PLACES];    /* places seen with something left, the one the party is in first */
    int32_t n_prizes;
    PmLogPrize prize[PM_LOG_PRIZES];    /* of the games the player has the passports of */
} PmLog;

/* What is over the field.  Every change counts up a serial: pcui shows the new thing for a few seconds. */
enum { PM_HUD_NOTE_SIDE_NEW = 1, PM_HUD_NOTE_SIDE_DONE, PM_HUD_NOTE_WARN };
typedef struct {
    volatile uint32_t seq;      /* odd while the game writes it */
    int32_t field;              /* the field is the player's: no event, talk, fight, minigame or window */
    int32_t mode;               /* [game] log_goal: 0 off, 1 when it changes, 2 always */
    uint32_t goal_serial;       /* the goal changed, a save was loaded, or the player asked: show it */
    char title[PM_NAME];        /* "" : none */
    char text[PM_DESC];
    char where[PM_NAME];        /* the area's name, "" */
    uint32_t note_serial;
    int32_t note_kind;          /* PM_HUD_NOTE_* */
    char note[PM_MSG];
} PmLogHud;

#ifdef __cplusplus
static_assert(sizeof(PmLog) % 4 == 0 && sizeof(PmLogHud) % 4 == 0, "");
#else
_Static_assert(sizeof(PmLog) % 4 == 0 && sizeof(PmLogHud) % 4 == 0, "");
void pm_log_publish(PmLog *out);
int pm_log_cmd(const PmCmd *c, PmReply *r);     /* nothing to do: every op is bad */
/* Every frame of the game loop.  fresh: the first since the title (a save loaded, a new game).  Writes *hud when something
   changed. */
void pm_log_tick(PmLogHud *hud, int fresh);
/* The game loop has not come round for a while (the title, a loading, a battle starting): nothing over the field. */
void pm_log_still(PmLogHud *hud);
#endif

#endif
