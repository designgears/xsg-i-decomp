/* The native PC UI: the new game's screen, from the title's "New game": the difficulty, New Game+ once a finished game's
 * clear data is there, and what the new game will be.  Start has the focus first: an ordinary new game is one press.
 * What can be kept, and how, is the game's (port/runtime/pcmenu/pm_newgame.c). */
#include "aloud.h"
#include "app.h"
#include "pause.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../menu/cfg.h"
#include "../ui/prompts.h"

namespace pcui {
namespace {

const PmNewGame& Ng() { return S().newgame; }

struct Level { const char *value, *label, *help; };
constexpr Level kLevels[5] = {
    {"story", N_("Story"), N_("Twice the damage dealt, 40% taken, 50% more rewards, Boost twice as fast. Achievements pause.")},
    {"easy", N_("Easy"), N_("40% more damage dealt, 70% taken, 25% more rewards, Boost 50% faster. Achievements pause.")},
    {"original", N_("Original"), N_("The game's own numbers.")},
    {"hard", N_("Hard"), N_("80% damage dealt, 140% taken, Boost 25% slower.")},
    {"expert", N_("Expert"), N_("60% damage dealt, 180% taken, Boost at half speed.")},
};
/* What each level does, as port/runtime/difficulty.c has it, percent: damage dealt, damage taken, rewards, the Boost gauge's speed */
constexpr int kFigures[5][4] = {{200, 40, 150, 200}, {140, 70, 125, 150}, {100, 100, 100, 100}, {80, 140, 100, 75}, {60, 180, 100, 50}};
constexpr const char* kFigureNames[4] = {N_("Damage dealt"), N_("Damage taken"), N_("Rewards"), N_("Boost gauge")};
struct Part { unsigned bit; const char *name, *icon, *help; };
constexpr Part kParts[7] = {
    {PM_NG_LEVELS, N_("Levels and stats"), ic::kArrowUp, N_("Everyone's level, experience and stats, from the levels and from T.Pts.")},
    {PM_NG_GROWTH, N_("Techs, Ethers and skills"), ic::kSparkle, N_("Tech Attacks and their levels, the Ethers and skills learned, the points not spent yet.")},
    {PM_NG_ITEMS, N_("Items and equipment"), ic::kBackpack, N_("Items, weapons, ammunition and accessories, and what everyone has equipped. Key items never.")},
    {PM_NG_MONEY, N_("Money"), ic::kCoins, N_("The gold the party has.")},
    {PM_NG_AGWS, N_("A.G.W.S. and their parts"), ic::kRobot, N_("The A.G.W.S. as they were fitted, and the ones bought in shops. The story still gives the others when it does.")},
    {PM_NG_CARDS, N_("Xenocards"), ic::kCards, N_("The cards collected and the deck.")},
    {PM_NG_RECORDS, N_("Enemy records"), ic::kDatabase, N_("The enemies the U.M.N. database has met and analyzed.")},
};
constexpr const char* kPresets[3] = {N_("Everything"), N_("Only records"), N_("Own choice")};
constexpr unsigned kPresetMask[2] = {PM_NG_ALL, PM_NG_ONLY_RECORDS};
constexpr const char* kNever = N_("Never kept: key items, Segment Address decoders, emails, the story's flags, and the casino's and the drill's prizes.");

enum RowId { kDiff, kRand0, kPlus = kRand0 + 6, kFrom, kPreset, kPart0, kGo = kPart0 + 7, kLeave };     // kRand0..: page_random.cpp (its six rows)
int g_focus = kGo, g_last = kDiff;      // the focus; the last row of the options it was on
int g_diff = 2;
bool g_plus;
int g_from;
int g_preset;
unsigned g_mask = PM_NG_ALL;
float g_scroll;

bool Rand(int row) { return row >= kRand0 && row < kPlus; }
bool Headed(int row) { return row == kDiff || row == kRand0 || row == kPlus || row == kPreset; }
bool Plus() { return g_plus && Ng().n > 0; }
std::vector<int> Rows() {
    std::vector<int> v{kDiff};
    for (int i = 0; i < RandomRows(); ++i) v.push_back(kRand0 + i);
    if (Ng().n) v.push_back(kPlus);
    if (Plus()) {
        v.push_back(kFrom);
        v.push_back(kPreset);
        for (int i = 0; i < 7; ++i) v.push_back(kPart0 + i);
    }
    v.push_back(kGo);
    v.push_back(kLeave);
    return v;
}
unsigned Mask() { return g_preset < 2 ? kPresetMask[g_preset] : g_mask; }
const PmSaveEntry* From() { return Plus() ? &Ng().clears[std::clamp(g_from, 0, Ng().n - 1)] : nullptr; }
int RoundOf(const PmSaveEntry& e) { return e.round > 1 ? e.round + 1 : 2; }

std::string Played(int s) {
    char b[24];
    std::snprintf(b, sizeof b, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    return b;
}
std::string Saved(const PmSaveEntry& e) {
    char b[64];
    TF(b, sizeof b, "%04d-%02d-%02d, %s played", e.year, e.month, e.day, Played(e.play_seconds).c_str());
    return b;
}

/* ------------------------------------------------------------- what can be done */
void Change(int row, int dir) {
    const int n = Ng().n;
    if (Rand(row)) { RandomAct(row - kRand0); return; }
    switch (row) {
    case kDiff: {
        const int to = std::clamp(g_diff + dir, 0, 4);
        if (to != g_diff) g_diff = to, Sfx(PM_SFX_MOVE);
        break;
    }
    case kPlus: g_plus = !g_plus, Sfx(PM_SFX_MOVE); break;
    case kFrom:
        if (n > 1) g_from = (g_from + dir + n) % n, Sfx(PM_SFX_MOVE);
        break;
    case kPreset:
        g_preset = (g_preset + dir + 3) % 3, Sfx(PM_SFX_MOVE);
        break;
    default:
        if (row >= kPart0 && row < kGo) {
            if (g_preset < 2) g_mask = kPresetMask[g_preset];
            g_preset = 2;
            g_mask ^= kParts[row - kPart0].bit;
            Sfx(PM_SFX_MOVE);
        }
    }
}

void Start() {
    if (Waiting()) return;
    xsgcfg::Set("game.difficulty", kLevels[g_diff].value);
    Cmd k{PM_NEWGAME_START};
    k.arg[0] = g_diff;
    k.arg[1] = From() ? From()->id : 0;
    k.arg[2] = int(Mask());
    RandomSend();
    // TR: read aloud when a new game begins: the page goes and the game's own pictures and sounds follow
    Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK), AloudNow(_("The game begins.")); });
}

