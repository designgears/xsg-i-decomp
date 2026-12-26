/*
 * The field's map, as data: the ground the leader can walk on in this room, and where the leader and what is worth finding are.
 * The game (minimap.c) publishes it at XSG_GPU_MAP_OFF; xsg-gpu draws the minimap and the large map (port/gpu/ui/minimap.cpp).
 *
 * The plan is the room's own collision (Undulate.c, CurrentColiHead's first direct header): written when it is new or one of
 * its triangles' attributes changed, so a few hundred triangles once a room.  `now` comes with every field frame the player
 * has the controls in; a part that is not written for a few vblanks is off the screen (cutscenes, fights, minigames).
 * Same rules as hud_shared.h: seqlocks, only 32-bit fields.
 */
#ifndef XSG_MAP_SHARED_H
#define XSG_MAP_SHARED_H

#include <stdint.h>

#include "hud_shared.h"

#define XSG_GPU_MAP_OFF (128u << 10)       /* in the header page, after HudShared */

#define MAP_TRIS 2048                       /* the largest room has some 600 */
typedef struct {
    float x[3], y[3], z[3];
    int32_t attr;                           /* the wall-attribute table's entry, low word: 0x1f00 a script trigger, 0xe000 off */
} MapTri;
typedef struct {
    HudHead h;
    int32_t room;                           /* counts the plans: a new value is a new room or a changed one */
    int32_t n;
    MapTri tri[MAP_TRIS];
} MapPlan;

#define MAP_MARKS 64
enum { MAP_MARK_SAVE = 1, MAP_MARK_SHOP, MAP_MARK_CHEST,
       MAP_MARK_DOOR,                       /* a door of the map (init_map_door.c): turn, size, state */
       MAP_MARK_EVS,                        /* the EVS's seat (game.c CheckGameSymbol, symbol 8) */
       MAP_MARK_RETURN };                   /* the way back out of the EVS (symbol 9) */
/* MapNow.mark[].state of a door: its type (init_map_door.c MAP_updateUnitDoor: 1 opens as she comes, 2 only when a script opens
   it, 4 at the button, 5 half way), and whether it stands open */
enum { MAP_DOOR_TYPE = 0xff, MAP_DOOR_OPEN = 0x100 };
/* a shop's: it is the person it is bought from (minimap.c keepers), whose radar blip it stands for */
enum { MAP_MARK_PERSON = 0x200 };
typedef struct {
    HudHead h;
    int32_t shown;                          /* 0..128: the room comes up with the picture after a door */
    int32_t room;                           /* the plan this goes with */
    float x, y, z;                          /* the leader */
    float facing;                           /* radians, as HudRadar's angle: 0 down the world's z */
    float yaw;                              /* the camera's, as HudRadar's yaw: what is ahead of it is up */
    int32_t n;
    struct { int32_t kind; float x, y, z, turn, size; int32_t state; } mark[MAP_MARKS];   /* a door: across it, half its width */
} MapNow;

/* The place the leader is in: its rooms, laid out (areamap.c, areamap_table.h), in eighths of a unit on their sheet.  Written a
   room at a time after the place changes (each one read from the disc), then whenever what is known of it changes. */
#define AREA_ROOMS 24                       /* the largest place has 18 */
#define AREA_LOOPS 640
#define AREA_PTS 7168
#define AREA_DOORS 160
#define AREA_MARKS 32
#define AREA_NAME 48
#define AREA_FINDS 96                       /* the finds left in a place: the Elsa has 48 */
#define AREA_FIND_NAME 32
#define AREA_SHOPS 2                        /* shop rooms in a place: the Elsa and the Kukai Foundation have 2 */
#define AREA_SHOP_TEXT 360
#define AREA_KEYS 8                         /* doors a key item opens, in a place: cf0840 has 3 */
enum { AREA_SEEN = 1,                       /* been there */
       AREA_KNOWN = 2,                      /* a door to it has been seen: its outline, no name */
       AREA_HERE = 4,
       AREA_GOAL = 8 };                     /* where the story goes on (pm_log.h pmLogGoalScene) */
