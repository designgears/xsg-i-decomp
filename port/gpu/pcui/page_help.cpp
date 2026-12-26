/* The native PC UI: Help.  Short topics in tabs (fights, statuses, growing, the field, what the PC version adds), a
 * list of them on the left and one card on the right: a picture, a name and one line for each point, the port's keys as
 * they are bound now.  The last tab shows the battle tutorial's own pages again, read from the disc (pm_help.h).
 * Reached from the menu's tabs and from the pause screen (page_pause.cpp); the texts are all in help_text.h. */
#include "app.h"
#include "help_text.h"
#include "pcui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>

namespace pcui {
namespace {

int g_group;
List g_list[help::kGroups];
int g_page[PM_HELP_SECTIONS];   // the tutorial's page shown in each section

struct Topics { const help::Topic* t; int n; };
Topics Of(int group) {
    switch (group) {
    case help::kFights: return {help::kFightTopics, int(std::size(help::kFightTopics))};
    case help::kStatuses: return {help::kStatusTopics, int(std::size(help::kStatusTopics))};
    case help::kGrowing: return {help::kGrowingTopics, int(std::size(help::kGrowingTopics))};
    case help::kField: return {help::kFieldTopics, int(std::size(help::kFieldTopics))};
    case help::kPc: return {help::kPcTopics, int(std::size(help::kPcTopics))};
    default: return {nullptr, 0};
    }
}

/* The key or button bound to one of the port's actions, for the device in use; its width, 0 when nothing is bound */
float ActKey(uint32_t act, float x, float cy) {
    if (ui.device == kPad) {
        const int sdl = xsginput::ActPad(act);
        if (sdl >= 0) return PadButton(xsginput::PromptOfPadButton(sdl), x, cy, 30);
    }
    const std::string k = xsginput::KeyNameFor(xsginput::kAct | act);
    return k.empty() ? 0 : KeyCap(k.c_str(), x, cy, 30, c::kText);
}

/* A card's head: its icon, its name, a short line under it; returns where its body starts */
float Head(const R& r, const char* icon, const char* title, const char* lead) {
    Icon(kIcoM, icon, r.x + 52, r.y + 56, c::kGold);
    Text(kHead, r.x + 92, r.y + 46, c::kText, title, kL, r.w - 120);
    if (lead && *lead) Text(kLabel, r.x + 92, r.y + 82, c::kText2, lead, kL, r.w - 120);
    Line(r.x + 28, r.y + 114, r.r() - 28, r.y + 114, c::kLine);
    return r.y + 136;
}

void Card(const R& r, const help::Topic& t, int key) {
    float y = Head(r, t.icon, _(t.title), t.lead && *t.lead ? _(t.lead) : "");
    const float tx = r.x + 104, tw = r.w - 104 - 36;
    for (int i = 0; i < t.n; ++i) {
        const help::Point& p = t.points[i];
        const float in = In(Key("help point", key, i), 0.2f, 0.03f * float(i)), keep = ui.a;
        ui.a *= in;
        const float x = (1 - in) * 14, mid = y + 20;
        float nx = tx;
        if (p.glyph) nx = std::max(tx, r.x + 52 - 17 + PromptPs2(p.glyph, r.x + 52 + x - 17, mid, 34, c::kText) + 16);   // (W A S D: four caps)
        else Icon(kIcoS, p.icon, r.x + 52 + x, mid, c::kGold);
        const float nw = Text(kRowB, nx + x, mid, c::kText, p.ctx ? C_(p.ctx, p.name) : _(p.name), kL, tw - (nx - tx));
        if (p.act) ActKey(p.act, nx + x + nw + 16, mid);
        const float h = Para(kBody, tx + x, y + 42, tw, c::kText2, _(p.text), 3);
        ui.a = keep;
        y += 42 + h + 20;
        if (y > r.b() - 40) break;
    }
}

/* The tutorial: a section's pages one at a time */
void Tutorial(const R& r, int s) {
    const PmHelp& h = S().help;
    const PmHelpSection& sec = h.section[s];
    int& at = g_page[s];
    at = std::clamp(at, 0, std::max(0, sec.n - 1));
    const int was = at;
    if (Hit(kLeft) && at > 0) --at;
    if (Hit(kRight) && at + 1 < sec.n) ++at;
    const R foot{r.x + 28, r.b() - 84, r.w - 56, 58};
    const R prev{foot.x, foot.y, 260, foot.h}, next{foot.r() - 260, foot.y, 260, foot.h};
    if (Button(prev, _(help::kPrevPage), false, at > 0, ic::kCaretLeft) && at > 0) --at;
    if (Button(next, _(help::kNextPage), false, at + 1 < sec.n, ic::kCaretRight) && at + 1 < sec.n) ++at;
    if (at != was) Sfx(PM_SFX_MOVE), Again(Key("help tut", s));
    Text(kLabel, foot.cx(), foot.cy(), c::kText2, TS(help::kTutorialPage, at + 1, sec.n).c_str(), kC);

    float y = Head(r, sec.fight ? ic::kRobot : ic::kBookOpen, sec.title[0] ? sec.title : _(help::kTutorialFight[sec.fight & 1]),
                   _(help::kTutorialFight[sec.fight & 1]));
    if (sec.n <= 0 || sec.first + at >= h.n_pages) return;
    const PmHelpPage& p = h.page[sec.first + at];
    const float in = In(Key("help tut", s), 0.18f), keep = ui.a;
    ui.a *= in;
    const float x = r.x + 52 + (1 - in) * 14, w = r.w - 104;
    if (p.title[0]) Text(kRowB, x, y + 16, c::kGold, p.title, kL, w), y += 46;
    if (p.note[0]) Text(kLabel, x, y + 10, c::kText2, p.note, kL, w), y += 36;
    Para(kBody, x, y + 6, w, c::kText, p.text, int((foot.y - y - 24) / LineH(kBody)));
    ui.a = keep;
}

}  // namespace

void PageHelp(const R& body) {
    const PmHelp& h = S().help;
    const int groups = h.ready > 0 && h.n_sections > 0 ? help::kGroups : help::kTutorial;   // no tutorial tab without it
    R b = body;
    g_group = std::clamp(g_group, 0, groups - 1);
    Views(b.top(48, 14), help::kGroupName, groups, &g_group);

    const bool tut = g_group == help::kTutorial;
    const Topics t = Of(g_group);
    const int n = tut ? h.n_sections : t.n;
    R left = b.left(std::floor(std::min(420.0f, b.w * 0.3f)), 24);
    Panel(left);
    List& l = g_list[g_group];
    l.sel = std::clamp(l.sel, 0, std::max(0, n - 1));
    const int was = l.sel;
    ListRun(l, left.in(12, 12), 64, n, true, [&](int i, const R& r, Look look) {
        const R q = r.in(0, 2);
        Slab(q, look);
        const char* icon = tut ? (h.section[i].fight ? ic::kRobot : ic::kBookOpen) : t.t[i].icon;
        const char* name = tut ? h.section[i].title : _(t.t[i].title);
        Icon(kIcoS, icon, q.x + 30, q.cy(), look == kFocus ? c::kInk : c::kGold);
        Text(kRow, q.x + 60, q.cy(), InkOf(look), name[0] ? name : _(help::kTutorialFight[h.section[i].fight & 1]), kL, q.w - 76);
    });
    if (l.sel != was) Again(Key("help card", g_group, l.sel));

    Panel(b);
    if (n <= 0) { Empty(b, ic::kBookOpen, _(help::kTutorialNone)); return; }
    const float in = In(Key("help card", g_group, l.sel), 0.16f), keep = ui.a;
    ui.a *= in;
    if (tut) Tutorial(b, l.sel);
    else Card(b, t.t[l.sel], g_group * 64 + l.sel);
    ui.a = keep;
}

}  // namespace pcui
