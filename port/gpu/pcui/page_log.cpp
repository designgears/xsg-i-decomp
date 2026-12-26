/* The native PC UI: the Log.  What to do now in the story on top, and what can be missed soon; under it the goals done, the
 * side goals and the places with something left to find, the chosen one in full.  Nothing of what comes later: the game publishes only what the
 * player has met (port/runtime/pcmenu/pm_log.c). */
#include "app.h"

#include "../menu/cfg.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace pcui {
namespace {

enum View { kStory, kSides, kPlaces, kViews };
int g_view;
List g_list[kViews];

const PmLog& L() { return S().log; }

const char* AreaName(int a) {
    const PmProgress& p = S().progress;
    return p.ready && a >= 0 && a < PM_PROGRESS_AREAS ? p.area[a].name : "";
}

const char* SideIcon(const PmLogSide& s) {
    if (s.done) return ic::kCheckCircle;
    switch (s.kind) {
    case PM_SIDE_SEGMENT: return ic::kLock;
    case PM_SIDE_MAIL: return ic::kEnvelope;
    case PM_SIDE_GAME: return s.ref == PM_PROG_DRILL ? ic::kWrench : s.ref == PM_PROG_CASINO ? ic::kPokerChip : s.ref == PM_PROG_CARDS ? ic::kCards : ic::kGameController;
    case PM_SIDE_SIM: return ic::kMonitor;
    case PM_SIDE_ERRAND: return ic::kUser;
    case PM_SIDE_FIGHT: return ic::kSword;
    case PM_SIDE_SHOP: return ic::kStorefront;
    default: return ic::kTarget;
    }
}

/* "Done", how many are left, or the place */
std::string SideWhere(const PmLogSide& s) {
    if (s.done) return _("Done");
    if (s.count > 0) return s.kind == PM_SIDE_MAIL ? TNS(s.count, "%d waiting", "%d waiting", s.count) : TNS(s.count, "%d left", "%d left", s.count);
    return AreaName(s.area);
}

/* ------------------------------------------------------------- the goal now */
/* What to do now, large, and where; beside it what will be gone once it is done, and where that is */
/* From the panel's head to the goal's text: label, title and place one under another, spaced by their sizes
   ([display] text_size, a small screen's least size). */
float NowText() { return 38 + Step(kLabel, kTitle, 54) + Step(kTitle, kRow, 42) + Step(kRow, kRow, 40); }
constexpr int kNowLines = 4;     // the goal's longest text takes four at the largest text size on the smallest screen
/* The panel's width less the flag's well and the side on its right, as Now lays them out */
float NowTextW(float w) { return w - 28 - 76 - 28 - 28 - std::min(520.0f, std::floor(w * 0.36f)) - 30; }

void Now(const R& r) {
    const PmLog& g = L();
    const float title = r.y + 38 + Step(kLabel, kTitle, 54);
    Panel(r);
    const R w{r.x + 28, r.y + 28, 76, 76};
    Fill(w, c::kWell, 10);
    Icon(kIcoM, ic::kFlag, w.cx(), w.cy(), g.has_goal ? c::kGold : c::kText3);
    const float side = std::min(520.0f, std::floor(r.w * 0.36f));
    const float x = w.r() + 28, tw = NowTextW(r.w);
    Text(kLabel, x, r.y + 38, c::kText2, _("What to do now"));
    if (!g.has_goal) {
        Text(kTitle, x, title, c::kText2, _("Nothing to do but go on"), kL, tw);
        return;
    }
    Text(kTitle, x, title, c::kText, g.goal.title, kL, tw);
    float y = title + Step(kTitle, kRow, 42);
    if (const char* at = AreaName(g.goal.area); *at) {
        Icon(kIcoS, ic::kMapPin, x + 12, y + 14, c::kGold);
        Text(kRow, x + 36, y + 14, c::kText, at, kL, tw - 36);
        y += Step(kRow, kRow, 40);
    }
    Para(kRow, x, y, tw, c::kText2, g.goal.text, std::clamp(int((r.b() - 12 - y) / LineH(kRow)), 1, kNowLines));

    const float sx = r.r() - 28 - side;
    Line(sx - 30, r.y + 24, sx - 30, r.b() - 24, c::kLine, 1);
    y = r.y + 38;
    if (g.closing > 0 || g.closing_mails > 0 || g.closing_gear > 0 || g.closing_errand[0]) {
        Icon(kIcoS, ic::kWarning, sx + 12, y, c::kWarn);
        Text(kRowB, sx + 36, y, c::kWarn, _("Can be missed soon"), kL, side - 36);
        y += 25 + LineH(kBody) * 0.5f;     // (larger text keeps clear of the heading)
        // the side goal, the emails and the shops' gear first, a sentence each, then the finds and their places; where that does
        // not fit (larger text, several at once) one short sentence says it all and the places follow as far as there is room
        std::string more, t;
        if (g.closing_errand[0]) more = TS("The side goal %s can no longer be finished once this goal is done.", g.closing_errand);
        if (g.closing_mails > 0)
            more += (more.empty() ? "" : " ") + TNS(g.closing_mails, "An email can no longer be answered once this goal is done.",
                                                                          "%d emails can no longer be answered once this goal is done.", g.closing_mails);
        if (g.closing_gear > 0)
            more += (more.empty() ? "" : " ") + (TNS(g.closing_gear, "%d piece of gear is no longer sold anywhere once this goal is done.", "%d pieces of gear are no longer sold anywhere once this goal is done.", g.closing_gear)
                                                                     );
        if (g.closing > 0)
            t = TNS(g.closing, "%d thing you have not found is lost for good once this goal is done:", "%d things you have not found are lost for good once this goal is done:", g.closing);
                               ;
        const float room = r.b() - 12 - y, row = 38;
        auto height = [&](const std::string& s) { return s.empty() ? 0.0f : Para(kBody, sx, 0, side, 0, s.c_str(), 99, false) + 10; };
        if (!more.empty() && height(more) + height(t) + (g.closing > 0 ? row : 0) > room) {
            std::string what;
            auto add = [&](const std::string& s) { what += (what.empty() ? "" : xsg_lang_sep()) + s; };
            if (g.closing_errand[0]) add(TS("the side goal %s", g.closing_errand));
            if (g.closing_mails > 0) add(TNS(g.closing_mails, "an email's answer", "%d emails' answers", g.closing_mails));
            if (g.closing_gear > 0) add(TNS(g.closing_gear, "%d piece of shop gear", "%d pieces of shop gear", g.closing_gear));
            if (g.closing > 0) add(TNS(g.closing, "%d thing not found", "%d things not found", g.closing));
            // TR: %s is a list of things of any gender and number ("the side goal X, 2 emails' answers, 3 things not found"): word it so nothing has to agree with it
            more = g.closing > 0 ? TS("Lost for good once this goal is done: %s:", what.c_str()) : TS("Lost for good once this goal is done: %s.", what.c_str());
            t.clear();
        }
        for (const std::string* s : {&more, &t})
            if (!s->empty())
                y += Para(kBody, sx, y - LineH(kBody) * 0.5f, side, c::kText, s->c_str(), std::max(1, int((r.b() - 12 - y) / LineH(kBody)))) + 10;
        for (int i = 0; i < g.n_places && y < r.b() - 30; ++i) {
            const PmLogPlace& p = g.place[i];
            if (p.closing <= 0) continue;
            Icon(kIcoS, ic::kMapPin, sx + 12, y, p.here ? c::kGold : c::kText2);
            const float n = Text(kRow, sx + side, y, c::kWarn, std::to_string(p.closing).c_str(), kRt);
            Text(kRow, sx + 36, y, c::kText, AreaName(p.area), kL, side - 36 - n - 16);
            y += 38;
        }
    } else if (xsgcfg::GetBool("game.log_warnings")) {
        Icon(kIcoS, ic::kCheckCircle, sx + 12, y, c::kHp);
        Text(kRowB, sx + 36, y, c::kText, _("You can go on"), kL, side - 36);
        Para(kBody, sx, y + 26, side, c::kText2, _("Nothing here can be missed by going on with the story."),
             std::clamp(int((r.b() - 12 - y - 26) / LineH(kBody)), 1, 3));
    }
}

/* ------------------------------------------------------------- the lists */
void Row(const R& r, Look l, const char* icon, ImU32 icol, const char* name, const std::string& right, ImU32 rcol, bool here = false) {
    const R q = r.in(0, 2);
    Slab(q, l);
    Icon(kIcoS, icon, q.x + 28, q.cy(), l == kFocus ? c::kInk : icol);
    const float w = right.empty() ? 0 : Text(kLabel, q.r() - 18, q.cy(), l == kFocus ? c::kInk : rcol, right.c_str(), kRt, q.w * 0.4f);
    const float nw = Text(kRow, q.x + 56, q.cy(), InkOf(l), name, kL, q.w - 56 - w - (here ? 70 : 40));
    if (here) Icon(kIcoS, ic::kMapPin, q.x + 56 + nw + 22, q.cy(), l == kFocus ? c::kInk : c::kGold);
}

int Count() {
    const PmLog& g = L();
    return g_view == kStory ? g.n_done : g_view == kSides ? g.n_sides : g.n_places;
}

void DrawRow(int i, const R& r, Look l) {
    const PmLog& g = L();
    if (g_view == kStory) {
        const PmLogGoal& d = g.done[i];
        Row(r, l, ic::kCheck, c::kText3, d.title, AreaName(d.area), c::kText3);
    } else if (g_view == kSides) {
        const PmLogSide& s = g.side[i];
        Row(r, l, SideIcon(s), s.done ? c::kText3 : c::kText2, s.title, SideWhere(s), c::kText3);
    } else {
        const PmLogPlace& p = g.place[i];
        std::string t = p.left ? TNS(p.left, "%d left", "%d left", p.left) : std::string();
        if (p.closing) t += (t.empty() ? "" : xsg_lang_sep()) + TNS(p.closing, "%d soon lost", "%d soon lost", p.closing);
        Row(r, l, ic::kPlanet, p.closing ? c::kWarn : c::kText2, AreaName(p.area), t, p.closing ? c::kWarn : c::kText3, p.here != 0);
    }
}

/* ------------------------------------------------------------- the detail */
R Head(R& d, const char* icon, ImU32 col, const char* name) {
    const R h = d.top(62, 18);
    Fill({h.x, h.y, 60, 60}, c::kWell, 10);
    Icon(kIcoM, icon, h.x + 30, h.y + 30, col);
    Text(kHead, h.x + 80, h.cy() - 1, c::kText, name, kL, h.w - 80);
    return h;
}

void Where(R& d, int area) {
    const char* at = AreaName(area);
    if (!*at) return;
    const R q = d.top(40, 6);
    Icon(kIcoS, ic::kMapPin, q.x + 12, q.cy(), c::kText3);
    Text(kLabel, q.x + 34, q.cy(), c::kText2, at, kL, q.w - 34);
}

void Fact(R& d, const char* name, int n, ImU32 ink) {
    if (n <= 0) return;
    const R q = d.top(44);
    Text(kLabel, q.x, q.cy(), c::kText2, name, kL, q.w - 70);
    Num(kNum, q.r(), q.cy(), ink, n);
    Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
}

/* A game's prizes still to be had, by name (one of a name with its count); those the story has not let in yet only counted */
void Prizes(R& d, int game) {
    const PmLog& g = L();
    std::vector<std::pair<std::string, int>> names;
    int later = 0;
    for (int i = 0; i < g.n_prizes; ++i) {
        const PmLogPrize& p = g.prize[i];
        if (p.game != game) continue;
        if (p.later) { ++later; continue; }
        auto same = std::find_if(names.begin(), names.end(), [&](const auto& n) { return n.first == p.name; });
        if (same != names.end()) ++same->second;
        else names.push_back({p.name, 1});
    }
    std::string now;
    for (const auto& [name, n] : names)
        now += (now.empty() ? "" : ",  ") + name + (n > 1 ? " x" + std::to_string(n) : "");
    if (!now.empty()) {
        Text(kLabel, d.x, d.top(34).cy(), c::kText3, _("Still to be had"), kL, d.w);
        d.top(Para(kBody, d.x, d.y + 2, d.w, c::kText, now.c_str(), 9) + 16);
    }
    if (later > 0) {
        const std::string more = TNS(later, "%d more comes later in the story.", "%d more come later in the story.", later);
        Text(kLabel, d.x, d.top(34).cy(), c::kText3, more.c_str(), kL, d.w);
    }
}

void Detail(R d, int i) {
    const PmLog& g = L();
    if (g_view == kStory) {
        const PmLogGoal& x = g.done[i];
        Head(d, ic::kCheck, c::kText2, x.title);
        Where(d, x.area);
        Para(kBody, d.x, d.y + 6, d.w, c::kText2, x.text);
        return;
    }
    if (g_view == kSides) {
        const PmLogSide& s = g.side[i];
        Head(d, SideIcon(s), s.done ? c::kText2 : c::kText, s.title);
        Where(d, s.area);
        d.top(Para(kBody, d.x, d.y + 6, d.w, c::kText2, s.text) + 24);
        if (s.kind == PM_SIDE_GAME && (s.ref == PM_PROG_DRILL || s.ref == PM_PROG_CASINO)) Prizes(d, s.ref);
        else if (s.kind == PM_SIDE_SEGMENT || (s.kind == PM_SIDE_GAME && s.ref >= 0) || s.kind == PM_SIDE_SIM)
            Text(kLabel, d.x, d.top(34).cy(), c::kText3, _("The Progress page lists these one by one."), kL, d.w);
        return;
    }
    const PmLogPlace& p = g.place[i];
    Head(d, ic::kPlanet, p.here ? c::kGold : c::kText2, AreaName(p.area));
    if (p.here) Text(kLabel, d.x, d.top(34, 10).cy(), c::kText2, _("The party is here."));
    Fact(d, _("Not found yet, within reach now"), p.left - p.sim, c::kText);
    Fact(d, _("Not found yet, in the simulator"), p.sim, c::kText);
    Fact(d, _("Lost for good once this goal is done"), p.closing, c::kWarn);
    Fact(d, _("Lost for good already"), p.lost, c::kText3);
    d.top(20);
    const char* say = p.closing ? _("The rest stays within reach, here or in the simulator. The Progress page names what is left.")
                    : p.left ? _("You can go on: nothing here can be missed. The Progress page names what is left.")
                             : _("Nothing is left here. The Progress page lists what was lost.");
    Para(kBody, d.x, d.y, d.w, c::kText2, say, 3);
}

const char* EmptyText() {
    if (g_view == kStory) return _("No goal is done yet.");
    if (g_view == kSides) return xsgcfg::GetBool("game.log_sides") ? _("No side goals right now.") : _("Side goals are off (Settings, Interface).");
    return _("Nothing is left to find in the places you have seen.");
}

}  // namespace