enum { AREA_DOOR_USED = 1, AREA_DOOR_LOCKED = 2 };    /* LOCKED: its trigger was off when last seen, or `why` says */
enum { AREA_SEG_ADDRESS = 1, AREA_SEG_DECODER = 2, AREA_SEG_OPENED = 4 };   /* AreaRoom.segment_state */
typedef struct { int16_t x, z; } AreaPt;
typedef struct {
    int32_t sheet;
    int32_t loop, loops;                    /* its outlines in loop[]: round the ground one way, round a hole the other */
    int32_t state;                          /* AREA_* */
    int32_t found, left, lost;              /* the Progress page's finds in it (pm_progress_room) */
    int16_t segment, segment_state;         /* the Segment Address whose prize is here, 1..18, 0; AREA_SEG_* */
    int16_t decoder, decoder_state;         /* the Segment Address whose decoder is hidden here, 1..18, 0; AREA_SEG_* */
    AreaPt label;                           /* where its name goes */
    int16_t x0, z0, x1, z1;                 /* its bounds */
    char name[AREA_NAME];                   /* the game's (savemap.bin), "" where it has none */
} AreaRoom;
typedef struct { int32_t pt, n; } AreaLoop;
enum { AREA_KIND_DOOR = 0, AREA_KIND_LADDER, AREA_KIND_LIFT };
enum { AREA_WHY_STORY = 1,                  /* a script opens it later: a door only scripts open, or a flag the exit tests */
       AREA_WHY_SEGMENT,                    /* it leads to a Segment Address's prize not yet opened */
       AREA_WHY_KEY,                        /* its script opens it with a key item (MapArea.key[] names it) */
       AREA_WHY_OTHER_SIDE };               /* it is unlocked from the room behind it */
typedef struct {
    int16_t room, to;                       /* indices in room[] */
    AreaPt at;                              /* the exit's strip, or the landing */
    int16_t dx, dz;                         /* the way through, in 1/1024 */
    int16_t kind, state;                    /* AREA_KIND_*, AREA_DOOR_* */
    int16_t trigger, why;                   /* the exit's trigger in the room's ground (-1: a ladder or lift); AREA_WHY_* when shut */
} AreaDoor;
enum { AREA_MARK_SAVE = 1, AREA_MARK_SHOP, AREA_MARK_EVS };
typedef struct { int16_t room, kind; AreaPt at; } AreaMark;
typedef struct { int32_t room; char name[AREA_FIND_NAME]; } AreaFind;   /* what is left in room[], "Med Kit S x2" */
typedef struct {
    int16_t room;                           /* in room[], one the party has been in */
    int16_t things;                         /* what its "Buy" lists now; -1: "Buy" is locked now */
    char names[AREA_SHOP_TEXT];             /* the first of them, a line each, as many as fit */
} AreaShop;
typedef struct {
    HudHead h;
    int32_t place;                          /* areamap_table.h's; -1: none */
    int32_t n, ready;                       /* rooms, and of them read so far */
    int32_t sheets;
    int32_t here;                           /* room[] the leader is in, -1 */
    int32_t goal;                           /* room[] of the story's next step; -1: none or in another place */
    int32_t goal_door;                      /* door[] out of here on the way there, -1 */
    int32_t loops, pts, doors, marks;
    int16_t here_x, here_z, here_turn, pad; /* the room the leader is in: where its origin lies, its quarter turns */
    char area[AREA_NAME];                   /* "Elsa" */
    AreaRoom room[AREA_ROOMS];
    AreaLoop loop[AREA_LOOPS];
    AreaPt pt[AREA_PTS];
    AreaDoor door[AREA_DOORS];
    AreaMark mark[AREA_MARKS];
    int32_t finds;
    AreaFind find[AREA_FINDS];
    int32_t shops;
    AreaShop shop[AREA_SHOPS];
    int32_t keys;
    AreaFind key[AREA_KEYS];                /* room: the door[] an AREA_WHY_KEY is on; name: its key item's, "" until the party has it */
} MapArea;

typedef struct {
    MapPlan plan;
    MapNow now;
    MapArea area;
} MapShared;

#endif
