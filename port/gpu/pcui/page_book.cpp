/* The native PC UI: the Progress page's Enemies view, the enemy book.  The enemies fought so far, by where they were first
 * fought; the chosen one in full.  What the player has not learned yet is a question mark: the name, what it is and where
 * once fought; what a win gives once beaten; the rest once analysed.  The data is the game's (pm_book.c). */
#include "app.h"

#include "../menu/cfg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace pcui {
namespace {

List g_list;

const PmBook& B() { return S().book; }
bool All() { return xsgcfg::GetBool("game.progress_show_all"); }
ImU32 KindInk(int kind) { return kind == PM_BOOK_GNOSIS ? c::kGnosis : kind == PM_BOOK_MECH ? c::kMech : c::kBio; }

const char* Where(const PmBookEntry& e) {
    if (!e.met) return "Not fought yet";
    return e.where >= 0 && e.where < PM_PROGRESS_AREAS ? S().progress.area[e.where].name : "Elsewhere";
}

/* The ones to list: by where they were first fought, then in the game's order; those not met only when everything is shown */
std::vector<const PmBookEntry*> Shown() {
    std::vector<const PmBookEntry*> v;
    for (const PmBookEntry& e : B().e)
        if (e.named && (e.met || All())) v.push_back(&e);
    std::stable_sort(v.begin(), v.end(), [](const PmBookEntry* a, const PmBookEntry* b) {
        const int wa = a->met ? a->where : PM_BOOK_ELSEWHERE + 1, wb = b->met ? b->where : PM_BOOK_ELSEWHERE + 1;
        return wa < wb;
    });
    return v;
}

void Row(const PmBookEntry& e, const R& r, Look l) {
    const R q = r.in(0, 2);
    Slab(q, l);
    PromptPs2(PM_GLYPH_BIO1 + e.kind, q.x + 16, q.cy(), 30, c::kText);
    const float w = e.beaten ? Text(kNum, q.r() - 18, q.y + 22, l == kFocus ? c::kInk : c::kText, Group(e.beaten).c_str(), kRt) : 0;
    if (e.analysed) Icon(kIcoS, ic::kEye, q.r() - 30, q.y + q.h - 17, l == kFocus ? c::kInk : c::kText3);
    Text(kRow, q.x + 60, q.y + 22, InkOf(l, e.met), e.name, kL, q.w - 60 - w - 40);
    Text(kMicro, q.x + 60, q.y + q.h - 16, Ink2Of(l, e.met), Where(e), kL, q.w - 60 - 60);
}

/* A figure on a tile: its name small over it; "?" until it is known */
void Tile(const R& r, const char* name, const std::string& v, bool known, ImU32 ink = c::kText) {
    Fill(r, c::kRaised, 8);
    Text(kMicro, r.x + 14, r.y + 17, c::kText3, name, kL, r.w - 20);
    Text(kNum, r.r() - 14, r.b() - 21, known ? ink : c::kText3, known ? v.c_str() : "?", kRt, r.w - 20);
}

void Tiles(R& d, const char* const* names, const std::string* v, int n, bool known, float h = 64) {
    const float gap = 10, w = (d.w - gap * float(n - 1)) / float(n);
    const R row = d.top(h, 14);
    for (int i = 0; i < n; ++i) Tile({row.x + float(i) * (w + gap), row.y, w, row.h}, names[i], v[i], known);
}

/* The elements in a bit set, as chips; returns the next line's y */
float Elements(float x, float y, float right, int bits, ImU32 ground, ImU32 ink, const char* none) {
    float at = x;
    for (int i = 0; i < 8; ++i) {
        if (!(bits >> i & 1)) continue;
        const float w = TextW(kMicro, kElements[i]) + 18;
        if (at + w > right) at = x, y += 31;
        at += Chip(at, y, kElements[i], ground, ink) + 6;
    }
    if (!bits) Text(kLabel, x, y + 13, c::kText3, none);
    return y + 31;
}

std::string Pct(int p) { return std::to_string(p) + " %"; }

void Drop(R& d, const char* tag, const char* name, int look, int pct, bool known, bool stolen) {
    const R q = d.top(44);
    Text(kLabel, q.x, q.cy(), c::kText2, tag);
    if (!known && stolen && name[0]) {         // what was stolen is known by its name: Steal said it
        Icon(kIcoS, LookIcon(look, 0), q.x + 134, q.cy(), c::kGold);
        const float w = Chip(q.r() - TextW(kMicro, "Stolen") - 18, q.cy() - 13, "Stolen", Fade(c::kGold, 0.25f), c::kText);
        Text(kRow, q.x + 160, q.cy(), c::kText, name, kL, q.w - 160 - w - 20);
    } else if (!known) {
        Text(kRow, q.x + 120, q.cy(), c::kText3, "?");
    } else if (!name[0]) {
        Text(kRow, q.x + 120, q.cy(), c::kText3, "Nothing");
    } else {
        Icon(kIcoS, LookIcon(look, 0), q.x + 134, q.cy(), c::kGold);
        float w = Text(kNum, q.r(), q.cy(), c::kText, Pct(pct).c_str(), kRt);
        if (stolen) w += Chip(q.r() - w - 14 - TextW(kMicro, "Stolen") - 18, q.cy() - 13, "Stolen", Fade(c::kGold, 0.25f), c::kText) + 14;
        Text(kRow, q.x + 160, q.cy(), c::kText, name, kL, q.w - 160 - w - 20);
    }
    Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
}

void Detail(R d, const PmBookEntry& e) {
    const bool won = e.beaten > 0 || e.analysed || All(), seen = e.analysed || All();
    // the head: what it is, its name, where and how often
    const R h = d.top(64, 18);
    Fill({h.x, h.y, 64, 64}, c::kWell, 10);
    Glow(h.x + 32, h.y + 32, 40, 40, Fade(KindInk(e.kind), 0.22f));
    Icon(kIcoM, e.kind == PM_BOOK_MECH ? ic::kRobot : ic::kSkull, h.x + 32, h.y + 32, KindInk(e.kind));
    float bw = 0;
    if (e.beaten) {
        bw = Text(kHead, h.r(), h.y + 20, c::kText, Group(e.beaten).c_str(), kRt);
        bw = std::max(bw, Text(kMicro, h.r(), h.y + 50, c::kText3, e.beaten == 1 ? "time defeated" : "times defeated", kRt));
    }
    Text(kHead, h.x + 84, h.y + 20, c::kText, e.name, kL, h.w - 84 - bw - 24);
    const float kw = PromptPs2(PM_GLYPH_BIO + e.kind, h.x + 84, h.y + 50, 26, c::kText);
    Icon(kIcoS, ic::kMapPin, h.x + 84 + kw + 22, h.y + 50, c::kText3);
    Text(kLabel, h.x + 84 + kw + 40, h.y + 50, c::kText2, Where(e), kL, h.w - 84 - kw - 40 - bw - 24);

    const PmChars& ch = S().chars;
    Heading(d.x, d.y + 12, "Figures", d.w);
    d.top(32);
    {
        const char* n1[5] = {"Level", ch.stat_short[PM_CHARS_HP], ch.stat_short[PM_CHARS_EP], ch.stat_short[PM_CHARS_STR], ch.stat_short[PM_CHARS_VIT]};
        const std::string v1[5] = {std::to_string(e.level), Group(e.hp), Group(e.ep), Group(e.str), Group(e.vit)};
        Tiles(d, n1, v1, 5, seen);
        const char* n2[5] = {ch.stat_short[PM_CHARS_EATK], ch.stat_short[PM_CHARS_EDEF], ch.stat_short[PM_CHARS_DEX], ch.stat_short[PM_CHARS_EVA], ch.stat_short[PM_CHARS_AGL]};
        const std::string v2[5] = {Group(e.eatk), Group(e.edef), Group(e.dex), Group(e.eva), Group(e.agl)};
        Tiles(d, n2, v2, 5, seen);
    }

    // weak to, and what it resists, side by side
    {
        const float half = (d.w - 32) * 0.5f;
        Heading(d.x, d.y + 12, "Weak to", half);
        Heading(d.x + half + 32, d.y + 12, "Resists", half);
        d.top(32);
        float y1 = d.y, y2 = d.y;
        if (!seen) {
            Text(kRow, d.x, d.y + 13, c::kText3, "?");
            Text(kRow, d.x + half + 32, d.y + 13, c::kText3, "?");
            y1 = y2 = d.y + 31;
        } else {
            y1 = Elements(d.x, d.y, d.x + half, e.weak, Fade(c::kUp, 0.3f), c::kText, "Nothing");
            y2 = Elements(d.x + half + 32, d.y, d.r(), e.resist, Fade(c::kDown, 0.3f), c::kText, "Nothing");
            if (e.resist) {
                char how[48];
                if (e.resist_how == PM_BOOK_ABSORBS) std::snprintf(how, sizeof how, e.resist_pct == 100 ? "Absorbs them" : "Absorbs %d %% of them", e.resist_pct);
                else std::snprintf(how, sizeof how, e.resist_pct ? "Takes %d %% of the damage" : "Takes no damage", e.resist_pct);
                Text(kMicro, d.x + half + 32, y2 + 10, c::kText2, how, kL, half);
                y2 += 26;
            }
        }
        d.top(std::max(y1, y2) - d.y + 16);
    }

    Heading(d.x, d.y + 12, "A win gives", d.w);
    d.top(32);
    {
        const char* n[5] = {"Experience", "Money", "T.Pts", "E.Pts", "S.Pts"};
        const std::string v[5] = {Group(e.exp), Group(e.money) + " G", Group(e.tpts), Group(e.epts), Group(e.spts)};
        Tiles(d, n, v, 5, won);
    }

    Heading(d.x, d.y + 12, "Drops", d.w);
    d.top(26);
    Drop(d, "Often", e.item, e.item_look, e.item_pct, seen, e.stolen_item);
    Drop(d, "Rarely", e.rare, e.rare_look, e.rare_pct, seen, e.stolen_rare);
    if (seen && (e.item[0] || e.rare[0])) {
        const std::string steal = e.item[0] && e.rare[0] ? std::string("Steal takes ") + e.rare + " first, then " + e.item + "."
                                                         : std::string("Steal takes ") + (e.rare[0] ? e.rare : e.item) + ".";
        Icon(kIcoS, ic::kHandFist, d.x + 12, d.y + 24, c::kText3);
        Text(kLabel, d.x + 34, d.y + 24, c::kText2, steal.c_str(), kL, d.w - 34);
        d.top(44);
    }
    if (!seen && d.h > 40)
        Text(kLabel, d.x, d.y + 30, c::kText3, e.beaten ? "Use Analyze in battle to learn its figures, weaknesses and drops."
                                                        : "Defeat it to learn what a win gives. Analyze tells the rest.", kL, d.w);
}

}  // namespace