/* ------------------------------------------------------------- drawing */
constexpr float kRowH = 52, kHeadH = 40;

void Toggle(const R& q, bool on, Look l, uint64_t key) {
    const bool focus = l == kFocus;
    const float t = Ease(key, on ? 1.0f : 0.0f, 24);
    const R sw{q.r() - 56, q.cy() - 14, 56, 28};
    Round(sw, focus ? Mix(Fade(c::kInk, 0.25f), c::kInk, t) : Mix(IM_COL32(255, 255, 255, 34), c::kGold, t), 14);
    Disc(sw.x + 14 + 28 * t, sw.cy(), 10, focus ? Mix(c::kInk, c::kGold, t) : Mix(c::kText2, c::kInk, t));
    Text(kRow, sw.x - 16, q.cy(), on ? InkOf(l) : Ink2Of(l), on ? _("On") : _("Off"), kRt);
}

/* "<  value  >": a click on an arrow steps it, on the value goes forward */
int Choice(const R& q, const char* s, Look l, bool can_left, bool can_right) {
    const ImU32 ink = InkOf(l == kCurrent ? kPlain : l);
    const float tw = std::min(TextW(kRow, s), q.w - 120);
    Text(kRow, q.r() - 30, q.cy(), ink, s, kRt, tw);
    const float show = l == kFocus || l == kHover ? 1.0f : 0.35f;
    Icon(kIcoS, ic::kCaretLeft, q.r() - tw - 52, q.cy(), Fade(ink, show * (can_left ? 1.0f : 0.3f)));
    Icon(kIcoS, ic::kCaretRight, q.r() - 8, q.cy(), Fade(ink, show * (can_right ? 1.0f : 0.3f)));
    if (!ui.nav.click || !Over(q)) return 0;
    const float x = ui.nav.mouse.x;
    if (x < q.r() - tw - 34 && x >= q.r() - tw - 72) return -1;
    return x >= q.r() - tw - 34 ? 1 : 0;
}

