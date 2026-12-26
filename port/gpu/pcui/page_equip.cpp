/* The native PC UI: Equip.  What a character wears, what else fits each slot and what it would change; the
 * second view raises their own stats with T.Pts. */
#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace pcui {
namespace {

int g_view;                 // 0 equipment, 1 T.Pts
int g_slot;                 // PM_CHARS_SLOT_*
bool g_choosing;            // the focus is on what fits the slot
List g_list, g_stats;
int g_want;                 // EquipWith: the thing to put the focus on, once the page is up

const char* const kSlotName[PM_CHARS_SLOTS] = {N_("Weapon"), N_("Ammo"), N_("Accessory 1"), N_("Accessory 2"), N_("Accessory 3")};

const char* AccIcon(int kind) { return kind == 0 ? ic::kTShirt : kind == 1 ? ic::kBaseballCap : ic::kDiamond; }
const PmCharsItem* Owned(int packed) {
    const PmChars& c = S().chars;
    for (int i = 0; i < c.n_item; ++i) if (c.item[i].id == packed) return &c.item[i];
    return nullptr;
}
const char* SlotIcon(int slot, int packed) {
    if (slot == PM_CHARS_SLOT_WEAPON) return ic::kSword;
    if (slot == PM_CHARS_SLOT_AMMO) return ic::kCrosshair;
    const PmCharsItem* it = Owned(packed);
    return AccIcon(it ? it->kind : 2);
}

/* HP .. AGL, now and as they would be */
void Stats(R r, const PmCharsMember* m, const PmReply* pv) {
    const PmChars& c = S().chars;
    const float h = std::min(46.0f, r.h / float(PM_CHARS_WEIGHT));
    for (int i = 0; i < PM_CHARS_WEIGHT; ++i) {
        const int now = m->stat[i].total, after = pv ? pv->val[PM_CHARS_V_AFTER + i] : now;
        const R q = r.top(h);
        StatRow(q, c.stat_name[i], now, after);
        Line(q.x + 14, q.b() - 1, q.r() - 14, q.b() - 1, c::kLine, 1);
    }
}

void Equipment(R b, const PmCharsMember* m) {
    const PmChars& c = S().chars;
    R left = b.left(std::floor(b.w * 0.33f), 20), mid = b.left(std::floor(b.w * 0.55f), 20);

    // ---- the slots
    int act = -1;
    if (!g_choosing) {
        const int was = g_slot;
        auto step = [&](int d) { do g_slot = (g_slot + d + PM_CHARS_SLOTS) % PM_CHARS_SLOTS; while (!m->slot[g_slot].shown); };
        if (Hit(kUp)) step(-1);
        if (Hit(kDown)) step(1);
        if (was != g_slot) Sfx(PM_SFX_MOVE), g_list = List();
        if (Hit(kOk) || Hit(kRight)) act = g_slot;
    }
    if (!m->slot[g_slot].shown) g_slot = PM_CHARS_SLOT_WEAPON;
    int n = 0;
    for (const PmCharsEquip& s : m->slot) n += s.shown != 0;
    // the slots share the column's height, so that it ends where the panels beside it do (it stopped 165 units short at four slots)
    const float h = std::min((left.h - float(n - 1) * 14) / float(n), 210.0f);
    R col = left;
    for (int i = 0; i < PM_CHARS_SLOTS; ++i) {
        const PmCharsEquip& s = m->slot[i];
        if (!s.shown) continue;
        const R q = col.top(h, 14);
        if (Clicked(q)) {
            if (g_slot == i && !g_choosing) act = i;
            else {
                if (g_slot != i) g_slot = i, g_list = List();
                g_choosing = false;
                Sfx(PM_SFX_MOVE);
            }
        }
        const bool cur = g_slot == i;
        const Look l = cur ? (g_choosing ? kCurrent : kFocus) : Over(q) ? kHover : kPlain;
        Fill(q, l == kPlain ? c::kPanel : c::kRaised, 16);
        Edge(q, 16);
        Slab(q, l, 16);
        const float mid_y = q.cy();
        Fill({q.x + 22, mid_y - 30, 60, 60}, l == kFocus ? Fade(c::kInk, 0.16f) : c::kWell, 9);
        Icon(kIcoM, SlotIcon(i, s.id), q.x + 52, mid_y, l == kFocus ? c::kInk : s.id ? c::kGold : c::kText3);
        Text(kLabel, q.x + 102, mid_y - 17, Ink2Of(l), _(kSlotName[i]));
        Text(kRowB, q.x + 102, mid_y + 16, InkOf(l == kCurrent ? kPlain : l, s.id != 0), s.id ? s.name : c.stolen ? _("Taken away") : _("Empty"), kL, q.w - 130);
        if (!s.open) Icon(kIcoS, ic::kLock, q.r() - 34, mid_y - 17, Ink2Of(l));
    }

    // ---- what fits
    Panel(mid);
    const PmCharsEquip& slot = m->slot[g_slot];
    std::vector<const PmCharsItem*> fit;
    if (g_slot >= PM_CHARS_SLOT_ACC1 && slot.id && slot.open) fit.push_back(nullptr);   // take it off
    for (int i = 0; i < c.n_item; ++i)
        if (m->id < PM_CHARS && ((c.item[i].can[m->id] >> g_slot) & 1) && c.item[i].id != slot.id) fit.push_back(&c.item[i]);   // not what is on already
    if (act >= 0 && !g_choosing) {
        if (!slot.open) Toast(slot.note, true);
        else if (fit.empty()) Toast(_("You have nothing for this slot."), true);
        else g_choosing = true, Eat(), Sfx(PM_SFX_OK);
        act = -1;
    }
    if (g_want) {
        for (size_t i = 0; i < fit.size(); ++i)
            if (fit[i] && fit[i]->id == g_want) {
                g_list = List();
                g_list.sel = int(i);
                g_list.target = g_list.scroll = std::max(0.0f, float(i) * 52 - 200);
                g_choosing = true;
            }
        g_want = 0;
    }
    if (fit.empty()) g_choosing = false;
    R in = mid.in(12, 12);
    R foot = in.bottom(212, 8);
    const PmReply* pv = nullptr;
    const char *head = slot.id ? slot.name : "", *text = slot.id ? slot.desc : "";
    const PmCharsItem* seen = slot.id ? Owned(slot.id) : nullptr;
    if (fit.empty()) {
        Empty(in, slot.open ? ic::kPackage : ic::kLock, slot.open ? _("You have nothing for this slot.") : slot.note);
    } else {
        const bool focus = g_choosing;
        const int go = ListRun(g_list, in, 52, int(fit.size()), focus, [&](int i, const R& r, Look l) {
            const PmCharsItem* it = fit[size_t(i)];
            const R q = r.in(0, 2);
            if (!focus) l = in.has(ui.nav.mouse) && Over(r) ? kHover : kPlain;
            Slab(q, l);
            if (!it) {
                Icon(kIcoS, ic::kX, q.x + 30, q.cy(), l == kFocus ? c::kInk : c::kText3);
                Text(kRow, q.x + 60, q.cy(), InkOf(l), _("Unequip"));
                return;
            }
            Icon(kIcoS, g_slot < PM_CHARS_SLOT_ACC1 ? SlotIcon(g_slot, 0) : AccIcon(it->kind), q.x + 30, q.cy(), l == kFocus ? c::kInk : c::kGold);
            char v[24] = "";
            if (it->atk) std::snprintf(v, sizeof v, "%d", it->atk);
            else if (it->pdef) std::snprintf(v, sizeof v, "+%d", it->pdef);
            else if (it->edef) std::snprintf(v, sizeof v, "+%d", it->edef);
            Text(kNum, q.r() - 78, q.cy(), InkOf(l), v, kRt);
            Text(kRow, q.x + 60, q.cy(), InkOf(l), it->name, kL, q.w - (*v ? 190 : 124));
            char o[16];
            std::snprintf(o, sizeof o, "x%d", it->owned);
            Text(kLabel, q.r() - 22, q.cy(), Ink2Of(l), o, kRt);
        });
        if (g_list.clicked) {          // straight from the slots: shows what the piece would change, the next click equips it
            if (slot.open) g_choosing = true;
            else Toast(slot.note, true);
        }
        if (g_choosing) {
            const PmCharsItem* it = fit[size_t(g_list.sel)];
            Cmd k{PM_CHARS_PREVIEW_EQUIP};
            k.arg[0] = m->id, k.arg[1] = g_slot, k.arg[2] = it ? it->id : 0;
            pv = Ask(k);
            if (pv && pv->code != PM_OK) pv = nullptr;
            if (it) head = it->name, text = it->desc, seen = it;
        }
        if (go >= 0) {
            const PmCharsItem* it = fit[size_t(go)];
            Cmd k{it ? PM_CHARS_EQUIP : PM_CHARS_UNEQUIP};
            k.arg[0] = m->id, k.arg[1] = g_slot, k.arg[2] = it ? it->id : 0;
            Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK), g_choosing = false; });
        }
    }
    Line(foot.x + 16, foot.y, foot.r() - 16, foot.y, c::kLine);
    foot = foot.in(20, 16);
    if (*head) {
        Text(kRowB, foot.x, foot.y + 14, c::kText, head, kL, foot.w);
        const float used = Describe(kBody, foot.x, foot.y + 34, foot.w, c::kText2, text, 3);
        if (seen && seen->skill[0]) {
            Icon(kIcoS, ic::kStar, foot.x + 12, foot.y + 58 + used, c::kGold);
            Text(kLabel, foot.x + 34, foot.y + 58 + used, c::kText, TS("Skill: %s", seen->skill).c_str(), kL, foot.w - 34);
        }
    } else Text(kBody, foot.x, foot.y + 14, c::kText3, _("Empty slot"));

    // ---- who it is, and the stats
    Panel(b);
    R st = b;
    R pic = st.top(std::max(140.0f, st.h - float(PM_CHARS_WEIGHT) * 46 - 20));
    PushClip(pic);             // the head and shoulders, on their colour
    FigureBlock(m->id, {pic.x + pic.w * 0.12f, pic.y, pic.w * 0.88f, pic.w * 0.92f * 93 / 64}, 150, 0, pic.w * 0.92f * 93 / 64);
    PopClip();
    GradV({pic.x, pic.y, pic.w, 130}, IM_COL32(12, 18, 31, 190), IM_COL32(12, 18, 31, 0));   // the name stays readable on it
    GradV({pic.x, pic.b() - 110, pic.w, 110}, IM_COL32(12, 18, 31, 0), IM_COL32(12, 18, 31, 235));
    Text(kTitle, pic.x + 26, pic.y + 46, c::kText, m->name);
    char lv[96];
    TF(lv, sizeof lv, "Level %d", m->level);
    Text(kLabel, pic.x + 28, pic.y + 92, c::kText2, lv);
    Stats(st.in(12, 4), m, pv);

    if (g_choosing) {
        Hint(kOk, _("Equip"));
        Hint(kBack, _("Back"));
        if (Back() || Hit(kLeft)) g_choosing = false;
    } else if (slot.open && !fit.empty()) Hint(kOk, _("Change"));
}

