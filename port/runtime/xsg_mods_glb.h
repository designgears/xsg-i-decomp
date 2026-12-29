/*
 * A glTF model made into the game's files (port/runtime/mods_glb.c; port/docs/MODS.md, "Models"): what
 * port/tools/mods/xsg_models.py import writes, byte for byte, done by the game itself.  No file is touched here:
 * the callers hand the bytes in and take them out (mods_models.c in the game, the checks in .work beside it).
 */
#ifndef XSG_MODS_GLB_H
#define XSG_MODS_GLB_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Changes whenever what the conversion writes may change: the cache keeps nothing made by another. */
#define XSG_GLB_VERSION "xsg-glb 3"

/* A picture of the file larger than the PS2's texture area takes: the new graphics engine draws this one in place of the
 * small one (port/gpu/engine/eg_surface.cpp Key: the hash of the small one's texels as the .xtx has them).  Or a material's
 * normals or metal and roughness, which only the new engine draws, by the key of the picture they lie on. */
typedef struct {
    uint64_t key;
    int map;                    /* 0: the picture; 1: its normals (glTF's normalTexture); 2: glTF's metallicRoughnessTexture */
    int w, h;                   /* of png */
    const uint8_t *png;         /* the file's own PNG when it is of the small one's shape, else NULL: rgba */
    size_t png_size;
    uint8_t *rgba;              /* malloc'd, 255 = opaque, when the file's is of another shape */
    char name[64];              /* the material's */
} XsgGlbPicture;

typedef struct {
    const uint8_t *glb;         /* the file: .glb, or a .gltf whose buffers and pictures are inside it */
    size_t glb_size;
    const uint8_t *lex;         /* the disc's .lex of the model it stands for */
    size_t lex_size;
    const uint8_t *xtx;         /* its pictures as they are now: the disc's .xtx or a mod's, NULL when it has none */
    size_t xtx_size;
    size_t room;                /* the size of the disc's .xtx: what the game keeps for it */
    const char *name;           /* the .lex's path without the extension, as on the disc ("char\\pc\\shion4") */
    const uint64_t (*others)[2];    /* the (TEX0, CLAMP) other models read from the same .xtx (a body's faces) */
    int nothers;
    int may_release;            /* 1: the pictures neither this model nor `others` reads may make room (xsg_models.py others) */
    const float (*normals)[4];  /* the program's s_aNormalTbl: 114 unit normals some parts without joints name by number */
    int nnormals;
    void (*log)(void *ctx, const char *line);   /* each line of what xsg_models.py would print, without the "  " */
    void *log_ctx;
} XsgGlbIn;

typedef struct {
    uint8_t *lex;               /* malloc'd, as xsg_models.py writes it (Split.file()) */
    size_t lex_size;
    uint8_t *xtx;               /* malloc'd, NULL when the model's pictures stay as they were */
    size_t xtx_size;
    XsgGlbPicture *pictures;    /* malloc'd */
    int npictures;
    char why[300];              /* when it fails: in plain words, one line */
} XsgGlbOut;

/* 0 and out filled, or -1 and out->why.  Any input at all: a damaged or hostile file fails, it does not crash. */
int xsg_glb_convert(const XsgGlbIn *in, XsgGlbOut *out);
void xsg_glb_free(XsgGlbOut *out);

/* The (TEX0, CLAMP) of each part of a .lex drawn with a picture, malloc'd: what a model that shares the .xtx reads
 * of it (the others above).  0, or -1 for a file that is not a model. */
int xsg_glb_lex_pictures(const uint8_t *lex, size_t size, uint64_t (**pairs)[2], int *npairs);

/* The key the new engine gives a picture of w x h RGBA8 texels (alpha 0x80 = 1.0), as eg_surface.cpp Key. */
uint64_t xsg_glb_texture_key(const uint8_t *rgba, int w, int h);

#ifdef __cplusplus
}
#endif

#endif
