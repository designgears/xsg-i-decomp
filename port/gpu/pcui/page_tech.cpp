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

const char* Range(int r) { return r == PM_TECH_NEAR ? _("Near") : r == PM_TECH_AIR ? _("Far (air)") : _("Far"); }

std::string Types(int attr) {
    static const struct { int bit; const char* n; } k[] = {{PM_TECH_BEAM, N_("Beam")}, {PM_TECH_SPIRIT, N_("Spirit")}, {PM_TECH_LIGHTNING, N_("Lightning")},
        {PM_TECH_FIRE, N_("Fire")}, {PM_TECH_ICE, N_("Ice")}, {PM_TECH_PIERCE, N_("Pierce")}, {PM_TECH_SLASH, N_("Slash")}, {PM_TECH_HIT, N_("Hit")}};
    std::string s;
    for (auto& t : k) if (attr & t.bit) s += (s.empty() ? "" : xsg_lang_sep()) + std::string(_(t.n));
    return s;
}

std::string UpText(int what, int v) {
    char b[24];
    if (what == PM_TECH_SPEED) return v ? _("High") : _("Low");
    std::snprintf(b, sizeof b, what == PM_TECH_WAIT ? "A%d" : "%d", v);
    return b;
}

float Glyphs(const PmTechSlot& s, float x, float cy, ImU32 col) {   // -> where they end
    for (int g : s.button)
        if (g) x += PromptPs2(g, x, cy, 27, col) + 8;
    return x;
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
    if (!ch.count) { Panel(b); Empty(b, ic::kHandFist, _("No Tech Attacks yet.")); return; }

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
    Heading(in.x, in.y + 12, g_placing ? _("Assign to slot") : _("Attack slots"), in.w);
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
        const float gx = Glyphs(s, q.x + 18, q.y + sh * 0.32f, l == kFocus ? c::kInk : c::kText);
        char tag[96];
        TF(tag, sizeof tag, "%s, %s", s.hi ? _("High speed") : _("Any speed"), s.far ? _("far") : _("near"));
        Text(kMicro, q.r() - 18, q.y + sh * 0.32f, l == kFocus ? Ink2Of(l) : c::kText3, tag, kRt, q.r() - 18 - gx - 8);
        const PmTechRow* t = Row(ch, s.tech);
        Text(kRow, q.x + 18, q.y + sh * 0.71f, InkOf(l, t != nullptr), t ? t->name : _("Empty"), kL, q.w - 36);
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
    const float pw = std::max(40.0f, TextW(kHead, Group(ch.points).c_str()));
    Heading(lh.x + 14, lh.cy(), _("Tech Attacks"), 0, lh.w - 54 - pw - TextW(kLabel, _("T.Pts")));
    Num(kHead, lh.r() - 14, lh.cy(), c::kGold, ch.points);
    // TR: T.Pts, the Tech Points: what Tech Attacks are bought with
    Text(kLabel, lh.r() - 26 - pw, lh.cy() + 2, c::kText2, _("T.Pts"), kRt);
    // name over range and slot keys, spaced by their sizes ([display] text_size, a small screen's least size)
    const float y1 = Step(kRow, kRow, 26), y2 = y1 + Step(kRow, kLabel, 31);
    const int go = ListRun(g_list, lin, 29 + y2, ch.count, g_zone == kList && !g_placing, [&](int i, const R& r, Look l) {
        const PmTechRow& t = ch.tech[i];
        const R q = r.in(0, 3);
        Slab(q, l);
        Text(kRow, q.x + 18, q.y + y1, InkOf(l), t.name, kL, q.w - 110);
        char lv[96];
        // TR: Lv, the abbreviation of Level (a number follows)
        TF(lv, sizeof lv, "Lv %d", t.up[PM_TECH_LEVEL].now);
        Text(kLabel, q.r() - 18, q.y + y1, Ink2Of(l), lv, kRt);
        const char* who = t.all ? _("all enemies") : _("one enemy");
        std::string d = t.up[PM_TECH_SPEED].now ? TS("%s, %s, high speed", Range(t.range), who) : TS("%s, %s", Range(t.range), who);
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
    if (cur.power) fact(_("Power"), Group(cur.power));
    if (cur.attr) fact(_("Type"), Types(cur.attr));
    fact(_("Times used"), Group(cur.used) );
    fact(cur.spirits ? _("Spirits absorbed") : _("Enemies defeated"), Group(cur.defeated));
    d.top(18);
    Heading(d.x, d.y + 12, _("Upgrades"), d.w);
    d.top(36);
    static const char* const kUp3[] = {N_("Level"), N_("Speed"), N_("Recovery")};
    static const char* const kUpHelp[] = {N_("Increases power."), N_("High fits the high-speed slots."), N_("Your next turn comes sooner.")};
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
        std::string v = UpText(i, u.now);
        if (u.state != PM_TECH_UP_MAX) v += "  \xe2\x86\x92  " + UpText(i, u.next);
        const float vw = Text(kNum, q.r() - 18, q.y + u1, l == kFocus ? c::kInk : c::kText, v.c_str(), kRt);
        Text(kRow, q.x + 18, q.y + u1, InkOf(l, can), _(kUp3[i]), kL, q.w - vw - 48);
        if (u.state == PM_TECH_UP_MAX) Text(kLabel, q.x + 18, q.y + u2, Ink2Of(l, false), _("Maxed out"));
        else {
            char p[96];
            TF(p, sizeof p, "%s T.Pts", Group(u.cost).c_str());
            const float w = Text(kLabel, q.r() - 18, q.y + u2, l == kFocus ? c::kInk : can ? c::kGold : c::kWarn, p, kRt);
            Text(kLabel, q.x + 18, q.y + u2, l == kFocus ? Ink2Of(l) : c::kText3, _(kUpHelp[i]), kL, q.w - w - 50);
        }
    }
    if (buy >= 0) {
        Cmd k{PM_TECH_UPGRADE};
        k.arg[0] = g_member, k.arg[1] = cur.id, k.arg[2] = buy;
        const auto send = [k] { Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); }); };
        const PmTechUp& u = cur.up[buy];
        if (u.state != PM_TECH_UP_OK) send();      // the game says why not
        else                                        // T.Pts spent stay spent: ask first (PCUI.md)
            AskYes(TS("%s of %s: %s \xe2\x86\x92 %s?", _(kUp3[buy]), cur.name, UpText(buy, u.now).c_str(), UpText(buy, u.next).c_str()),
                   TS("%s T.Pts, %s left.", Group(u.cost).c_str(), Group(ch.points - u.cost).c_str()), _("Upgrade"), send);
    }

    if (g_placing) {
        Hint(kOk, _("Assign"));
        Hint(kBack, _("Cancel"));
        if (Back()) g_placing = false, g_zone = kList;
        return;
    }
    if (go >= 0) {
        if (!cur.fit) Toast(_("This Tech Attack doesn't fit any slot."), true);
        else {
            g_placing = true;
            if (!((cur.fit >> g_slot) & 1))
                for (int i = 0; i < PM_TECH_SLOTS; ++i) if ((cur.fit >> i) & 1) { g_slot = i; break; }
            Sfx(PM_SFX_OK);
        }
    }
    Hint(kOk, g_zone == kUpgrades ? _("Upgrade") : g_zone == kSlots ? _("Select") : _("Assign"));
    // the Upgrades are a column to the right, which a new player does not find by the cursor alone
    if (g_zone != kUpgrades) Hint(kRight, g_zone == kSlots ? _("Tech Attacks") : _("Upgrades"));
    else Hint(kLeft, _("Tech Attacks"));
    Hint(kNextSub, _("Next character"));
}

}  // namespace pcui
