/* The native PC UI: Tech Attacks.  On the left the six button combinations of battle and what each does; in the
 * middle what the character knows; on the right the one chosen, and what T.Pts can make of it. */
#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace pcui {
namespace {

enum Zone { kSlots, kList, kUpgrades };
int g_zone = kList;
List g_list;
int g_slot;                 // 0..5
int g_up;                   // 0..2
bool g_placing;             // a tech is chosen: now the slot it goes in

const char* Range(int r) { return r == PM_TECH_NEAR ? "Near" : r == PM_TECH_AIR ? "Far (air)" : "Far"; }

std::string Types(int attr) {
    static const struct { int bit; const char* n; } k[] = {{PM_TECH_BEAM, "Beam"}, {PM_TECH_SPIRIT, "Spirit"}, {PM_TECH_LIGHTNING, "Lightning"},
        {PM_TECH_FIRE, "Fire"}, {PM_TECH_ICE, "Ice"}, {PM_TECH_PIERCE, "Pierce"}, {PM_TECH_SLASH, "Slash"}, {PM_TECH_HIT, "Hit"}};
    std::string s;
    for (auto& t : k) if (attr & t.bit) s += (s.empty() ? "" : ", ") + std::string(t.n);
    return s;
}

std::string UpText(int what, int v) {
    char b[24];
    if (what == PM_TECH_SPEED) return v ? "High" : "Low";
    std::snprintf(b, sizeof b, what == PM_TECH_WAIT ? "A%d" : "%d", v);
    return b;
}

void Glyphs(const PmTechSlot& s, float x, float cy, ImU32 col) {
    for (int g : s.button)
        if (g) x += PromptPs2(g, x, cy, 27, col) + 8;
}

const PmTechRow* Row(const PmTechChar& ch, int id) {
    for (int i = 0; i < ch.count; ++i) if (ch.tech[i].id == id) return &ch.tech[i];
    return nullptr;
}

}  // namespace