const char* const kElements[8] = {"Beam", "Spirit", "Lightning", "Fire", "Ice", "Pierce", "Slash", "Hit"};

void ProgressBook(R b) {
    const PmBook& k = B();
    if (!k.ready) { Panel(b); return; }
    const std::vector<const PmBookEntry*> v = Shown();
    if (v.empty()) { Panel(b); Empty(b, ic::kSkull, "No enemies yet. Each is added here when you first fight it."); return; }
    R left = b.left(std::floor(b.w * 0.40f), 24);
    Panel(left);
    Panel(b);
    R in = left.in(12, 10);
    {
        const R t = in.top(44, 6);
        char s[96];
        std::snprintf(s, sizeof s, "%d of %d fought", k.met, k.named);
        Text(kLabel, t.x + 14, t.cy(), c::kText2, s);
        std::snprintf(s, sizeof s, "%d analyzed", k.analysed);
        Icon(kIcoS, ic::kEye, t.r() - 14 - TextW(kLabel, s) - 18, t.cy(), c::kText3);
        Text(kLabel, t.r() - 14, t.cy(), c::kText2, s, kRt);
        Line(t.x, t.b(), t.r(), t.b(), c::kLine, 1);
    }
    const int n = int(v.size());
    const int was = g_list.sel;
    g_list.sel = std::clamp(g_list.sel, 0, n - 1);
    ListRun(g_list, in, 62, n, true, [&](int i, const R& r, Look l) { Row(*v[size_t(i)], r, l); });
    if (g_list.sel != was) Again(Key("book detail"));
    const float a = In(Key("book detail"), 0.22f), keep = ui.a;
    ui.a *= a;
    Detail(b.in(36, 26), *v[size_t(g_list.sel)]);
    ui.a = keep;
}

}  // namespace pcui