/* The five levels on one track, the chosen one's mark sliding along it; a click chooses one */
void Levels(const R& q, Look l) {
    const float w = std::min(140.0f, (q.w - 260) / 5), x0 = q.r() - 5 * w;
    const bool focus = l == kFocus;
    Round({x0, q.y + 7, 5 * w, q.h - 14}, focus ? Fade(c::kInk, 0.22f) : c::kWell, 8);      // the track: the five read as one choice
    const float at = ui.motion ? Ease(Key("ng.level"), float(g_diff), 22) : float(g_diff);
    Round({x0 + at * w + 3, q.y + 10, w - 6, q.h - 20}, focus ? c::kInk : c::kGold, 6);
    AloudText({x0 + float(g_diff) * w, q.cy() - 4, w, 8}, _(kLevels[g_diff].label));   // of the five labels, the chosen one
    const AloudHush others;
    for (int i = 0; i < 5; ++i) {
        const R b{x0 + float(i) * w + 3, q.y + 10, w - 6, q.h - 20};
        const bool on = i == g_diff;
        if (!on && Over(b)) Round(b, focus ? Fade(c::kInk, 0.16f) : IM_COL32(255, 255, 255, 24), 6);
        // the label takes the mark's ink as the mark comes under it, not at once
        const float under = std::clamp(1 - std::fabs(at - float(i)), 0.0f, 1.0f);
        Text(kLabel, b.cx(), b.cy(), Mix(InkOf(l == kCurrent ? kPlain : l), focus ? c::kGold : c::kInk, under), _(kLevels[i].label), kC, b.w - 8);
        if (Clicked(b) && !on) g_diff = i, g_focus = kDiff, Sfx(PM_SFX_MOVE);
    }
}

const char* RowName(int row) {
    switch (row) {
    case kDiff: return _("Difficulty");
    case kPlus: return _("Start from a finished game");
    case kFrom: return _("Finished game");
    case kPreset: return _("Keep");
    default: return _(kParts[row - kPart0].name);
    }
}
const char* RowHelp(int row) {
    if (Rand(row)) return RandomHelp(row - kRand0);
    switch (row) {
    case kDiff: return _(kLevels[g_diff].help);
    case kPlus: return _("Start again from the clear data of a finished game, keeping what you choose. That save is never written over. Achievements pause in a New Game+.");
    case kFrom: return _("The clear data a finished game made after the ending.");
    case kPreset: return g_preset == 0 ? _("Everything below is kept.") : g_preset == 1 ? _("Only the Xenocards and the enemy records: the party starts as weak as the first time.")
                                                                  : _("Choose below what is kept.");
    default: return _(kParts[row - kPart0].help);
    }
}

void OptionRow(int row, const R& r, const R& area) {
    const R q = r.in(0, 3);
    const bool over = area.has(ui.nav.mouse) && Over(q);
    if (Rand(row)) {
        RandomRow(row - kRand0, q, g_focus == row, over);
        if (over && ui.nav.click) g_focus = g_last = row, RandomAct(row - kRand0);
        return;
    }
    const Look l = g_focus == row ? kFocus : over ? kHover : kPlain;
    Slab(q, l);
    const bool part = row >= kPart0 && row < kGo;
    float x = q.x + 18;
    if (part) {
        Icon(kIcoS, kParts[row - kPart0].icon, x + 13, q.cy(), Ink2Of(l));
        x += 40;
    }
    Text(kRow, x, q.cy(), InkOf(l == kCurrent ? kPlain : l), RowName(row), kL, q.w * 0.45f);
    const R ctl{q.x, q.y, q.w - 18, q.h};
    int step = 0;
    switch (row) {
    case kDiff: Levels(ctl, l); break;
    case kPlus: Toggle(ctl, g_plus, l, Key("ng.plus")); step = over && ui.nav.click; break;
    case kFrom: {
        const PmSaveEntry& e = *From();
        std::string s = e.name[0] ? std::string(e.name) : std::string(e.area[0] ? e.area : _("Clear data"));
        s += xsg_lang_sep() + Played(e.play_seconds);
        step = Choice(ctl, s.c_str(), l, Ng().n > 1, Ng().n > 1);
        break;
    }
    case kPreset: step = Choice(ctl, _(kPresets[g_preset]), l, true, true); break;
    default: Toggle(ctl, (Mask() & kParts[row - kPart0].bit) != 0, l, Key("ng.part", row)); step = over && ui.nav.click; break;
    }
    if (over && ui.nav.click) {
        g_focus = g_last = row;
        if (step) Change(row, step);
    }
}