void PageTech(const R& body) {
    const PmTech& st = S().tech;
    if (Entered()) g_zone = kList, g_placing = false;
    R b = body;
    const R col = b.left(196, 24);
    if (!g_placing) { if (MemberColumn(col)) g_list = List(); }
    else { ui.block = true; MemberColumn(col); ui.block = false; }
    const PmTechChar& ch = st.chars[std::clamp(g_member, 0, PM_CHARS - 1)];
    if (!ch.count) { Panel(b); Empty(b, ic::kHandFist, "No Tech Attacks yet."); return; }

    R slots = b.left(std::floor(b.w * 0.31f), 20), list = b.left(std::floor(b.w * 0.44f), 20);
    g_list.sel = std::clamp(g_list.sel, 0, ch.count - 1);
    const PmTechRow& cur = ch.tech[g_list.sel];

    // moving between the three parts
    if (!g_placing) {
        const int was = g_zone;
        if (Hit(kLeft)) g_zone = std::max<int>(kSlots, g_zone - 1);
        if (Hit(kRight)) g_zone = std::min<int>(kUpgrades, g_zone + 1);
        if (g_zone != was) Sfx(PM_SFX_MOVE);
    }

    // ---- the slots, three ranks: HI, then the LW ones
    Panel(slots);
    R in = slots.in(24, 20);
    Heading(in.x, in.y + 12, g_placing ? "Assign to slot" : "Attack slots", in.w);
    in.top(40);
    const bool sf = g_zone == kSlots || g_placing;
    if (sf) {
        const int was = g_slot;
        auto next = [&](int d) {
            int k = g_slot;
            for (int n = 0; n < PM_TECH_SLOTS; ++n) {
                k = (k + d + PM_TECH_SLOTS) % PM_TECH_SLOTS;
                if (!g_placing || ((cur.fit >> k) & 1)) break;
            }
            g_slot = k;
        };
        if (Hit(kUp)) next(-1);
        if (Hit(kDown)) next(1);
        if (g_slot != was) Sfx(PM_SFX_MOVE);
    }
    int act = sf && Hit(kOk) ? g_slot : -1;
    const float sh = std::min((in.h - 5 * 10) / 6, 112.0f);
    for (int i = 0; i < PM_TECH_SLOTS; ++i) {
        const PmTechSlot& s = ch.slot[i];
        const R q{in.x, in.y + float(i) * (sh + 10), in.w, sh};
        const bool ok = !g_placing || ((cur.fit >> i) & 1);
        if (ok && Clicked(q)) {
            g_zone = kSlots, g_slot = act = i;     // a slot shows all it has: one click does its work
        }
        const Look l = sf && g_slot == i ? kFocus : ok && Over(q) ? kHover : kPlain;
        const float keep = ui.a;
        if (!ok) ui.a *= 0.35f;
        Fill(q, c::kRaised, 12);
        Slab(q, l, 12);
        if (l != kFocus && cur.id == s.tech && s.tech) Fill({q.x, q.y, 4, q.h}, c::kGold);
        Glyphs(s, q.x + 18, q.y + sh * 0.32f, l == kFocus ? c::kInk : c::kText);
        char tag[32];
        std::snprintf(tag, sizeof tag, "%s, %s", s.hi ? "High speed" : "Any speed", s.far ? "far" : "near");
        Text(kMicro, q.r() - 18, q.y + sh * 0.32f, l == kFocus ? Ink2Of(l) : c::kText3, tag, kRt);
        const PmTechRow* t = Row(ch, s.tech);
        Text(kRow, q.x + 18, q.y + sh * 0.71f, InkOf(l, t != nullptr), t ? t->name : "Empty", kL, q.w - 36);
        ui.a = keep;
    }
    if (act >= 0) {
        Eat();                 // both ways lead back to the list, which takes OK too
        if (g_placing) {
            Cmd k{PM_TECH_SET};
            k.arg[0] = g_member, k.arg[1] = act, k.arg[2] = cur.id;
            Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
            g_placing = false;
            g_zone = kList;
        } else if (const PmTechRow* t = Row(ch, ch.slot[act].tech)) {   // a slot leads to its tech
            g_list.sel = int(t - ch.tech);
            g_zone = kList;
            Sfx(PM_SFX_OK);
        }
    }

    // ---- the techs
    Panel(list);
    R lin = list.in(12, 12);
    R lh = lin.top(44);
    Heading(lh.x + 14, lh.cy(), "Tech Attacks");
    const float pw = std::max(40.0f, TextW(kHead, Group(ch.points).c_str()));
    Num(kHead, lh.r() - 14, lh.cy(), c::kGold, ch.points);
    Text(kLabel, lh.r() - 26 - pw, lh.cy() + 2, c::kText2, "T.Pts", kRt);
    // name over range and slot keys, spaced by their sizes ([display] text_size, a small screen's least size)
    const float y1 = Step(kRow, kRow, 26), y2 = y1 + Step(kRow, kLabel, 31);
    const int go = ListRun(g_list, lin, 29 + y2, ch.count, g_zone == kList && !g_placing, [&](int i, const R& r, Look l) {
        const PmTechRow& t = ch.tech[i];
        const R q = r.in(0, 3);
        Slab(q, l);
        Text(kRow, q.x + 18, q.y + y1, InkOf(l), t.name, kL, q.w - 110);
        char lv[24];
        std::snprintf(lv, sizeof lv, "Lv %d", t.up[PM_TECH_LEVEL].now);
        Text(kLabel, q.r() - 18, q.y + y1, Ink2Of(l), lv, kRt);
        std::string d = std::string(Range(t.range)) + (t.all ? ", all enemies" : ", one enemy") + (t.up[PM_TECH_SPEED].now ? ", high speed" : "");
        float x = q.r() - 18;      // the slots it is in, as their buttons
        for (int s = PM_TECH_SLOTS - 1; s >= 0; --s)
            if ((t.set >> s) & 1) {
                float w = 0;
                for (int g : ch.slot[s].button) if (g) w += PromptPs2(g, 0, 0, 22, 0, false) + 4;
                x -= w;
                float at = x;
                for (int g : ch.slot[s].button) if (g) at += PromptPs2(g, at, q.y + y2, 22, l == kFocus ? c::kInk : c::kText2) + 4;
                x -= 10;
            }
        const float room = x - q.x - 26;      // up to the buttons
        if (TextW(kLabel, d.c_str()) > room) d = Range(t.range);
        Text(kLabel, q.x + 18, q.y + y2, l == kFocus ? Ink2Of(l) : c::kText3, d.c_str(), kL, room);
    });
    if (g_list.clicked) g_zone = kList, g_placing = false;

    // ---- the one chosen
    Panel(b);
    R d = b.in(28, 24);
    Text(kHead, d.x, d.y + 16, c::kText, cur.name, kL, d.w);
    d.top(46);
    d.top(Describe(kBody, d.x, d.y, d.w, c::kText2, cur.desc) + 14);
    auto fact = [&](const char* n, const std::string& v) {
        const R q = d.top(38);
        Text(kLabel, q.x, q.cy(), c::kText3, n);
        Text(kLabel, q.r(), q.cy(), c::kText, v.c_str(), kRt, q.w - TextW(kLabel, n) - 14);
    };
    if (cur.power) fact("Power", Group(cur.power));
    if (cur.attr) fact("Type", Types(cur.attr));
    fact("Times used", Group(cur.used) );
    fact(cur.spirits ? "Spirits absorbed" : "Enemies defeated", Group(cur.defeated));
    d.top(18);
    Heading(d.x, d.y + 12, "Upgrades", d.w);
    d.top(36);
    static const char* const kUp3[] = {"Level", "Speed", "Recovery"};
    static const char* const kUpHelp[] = {"Increases power.", "High fits the high-speed slots.", "Your next turn comes sooner."};
    const bool uf = g_zone == kUpgrades && !g_placing;
    if (uf) {
        const int was = g_up;
        if (Hit(kUp)) g_up = (g_up + 2) % 3;
        if (Hit(kDown)) g_up = (g_up + 1) % 3;
        if (g_up != was) Sfx(PM_SFX_MOVE);
    }
    int buy = uf && Hit(kOk) ? g_up : -1;
    for (int i = 0; i < 3; ++i) {
        const PmTechUp& u = cur.up[i];
        const float u1 = Step(kRow, kRow, 27), u2 = u1 + Step(kRow, kLabel, 30);
        const R q = d.top(25 + u2, 8);
        if (!g_placing && Clicked(q)) {
            g_zone = kUpgrades, g_up = buy = i;    // the row shows now, next and the cost: one click goes on, as OK does
        }
        const Look l = uf && g_up == i ? kFocus : !g_placing && Over(q) ? kHover : kPlain;
        Fill(q, c::kRaised, 10);
        Slab(q, l, 10);
        const bool can = u.state == PM_TECH_UP_OK;
        Text(kRow, q.x + 18, q.y + u1, InkOf(l, can), kUp3[i]);
        std::string v = UpText(i, u.now);
        if (u.state != PM_TECH_UP_MAX) v += "  \xe2\x86\x92  " + UpText(i, u.next);
        Text(kNum, q.r() - 18, q.y + u1, l == kFocus ? c::kInk : c::kText, v.c_str(), kRt);
        if (u.state == PM_TECH_UP_MAX) Text(kLabel, q.x + 18, q.y + u2, Ink2Of(l, false), "Maxed out");
        else {
            char p[32];
            std::snprintf(p, sizeof p, "%s T.Pts", Group(u.cost).c_str());
            const float w = Text(kLabel, q.r() - 18, q.y + u2, l == kFocus ? c::kInk : can ? c::kGold : c::kWarn, p, kRt);
            Text(kLabel, q.x + 18, q.y + u2, l == kFocus ? Ink2Of(l) : c::kText3, kUpHelp[i], kL, q.w - w - 50);
        }
    }
    if (buy >= 0) {
        Cmd k{PM_TECH_UPGRADE};
        k.arg[0] = g_member, k.arg[1] = cur.id, k.arg[2] = buy;
        const auto send = [k] { Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); }); };
        const PmTechUp& u = cur.up[buy];
        if (u.state != PM_TECH_UP_OK) send();      // the game says why not
        else                                        // T.Pts spent stay spent: ask first (PCUI.md)
            AskYes(std::string(kUp3[buy]) + " of " + cur.name + ": " + UpText(buy, u.now) + " \xe2\x86\x92 " + UpText(buy, u.next) + "?",
                   Group(u.cost) + " T.Pts, " + Group(ch.points - u.cost) + " left.", "Upgrade", send);
    }

    if (g_placing) {
        Hint(kOk, "Assign");
        Hint(kBack, "Cancel");
        if (Back()) g_placing = false, g_zone = kList;
        return;
    }
    if (go >= 0) {
        if (!cur.fit) Toast("This Tech Attack doesn't fit any slot.", true);
        else {
            g_placing = true;
            if (!((cur.fit >> g_slot) & 1))
                for (int i = 0; i < PM_TECH_SLOTS; ++i) if ((cur.fit >> i) & 1) { g_slot = i; break; }
            Sfx(PM_SFX_OK);
        }
    }
    Hint(kOk, g_zone == kUpgrades ? "Upgrade" : g_zone == kSlots ? "Select" : "Assign");
    // the Upgrades are a column to the right, which a new player does not find by the cursor alone
    if (g_zone != kUpgrades) Hint(kRight, g_zone == kSlots ? "Tech Attacks" : "Upgrades");
    else Hint(kLeft, "Tech Attacks");
    Hint(kNextSub, "Next character");
}

}  // namespace pcui