void PageLog(const R& body) {
    const PmLog& g = L();
    if (Entered()) {
        for (List& l : g_list) l.sel = 0;
        for (int i = 0; i < g.n_places; ++i) if (g.place[i].here) g_list[kPlaces].sel = i;
    }
    if (!g.ready) { Empty(body, ic::kBookOpen, _("The Log is not ready yet. Open the menu again.")); return; }

    R b = body;
    // the goal's text whole, two lines at the least so that the panel does not jump between goals ([display] text_size)
    const float text = g.has_goal ? Para(kRow, 0, 0, NowTextW(b.w), 0, g.goal.text, kNowLines, false) : 0;
    Now(b.top(std::max(250.0f, NowText() + std::max(text, 2 * LineH(kRow)) + 14), 16));
    // TR: Story: the game's story (the goals it sets), not the difficulty
    const char* const kViewName[] = {C_("the story", "Story"), _("Side goals"), _("Places")};
    Views(b.top(48, 10), kViewName, kViews, &g_view);
    const int n = Count();
    List& l = g_list[g_view];
    l.sel = std::clamp(l.sel, 0, std::max(0, n - 1));
    if (!n) {       // nothing to list, nothing to tell of it: one panel, not a list beside a blank half
        Panel(b);
        Empty(b, g_view == kStory ? ic::kBookOpen : g_view == kSides ? ic::kTarget : ic::kPlanet, EmptyText());
        return;
    }
    const R left = b.left(std::floor(b.w * 0.44f), 24);
    Panel(left);
    Panel(b);
    ListRun(l, left.in(12, 10), 58, n, true, DrawRow);
    Detail(b.in(36, 26), l.sel);
}

}  // namespace pcui
