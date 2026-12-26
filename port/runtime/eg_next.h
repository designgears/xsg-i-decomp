/*
 * The new renderer's time (port/docs/spec/RENDER2.md A5): what the game says of a step beside its picture.  eg_next.cpp sends it,
 * port/gpu/engine/eg_time.cpp takes it.
 *
 * EG_STEP ends a step: all that came since the last one is its picture.  It is sent when the picture is built, not after the vblank it
 * waits for next.  Before it, where that is known, come the figures as they will be in the next step if nobody intervenes (EG_NEXT, one a
 * model: their motions are curves, and their clocks have moved on already), and the third-person camera (EG_LOOK) or the game's own (EG_VIEW).
 */
#ifndef XSG_EG_NEXT_H
#define XSG_EG_NEXT_H

#include <stdint.h>

#include "hud_shared.h"

typedef struct {
    uint32_t frame;             /* xsg_frame when it was built: what the interface and the camera say of it bears this number */
    uint32_t pad;               /* xsg_frame when its pad was read: its time is the end of that vblank (GpuShm vblank0, period) */
    uint32_t built_us, next_us; /* from the pad being read to here; how much of that went into what is next */
    uint32_t looks;             /* 1: the third-person camera's, a HudLook, follows */
    uint32_t show;              /* the width in the GS's pixels this picture is framed at, black beside it; 0: all (wide_frame.c) */
    uint32_t field;             /* a field room by the game's camera, where its set ends beside 4:3 is black (eg_edges.cpp); 2: one whose set does */
    uint32_t shape;             /* the width in the GS's pixels the whole picture is drawn at, a cutscene's shape (scene_shape.c); 0: the window's */
    uint32_t scene;             /* 1: a cutscene (an ev room, the field loop running, no fight; scene_shape.c xsg_scene_cutscene) */
} EgStep;

/* EG_NEXT, then the model's matrices, n of 4 x 4: those that a block's list names (EgMesh.block at 0x30, from 1) */
typedef struct {
    uint32_t slot;              /* EgPart.slot */
    uint32_t model;             /* where the game has the model: its blocks' EgMesh.address lie behind it */
    uint32_t leader, n;         /* leader: 1: the player's figure, 2: and the stick turns her (GameCfPlayerMove), at once */
    float now[4][4], next[4][4];    /* where it stands: model -> world without the size it is drawn in */
} EgNext;

/* EG_LOOK is a HudLook: the camera of the next step without the mouse, whose sums in it are those of this one's. */

/* EG_VIEW, without the third-person camera: the game's own cameras (StudioCamera viewMatrix, world -> clip) as they are and as they will be in
   the next step if nobody intervenes, made by the same camera code once more.  One for each camera in use. */
typedef struct {
    float now[4][4], next[4][4];
} EgView;

#endif
