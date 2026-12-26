/* The native PC UI: Map.  The area map of the place the party is in (ui/areamap.cpp), the room chosen on it, and the places
 * of the whole game: which have been reached and what is left in each, as the Progress page counts it (pm_progress.c). */
#include "aloud.h"
#include "app.h"

#include "../menu/cfg.h"
#include "../ui/hud.h"

#include <algorithm>
#include <string>

namespace pcui {
namespace {

int g_place = -1;     // the place whose card is up instead of the room's; -1: none
List g_places;        // the rows of the places reached
int g_room = -1;      // the room chosen on the map when that was: choosing another one brings its card back

bool Shown(const PmProgressArea& a) { return a.seen || xsgcfg::GetBool("game.progress_show_all"); }

/* One place of the game reached: its name, what was found of it, what is left within reach and what is lost */
void Place(const PmProgressArea& a, const R& r, bool chosen) {
    const bool seen = Shown(a);
    Slab(r, chosen ? kCurrent : Over(r) ? kHover : kPlain);
    if (a.here && !chosen) Fill(r, c::kRaised, 9);
    Icon(kIcoS, a.here ? ic::kMapPin : ic::kPlanet, r.x + 20, r.cy(), a.here ? xsgui::mapc::kYou : seen ? c::kText2 : c::kText3);   // the map's colours: white is the player
    const std::string got = Group(a.found) + " / " + Group(a.total);
    const float gw = Text(kNum, r.r() - 12, r.cy(), a.found == a.total && a.total ? c::kUp : seen ? c::kText : c::kText3, got.c_str(), kRt);
    std::string left;
    if (seen && a.open > 0) left = TNS(a.open, "%d within reach", "%d within reach", a.open);
    if (seen && a.lost > 0) left += (left.empty() ? "" : xsg_lang_sep()) + TNS(a.lost, "%d lost", "%d lost", a.lost);
    // the name comes first: on a narrow screen the place's card still says what is within reach
    if (!left.empty() && TextW(kRow, a.name) + TextW(kLabel, left.c_str()) + 16 > r.w - 72 - gw) left.clear();
    const float lw = left.empty() ? 0 : Text(kLabel, r.r() - 24 - gw, r.cy(), a.lost ? c::kDown : c::kText2, left.c_str(), kRt) + 16;
    Text(kRow, r.x + 48, r.cy(), seen ? c::kText : c::kText3, seen ? a.name : _("Not reached yet"), kL, r.w - 72 - gw - lw);
}

/* The chosen place: what is left in it and where, as far as the player may know it */
void PlaceCard(const PmProgressArea& a, const R& box) {
    Panel(box);
    const R d = box.in(28, 22);
    const bool seen = a.seen || xsgcfg::GetBool("game.progress_show_all");
    Text(kHead, d.x, d.y + 20, seen ? c::kText : c::kText3, seen ? a.name : _("Not reached yet"), kL, d.w);
    float y = d.y + 62;
    if (a.here) Chip(d.x, y, _("You are here"), c::kText, c::kInk), y += 58;
    auto row = [&](const char* label, int n, ImU32 col) {
        Text(kRow, d.x, y, c::kText2, label);
        Num(kNum, d.r(), y, col, n);
        y += 40;
    };
    row(_("Found"), a.found, c::kText);
    // TR: Left: how many are still to be found here (not a side)
    row(C_("remaining", "Left"), a.total - a.found, a.total > a.found ? xsgui::mapc::kFind : c::kText3);
    if (!seen) return;
    if (a.open > 0) row(a.sim > 0 ? _("Within reach (some by simulator)") : _("Within reach"), a.open, c::kText);
    if (a.lost > 0) row(_("Lost for good"), a.lost, c::kDown);
    if (a.here && a.room > 0) row(_("Left in this room"), a.room, xsgui::mapc::kFind);
}

}  // namespace

void PageMap(const R& body) {
    const bool fresh = Entered();
    R b = body;
    if (xsgui::AreaReady() && xsgui::AreaSheets() > 1) xsgui::MapLevels(b.top(48, 12));
    R side = b.right(std::clamp(b.w * 0.28f, 400.0f, 520.0f), 24);
    // the legend under the map takes only the lines that what this level has needs: the rest is map
    const float lh = xsgui::AreaReady() ? xsgui::AreaLegendHeight(b) : 0;
    const R legend = lh > 0 ? b.bottom(lh, 10) : R{b.x, b.b(), b.w, 0};
    xsgui::AreaView(b, true, fresh);
    if (xsgui::AreaReady()) {
        xsgui::AreaLegend(legend);
        Hint(kOk, _("Back to you"));
        Hint(kPrevSub, _("Zoom out"));
        Hint(kNextSub, _("Zoom in"));
        xsgui::MapChests();
    }
    const PmProgress& p = S().progress;
    const int room = xsgui::AreaChosen();
    if (fresh || room != g_room) g_place = -1, g_room = room;
    const R card = side.top(440, 18);
    AloudStandIn(card);        // read aloud: the place or the room the card shows, as nothing has the focus here
    if (p.ready && g_place >= 0) {
        Hint(kMenu, _("Next place"));
        PlaceCard(p.area[g_place], card);
    } else {
        if (p.ready) Hint(kMenu, _("Places"));
        xsgui::AreaRoomCard(card);
    }
    // the places reached, by pad and keys in turn as a click on one does; after the last, the room's card again
    int reached[PM_PROGRESS_AREAS], n = 0, ahead = 0;
    for (int i = 0; i < PM_PROGRESS_AREAS; ++i) {
        if (Shown(p.area[i])) reached[n++] = i;
        else ++ahead;
    }
    bool turned = fresh;      // the list goes to the place chosen, or (none is) to the party's
    if (p.ready && Hit(kMenu)) {
        const int* at = std::find(reached, reached + n, g_place);
        g_place = at == reached + n ? (n ? reached[0] : -1) : at + 1 < reached + n ? at[1] : -1;
        Sfx(PM_SFX_MOVE);
        turned = true;
    }
    Panel(side);
    R in = side.in(20, 14);
    Heading(in.x, in.y + 14, _("Places"), in.w);
    in.top(40);
    if (!p.ready) return;
    // as many rows as there are places while each has room for its line, then the list scrolls
    const int rows = n + (ahead > 0);
    const float row = std::clamp(in.h / float(std::max(1, rows)), LineH(kRow) + 6, std::max(52.0f, LineH(kRow) + 6));
    if (turned) {
        for (int k = 0; k < n; ++k)
            if (g_place >= 0 ? reached[k] == g_place : p.area[reached[k]].here) g_places.target = (float(k) + 0.5f) * row - in.h * 0.5f;
        if (fresh) g_places.scroll = g_places.target = std::clamp(g_places.target, 0.0f, std::max(0.0f, float(rows) * row - in.h));
    }
    ListRun(g_places, in, row, rows, false, [&](int k, const R& r, Look) {
        if (k < n) return Place(p.area[reached[k]], r, reached[k] == g_place);
        // the places not reached yet: only how many, as the story has not named them
        Icon(kIcoS, ic::kPlanet, r.x + 20, r.cy(), c::kText3);
        Text(kRow, r.x + 48, r.cy(), c::kText3, TNS(ahead, "%d more place later in the story", "%d more places later in the story", ahead).c_str(), kL, r.w - 60);
    });
    if (g_places.clicked && g_places.sel < n) {
        const int i = reached[g_places.sel];
        g_place = i == g_place ? -1 : i;
    }
}

}  // namespace pcui
