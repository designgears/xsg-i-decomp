/*
 * The native PC menu: the Progress page, what of the game has been found and done.  The PS2 has nothing like it.
 *
 * Everything is counted from the save's own flags and the disc's own tables.  Which find lies in which room, and when the
 * story lets the party in, comes from the scene scripts (pm_progress_table.h; port/docs/spec/progress.md says how and what was
 * left out).  That a room can be entered does not say that no door in it is locked.
 *
 * Names are always filled in: the UI hides those of places and things the player has not seen (PmProgressArea.seen,
 * PmProgressFind.state) unless [game] progress_show_all is on.
 */
#ifndef XSG_PM_PROGRESS_H
#define XSG_PM_PROGRESS_H

#include "pm.h"

#define PM_PROGRESS_AREAS 12
#define PM_PROGRESS_FINDS 280
#define PM_PROGRESS_SEGMENTS 18

/* What is counted.  Every one is something that is had once and stays had. */
enum { PM_PROG_STORY = 0,       /* the story's events */
       PM_PROG_FINDS,           /* boxes and things lying in the rooms, without the prizes behind Segment Addresses */
       PM_PROG_SEGMENTS,        /* Segment Addresses opened */
       PM_PROG_DRILL,           /* the drill's prizes that are there only once */
       PM_PROG_CASINO,          /* the casino's prizes that are sold only once */
       PM_PROG_CARDS,           /* different cards of Xenocard */
       PM_PROG_GNOSIS,          /* Gnosis in the U.M.N. database (defeated once) */
       PM_PROG_KEYWORDS,        /* its keywords */
       PM_PROG_ETHER,           /* Ethers known to the character whose own they are */
       PM_PROG_TECH,            /* Tech Attacks learned */
       PM_PROG_AGWS,            /* A.G.W.S. that can stay with the party */
       PM_PROG_KINDS };

typedef struct {
    int32_t seen;               /* the player has come across this kind of thing */
    int32_t found, total;       /* total 0: could not be read from the disc */
    int32_t open;               /* of those left: within reach now; -1: not known */
    int32_t lost;               /* of those left: cannot be had any more in this game */
} PmProgressKind;

typedef struct {
    char name[PM_NAME];
    int32_t seen;               /* the story has been there */
    int32_t here;               /* the party is there */
    int32_t found, total;       /* PM_PROG_FINDS and the prizes behind Segment Addresses */
    int32_t open;               /* of those left: within reach now, */
    int32_t sim;                /* ... of these: only through the simulator, from an E.V.S. point */
    int32_t lost;
    int32_t room;               /* left in the very room the party is in */
} PmProgressArea;

enum { PM_FIND_FOUND = 0,
       PM_FIND_OPEN,            /* its room can be entered now */
       PM_FIND_SIM,             /* ... only through the simulator */
       PM_FIND_LATER,           /* not yet, or not at this point of the story */
       PM_FIND_LOST };          /* its room is closed for good */
typedef struct {
    int32_t area;               /* index in area[]; -1: the drill */
    int32_t state;              /* PM_FIND_* */
    int32_t packed;             /* PM_PACK; 0: money */
    int32_t look;               /* PM_LOOK_* */
    int32_t count;              /* how many, or how much money */
    int32_t segment;            /* 1..18: the prize behind that Segment Address; 0 */
    int32_t room;               /* it is in the room the party is in */
    char name[PM_NAME];
} PmProgressFind;

typedef struct {
    int32_t area;
    int32_t address, decoder, opened;
    int32_t state;              /* PM_FIND_*: of what is still missing, the part that is hardest to come by */
    int32_t lost_decoder;       /* PM_FIND_LOST because its decoder cannot be had any more */
} PmProgressSegment;

typedef struct {
    int32_t found, total;
} PmProgressPart;

typedef struct {
    int32_t ready;              /* 0: the disc's tables could not be read yet */
    int32_t permille;           /* the overall figure: the mean of the kinds' shares, each counting the same */
    int32_t mails, mails_unread;
    int32_t mails_waiting;      /* received ones Shion can still answer, */
    int32_t mails_until;        /* ... and how many events of the story the first of them waits for */
    int32_t finds;
    PmProgressKind kind[PM_PROG_KINDS];
    PmProgressArea area[PM_PROGRESS_AREAS];
    PmProgressSegment segment[PM_PROGRESS_SEGMENTS];
    PmProgressPart ether[PM_CHARS], tech[PM_CHARS];   /* by party id: that character's share */
    PmProgressFind find[PM_PROGRESS_FINDS];     /* by area */
} PmProgress;

#ifdef __cplusplus
static_assert(sizeof(PmProgress) % 4 == 0, "");
#else
_Static_assert(sizeof(PmProgress) % 4 == 0, "");
void pm_progress_open(void);    /* after the other pages': the Ether tree and the segments' texts are read by theirs */
void pm_progress_publish(PmProgress *out);
int pm_progress_cmd(const PmCmd *c, PmReply *r);        /* there is nothing to do here: every op is bad */
/* Every frame of the game loop.  1: a sentence for the player, once on coming into an area where something is left
   ([game] progress_hints). */
int pm_progress_hint(char *msg, int size);
/* For the Log (pm_log.c), from the scripts' tables and the flags alone (no disc): by area, finds not had yet that are within
   reach at the story's point now (*left, the simulator's in *sim), how many of those are gone for good at point `later`
   (*closing), and how many are gone already (*lost).  Arrays of PM_PROGRESS_AREAS.  Returns the sum of *closing. */
int pm_progress_closing(int later, int *left, int *sim, int *closing, int *lost);
int pm_progress_area_of(int scene);     /* the area a room is in (PmProgress.area[]), -1: none (the drill, the tests) */
int pm_progress_find_area(int no, char *name, int size);  /* the area a find (ItemBoxTbl's index) lies in, and its name; -1 */
void pm_progress_room(const short *scenes, int n, int *found, int *left, int *lost);
/* For the area map: the finds of one area (PmProgress.area[]) not had yet, lost ones included, each with the rooms it can lie
   in (one room's scenes: its copy in the simulator, the same room at other points of the story; 0 ends them).  Names are always
   filled in: hide them as the Progress page does (PmProgressFind.state).  Returns how many were written, max at most. */
typedef struct {
    short scene[4];
    PmProgressFind find;
} PmProgressMissing;
int pm_progress_missing(int area, PmProgressMissing *out, int max);
enum { PM_SEG_ADDRESS = 1, PM_SEG_DECODER = 2, PM_SEG_OPENED = 4 };   /* found, its decoder had, opened */
int pm_progress_room_segment(const short *scenes, int n, int *state);
#endif

#endif
