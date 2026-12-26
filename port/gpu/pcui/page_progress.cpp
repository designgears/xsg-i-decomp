/* The native PC UI: Progress.  One figure for the whole game, then what there is by kind or by place, and the chosen
 * one in full.  Kinds and places the player has not come across are not listed, only how many more there are, unless
 * everything is shown.  The counting is the game's (port/runtime/pcmenu/pm_progress.c). */
#include "ach.h"
#include "app.h"

#include "../menu/cfg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace pcui {
namespace {

const char* const kShowAll = "game.progress_show_all";

enum View { kKinds, kPlaces, kAch, kBook, kViews };   // kAch only while achievements are on
int g_view;
List g_left[kViews], g_right;
bool g_in_right;                // the focus is on the detail's list

const PmProgress& P() { return S().progress; }
bool All() { return xsgcfg::GetBool(kShowAll); }
const char* KindName(int i);

struct KindText { const char *name, *icon, *counts, *what; };     // counts: what its figure is, in a few words
const KindText kKind[PM_PROG_KINDS] = {
    // TR: Story: the game's story (as the Log's tab), not the difficulty
    {NC_("the story", "Story"), ic::kBookOpen, N_("Story events seen"), N_("Events of the story that have happened.")},
    {N_("Items found"), ic::kPackage, N_("Containers opened and things picked up"), N_("Containers and things lying about. Each is there once.")},
    {N_("Segment Addresses"), ic::kLock, N_("Locked rooms opened"), N_("Locked rooms. Each needs its address and its decoder before it can be opened.")},
    {N_("Drill prizes"), ic::kWrench, N_("One-time prizes won"), N_("Prizes the drill can win only once. The Drill Passport takes you there from an EVS point.")},
    {N_("Casino prizes"), ic::kPokerChip, N_("One-time prizes bought"), N_("Prizes the casino sells only once.")},
    {N_("Xenocard cards"), ic::kCards, N_("Different cards collected"), N_("Different cards in your collection.")},
    {N_("Gnosis"), ic::kSkull, N_("Kinds of Gnosis defeated"), N_("Gnosis in the U.M.N. database. Defeat one to add it.")},
    {N_("Keywords"), ic::kDatabase, N_("Words in the database"), N_("Keywords in the U.M.N. database. The story adds them.")},
    {N_("Ether"), ic::kSparkle, N_("Ethers learned"), N_("Ethers learned by the characters they belong to.")},
    {N_("Tech Attacks"), ic::kHandFist, N_("Tech Attacks learned"), N_("Tech Attacks learned. Most come with a level, some with the story or an email.")},
    {N_("A.G.W.S."), ic::kRobot, N_("A.G.W.S. in the party"), N_("A.G.W.S. that stay with the party.")},
};
const char* KindName(int i) { return i == 0 ? C_("the story", kKind[0].name) : _(kKind[i].name); }


/* The kinds or places the list shows: those come across, all of them when everything is shown */
std::vector<int> Rows(int view) {
    std::vector<int> v;
    const int n = view == kKinds ? PM_PROG_KINDS : PM_PROGRESS_AREAS;
    for (int i = 0; i < n; ++i)
        if (All() || (view == kKinds ? P().kind[i].seen : P().area[i].seen)) v.push_back(i);
    return v;
}

/* ------------------------------------------------------------- words */
std::string Of(int n, int total) { return Group(n) + " / " + Group(total); }

/* "3 within reach, 1 in this room, 2 lost for good" */
std::string Left(int open, int room, int lost) {
    std::string t;
    const auto add = [&](int n, const std::string& s) {
        if (n > 0) t += (t.empty() ? "" : xsg_lang_sep()) + s;
    };
    add(open, TNS(open, "%d within reach", "%d within reach", open));
    add(room, TNS(room, "%d in this room", "%d in this room", room));
    add(lost, TNS(lost, "%d lost for good", "%d lost for good", lost));
    return t;
}

const char* StateWord(const PmProgressFind& f) {
    if (f.room) return _("In this room");
    switch (f.state) {
    case PM_FIND_OPEN: return _("Within reach");
    case PM_FIND_SIM: return _("In the simulator");
    case PM_FIND_LATER: return _("Not right now");
    case PM_FIND_LOST: return _("Lost for good");
    default: return "";
    }
}
ImU32 StateInk(int state, Look l) {
    if (l == kFocus) return c::kInk;
    return state == PM_FIND_LOST ? c::kWarn : state == PM_FIND_OPEN || state == PM_FIND_SIM ? c::kText : c::kText3;
}

/* ------------------------------------------------------------- the left list */
/* name and figure on the first line; under them what it counts (counts) and what is left (sub) */
void Row(const R& r, Look l, uint64_t key, const char* icon, const char* name, const char* counts, int found, int total, const std::string& sub, bool here) {
    const R q = r.in(0, 2);
    Slab(q, l);
    const ImU32 ink = InkOf(l, true), ink2 = Ink2Of(l);
    const bool two = *counts || !sub.empty();
    // the two lines a fixed step apart about the middle, above the bar: with every list shown the rows are low
    const float mid = two ? q.cy() - Step(kRow, kLabel, 16) : q.y + q.h * 0.46f, low = q.cy() + Step(kRow, kLabel, 9);
    Icon(kIcoS, icon, q.x + 28, two ? mid : q.cy() - 2, l == kFocus ? c::kInk : found == total ? c::kGold : c::kText3);
    const float w = Text(kNum, q.r() - 18, mid, l == kFocus ? c::kInk : c::kText, Of(found, total).c_str(), kRt);
    const float nw = Text(kRow, q.x + 56, mid, ink, name, kL, q.w - 56 - w - 70);
    if (here) Icon(kIcoS, ic::kMapPin, q.x + 56 + nw + 22, mid, l == kFocus ? c::kInk : c::kGold);
    const float sw = sub.empty() ? 0 : Text(kLabel, q.r() - 18, low, ink2, sub.c_str(), kRt, q.w * 0.45f);
    if (*counts) Text(kLabel, q.x + 56, low, ink2, counts, kL, q.w - 56 - sw - 40);
    const R bar{q.x + 56, q.b() - 4, q.w - 74, 3};
    if (l == kFocus) {          // a gold bar would not show on the gold
        Fill(bar, Fade(c::kInk, 0.25f));
        Fill({bar.x, bar.y, total ? bar.w * float(found) / float(total) : 0, bar.h}, c::kInk);
    } else Bar(bar, key, float(found), float(std::max(1, total)), found == total ? c::kGold : c::kText2);
}

int KindList(const R& in, float row_h, const std::vector<int>& rows) {
    return ListRun(g_left[kKinds], in, row_h, int(rows.size()), !g_in_right, [&](int at, const R& r, Look l) {
        const int i = rows[size_t(at)];
        const PmProgressKind& k = P().kind[i];
        Row(r, l, Key("progress kind", i), kKind[i].icon, KindName(i), _(kKind[i].counts), k.found, k.total, k.open < 0 ? "" : Left(k.open, 0, k.lost), false);
    });
}

int PlaceList(const R& in, float row_h, const std::vector<int>& rows) {
    return ListRun(g_left[kPlaces], in, row_h, int(rows.size()), !g_in_right, [&](int at, const R& r, Look l) {
        const int i = rows[size_t(at)];
        const PmProgressArea& a = P().area[i];
        Row(r, l, Key("progress area", i), ic::kPlanet, a.name, "", a.found, a.total, Left(a.open, a.room, a.lost), a.here != 0);
    });
}

/* ------------------------------------------------------------- the detail */
/* A list on the right that can take the focus */
template <class F>
void RightList(const R& r, float row_h, int n, F draw) {
    ListRun(g_right, r, row_h, n, g_in_right, draw);
    if (g_right.clicked) g_in_right = true;
}

R Head(R& d, const char* icon, const char* name, int found, int total) {
    const R h = d.top(62, 12);
    Fill({h.x, h.y, 60, 60}, c::kWell, 10);
    Icon(kIcoM, icon, h.x + 30, h.y + 30, c::kGold);
    const float w = Text(kHead, h.r(), h.cy() - 1, found == total && total ? c::kGold : c::kText, Of(found, total).c_str(), kRt);
    Text(kHead, h.x + 80, h.cy() - 1, c::kText, name, kL, h.w - w - 100);
    return h;
}

void FindRow(const PmProgressFind& f, const R& r, Look l) {
    const R q = r.in(0, 2);
    Slab(q, l);
    const bool got = f.state == PM_FIND_FOUND;
    std::string name = f.packed ? f.name : TS("%s G", Group(f.count).c_str());
    if (f.packed && f.count > 1) name += " x" + std::to_string(f.count);
    Icon(kIcoS, f.packed ? LookIcon(f.look, f.packed) : ic::kCoins, q.x + 28, q.cy(), l == kFocus ? c::kInk : got ? c::kGold : c::kText3);
    std::string at = StateWord(f);
    if (f.segment) at = at.empty() ? TS("Segment Address %d", f.segment) : TS("Segment Address %d. %s", f.segment, at.c_str());
    const float w = at.empty() ? 0 : Text(kLabel, q.r() - (got ? 52 : 18), q.cy(), got ? Ink2Of(l) : StateInk(f.state, l), at.c_str(), kRt);
    if (got) Icon(kIcoS, ic::kCheck, q.r() - 26, q.cy(), l == kFocus ? c::kInk : c::kText2);
    Text(kRow, q.x + 56, q.cy(), InkOf(l, got || All()), name.c_str(), kL, q.w - 56 - w - 74);
}

/* What is left, in figures: all there is to say about things not seen yet */
void Remaining(R& d, int left, int open, int sim, int room, int lost) {
    const struct { const char* name; int n; ImU32 ink; } line[] = {
        {N_("In this room"), room, c::kText}, {N_("Within reach now"), open - sim, c::kText}, {N_("Within reach in the simulator, from an EVS point"), sim, c::kText},
        {N_("Not at this point of the story"), left - open - lost, c::kText2}, {N_("Lost for good"), lost, c::kWarn}};
    for (const auto& x : line) {
        if (x.n <= 0) continue;
        const R q = d.top(40);
        Text(kLabel, q.x, q.cy(), c::kText2, _(x.name), kL, q.w - 70);
        Num(kNum, q.r(), q.cy(), x.ink, x.n);
        Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
    }
}

/* The finds of an area (-1: the drill's): those found by name, the others only when everything is shown */
void Finds(R& d, int area) {
    const PmProgress& p = P();
    std::vector<int> show;
    for (int pass = 0; pass < 2; ++pass)        // what is left first
        for (int i = 0; i < p.finds; ++i)
            if (p.find[i].area == area && (p.find[i].state == PM_FIND_FOUND) == (pass == 1) && (pass || All())) show.push_back(i);
    if (show.empty()) { g_in_right = false; return; }
    if (!All()) Heading(d.x, d.y + 12, _("Found"), d.w), d.top(36);
    RightList({d.x - 16, d.y, d.w + 32, d.h}, 46, int(show.size()), [&](int i, const R& r, Look l) { FindRow(p.find[show[size_t(i)]], r, l); });
}

void AreaDetail(R d, int i) {
    const PmProgressArea& a = P().area[i];
    if (!All() && !a.seen) {
        g_in_right = false;
        Head(d, ic::kMagnifyingGlass, "?", a.found, a.total);
        Para(kBody, d.x, d.y + 4, d.w, c::kText2, TNS(a.total, "There is one thing to find here. The story has not been here yet.",
             "There are %d things to find here. The story has not been here yet.", a.total).c_str());
        return;
    }
    Head(d, ic::kPlanet, a.name, a.found, a.total);
    const int left = a.total - a.found;
    if (left) Remaining(d, left, a.open, a.sim, a.room, a.lost);
    else Text(kBody, d.x, d.top(34).cy(), c::kText2, _("You have found everything here."));
    d.top(18);
    Finds(d, i);
}

void SegmentRow(int i, const R& r, Look l) {
    const PmProgressSegment& s = P().segment[i];
    const PmSegment& t = S().items.segment[i];
    const bool all = All();
    const R q = r.in(0, 2);
    Slab(q, l);
    char n[8];
    std::snprintf(n, sizeof n, "%d", i + 1);
    Text(kNum, q.x + 24, q.cy(), Ink2Of(l), n, kC);
    std::string at = s.address || all ? (s.address ? std::string(t.location) : std::string(P().area[std::clamp(s.area, 0, PM_PROGRESS_AREAS - 1)].name)) : "?";
    std::replace(at.begin(), at.end(), '\n', ',');
    if (const size_t k = at.find(','); k != std::string::npos) at.insert(k + 1, " ");
    // the three things it takes, in the order they are needed
    const struct { const char* icon; bool on; } step[3] = {{ic::kMapPin, s.address != 0}, {ic::kKey, s.decoder != 0}, {ic::kFolderOpen, s.opened != 0}};
    for (int k = 0; k < 3; ++k) {
        const float x = q.r() - 26 - float(2 - k) * 40;
        Icon(kIcoS, step[k].icon, x, q.cy(), l == kFocus ? Fade(c::kInk, step[k].on ? 1 : 0.3f) : step[k].on ? c::kGold : Fade(c::kText3, 0.5f));
    }
    const char* say = s.opened ? "" : s.lost_decoder ? _("Decoder lost for good") : s.state == PM_FIND_LOST ? _("Lost for good") : s.state == PM_FIND_LATER ? _("Not right now") : _("Within reach");
    const float w = *say ? Text(kLabel, q.r() - 140, q.cy(), StateInk(s.state, l), say, kRt) : 0;
    Text(kRow, q.x + 50, q.cy(), InkOf(l, s.address || all), at.c_str(), kL, q.w - 50 - 150 - w);
}

/* Where the finds are: the places with something left to find come first, as far as they have been seen */
void WhereFinds(R& d) {
    const PmProgress& p = P();
    std::vector<int> at;
    int unseen = 0;
    for (int i = 0; i < PM_PROGRESS_AREAS; ++i) {
        const PmProgressArea& a = p.area[i];
        if (!All() && !a.seen) { unseen += a.total; continue; }
        if (a.open) at.push_back(i);
    }
    Heading(d.x, d.y + 12, _("Within reach now"), d.w);
    d.top(40);
    if (at.empty()) Text(kBody, d.x, d.top(40).cy(), c::kText3, _("Nothing. The rest is lost for good, or comes later."));
    for (const int i : at) {
        const PmProgressArea& a = p.area[i];
        const R q = d.top(44);
        if (Over(q)) Fill(q.in(-10, 0), IM_COL32(255, 255, 255, 16), 9);
        if (Clicked(q)) {
            const std::vector<int> rows = Rows(kPlaces);
            g_view = kPlaces, g_left[kPlaces].sel = int(std::find(rows.begin(), rows.end(), i) - rows.begin()), g_in_right = false, Sfx(PM_SFX_OK), Eat();
        }
        float w = 0;
        if (a.sim == a.open) w = Text(kLabel, q.r() - 64, q.cy(), c::kText3, _("in the simulator"), kRt);
        else if (a.room) w = Text(kLabel, q.r() - 64, q.cy(), c::kText3, TNS(a.room, "%d in this room", "%d in this room", a.room).c_str(), kRt);
        Text(kRow, q.x, q.cy(), c::kText, a.name, kL, q.w - w - 90);
        Num(kNum, q.r(), q.cy(), c::kText, a.open);
        Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
    }
    d.top(14);
    if (unseen) Text(kLabel, d.x, d.top(34).cy(), c::kText3, TNS(unseen, "%d more in places you have not seen yet.", "%d more in places you have not seen yet.", unseen).c_str(), kL, d.w);
}

/* What each character has of it */
void People(R& d, const PmProgressPart* part) {
    static const int kOrder[] = {3, 2, 1, 5, 6, 7};
    Heading(d.x, d.y + 12, _("By character"), d.w);
    d.top(40);
    for (const int id : kOrder) {
        const PmProgressPart& p = part[id];
        if (!p.total) continue;
        const bool met = Member(id)->id != 0;
        const R q = d.top(66);
        const R f{q.x, q.y + 4, 56, 56};
        Fill(f, c::kWell);
        if (met) Face(id, f);
        else Icon(kIcoS, ic::kUser, f.cx(), f.cy(), c::kText3);
        Text(kRow, f.r() + 18, q.y + 24, met ? c::kText : c::kText3, met ? Member(id)->name : "?", kL, q.w - 220);
        Text(kNum, q.r(), q.y + 24, met ? c::kText : c::kText2, Of(p.found, p.total).c_str(), kRt);
        Bar({f.r() + 18, q.y + 50, q.r() - f.r() - 18, 4}, Key("progress person", id), float(p.found), float(p.total), p.found == p.total ? c::kGold : c::kText2);
    }
}

void Fact(R& d, const char* name, const std::string& v) {
    const R q = d.top(44);
    Text(kLabel, q.x, q.cy(), c::kText2, name);
    Text(kNum, q.r(), q.cy(), c::kText, v.c_str(), kRt);
    Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
}

void KindDetail(R d, int i) {
    const PmProgress& p = P();
    const PmProgressKind& k = p.kind[i];
    if (!All() && !k.seen) {
        g_in_right = false;
        Head(d, ic::kMagnifyingGlass, "?", k.found, k.total);
        Para(kBody, d.x, d.y + 4, d.w, c::kText2, _("You have not come across this yet."));
        return;
    }
    Head(d, kKind[i].icon, KindName(i), k.found, k.total);
    d.top(Para(kBody, d.x, d.y, d.w, c::kText2, _(kKind[i].what)) + 20);
    if (i == PM_PROG_SEGMENTS) {
        RightList({d.x - 16, d.y, d.w + 32, d.h}, 46, PM_PROGRESS_SEGMENTS, SegmentRow);
        return;
    }
    if (i == PM_PROG_DRILL) {
        Remaining(d, k.total - k.found, k.open, 0, 0, k.lost);
        d.top(18);
        Finds(d, -1);
        return;
    }
    g_in_right = false;
    if (i == PM_PROG_FINDS) {
        WhereFinds(d);
        return;
    }
    const R b = d.top(10, 26);
    Bar(b, Key("progress big", i), float(k.found), float(std::max(1, k.total)), k.found == k.total ? c::kGold : c::kText2);
    if (i == PM_PROG_ETHER) People(d, p.ether);
    if (i == PM_PROG_TECH) People(d, p.tech);
    if (i != PM_PROG_STORY) return;
    Fact(d, _("Play time"), Clock(S().options.play_seconds));
    Fact(d, _("Emails received"), Group(p.mails));
    if (p.mails_unread) Fact(d, _("Not read yet"), Group(p.mails_unread));
}

/* ------------------------------------------------------------- the whole game */
void Strip(const R& r) {
    const PmProgress& p = P();
    Panel(r);
    char t[24], num[16];
    std::snprintf(num, sizeof num, "%d%s%d", p.permille / 10, xsg_lang_decimal(), p.permille % 10);
    // TR: %s: the share of the game done, with its decimal mark ("12.5"); the percent sign as your language writes it
    TF(t, sizeof t, "%s %%", num);
    // TR: %s is where the large figure ("12.5 %") is drawn; the words after it stand beside it, those before it in front
    const std::string all = _("%s of the whole game done. Each list below counts for an equal share.");
    const size_t at = all.find("%s");
    std::string pre = at == std::string::npos ? "" : all.substr(0, at), post = at == std::string::npos ? all : all.substr(at + 2);
    while (!pre.empty() && pre.back() == ' ') pre.pop_back();
    while (!post.empty() && post.front() == ' ') post.erase(0, 1);
    const float pw = pre.empty() ? 0 : Text(kBody, r.x + 28, r.cy(), c::kText2, pre.c_str()) + 14;
    const float w = Text(kTitle, r.x + 28 + pw, r.cy(), p.permille == 1000 ? c::kGold : c::kText, t);
    const float x = r.x + 28 + pw + std::max(w, 170.0f) + 28;
    std::string mail;
    if (p.mails_waiting) mail = TNS(p.mails_waiting, "%d email can still be answered", "%d emails can still be answered", p.mails_waiting);
    const float mw = mail.empty() ? 0 : std::max(TextW(kLabel, mail.c_str()), 250.0f) + 60;
    const float bw = r.r() - 28 - mw - x;         // the strip's width (it stopped halfway), up to the email note
    Text(kBody, x, r.y + 32, c::kText2, post.c_str(), kL, bw);
    Bar({x, r.b() - 34, bw, 8}, Key("progress all"), float(p.permille), 1000, c::kGold);
    if (mail.empty()) return;
    const float mx = r.r() - 28;
    const float a = Text(kLabel, mx, r.y + 32, c::kText, mail.c_str(), kRt);
    Icon(kIcoS, ic::kEnvelope, mx - a - 22, r.y + 32, c::kGold);
    std::snprintf(t, sizeof t, "%d", std::max(1, p.mails_until));
    const std::string until = TNS(std::max(1, p.mails_until), "One can be answered only until the next story event", "One can be answered only for %d more story events", std::max(1, p.mails_until));
    Text(kLabel, mx, r.y + 62, c::kText3, until.c_str(), kRt);
}

void ShowAll() {
    Hint(kAlt, All() ? _("Hide what you have not seen") : _("Show everything"));
    if (Hit(kAlt)) {
        if (All()) xsgcfg::Set(kShowAll, "0"), Sfx(PM_SFX_OK);
        else AskYes(_("Show everything?"), _("Names places you have not been to and things you have not found. You can hide them again at any time."), _("Show"),
                    [] { xsgcfg::Set(kShowAll, "1"); });
    }
}

}  // namespace