void Raise(R b, const PmCharsMember* m) {
    const PmChars& c = S().chars;
    R left = b.left(std::floor(b.w * 0.6f), 24);
    Panel(left);
    R in = left.in(12, 12);
    R h = in.top(56);
    Text(kLabel, h.x + 24, h.cy(), c::kText3, _("Stat"));
    const float cx[3] = {h.x + h.w * 0.40f, h.x + h.w * 0.78f, h.r() - 24};
    Text(kLabel, cx[0], h.cy(), c::kText3, _("Now"), kRt);
    Text(kLabel, h.x + h.w * 0.46f, h.cy(), c::kText3, _("Base value / maximum"));
    // TR: T.Pts, the Tech Points: what raises the stats
    Text(kLabel, cx[2], h.cy(), c::kText3, _("T.Pts"), kRt);
    const int act = ListRun(g_stats, in, std::min(84.0f, in.h / PM_CHARS_BUYABLE), PM_CHARS_BUYABLE, true, [&](int i, const R& r, Look l) {
        const PmCharsStat& s = m->stat[i];
        const R q = r.in(0, 3);
        const int own = s.base + s.bought;
        Slab(q, l);
        Text(kRow, q.x + 24, q.cy(), InkOf(l), c.stat_name[i]);
        Num(kNum, cx[0], q.cy(), InkOf(l), s.total);
        const R bar{q.x + q.w * 0.46f, q.cy() + 10, q.w * 0.32f, 7};
        char t[48];
        std::snprintf(t, sizeof t, "%s / %s", Group(own).c_str(), Group(s.cap).c_str());
        Text(kMicro, bar.x, q.cy() - 9, Ink2Of(l, true), t);
        if (l == kFocus) {
            Fill(bar, Fade(c::kInk, 0.25f));
            Fill({bar.x, bar.y, bar.w * std::clamp(float(own) / float(std::max(1, s.cap)), 0.0f, 1.0f), bar.h}, c::kInk);
        } else Bar(bar, Key("cap", i, m->id), float(own), float(s.cap), c::kText2);
        if (s.cost < 0) Text(kLabel, cx[2], q.cy(), Ink2Of(l, false), _("Maxed out"), kRt);
        else Num(kNum, cx[2], q.cy(), l == kFocus ? c::kInk : s.max_steps ? c::kGold : c::kText3, s.cost);
    });
    Panel(b);
    R d = b.in(36, 30);
    const int i = g_stats.sel;
    const PmCharsStat& s = m->stat[i];
    Text(kLabel, d.x, d.y + 12, c::kText2, "T.Pts");
    Num(kTitle, d.r(), d.y + 22, c::kGold, m->tp);
    d.top(76);
    Line(d.x, d.y, d.r(), d.y, c::kLine);
    d.top(28);
    Text(kHead, d.x, d.y + 14, c::kText, c.stat_name[i]);
    d.top(52);
    auto fact = [&](const char* n, int v) {
        const R q = d.top(44);
        Text(kLabel, q.x, q.cy(), c::kText2, n);
        Num(kNum, q.r(), q.cy(), c::kText, v);
        Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
    };
    fact(_("Base"), s.base);
    fact(_("T.Pts upgrades"), s.bought);
    fact(_("Equipment"), s.gear);
    fact(_("Total"), s.total);
    d.top(22);
    Para(kBody, d.x, d.y, d.w, c::kText2,
         s.cost < 0 ? _("This is already the highest value in the party, so it can't be raised any further for now.")
                    : _("A stat can be raised up to the highest base value in the party."));
    if (s.cost >= 0) Hint(kOk, _("Upgrade"));
    if (act >= 0) {
        if (!m->can_edit) { Toast(_("This character can't be changed right now."), true); return; }
        if (s.cost < 0) { Toast(_("This stat can't be raised any further for now."), true); return; }
        if (!s.max_steps) { Toast(_("Not enough T.Pts."), true); return; }
        const int who = m->id, each = s.step;
        AskCount(TS("Upgrade %s", c.stat_name[i]), _("Upgrade"), s.max_steps,
                 [who, i, each](int n) {
                     Cmd k{PM_CHARS_PREVIEW_UPGRADE};
                     k.arg[0] = who, k.arg[1] = i, k.arg[2] = n;
                     const PmReply* r = Ask(k);
                     char t[96];
                     if (r && r->code == PM_OK)
                         TF(t, sizeof t, "%s \xe2\x86\x92 %s for %s T.Pts", Group(r->val[PM_CHARS_U_TOTAL_BEFORE]).c_str(),
                                       Group(r->val[PM_CHARS_U_TOTAL_AFTER]).c_str(), Group(r->val[PM_CHARS_U_COST]).c_str());
                     else std::snprintf(t, sizeof t, "+%d", n * each);
                     return std::string(t);
                 },
                 [who, i](int n) {
                     Cmd k{PM_CHARS_UPGRADE};
                     k.arg[0] = who, k.arg[1] = i, k.arg[2] = n;
                     Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
                 });
    }
}

}  // namespace

