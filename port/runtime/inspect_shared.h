/*
 * The inspector (port/docs/MENU.md "Looking inside"): what is in the room and what the game is doing, as data for people who
 * mod or test it.  The game (inspect.cpp) publishes it at XSG_GPU_INSPECT_OFF while xsg-gpu shows the inspector
 * (port/gpu/ui/inspect.cpp) and asks for it (`want`); with [display] inspector off it does nothing at all.  It only reads the
 * game: nothing here changes a value.  Same rules as hud_shared.h: a seqlock, only 32-bit fields and char arrays.
 */
#ifndef XSG_INSPECT_SHARED_H
#define XSG_INSPECT_SHARED_H

#include <stdint.h>

#include "gpu_ipc.h"
#include "hud_shared.h"

#define INS_PATH 80                         /* a disc file's path, under data\ */
#define INS_NAME 40
#define INS_FLAGS 24
#define INS_ACTORS 64
#define INS_THREADS 48
#define INS_SOUNDS 12
#define INS_FILES 40

/* A story flag that changed: its first bit and width (xgl_flags.c xglFlagsSet), what it was and is */
typedef struct {
    int32_t bit, count, was, now;
    uint32_t frame;
    char by[INS_NAME];                      /* the script that set it ("Class.method"), "" the game's own code */
} InsFlag;

enum { INS_ACT_PERSON = 1, INS_ACT_LEADER = 2, INS_ACT_HIDDEN = 4, INS_ACT_HELD = 8 /* a weapon, a staff: held by `parent` */,
       INS_ACT_SEEN = 16 /* sx, sy are on the picture */, INS_ACT_MOD = 32 /* its model's file came from a mod */ };
typedef struct {
    int32_t slot;                           /* in the game's 64 actors; the new engine's object id is slot + 1 */
    int32_t flags;                          /* INS_ACT_* */
    int32_t parent;                         /* the actor that holds it, -1 */
    int32_t motion;                         /* the animation it plays (its number in the model's motion data), -1 */
    float x, y, z, facing;                  /* metres; radians, as MapNow.facing */
    int32_t sx, sy;                         /* its middle on the picture, in the game's 512 x 448 (x16), when SEEN */
    float sight, sight_width, sight_dir;    /* a field enemy's (enemy_1.c Check_InsideFan): how far it sees in metres (0: not an
                                               enemy), the fan's width in degrees, where its middle points (radians, as facing) */
    char name[INS_NAME];                    /* the script class it is ("Chr", "Enepc"...) or its talk handler, "" none */
    char model[INS_PATH];                   /* the file its model was read from, "" not known */
} InsActor;

typedef struct {
    int32_t actor;                          /* the actor it runs for, -1 */
    int32_t kind;                           /* chr.h JThread.kind: 0 the scene's VM, 1 a character's, 2 the stage's, 4 Thread.create */
    int32_t pc;                             /* the byte offset in its method's code, -1 not known */
    int32_t depth;                          /* calls deep */
    int32_t waiting;                        /* it waits (chr.h JThread.wait_kind), 0 it runs */
    char cls[INS_NAME];
    char method[INS_NAME];
    char file[INS_PATH];                    /* the file its class came from, "" not known */
} InsThread;

/* What xsg-gpu draws the world with (InspectShared.lines) */
enum { INS_LINE_WALLS = 1, INS_LINE_FLOOR = 2, INS_LINE_DOORS = 4 /* and the scripts' trigger areas */, INS_LINE_SIGHT = 8 };
enum { INS_SND_MUSIC = 1, INS_SND_EFFECTS, INS_SND_STREAM };
typedef struct {
    int32_t kind;                           /* INS_SND_* */
    int32_t channel;                        /* the game's sequence channel (music) or effect bank (effects), -1 a stream */
    int32_t id;                             /* the sound driver's handle, -1 a stream */
    int32_t mod;                            /* its file came from a mod */
    char file[INS_PATH];
} InsSound;

enum { INS_FILE_READ = 1, INS_FILE_STREAM, INS_FILE_MOD = 0x100 /* a mod's file was read instead (`from`) */,
       INS_FILE_TEXT = 0x200 /* the disc's, with a mod's texts or tables in it */ };
typedef struct {
    uint32_t frame;                         /* the vblank it was opened at */
    int32_t kind;                           /* INS_FILE_* */
    uint32_t size;                          /* bytes, 0 not known */
    char path[INS_PATH];                    /* as the game names it, under data\ */
    char from[INS_PATH];                    /* the mod and its file, "" the disc's */
} InsFile;

typedef struct {
    HudHead h;
    char scene[16];                         /* "cf2130", "ev1010" (rooms.c) */
    char map[24];                           /* the map's name, "" none */
    int32_t field;                          /* there is a leader in a field */
    float x, y, z, facing;                  /* the leader's */
    int32_t cam;                            /* the field camera's projection follows (mouse.cpp Project): world row vector times
                                               view, over w, times scale plus offset, less 1792 and 1824, is the 512 x 448 picture */
    float view[16], scale[2], offset[2];
    int32_t flags, actors, threads, sounds, files;
    InsFlag flag[INS_FLAGS];                /* newest first */
    InsActor actor[INS_ACTORS];
    InsThread thread[INS_THREADS];
    InsSound sound[INS_SOUNDS];
    InsFile file[INS_FILES];                /* newest first */
} InsNow;

typedef struct {
    volatile uint32_t want;                 /* xsg-gpu: nonzero while the inspector is shown; the game publishes `now` then */
    volatile uint32_t gen;                  /* xsg-gpu: bumped to ask for the lists to start afresh (flags, files) */
    volatile uint32_t lines;                /* xsg-gpu: INS_LINE_* it draws the world with; the game publishes `now` then too */
    uint32_t reserved[13];
    InsNow now;
} InspectShared;

/* Its own block after the others (gpu_ipc.h XSG_GPU_SHM_SIZE) */
#define XSG_GPU_INSPECT_OFF (XSG_GPU_ACH_OFF + XSG_GPU_ACH)

#ifdef __cplusplus
static_assert(sizeof(InspectShared) <= XSG_GPU_INSPECT, "inspector block");
#else
_Static_assert(sizeof(InspectShared) <= XSG_GPU_INSPECT, "inspector block");
#endif

#endif