/* The chosen level's four numbers, large: what it changes, readable from the couch */
void Figures(const R& r) {
    const float gap = 12, w = (r.w - 3 * gap) / 4;
    for (int i = 0; i < 4; ++i) {
        const int v = kFigures[g_diff][i];
        const R q{r.x + float(i) * (w + gap), r.y, w, r.h};
        Fill(q, c::kWell, 10);
        const bool good = i == 1 ? v < 100 : v > 100;
        const ImU32 col = v == 100 ? c::kText : good ? c::kUp : c::kDown;
        char b[16];
        TF(b, sizeof b, "%d%%", int(std::lround(Ease(Key("ng.figure", i), float(v), 16))));
        Text(kTitle, q.cx(), q.cy() - 14, Mix(c::kText, col, Ease(Key("ng.figure col", i), v == 100 ? 0.0f : 1.0f, 16)), b, kC);
        Text(kLabel, q.cx(), q.b() - 24, c::kText2, _(kFigureNames[i]), kC, q.w - 16);
    }
}

/* The picture of a save, filling r */
void Shot(const PmSaveEntry& e, const R& r) {
    Fill(r, c::kWell);
    if (e.party_n) { PartyShot(r, e.party, e.party_n); return; }    // the list here is clear data only
    if (e.thumb_format != PM_THUMB_RGB8) { Icon(kIcoL, ic::kFlag, r.cx(), r.cy(), c::kText3); return; }
    const Picture p = SavePicture(Key("save", e.id, int(e.time_lo)) ^ Key(e.thumb_file, e.thumb_offset, 0),
                                  std::string(Ng().dir) + "/" + e.thumb_file, e.thumb_offset, e.thumb_w, e.thumb_h, false);
    if (!p.tex) { Icon(kIcoL, ic::kImage, r.cx(), r.cy(), c::kText3); return; }
    const float part = (r.w / r.h) / (p.w / p.h);
    const ImVec2 a{part < 1 ? (1 - part) / 2 : 0, part > 1 ? (1 - 1 / part) / 2 : 0};
    Image(p.tex, r, a, {1 - a.x, 1 - a.y});
}