void EquipWith(int member, int packed) {
    const PmCharsItem* it = Owned(packed);
    if (!it || member <= 0 || member >= PM_CHARS || !it->can[member]) return;
    int slot = 0;
    while (!((it->can[member] >> slot) & 1)) ++slot;
    // an accessory goes into an empty place first, if there is one
    for (int i = PM_CHARS_SLOT_ACC1; i < PM_CHARS_SLOTS; ++i)
        if (((it->can[member] >> i) & 1) && !Member(member)->slot[i].id) { slot = i; break; }
    g_member = member;
    g_view = 0;
    g_slot = slot;
    g_want = packed;
    GoPage(kPgEquip);
}

void PageEquip(const R& body) {
    if (Entered()) g_choosing = false;
    R b = body;
    const R col = b.left(196, 24);
    if (MemberColumn(col)) g_choosing = false, g_list = List();
    const PmCharsMember* m = Member(g_member);
    if (!m->id) { Panel(b); return; }
    static const char* const kViews[] = {N_("Equipment"), N_("Upgrade stats")};
    if (Views(b.top(48, 14), kViews, 2, &g_view)) g_choosing = false;
    if (g_view == 0) Equipment(b, m);
    else Raise(b, m);
    if (m->battle && !m->leader && m->can_lead) {
        Hint(kAlt, _("Make leader"));
        if (Hit(kAlt)) {
            Cmd k{PM_CHARS_LEADER};
            k.arg[0] = m->id;
            Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
        }
    }
    Hint(kNextSub, _("Next character"));
}

}  // namespace pcui
