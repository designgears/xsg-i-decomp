/* The native PC UI: Skills.  Three slots and the skills learned; the second view learns new ones from the
 * accessories in the bag. */
#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace pcui {
namespace {

int g_view;                 // 0 set, 1 learn
List g_known, g_src;
bool g_in_slots;            // the focus is on the three slots
int g_slot;

void Set(int skill, int slot) {
    Cmd k{PM_SKILLS_SET};
    k.arg[0] = g_member, k.arg[1] = skill, k.arg[2] = slot;
    Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
}

void Strip(const R& r, const PmSkillsChar& ch) {
    Panel(r);
    const float x = r.x + 28;
    const float at = x + std::max(112.0f, Text(kLabel, x, r.cy(), c::kText2, _("Skill level")) + 12);   // a longer label moves the rest
    char n[96];
    std::snprintf(n, sizeof n, "%d", ch.level);
    Text(kHead, at, r.cy() - 1, c::kText, n);
    const R bar{at + 48, r.cy() + 11, 300, 7};
    if (ch.next_total > 0) {
        // TR: S.Pts, the Skill points: what learns a skill from an accessory
        TF(n, sizeof n, "%s S.Pts", Group(ch.next).c_str());
        const float nw = Text(kMicro, bar.r(), r.cy() - 9, c::kText2, n, kRt);
        Text(kMicro, bar.x, r.cy() - 9, c::kText3, _("Next level"), kL, bar.w - nw - 10);
        Bar(bar, Key("skilllv", g_member), float(ch.next_total - ch.next), float(ch.next_total), c::kGold);
    } else Text(kLabel, bar.x, r.cy(), c::kText3, _("Max level"));
    Num(kHead, r.r() - 28, r.cy(), c::kGold, ch.points);
    Text(kLabel, r.r() - 42 - std::max(40.0f, TextW(kHead, Group(ch.points).c_str())), r.cy() + 2, c::kText2, _("S.Pts"), kRt);
}

void ViewSet(R b, const PmSkillsChar& ch) {
    const PmSkills& st = S().skills;
    std::vector<int> ids;
    for (int i = 1; i <= PM_SKILLS_MAX; ++i) if (ch.known[i]) ids.push_back(i);
    if (ids.empty()) g_in_slots = true;
    const int zone = g_in_slots;
    if (Hit(kLeft)) g_in_slots = true;
    if (Hit(kRight) && !ids.empty()) g_in_slots = false;
    if (zone != g_in_slots) Sfx(PM_SFX_MOVE);

    R left = b.left(std::floor(b.w * 0.42f), 24);
    if (g_in_slots) {
        const int was = g_slot;
        if (Hit(kUp)) g_slot = (g_slot + 2) % 3;
        if (Hit(kDown)) g_slot = (g_slot + 1) % 3;
        if (was != g_slot) Sfx(PM_SFX_MOVE);
    }
    int act = g_in_slots && Hit(kOk) ? g_slot : -1;
    int to = ch.set[g_slot] ? -1 : g_slot;     // where a skill goes: the empty slot chosen, else the first one
    for (int i = 0; i < PM_SKILLS_SLOTS; ++i) if (!ch.set[i] && to < 0) to = i;
    const float h = (left.h - 2 * 16) / 3;
    for (int i = 0; i < PM_SKILLS_SLOTS; ++i) {
        const R q{left.x, left.y + float(i) * (h + 16), left.w, h};
        if (Clicked(q)) {
            const bool now = (g_in_slots && g_slot == i) || ch.set[i];     // a filled slot shows its skill: one click takes it off
            g_in_slots = true, g_slot = i;
            if (now) act = i;
            else Sfx(PM_SFX_MOVE);
        }
        const bool on = g_in_slots && g_slot == i;
        const int id = std::clamp(ch.set[i], 0, PM_SKILLS_MAX);
        Fill(q, on || Over(q) ? c::kRaised : c::kPanel, 18);
        Edge(q, 18);
        if (!g_in_slots && i == to) Fill({q.x, q.y, 5, q.h}, c::kGold);
        if (id) {
            Icon(kIcoM, ic::kStar, q.x + 48, q.y + 48, c::kGold);
            Text(kHead, q.x + 86, q.y + 46, c::kText, st.skill[id].name, kL, q.w - 120);
            Para(kBody, q.x + 30, q.y + 84, q.w - 60, c::kText2, st.skill[id].desc, int((q.h - 96) / LineH(kBody)));
        } else {
            Icon(kIcoM, ic::kPlus, q.x + 48, q.cy(), c::kText3);
            Text(kRow, q.x + 86, q.cy(), c::kText3, _("Empty slot"));
        }
    }
    if (g_in_slots) Frame("skill slots", {left.x, left.y + float(g_slot) * (h + 16), left.w, h}, 18);
    if (act >= 0 && ch.set[act]) {
        Cmd k{PM_SKILLS_REMOVE};
        k.arg[0] = g_member, k.arg[1] = act;
        Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
    } else if (act >= 0 && !ids.empty()) g_in_slots = false, Eat(), Sfx(PM_SFX_OK);

    Panel(b);
    if (ids.empty()) { Empty(b, ic::kStar, _("No skills yet. Extract them from accessories.")); return; }
    R in = b.in(12, 12);
    R foot = in.bottom(150, 10);
    const int go = ListRun(g_known, in, 52, int(ids.size()), !g_in_slots, [&](int i, const R& r, Look l) {
        const int id = ids[size_t(i)];
        const R q = r.in(0, 2);
        Slab(q, l);
        bool set = false;
        for (int s : ch.set) set |= s == id;
        Text(kRow, q.x + 20, q.cy(), InkOf(l), st.skill[id].name, kL, q.w - 100);
        if (set) Icon(kIcoS, ic::kCheckCircle, q.r() - 40, q.cy(), l == kFocus ? c::kInk : c::kGold);
        else Ring(q.r() - 40, q.cy(), 9, l == kFocus ? c::kInk : c::kText3, 1.5f);
    });
    if (g_known.clicked) g_in_slots = false;
    const int id = ids[size_t(g_known.sel)];
    Line(foot.x + 16, foot.y, foot.r() - 16, foot.y, c::kLine);
    Para(kBody, foot.x + 20, foot.y + 18, foot.w - 40, c::kText, st.skill[id].desc, 4);
    if (go >= 0) {
        int at = -1;
        for (int i = 0; i < PM_SKILLS_SLOTS; ++i) if (ch.set[i] == id) at = i;
        if (at >= 0) {
            Cmd k{PM_SKILLS_REMOVE};
            k.arg[0] = g_member, k.arg[1] = at;
            Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
        } else if (to >= 0) Set(id, to);
        else {
            std::vector<std::string> o;
            for (int s : ch.set) o.push_back(st.skill[std::clamp(s, 0, PM_SKILLS_MAX)].name);
            AskChoice(TS("Replace which skill with %s?", st.skill[id].name), o, [id](int i) { Set(id, i); });
            Sfx(PM_SFX_OK);
        }
    }
    bool set = false;
    for (int s : ch.set) set |= s == id;
    if (!g_in_slots) Hint(kOk, set ? _("Unequip") : _("Equip"));
    else Hint(kOk, ch.set[g_slot] ? _("Unequip") : _("Choose skill"));
}

void ViewLearn(R b, const PmSkillsChar& ch) {
    const PmSkills& st = S().skills;
    R left = b.left(std::floor(b.w * 0.5f), 24);
    Panel(left);
    if (!st.sources) {
        Empty(left, ic::kDiamond, st.stolen ? _("Your equipment has been taken away.") : _("No accessories with skills."));
        Panel(b);
        return;
    }
    const int me = std::clamp(g_member, 0, PM_CHARS - 1);
    R in = left.in(12, 12);
    const int act = ListRun(g_src, in, 52, st.sources, true, [&](int i, const R& r, Look l) {
        const PmSkillsSource& s = st.source[i];
        const int why = s.state[me];
        const R q = r.in(0, 2);
        Slab(q, l);
        const char* icon = s.kind == PM_SKILLS_BODY ? ic::kTShirt : s.kind == PM_SKILLS_HEAD ? ic::kBaseballCap : ic::kDiamond;
        Icon(kIcoS, icon, q.x + 30, q.cy(), l == kFocus ? c::kInk : why == PM_SKILLS_OK ? c::kGold : c::kText3);
        Text(kRow, q.x + 60, q.cy(), InkOf(l, why == PM_SKILLS_OK), st.skill[std::clamp(s.skill, 0, PM_SKILLS_MAX)].name, kL, q.w * 0.42f);
        Text(kLabel, q.x + 74 + q.w * 0.42f, q.cy(), Ink2Of(l, l == kFocus), s.name, kL, q.w * 0.58f - 240);
        if (why == PM_SKILLS_KNOWN) Icon(kIcoS, ic::kCheck, q.r() - 40, q.cy(), l == kFocus ? c::kInk : c::kText3);
        else Num(kNum, q.r() - 24, q.cy(), l == kFocus ? c::kInk : why == PM_SKILLS_OK ? c::kText : c::kText3, s.cost);
    });
    const PmSkillsSource& s = st.source[g_src.sel];
    const int id = std::clamp(s.skill, 0, PM_SKILLS_MAX);
    Panel(b);
    R d = b.in(36, 30);
    Fill({d.x, d.y, 60, 60}, c::kWell, 10);
    Icon(kIcoM, ic::kStar, d.x + 30, d.y + 30, c::kGold);
    Text(kHead, d.x + 80, d.y + 17, c::kText, st.skill[id].name, kL, d.w - 80);
    Text(kLabel, d.x + 80, d.y + 50, c::kText2, TS("From %s (you keep it)", s.name).c_str(), kL, d.w - 80);
    d.top(84);
    d.top(Para(kBody, d.x, d.y, d.w, c::kText, st.skill[id].desc) + 24);
    auto fact = [&](const char* n, int v, bool ok) {
        const R q = d.top(44);
        Text(kLabel, q.x, q.cy(), c::kText2, n);
        Num(kNum, q.r(), q.cy(), ok ? c::kText : c::kWarn, v);
        Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
    };
    fact(_("S.Pts cost"), s.cost, ch.points >= s.cost);
    fact(_("Required skill level"), s.level, ch.level >= s.level);
    d.top(24);
    uint32_t who = 0;
    for (int i = 1; i < PM_CHARS; ++i) if (st.chars[i].known[id]) who |= 1u << i;
    Heading(d.x, d.y + 12, _("Learned by"), d.w);
    if (who) FaceRow(d.x, d.y + 66, 64, who, 0);
    else Text(kBody, d.x, d.y + 46, c::kText3, _("No one yet."));
    const char* why = s.state[me] == PM_SKILLS_KNOWN ? _("Already learned.") : s.state[me] == PM_SKILLS_LEVEL ? _("Your skill level is too low.")
                    : s.state[me] == PM_SKILLS_POINTS ? _("Not enough S.Pts.") : "";
    if (*why) {
        Icon(kIcoS, ic::kInfo, b.x + 49, b.b() - 40, c::kText3);
        Text(kLabel, b.x + 74, b.b() - 40, c::kText3, why);
    }
    Hint(kOk, _("Learn"));
    if (act >= 0) {
        if (*why) { Toast(why, true); return; }
        char t[160];
        TF(t, sizeof t, "%s spends %s S.Pts. You keep the accessory.", Member(g_member)->name, Group(s.cost).c_str());
        const int who_id = g_member, acc = s.acc;
        AskYes(TS("Learn %s?", st.skill[id].name), t, _("Learn"), [who_id, acc] {
            Cmd k{PM_SKILLS_EXTRACT};
            k.arg[0] = who_id, k.arg[1] = acc;
            Send(k, [](const PmReply& r) {
                if (r.code != PM_OK) return;
                Sfx(22);       // the PS2 page's own sound for it
                if (r.val[2]) { char m[64]; TF(m, sizeof m, "Skill level %d!", r.val[1]); Toast(m, false); }
            });
        });
    }
}

}  // namespace

void PageSkills(const R& body) {
    const PmSkills& st = S().skills;
    if (Entered()) g_in_slots = false;
    R b = body;
    if (MemberColumn(b.left(196, 24))) g_known = List();
    const PmSkillsChar& ch = st.chars[std::clamp(g_member, 0, PM_CHARS - 1)];
    static const char* const kViews[] = {N_("Equipped skills"), N_("Extract skills")};
    Views(b.top(48, 14), kViews, 2, &g_view);
    Strip(b.top(76, 18), ch);
    if (g_view == 0) ViewSet(b, ch);
    else ViewLearn(b, ch);
    Hint(kNextSub, _("Next character"));
}

}  // namespace pcui
