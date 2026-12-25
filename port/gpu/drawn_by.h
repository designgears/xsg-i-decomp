/* What draws the game ([renderer] engine, port/docs/ENGINE.md): the new engine, or the PS2's graphics chip reproduced
 * (paraLLEl-GS alone, "ps2").  Any other value, as older settings files have, is the new engine (menu/cfg.cpp). */
#ifndef XSG_GPU_DRAWN_BY_H
#define XSG_GPU_DRAWN_BY_H

#include "menu/cfg.h"

namespace xsgdraw {

inline bool Gs() { return xsgcfg::Get("renderer.engine") == "ps2"; }
inline bool Engine() { return !Gs(); }

}  // namespace xsgdraw

#endif