void PageProgress(const R& body) {
    const PmProgress& p = P();
    if (Entered()) {
        g_in_right = false;
        const std::vector<int> places = Rows(kPlaces);
        for (size_t k = 0; k < places.size(); ++k) if (p.area[places[k]].here) g_left[kPlaces].sel = int(k);
    }
    if (!p.ready) { Empty(body, ic::kDisc, _("The disc could not be read. Open the menu again.")); return; }

    R b = body;
    Strip(b.top(92, 14));
    static const char* const kViewName[] = {N_("By kind"), N_("By place"), N_("Achievements"), N_("Enemies")};
    const char* names[kViews];
    int shown[kViews], views = 0, at = 0;
    for (int v = 0; v < kViews; ++v)
        if (v != kAch || AchOn()) {
            if (v == g_view) at = views;
            shown[views] = v, names[views++] = kViewName[v];
        }
    if (Views(b.top(48, 10), names, views, &at)) g_right = List(), g_in_right = false;
    g_view = shown[at];
    if (g_view == kAch || g_view == kBook) {
        if (g_view == kAch) AchProgress(b);
        else ProgressBook(b);
        ShowAll();
        return;
    }
    const R left = b.left(std::floor(b.w * 0.44f), 24);
    Panel(left);
    Panel(b);
    R in = left.in(12, 10);
    const std::vector<int> rows = Rows(g_view);
    const int ahead = (g_view == kKinds ? PM_PROG_KINDS : PM_PROGRESS_AREAS) - int(rows.size());
    if (ahead > 0) {    // what the player has not come across yet: only how many, at the list's foot
        const R r = in.bottom(52, 6);
        Icon(kIcoS, ic::kMagnifyingGlass, r.x + 28, r.cy(), c::kText3);
        const std::string more = g_view == kPlaces ? TNS(ahead, "%d more place later in the story", "%d more places later in the story", ahead)
                                                   : TNS(ahead, "%d more list later in the story", "%d more lists later in the story", ahead);
        Text(kRow, r.x + 56, r.cy(), c::kText3, more.c_str(), kL, r.w - 70);
    }
    // the rows share the panel, but never lower than their two lines and bar need (a larger text size): then the list scrolls
    const float row_h = std::max(LineH(kRow) + LineH(kLabel) + 16, std::min(84.0f, in.h / float(std::max<size_t>(rows.size(), 6))));
    List& l = g_left[g_view];
    const int was = l.sel;
    const int act = g_view == kKinds ? KindList(in, row_h, rows) : PlaceList(in, row_h, rows);
    if (l.clicked) g_in_right = false;
    if (l.sel != was) g_right = List();
    if (act >= 0 || (!g_in_right && Hit(kRight))) {        // into the list beside it; a page without one puts the focus back
        g_in_right = true;
        Sfx(PM_SFX_MOVE);
        Eat();
    }
    const R d = b.in(36, 26);
    const int pick = rows.empty() ? 0 : rows[size_t(std::clamp(l.sel, 0, int(rows.size()) - 1))];
    if (g_view == kKinds) KindDetail(d, pick);
    else AreaDetail(d, pick);
    if (g_in_right && (Hit(kLeft) || Back())) g_in_right = false, Sfx(PM_SFX_MOVE);

    if (g_in_right) Hint(kBack, _("Back"));
    ShowAll();
}

}  // namespace pcui
