/*
 * Which VU1 program of the model library a part is drawn with, by the set of microcode and the address it is started at
 * (VU1_PROGRAMS.md, section 1).  eg_part.vert does what they do.
 */
#ifndef XSG_EG_PROGRAM_H
#define XSG_EG_PROGRAM_H

#include <cstdint>

namespace eg {

enum { kStrip = 0, kSkin = 1, kLit = 2 };               /* the three batch headers: 0x0170, 0x0188, 0x05e8 */
struct Program {
    int layout;         /* of its batches: kStrip, kSkin, kLit */
    int group;          /* 0..3 with bones: up to four, one, two, two or one; 4 lit in the part's own space; 5 light painted into the colours */
    int variant;        /* 0 plain, 1 shine, 2 shine as a second strip, 3 shine and a mirrored picture as a second strip (six kicks) */
    int face;           /* 1 only the front, 2 only the back */
    int style;          /* kPoints .. */
};
enum : int {            /* (eg_part.vert has the same) */
    kPoints = 1,        /* three point lights added */
    kProjected = 2,     /* set 3: a texture thrown from a light */
    kScreen = 4,        /* set 1: its matrix goes to the GS's coordinates */
    kPalette = 8,       /* normals by number (EG_NORMALS) */
    kFlat = 16,         /* one colour */
    kShadow = 32,       /* only what faces the light, a normal for each batch */
    kSet4 = 64,         /* that set's own limits */
};

/* false: none of ours, the part is drawn from the vertices the game sends the GS */
bool Find(uint32_t family, uint32_t entry, Program* o);

}  // namespace eg

#endif
