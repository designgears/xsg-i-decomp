/* The native PC UI: the randomizer's options for a new game, and the seed (port/runtime/xsg_mix.h, port/docs/spec/randomizer.md).
 * The mix itself is the game's; here the player chooses, and the choice goes to the game as PM_MIX_SET. */
#include "app.h"

#include <chrono>
#include <cstdio>
#include <random>
#include <string>

namespace pcui {
namespace {

enum { kMixBoxes = 1, kMixShops = 2, kMixDrops = 4, kMixFights = 8, kMixUsual = 7 };   // xsg_mix.h XSG_MIX_*; fights start off
enum RowId { kRowOn, kRowSeed, kRowBoxes, kRowShops, kRowDrops, kRowFights, kRowCount };

bool g_ready, g_on;
int g_what = kMixUsual;
uint32_t g_seed;

uint32_t NewSeed() {
    std::random_device rd;
    return rd() ^ uint32_t(std::chrono::steady_clock::now().time_since_epoch().count());
}

/* "3F2A-91C0": as the game's log and the save list write it (xsg_mix_rules.c xsg_mix_seed_text) */
std::string SeedText(uint32_t s) {
    char t[16];
    std::snprintf(t, sizeof t, "%04X-%04X", unsigned(s >> 16), unsigned(s & 0xffff));
    return t;
}
/* What was typed: eight hex digits (dashes and spaces between them are fine), else any text, as its FNV-1a hash.  So a
   shared seed is typed as shown, and a word gives the same game to everyone who types it. */
bool SeedParse(const std::string& text, uint32_t* seed) {
    uint32_t v = 0, h = 0x811C9DC5u;
    int digits = 0;
    bool other = false, any = false;
    for (unsigned char c : text) {
        if (c == ' ' || c == '-') continue;
        any = true;
        h = (h ^ c) * 0x01000193u;
        const int lc = c | 0x20;
        if (c >= '0' && c <= '9') v = v << 4 | (c - '0'), ++digits;
        else if (lc >= 'a' && lc <= 'f') v = v << 4 | uint32_t(lc - 'a' + 10), ++digits;
        else other = true;
    }
    if (!any) return false;
    *seed = !other && digits == 8 ? v : h;
    return true;
}

/* Each time the screen opens the randomizer is off, as Start with the focus first promises an ordinary game; the kinds last
   mixed in this run wait under the switch, with a new seed (the old game's own is in its saves) */
void Ready() {
    if (g_ready) return;
    g_ready = true;
    const PmMix& m = S().mix;
    g_on = false;
    if (m.chosen && m.what) g_what = m.what;
    g_seed = NewSeed();
}

const char* Name(int row) {
    static const char* const names[kRowCount] = {N_("Randomize the game"), N_("Seed"), N_("Containers and finds"), N_("Shop stock"), N_("Drops and steals"), N_("Enemies in ordinary fights")};
    return _(names[row]);
}
const char* Help(int row) {
    switch (row) {
    case kRowOn: return _("Mixes where things are, by a seed. All the story needs stays where it is, so the game can always be finished. Achievements pause.");
    case kRowSeed: return _("The same seed and options give the same game on every PC. Type one someone shared with you; a word works too.");
    case kRowBoxes: return _("What containers and things lying about hold. Money stays in purses, and what is in rooms that close for good only swaps among those.");
    case kRowShops: return _("What each shop sells, from what any shop sells up to two parts of the story later.");
    case kRowDrops: return _("What enemies leave behind and what can be stolen from them. How likely that is stays the enemy's.");
    case kRowFights: return _("Enemies on the map can bring another group, about as strong. Bosses, story fights and lessons stay.");
    default: return "";
    }
}
int Bit(int row) { return row == kRowBoxes ? kMixBoxes : row == kRowShops ? kMixShops : row == kRowDrops ? kMixDrops : row == kRowFights ? kMixFights : 0; }
bool Can(int row) { return row == kRowOn || g_on; }

void TypeSeed() {
    AskText(_("Type a seed"), SeedText(g_seed), 40, [](const std::string& t) {
        uint32_t s;
        if (SeedParse(t, &s)) g_seed = s, Sfx(PM_SFX_OK);
    });
}
void Act(int row) {
    if (!Can(row)) { Toast(_("Turn the randomizer on first."), true); return; }
    if (row == kRowOn) g_on = !g_on;
    else if (row == kRowSeed) { TypeSeed(); return; }
    else if (g_what & ~Bit(row) || !(g_what & Bit(row))) g_what ^= Bit(row);
    else { Toast(_("At least one of them stays on, or turn the randomizer off."), true); return; }
    Sfx(PM_SFX_OK);
}

/* The on / off switch, as System's (page_system.cpp Control) */
void Switch(const R& q, uint64_t key, bool on, Look l, bool can) {
    const bool focus = l == kFocus;
    const float t = Ease(key, on ? 1.0f : 0.0f, 24);
    const R sw{q.r() - 56, q.cy() - 14, 56, 28};
    Round(sw, focus ? Mix(Fade(c::kInk, 0.25f), c::kInk, t) : Mix(IM_COL32(255, 255, 255, 34), can ? c::kGold : c::kText3, t), 14);
    Disc(sw.x + 14 + 28 * t, sw.cy(), 10, focus ? Mix(c::kInk, c::kGold, t) : Mix(c::kText2, c::kInk, t));
    Text(kRow, sw.x - 16, q.cy(), on ? InkOf(l == kCurrent ? kPlain : l, can) : Ink2Of(l, can), on ? _("On") : _("Off"), kRt);
}

void Row(int row, const R& r, Look l) {
    static const char* const icons[kRowCount] = {ic::kSparkle, ic::kKeyboard, ic::kPackage, ic::kStorefront, ic::kSword, ic::kSkull};
    const bool can = Can(row);
    Slab(r, l);
    Icon(kIcoS, icons[row], r.x + 31, r.cy(), Ink2Of(l, can));
    Text(kRow, r.x + 58, r.cy(), InkOf(l, can), Name(row));
    const R ctl{r.r() - 248, r.y, 230, r.h};
    if (row == kRowSeed) {
        const R dice{ctl.r() - 44, r.cy() - 22, 44, 44};    // a new one, for the mouse; R or X on the others
        if (can && Over(dice)) Round(dice.in(3), l == kFocus ? Fade(c::kInk, 0.18f) : IM_COL32(255, 255, 255, 30), 8);
        Icon(kIcoS, ic::kArrowsClockwise, dice.cx(), dice.cy(), Ink2Of(l, can));
        if (can && Clicked(dice)) RandomNew(), Eat();
        Text(kNum, dice.x - 14, r.cy(), can ? (l == kFocus ? c::kInk : c::kGold) : c::kText3, SeedText(g_seed).c_str(), kRt);
    } else {
        Switch(ctl, Key("mix switch", row), row == kRowOn ? g_on : (g_what & Bit(row)) != 0, l, can);
    }
}

}  // namespace

void RandomOpened() { g_ready = false; }
int RandomRows() { return Ready(), g_on ? kRowCount : 1; }
void RandomRow(int i, const R& r, bool focus, bool over) { Row(i, r, focus ? kFocus : over ? kHover : kPlain); }
void RandomAct(int i) { Act(i); }
bool RandomSeed(int i) { return i == kRowSeed; }
void RandomNew() { g_seed = NewSeed(), Sfx(PM_SFX_OK); }
const char* RandomHelp(int i) { return Help(i); }

std::string RandomSays() {
    Ready();
    if (!g_on) return "";
    static const char* const what[] = {N_("containers"), N_("shops"), N_("drops"), N_("enemies")};
    std::string list;
    bool any = false;
    for (int k = 0; k < 4; ++k)
        if (g_what & 1 << k) list += (any ? xsg_lang_sep() : "") + std::string(_(what[k])), any = true;
    return TS("Randomized, seed %s: %s.", SeedText(g_seed).c_str(), list.c_str());
}

void RandomSend() {
    Ready();
    Cmd k{PM_MIX_SET};
    k.arg[0] = int(g_seed), k.arg[1] = g_on ? g_what : 0;
    Send(k);
}

}  // namespace pcui
