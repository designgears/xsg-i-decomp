/* Color-blind-safe marks (color_safe.h) */
#include "color_safe.h"
#include "ui.h"
#include "../menu/cfg.h"

namespace pcui::safe {

bool On() {
    static unsigned at = ~0u;
    static bool on;
    if (at != xsgcfg::Version()) at = xsgcfg::Version(), on = xsgcfg::GetBool("display.color_safe");   // read for every mark: only on a change
    return on;
}

/* Sky blue and orange (and the moves' own blue) stay apart in every kind of color blindness; the light gray of a command differs
   from both in brightness */
ImU32 Friend() { return On() ? IM_COL32(86, 180, 233, 255) : c::kHp; }
ImU32 Foe() { return On() ? IM_COL32(230, 159, 0, 255) : c::kDown; }
ImU32 Lost() { return On() ? Fade(c::kText, 0.7f) : Fade(c::kDown, 0.85f); }
ImU32 Up() { return On() ? Friend() : c::kUp; }
ImU32 Down() { return On() ? Foe() : c::kDown; }
ImU32 MoveKind(int kind, ImU32 own) {
    if (!On()) return own;
    return kind == 2 ? IM_COL32(170, 178, 194, 255) : kind == 1 ? IM_COL32(230, 159, 0, 255) : own;   // physical is blue already
}

}  // namespace pcui::safe