/* What the new game will be, and Start */
void Summary(R r) {
    Panel(r);
    R in = r.in(28, 24);
    const PmSaveEntry* e = From();
    R foot = in.bottom(52 * 2 + 12, 18);
    if (e) {
        Shot(*e, in.top(std::floor(std::min(in.w * 9 / 16, in.h * 0.32f)), 18));
        char round[96];
        TF(round, sizeof round, "New Game+ %d", RoundOf(*e));
        const float tw = Text(kHead, in.x, in.y + 18, c::kText, round);
        Chip(in.x + tw + 16, in.y + 6, _(kLevels[g_diff].label), c::kGold, c::kInk);
        in.top(46);
        Text(kLabel, in.x, in.y + 12, c::kText2, TS("From the clear data of %s", Saved(*e).c_str()).c_str(), kL, in.w);
        in.top(34);
        const float size = 30, step = std::min(76.0f, in.w / 6);
        for (int i = 0; i < e->party_n && i < 6; ++i) {
            const R f{in.x + float(i) * step, in.y, size, size};
            Fill(f, c::kWell);
            Face(e->party[i].id, f);
            Text(kLabel, f.r() + 6, f.cy() + 1, c::kText2, std::to_string(e->party[i].level).c_str());
        }
        in.top(48);
        const unsigned m = Mask();
        const float half = std::floor(in.w / 2);
        for (int i = 0; i < 7 && in.h > 34; ++i) {
            const bool kept = (m & kParts[i].bit) != 0;
            const R q = in.top(34);
            Icon(kIcoS, kept ? ic::kCheck : ic::kMinus, q.x + 13, q.cy(), kept ? c::kUp : c::kText3);
            Text(kLabel, q.x + 38, q.cy(), kept ? c::kText : c::kText3, _(kParts[i].name), kL, half * 2 - 40);
        }
        if (const std::string rnd = RandomSays(); !rnd.empty() && in.h > 2 * LineH(kLabel))
            in.top(8 + Para(kLabel, in.x, in.y + 8, in.w, c::kGold, rnd.c_str(), 2));
        if (in.h > LineH(kLabel)) Para(kLabel, in.x, in.y + 8, in.w, c::kText3, _(kNever), int(in.h / LineH(kLabel)));
    } else {
        const float tw = Text(kHead, in.x, in.y + 18, c::kText, _("Episode I"));
        Chip(in.x + tw + 16, in.y + 6, _(kLevels[g_diff].label), c::kGold, c::kInk);
        in.top(52);
        in.top(Para(kRow, in.x, in.y, in.w, c::kText2, _("The story from the beginning, with the original start: levels, items and money as on the disc.")) + 16);
        if (const std::string rnd = RandomSays(); !rnd.empty()) in.top(Para(kRow, in.x, in.y, in.w, c::kGold, rnd.c_str()) + 16);
        if (in.h > 5 * 58 + 120) {     // the controls a first game needs, until its hints take over
            Heading(in.x, in.y + 34, _("Controls"), in.w);
            in.top(58);
            in.top(FirstControls({in.x, in.y, in.w, 0}) + 8);
            if (xsgcfg::GetBool("game.hints") && xsgcfg::ModernUi()) {   // the pause button as the device in use has it
                in.top(Para(kBody, in.x, in.y, in.w, c::kText3, _("The rest is shown the first time it is of use."), 2) + 6);
                // TR: %s is where the button's picture is drawn (Esc, Start, Options, the middle mouse button...)
                const bool mouse = ui.device == kMouse;   // (the mouse's menu: its System page has them)
                const std::string all = mouse ? _("Press %s then System and Controls, for all of them.") : _("Press %s then Controls, for all of them.");
                const size_t at = all.find("%s");
                std::string a = at == std::string::npos ? all : all.substr(0, at), b = at == std::string::npos ? "" : all.substr(at + 2);
                while (!a.empty() && a.back() == ' ') a.pop_back();
                while (!b.empty() && b.front() == ' ') b.erase(0, 1);
                const float cy = in.y + 18, pw = a.empty() ? -10 : Text(kBody, in.x, cy, c::kText3, a.c_str());
                const float w = mouse ? PadButton(xsgui::kMouseMiddle, in.x + pw + 10, cy, 32) : PauseButton(in.x + pw + 10, cy, 32);
                Text(kBody, in.x + pw + w + 20, cy, c::kText3, b.c_str(), kL, in.w - pw - w - 20);
            }
        }
    }
    if (Button(foot.top(52, 12), _("Start"), g_focus == kGo, true, ic::kPlay)) { g_focus = kGo; Eat(); Start(); }
    if (Button(foot.top(52), _("Back"), g_focus == kLeave, true, ic::kSignOut)) { Eat(); CloseMenu(); }
}

}  // namespace

