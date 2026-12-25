/* The native PC UI: Map.  The area map of the place the party is in (ui/areamap.cpp), the room chosen on it, and the places
 * of the whole game: which have been reached and what is left in each, as the Progress page counts it (pm_progress.c). */
#include "app.h"

#include "../menu/cfg.h"
#include "../ui/hud.h"

#include <algorithm>
#include <string>

namespace pcui {
namespace {

int g_place = -1;     // the place whose card is up instead of the room's; -1: none
int g_room = -1;      // the room chosen on the map when that was: choosing another one brings its card back

/* One place of the game: its name once reached, what was found of it, what is left within reach and what is lost */
void Place(const PmProgressArea& a, const R& r, bool chosen) {
    const bool seen = a.seen || xsgcfg::GetBool("game.progress_show_all");
    Slab(r, chosen ? kCurrent : Over(r) ? kHover : kPlain);
    if (a.here && !chosen) Fill(r, c::kRaised, 9);
    Icon(kIcoS, a.here ? ic::kMapPin : ic::kPlanet, r.x + 20, r.cy(), a.here ? xsgui::mapc::kYou : seen ? c::kText2 : c::kText3);   // the map's colours: white is the player
    const std::string got = Group(a.found) + " / " + Group(a.total);
    const float gw = Text(kNum, r.r() - 12, r.cy(), a.found == a.total && a.total ? c::kUp : seen ? c::kText : c::kText3, got.c_str(), kRt);
    std::string left;
    if (seen && a.open > 0) left = std::to_string(a.open) + " within reach";
    if (seen && a.lost > 0) left += (left.empty() ? "" : ", ") + std::to_string(a.lost) + " lost";
    const float lw = left.empty() ? 0 : Text(kMicro, r.r() - 24 - gw, r.cy(), a.lost ? c::kDown : c::kText2, left.c_str(), kRt) + 16;
    Text(kRow, r.x + 48, r.cy(), seen ? c::kText : c::kText3, seen ? a.name : "Not reached yet", kL, r.w - 72 - gw - lw);
}

/* The chosen place: what is left in it and where, as far as the player may know it */
void PlaceCard(const PmProgressArea& a, const R& box) {
    Panel(box);
    const R d = box.in(28, 22);
    const bool seen = a.seen || xsgcfg::GetBool("game.progress_show_all");
    Text(kHead, d.x, d.y + 20, seen ? c::kText : c::kText3, seen ? a.name : "Not reached yet", kL, d.w);
    float y = d.y + 62;
    if (a.here) Chip(d.x, y, "You are here", c::kText, c::kInk), y += 58;
    auto row = [&](const char* label, int n, ImU32 col) {
        Text(kRow, d.x, y, c::kText2, label);
        Num(kNum, d.r(), y, col, n);
        y += 40;
    };
    row("Found", a.found, c::kText);
    row("Left", a.total - a.found, a.total > a.found ? xsgui::mapc::kFind : c::kText3);
    if (!seen) return;
    if (a.open > 0) row(a.sim > 0 ? "Within reach (some by simulator)" : "Within reach", a.open, c::kText);
    if (a.lost > 0) row("Lost for good", a.lost, c::kDown);
    if (a.here && a.room > 0) row("Left in this room", a.room, xsgui::mapc::kFind);
}

}  // namespace

void PageMap(const R& body) {
    const bool fresh = Entered();
    R b = body;
    if (xsgui::AreaReady() && xsgui::AreaSheets() > 1) xsgui::MapLevels(b.top(48, 12));
    R side = b.right(std::clamp(b.w * 0.3f, 400.0f, 540.0f), 24);
    const R legend = b.bottom(b.w < 1000 ? 152 : 116, 10);     // four lines at 4:3, three when wider
    xsgui::AreaView(b, true, fresh);
    if (xsgui::AreaReady()) {
        xsgui::AreaLegend(legend);
        Hint(kOk, "Back to you");
        Hint(kPrevSub, "Zoom out");
        Hint(kNextSub, "Zoom in");
        xsgui::MapChests();
    }
    const PmProgress& p = S().progress;
    const int room = xsgui::AreaChosen();
    if (fresh || room != g_room) g_place = -1, g_room = room;
    if (p.ready && g_place >= 0) {
        Hint(kMenu, "Next place");
        PlaceCard(p.area[g_place], side.top(300, 18));
    } else {
        if (p.ready) Hint(kMenu, "Places");
        xsgui::AreaRoomCard(side.top(300, 18));
    }
    // the places' cards in turn by pad and keys, as a click on a place does; after the last, the room's again
    if (p.ready && Hit(kMenu)) g_place = g_place + 1 < PM_PROGRESS_AREAS ? g_place + 1 : -1, Sfx(PM_SFX_MOVE);
    Panel(side);
    R in = side.in(20, 14);
    Heading(in.x, in.y + 14, "Places", in.w);
    in.top(40);
    if (!p.ready) return;
    const float row = std::min(52.0f, in.h / float(PM_PROGRESS_AREAS));
    for (int i = 0; i < PM_PROGRESS_AREAS; ++i) {
        const R r = in.top(row);
        Place(p.area[i], r, i == g_place);
        if (Clicked(r)) g_place = i == g_place ? -1 : i, Sfx(PM_SFX_MOVE);
    }
}

}  // namespace pcui
