/* The native PC UI: Map.  The area map of the place the party is in (ui/areamap.cpp), the room chosen on it, and the places
 * of the whole game: which have been reached and what is left in each, as the Progress page counts it (pm_progress.c). */
#include "app.h"

#include "../menu/cfg.h"
#include "../ui/hud.h"

#include <algorithm>
#include <string>

namespace pcui {
namespace {

/* One place of the game: its name once reached, what was found of it, what is left within reach and what is lost */
void Place(const PmProgressArea& a, const R& r) {
    const bool seen = a.seen || xsgcfg::GetBool("game.progress_show_all");
    if (a.here) Fill(r, c::kRaised, 9);
    Icon(kIcoS, a.here ? ic::kMapPin : ic::kPlanet, r.x + 20, r.cy(), a.here ? c::kGold : seen ? c::kText2 : c::kText3);
    const std::string got = Group(a.found) + " / " + Group(a.total);
    const float gw = Text(kNum, r.r() - 12, r.cy(), a.found == a.total && a.total ? c::kGold : seen ? c::kText : c::kText3, got.c_str(), kRt);
    std::string left;
    if (seen && a.open > 0) left = std::to_string(a.open) + " within reach";
    if (seen && a.lost > 0) left += (left.empty() ? "" : ", ") + std::to_string(a.lost) + " lost";
    const float lw = left.empty() ? 0 : Text(kMicro, r.r() - 24 - gw, r.cy(), a.lost ? c::kDown : c::kText2, left.c_str(), kRt) + 16;
    Text(kRow, r.x + 48, r.cy(), seen ? c::kText : c::kText3, seen ? a.name : "Not reached yet", kL, r.w - 72 - gw - lw);
}

}  // namespace

void PageMap(const R& body) {
    const bool fresh = Entered();
    R b = body;
    if (xsgui::AreaReady() && xsgui::AreaSheets() > 1) xsgui::MapLevels(b.top(48, 12));
    R side = b.right(std::clamp(b.w * 0.3f, 400.0f, 540.0f), 24);
    const R legend = b.bottom(116, 10);     // three lines at 4:3
    xsgui::AreaView(b, true, fresh);
    if (xsgui::AreaReady()) {
        xsgui::AreaLegend(legend);
        Hint(kOk, "Back to you");
        Hint(kPrevSub, "Zoom out");
        Hint(kNextSub, "Zoom in");
        xsgui::MapChests();
    }
    xsgui::AreaRoomCard(side.top(300, 18));
    Panel(side);
    R in = side.in(20, 14);
    Heading(in.x, in.y + 14, "Places", in.w);
    in.top(40);
    const PmProgress& p = S().progress;
    if (!p.ready) return;
    const float row = std::min(52.0f, in.h / float(PM_PROGRESS_AREAS));
    for (int i = 0; i < PM_PROGRESS_AREAS; ++i) Place(p.area[i], in.top(row));
}

}  // namespace pcui
