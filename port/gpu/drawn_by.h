/* What draws the game ([renderer] engine, port/docs/ENGINE.md): the new engine, or the PS2's graphics chip reproduced
 * (paraLLEl-GS alone, "ps2").  In builds with XSG_CLASSIC, [debug] classic = 1 puts the classic native renderer in the
 * engine's place, for comparing them.  Older settings files are read so by menu/cfg.cpp. */
#ifndef XSG_GPU_DRAWN_BY_H
#define XSG_GPU_DRAWN_BY_H

#include "menu/cfg.h"

namespace xsgdraw {

inline bool Gs() { return xsgcfg::Get("renderer.engine") == "ps2"; }
inline bool Classic() { return XSG_CLASSIC && !Gs() && xsgcfg::GetBool("debug.classic"); }
inline bool Engine() { return !Gs() && !Classic(); }

}  // namespace xsgdraw

#endif
