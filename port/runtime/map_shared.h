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
enum { MAP_MARK_SAVE = 1, MAP_MARK_SHOP, MAP_MARK_CHEST };
typedef struct {
    HudHead h;
    int32_t shown;                          /* 0..128: the room comes up with the picture after a door */
    int32_t room;                           /* the plan this goes with */
    float x, y, z;                          /* the leader */
    float facing;                           /* radians, as HudRadar's angle: 0 down the world's z */
    float yaw;                              /* the camera's, as HudRadar's yaw: what is ahead of it is up */
    int32_t n;
    struct { int32_t kind; float x, y, z; } mark[MAP_MARKS];
} MapNow;

/* The place the leader is in: its rooms, laid out (areamap.c, areamap_table.h), in eighths of a unit on their sheet.  Written a
   room at a time after the place changes (each one read from the disc), then whenever what is known of it changes. */
#define AREA_ROOMS 24                       /* the largest place has 18 */
#define AREA_LOOPS 640
#define AREA_PTS 7168
#define AREA_DOORS 160
#define AREA_MARKS 32
#define AREA_NAME 48
enum { AREA_SEEN = 1,                       /* been there */
       AREA_KNOWN = 2,                      /* a door to it has been seen: its outline, no name */
       AREA_HERE = 4,
       AREA_GOAL = 8 };                     /* where the story goes on (pm_log.h pmLogGoalScene) */
enum { AREA_DOOR_USED = 1, AREA_DOOR_LOCKED = 2 };
enum { AREA_SEG_ADDRESS = 1, AREA_SEG_DECODER = 2, AREA_SEG_OPENED = 4 };   /* AreaRoom.segment_state */   /* LOCKED: its trigger was off when last seen */
typedef struct { int16_t x, z; } AreaPt;
typedef struct {
    int32_t sheet;
    int32_t loop, loops;                    /* its outlines in loop[]: round the ground one way, round a hole the other */
    int32_t state;                          /* AREA_* */
    int32_t found, left, lost;              /* the Progress page's finds in it (pm_progress_room) */
    int16_t segment, segment_state;         /* the Segment Address whose prize is here, 1..18, 0; AREA_SEG_* */
    AreaPt label;                           /* where its name goes */
    int16_t x0, z0, x1, z1;                 /* its bounds */
    char name[AREA_NAME];                   /* the game's (savemap.bin), "" where it has none */
} AreaRoom;
typedef struct { int32_t pt, n; } AreaLoop;
enum { AREA_KIND_DOOR = 0, AREA_KIND_LADDER, AREA_KIND_LIFT };
typedef struct {
    int16_t room, to;                       /* indices in room[] */
    AreaPt at;                              /* the exit's strip, or the landing */
    int16_t dx, dz;                         /* the way through, in 1/1024 */
    int16_t kind, state;                    /* AREA_KIND_*, AREA_DOOR_* */
} AreaDoor;
enum { AREA_MARK_SAVE = 1, AREA_MARK_SHOP };
typedef struct { int16_t room, kind; AreaPt at; } AreaMark;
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
} MapArea;

typedef struct {
    MapPlan plan;
    MapNow now;
    MapArea area;
} MapShared;

#endif