void PageNewGame(const R& body) {
    const PmNewGame& ng = Ng();
    if (Entered()) {
        const std::string d = xsgcfg::Get("game.difficulty");
        g_diff = 2;
        for (int i = 0; i < 5; ++i)
            if (d == kLevels[i].value) g_diff = i;
        g_plus = ng.at >= 0;
        g_from = std::max(0, ng.at);
        g_focus = kGo;
        g_last = g_plus ? kPlus : kDiff;
        g_scroll = 0;
        RandomOpened();
    }
    if (g_from >= ng.n) g_from = 0;
    std::vector<int> rows = Rows();
    if (std::find(rows.begin(), rows.end(), g_focus) == rows.end()) g_focus = kGo;
    if (std::find(rows.begin(), rows.end(), g_last) == rows.end()) g_last = kDiff;

    // ---- the keys and the pad
    const auto at = std::find(rows.begin(), rows.end(), g_focus) - rows.begin();
    const bool on_button = g_focus == kGo || g_focus == kLeave;
    if (Hit(kUp) && at > 0) g_focus = rows[size_t(at - 1)], Sfx(PM_SFX_MOVE);
    else if (Hit(kDown) && at + 1 < long(rows.size())) g_focus = rows[size_t(at + 1)], Sfx(PM_SFX_MOVE);
    else if (on_button && Hit(kLeft)) g_focus = g_last, Sfx(PM_SFX_MOVE);
    else if (Rand(g_focus) && RandomSeed(g_focus - kRand0) && Hit(kAlt)) RandomNew();
    else if (!on_button && !(Rand(g_focus) && RandomSeed(g_focus - kRand0)) && (Hit(kLeft) || Hit(kRight))) Change(g_focus, Hit(kLeft) ? -1 : 1);
    else if (!on_button && Hit(kOk)) { Change(g_focus, 1); Eat(); }
    if (g_focus != kGo && g_focus != kLeave) g_last = g_focus;
    rows = Rows();

    R b = body;
    const R head = b.top(76, 16);
    const float tw = Text(kTitle, head.x, head.cy(), c::kText, _("New game"));
    const char* say = ng.n ? _("Choose how to play, or start again from a finished game.") : _("Choose how to play. The difficulty can be changed at any time in the settings.");
    Text(kRow, head.x + tw + 30, head.cy() + 8, c::kText2, say, kL, head.w - tw - 30);
    if (Entered()) AloudPage(AloudJoin({_("New game"), say}));

    // ---- the options
    const R left = b.left(std::floor(std::clamp(b.w * 0.56f, 760.0f, 1040.0f)), 20);
    Panel(left);
    R area = left.in(16, 14);
    const R help = area.bottom(LineH(kRow) * 2 + 20, 10);
    Line(help.x, help.y - 4, help.r(), help.y - 4, c::kLine);
    // (the focus as the keys above left it, not on_button: down from the last row onto Start would take Start for a
    // part of New Game+ and read past kParts; xsg-gpu crashed so on Windows)
    const bool on_button_now = g_focus == kGo || g_focus == kLeave;
    Para(kRow, help.x + 4, help.y + 10, help.w - 8, c::kText2, on_button_now ? (Plus() ? _(kNever) : _(kLevels[g_diff].help)) : RowHelp(g_focus), 2);

    float content = 0;          // the rows' heights, headings included, to scroll by
    for (int row : rows)
        if (row != kGo && row != kLeave) content += kRowH + (Headed(row) ? kHeadH : 0);
    float want = g_scroll;
    {
        float y = 0;
        for (int row : rows) {
            if (row == kGo || row == kLeave) continue;
            y += Headed(row) ? kHeadH : 0;
            if (row == g_focus) want = std::clamp(want, y + kRowH - area.h, y - (Headed(row) ? kHeadH : 0));
            y += kRowH;
        }
    }
    if (Over(area) && ui.nav.wheel != 0) want -= ui.nav.wheel * kRowH * 2;
    g_scroll = std::clamp(want, 0.0f, std::max(0.0f, content - area.h));
    const float scroll = Ease(Key("ng.scroll"), g_scroll, 18);

    PushClip({area.x - 2, area.y, area.w + 4, area.h});
    float y = area.y - scroll;
    for (int row : rows) {
        if (row == kGo || row == kLeave) continue;
        if (Headed(row)) {
            Heading(area.x + 16, y + 26, row == kDiff ? _("Fights") : row == kRand0 ? _("Randomizer") : row == kPlus ? _("New Game+") : _("What is kept"), area.w - 32);
            y += kHeadH;
        }
        OptionRow(row, {area.x, y, area.w, kRowH}, area);
        y += kRowH;
    }
    PopClip();
    constexpr float kFigH = 150;
    if (area.h - content >= kFigH + 70) {      // room under the options: the difficulty's numbers, right under them (at the foot they left a hole)
        const R f{area.x + 16, area.y + content + 48, area.w - 32, kFigH};    // the edges of the headings and rows above
        Heading(area.x + 16, f.y - 22, TS("What %s changes", _(kLevels[g_diff].label)).c_str(), area.w - 32);
        Figures(f);
    }

    // ---- what it will be
    Summary(b);

    // on the buttons the help under the options is the difficulty's: said with which one it is
    AloudHelp(!on_button_now ? std::string(RowHelp(g_focus)) : Plus() ? std::string(_(kNever))
                                                                      : AloudJoin({TS("%s, %s", RowName(kDiff), _(kLevels[g_diff].label)), _(kLevels[g_diff].help)}));
    Hint(kOk, g_focus == kGo ? _("Start") : g_focus == kLeave ? _("Back") : Rand(g_focus) && RandomSeed(g_focus - kRand0) ? _("Type a seed") : _("Change"));
    if (Rand(g_focus) && RandomSeed(g_focus - kRand0)) Hint(kAlt, _("New seed"));
}

}  // namespace pcui
