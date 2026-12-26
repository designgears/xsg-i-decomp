/*
 * What the new renderer leaves out of its pictures, by reason and by name ([debug] engine_drops): so that something missing can be found
 * from the log of a run, without pictures.  A line when a kind of draw starts being left out, one with its count when it stops.
 */
#ifndef XSG_EG_DROPS_H
#define XSG_EG_DROPS_H

#include <cstdint>

namespace eg::drops {

enum Reason {
    kNoMesh,            /* a part whose model never came, or was forgotten */
    kLayout,            /* a part whose model was made for another program */
    kNoImage,           /* a part whose texture has no name */
    kPrimTexture,       /* a GS prim whose texture has no name */
    kCopyFormat,        /* a copy between buffers in a format not followed */
    kUnlaid,            /* a texture that reads texels its set never wrote (counted once, when it is made) */
    kReasons
};

bool On();
void Count(Reason r, const char* name, const char* texture = nullptr);      /* a model's block and texture, or a prim's texture */
void Step(uint32_t vsync);      /* after each picture's draws are known */

}  // namespace eg::drops

#endif
