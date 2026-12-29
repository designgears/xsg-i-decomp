/*
 * What the game tells the new renderer ([renderer] engine = new; port/docs/spec/RENDER2.md A2), in the ring of gpu_ipc.h:
 * GPU_MSG_EG, a = EG_*, b = the asset's id.  In the order of the stream, between the GIF messages: the GS registers a part is
 * drawn with are those that the GIF data before it has set.
 *
 * A part is one block of a model, drawn with one VU1 program of the model library.  Assets (meshes, texture sets) go once, before
 * the first part that uses them, and again under another id when the game has something else at that address.
 */
#ifndef XSG_EG_IPC_H
#define XSG_EG_IPC_H

#include <stdint.h>

enum {
    EG_MESH = 1,        /* b = id; EgMesh, then the block's VIF codes (UNPACKs and an MSCNT for each strip) as in the file */
    EG_SET = 2,         /* b = id; EgSet, its EgUpload[], then their data */
    EG_PART = 3,        /* EgPart, then joints * 4 quadwords: the matrices at VU1 quadword 732 and on */
    EG_CAMERA = 4,      /* b = id (0..63, used again); EgCamera */
    EG_NORMALS = 5,     /* 114 quadwords, once: the directions that sets 3 and 4 look a normal up in (VU1 quadword 848 and on) */
    EG_STEP = 6, EG_NEXT = 7, EG_LOOK = 8, EG_VIEW = 12,     /* eg_next.h */
    EG_ALONE = 9,       /* b = 1: from here on only what the new renderer needs comes, no batches of VU1's; 0: everything again */
    EG_LAY = 10,        /* b = a set's id: it lies in the texture area from here on (alone; else its uploads come as GIF data) */
    EG_FORGET = 11,     /* b = a mesh's or set's id: the game has no more use for it, and never names it again */
};

#define EG_BLOCK 0x190u
typedef struct {
    uint32_t bytes, address;        /* of the VIF codes; address: where the game has them, only for the log */
    uint32_t pad[2];
    uint8_t block[EG_BLOCK];        /* the block's header as in the file: names at 0 (block) and 0x150 (texture), flags, GS state */
} EgMesh;

/* A texture set: what the game uploads into its texture area, as it lies in the file.  Block numbers are the GS's own. */
typedef struct {
    uint32_t n, bytes, address, pad;
} EgSet;
typedef struct {
    uint32_t dbp, dbw, psm, w, h;   /* BITBLTBUF and TRXREG */
    uint32_t at, size, xy;          /* in the data; TRXPOS: x | y << 16 */
} EgUpload;

typedef struct {
    float vp[4][4];                 /* world -> clip, rows as VU0 holds them */
    float scale[4], offset[4], pos[4];
    uint32_t free, pad[3];          /* the player's camera: polygons near it are cut, the game's own drops them whole (WholeAdc, gs_bridge.cpp) */
} EgCamera;

#define EG_CONST_QW0 962u
#define EG_CONST_NQW 62u            /* 962..1023: all constants of the programs (VU1_PROGRAMS.md, section 2) */
typedef struct {
    uint32_t slot, spare, kind, block;      /* whose it is: the actor (1..64) or 0, the map's number + 1 (0 or anything in old recordings), EG_KIND_* | line of sky_kinds.h << 8 | its shadow, kind << 16, alpha << 24
                                               (act_2.h shadow_kind: 0 none), the block in its model */
    uint32_t mesh, set, camera, joints;     /* ids; set 0: none was ever uploaded; joints: matrices that follow */
    uint32_t family, entry;                 /* the microcode set (0..6, VU1_PROGRAMS.md) and the program's address in it */
    uint32_t status, level;                 /* NmlModelRenderState render_status, render_level */
    float place[4][4];                      /* model -> world (status & 1), else nothing */
    float q[EG_CONST_NQW][4];               /* as the program finds them */
} EgPart;
enum { EG_KIND_MODEL = 0, EG_KIND_ACTOR = 1, EG_KIND_BESIDE = 2 };   /* BESIDE (with either): drawn beside the 4:3 picture alone (freecam_patch.cpp) */

#endif
