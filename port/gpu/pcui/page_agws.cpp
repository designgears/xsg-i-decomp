/* The native PC UI: the A.G.W.S.  A machine, its pilot, weapons with their mounts and ammunition, and accessories,
 * with every change shown on the machine's figures before it is made. */
#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace pcui {
namespace {

enum Kind { kPilot, kWeapon, kAmmo, kAcc, kFrame, kEngine };
struct Part { Kind kind; int slot; };

int g_unit;                 // 17..32
int g_part;
bool g_choosing;
List g_list;

const PmAgwsUnit* Unit(int id) {
    static const PmAgwsUnit none = {};
    return id >= 17 && id <= 32 && S().agws.unit[id - 17].owned ? &S().agws.unit[id - 17] : &none;
}

/* The machines, as MemberColumn shows people */
bool UnitColumn(const R& r) {
    int ids[PM_AGWS], n = 0, cur = -1;
    for (int i = 0; i < PM_AGWS; ++i) if (S().agws.unit[i].owned) ids[n++] = 17 + i;
    for (int i = 0; i < n; ++i) if (ids[i] == g_unit) cur = i;
    if (!n) { g_unit = 0; return false; }
    const int was = g_unit;
    if (cur < 0) g_unit = ids[cur = 0];
    if (Hit(kPrevSub)) g_unit = ids[cur = (cur + n - 1) % n];
    if (Hit(kNextSub)) g_unit = ids[cur = (cur + 1) % n];
    const float gap = 10, h = std::min((r.h - gap * float(n - 1)) / float(n), 150.0f);
    for (int i = 0; i < n; ++i) {
        const R q{r.x, r.y + float(i) * (h + gap), r.w, h};
        const bool on = ids[i] == g_unit;
        if (Clicked(q)) g_unit = ids[cur = i];
        Fill(q, on ? c::kRaised : c::kPanel);
        const Picture p = AgwsPicture(ids[i]);
        const int v = int(Ease(Key("unit light", ids[i]), on ? 255.0f : Over(q) ? 200.0f : 130.0f, 16));
        const float part = std::min(1.0f, (q.h / q.w) / (48.0f / 63));   // cropped to the card, never stretched
        if (p.tex) Image(p.tex, q, {0, (1 - part) * 0.5f}, {1, 1 - (1 - part) * 0.5f}, IM_COL32(v, v, v, 255));
        GradV({q.x, q.b() - 64, q.w, 64}, 0, IM_COL32(6, 10, 18, 225));
        Text(kLabel, q.x + 14, q.b() - 20, on ? c::kText : c::kText2, S().agws.unit[ids[i] - 17].name, kL, q.w - 24);
    }
    const float y = Ease(Key("unit mark"), r.y + float(cur) * (h + gap), 30);     // as the people's
    Fill({r.x, y, 5, h}, c::kGold);
    GradH({r.x + 5, y, 42, h}, Fade(c::kGold, 0.22f), Fade(c::kGold, 0));
    if (g_unit != was && was) Sfx(PM_SFX_MOVE);
    return g_unit != was;
}

const char* const kStat[PM_AGWS_STATS] = {N_("Frame HP"), N_("Attack"), N_("Armor"), N_("Ether armor"), N_("Agility"), N_("Weapon agility"), N_("EP"), N_("Ether attack"),
                                          N_("Dexterity"), N_("Evasion")};

struct Choice {
    int id = 0;             // 0: take it off / nobody
    const char *name = "", *desc = "", *note = "";
    int value = 0, stock = 0;
    bool ok = true;
    int positions = 0;      // weapon: where it could go now
    const char* icon = ic::kX;
};

/* The pilot under the list, the one in the seat or the one the list's focus is on: face, level and whether he fights
   (the name alone stood in an empty foot).  text: why he cannot take the seat, if so. */
void PilotCard(const R& f, int who, const char* text) {
    const PmAgws& a = S().agws;
    const PmAgwsPilot* p = nullptr;
    for (int i = 0; i < a.pilots; ++i)
        if (a.pilot[i].id == who) p = &a.pilot[i];
    const float side = std::min(f.h, 132.0f);
    Face(who, {f.x, f.y, side, side}, 0);
    const float x = f.x + side + 20, w = f.r() - x;
    float y = f.y + LineH(kRowB) * 0.5f;
    Text(kRowB, x, y, c::kText, p ? p->name : "", kL, w);
    y += LineH(kRowB) * 0.5f + 6;
    if (const int level = Member(who)->level) {
        char t[96];
        TF(t, sizeof t, "Level %d", level);
        Text(kBody, x, y + LineH(kBody) * 0.5f, c::kText2, t, kL, w);
        y += LineH(kBody) + 4;
    }
    if (p) {
        Text(kLabel, x, y + LineH(kLabel) * 0.5f, p->active ? c::kGold : c::kText3, p->active ? _("Active") : _("Reserve"), kL, w);
        y += LineH(kLabel) + 8;
    }
    if (*text) Describe(kBody, x, y, w, c::kText2, text, 3);
}

/* What could go into a part of the machine */
std::vector<Choice> Choices(const PmAgwsUnit* u, const Part& p) {
    const PmAgws& a = S().agws;
    const int n = u->id - 17;
    std::vector<Choice> v;
    auto off = [&](const char* t) { Choice k; k.name = t; v.push_back(k); };
    switch (p.kind) {
    case kPilot:
        if (u->pilot) off(_("No pilot"));
        for (int i = 0; i < a.pilots; ++i) {
            const PmAgwsPilot& m = a.pilot[i];
            if (!m.can_pilot || m.id == u->pilot) continue;
            Choice k;
            k.id = m.id, k.name = m.name, k.icon = ic::kUser, k.ok = !m.agws;
            k.note = m.agws ? Unit(m.agws)->name : m.active ? _("Active") : _("Reserve");
            v.push_back(k);
        }
        break;
    case kWeapon:
        if (u->slot[p.slot].weapon) off(_("Unequip"));
        for (int i = 0; i < a.weapons; ++i) {
            const PmAgwsWeapon& w = a.weapon[i];
            if (!((w.users >> n) & 1)) continue;
            Choice k;
            k.id = w.id, k.name = w.name, k.desc = w.desc, k.value = w.attack, k.stock = w.stock, k.icon = ic::kSword;
            k.positions = w.fit[n][p.slot], k.ok = k.positions != 0;
            if (!k.ok) k.positions = w.positions;      // the denial says what is wrong
            v.push_back(k);
        }
        break;
    case kAmmo:
        for (int i = 0; i < a.ammos; ++i) {
            const PmAgwsAmmo& m = a.ammo[i];
            if (m.weapon != u->slot[p.slot].weapon) continue;
            Choice k;
            k.id = m.id, k.name = m.name, k.desc = m.desc, k.value = m.attack, k.stock = m.stock, k.icon = ic::kCrosshair;
            k.ok = (m.fit[n] >> p.slot) & 1;
            v.push_back(k);
        }
        break;
    case kAcc:
        if (u->acc[p.slot].id) off(_("Unequip"));
        for (int i = 0; i < a.accs; ++i) {
            const PmAgwsAcc& m = a.acc[i];
            Choice k;
            k.id = m.id, k.name = m.name, k.desc = m.desc, k.value = m.armor ? m.armor : m.ether_armor, k.stock = m.stock, k.icon = ic::kShield;
            k.ok = (m.fit[n] >> p.slot) & 1;
            v.push_back(k);
        }
        break;
    default: break;
    }
    // what can be done first, the rest after it
    std::stable_partition(v.begin(), v.end(), [](const Choice& k) { return k.ok; });
    return v;
}

int LowBit(int m) { for (int i = 0; i < 8; ++i) if ((m >> i) & 1) return i; return 1; }

Cmd CmdFor(const PmAgwsUnit* u, const Part& p, const Choice& k, bool preview, int pos) {
    Cmd c{0};
    c.arg[0] = u->id;
    c.arg[1] = p.slot;
    switch (p.kind) {
    case kPilot: c.op = PM_AGWS_SET_PILOT; c.arg[1] = k.id; break;
    case kWeapon:
        c.op = k.id ? PM_AGWS_EQUIP_WEAPON : PM_AGWS_UNEQUIP_WEAPON;
        if (k.id) c.arg[2] = pos, c.arg[3] = k.id;
        break;
    case kAmmo: c.op = PM_AGWS_LOAD_AMMO; c.arg[2] = k.id; break;
    default:
        c.op = k.id ? PM_AGWS_EQUIP_ACC : PM_AGWS_UNEQUIP_ACC;
        c.arg[2] = k.id;
        break;
    }
    if (preview) c.op += 10;       // PREVIEW_x is x + 10
    return c;
}

void Run(const Cmd& k, int sound) {
    Send(k, [sound](const PmReply& r) { if (r.code == PM_OK) Sfx(sound), g_choosing = false; });
}

}  // namespace

void PageAgws(const R& body) {
    const PmAgws& a = S().agws;
    if (Entered()) g_choosing = false;
    R b = body;
    if (!a.owned) { Panel(b); Empty(b, ic::kRobot, _("The party has no A.G.W.S. yet.")); return; }
    if (UnitColumn(b.left(196, 24))) g_choosing = false, g_list = List();
    const PmAgwsUnit* u = Unit(g_unit);
    if (!u->id) { Panel(b); return; }

    std::vector<Part> parts = {{kPilot, 0}};
    for (int i = 0; i < PM_AGWS_SLOTS; ++i) {
        parts.push_back({kWeapon, i});
        if (u->slot[i].takes_ammo) parts.push_back({kAmmo, i});
    }
    for (int i = 0; i < PM_AGWS_SLOTS; ++i) parts.push_back({kAcc, i});
    parts.push_back({kFrame, 0});
    parts.push_back({kEngine, 0});
    const int n = int(parts.size());
    g_part = std::clamp(g_part, 0, n - 1);

    R left = b.left(std::floor(b.w * 0.40f), 20), mid = b.left(std::floor(b.w * 0.56f), 20);

    // ---- the machine
    int act = -1;
    if (!g_choosing) {
        const int was = g_part;
        if (Hit(kUp)) g_part = (g_part + n - 1) % n;
        if (Hit(kDown)) g_part = (g_part + 1) % n;
        if (g_part != was) Sfx(PM_SFX_MOVE), g_list = List();
        if (Hit(kOk) || Hit(kRight)) act = g_part;
    }
    Panel(left);
    R in = left.in(14, 14);
    const float gap = 5, rh = std::min((in.h - float(n - 1) * gap) / float(n), 74.0f);
    for (int i = 0; i < n; ++i) {
        const Part& p = parts[size_t(i)];
        R q = in.top(rh, gap);
        if (p.kind == kAmmo) q.left(36);
        if (Clicked(q)) {
            if (g_part == i && !g_choosing) act = i;
            else {
                if (g_part != i) g_part = i, g_list = List();
                g_choosing = false;
                Sfx(PM_SFX_MOVE);
            }
        }
        const Look l = g_part == i ? (g_choosing ? kCurrent : kFocus) : Over(q) ? kHover : kPlain;
        const bool fixed = p.kind >= kFrame || u->fixed;
        Fill(q, fixed ? Fade(c::kRaised, 0.4f) : c::kRaised, 9);
        Slab(q, l);
        const char *name = "", *what = "", *icon = ic::kShield;
        std::string tail;
        switch (p.kind) {
        case kPilot: what = _("Pilot"), name = u->pilot ? u->pilot_name : "", icon = ic::kUser; break;
        case kWeapon: {
            const PmAgwsSlot& s = u->slot[p.slot];
            what = s.weapon ? a.position_name[std::clamp(s.position, 0, PM_AGWS_POS_COUNT - 1)] : _("Weapon"), name = s.name, icon = ic::kSword;
            // its attack with the loaded ammo, as POW counts it; a beam gun's is 0 (its power is the generator's): then none
            if (s.weapon && s.attack) tail = Group(s.attack);
            break;
        }
        case kAmmo: what = _("Ammo"), name = u->slot[p.slot].ammo_name, icon = ic::kCrosshair; break;
        case kAcc: what = _("Accessory"), name = u->acc[p.slot].name; break;
        case kFrame: what = _("Frame"), name = u->frame.name, icon = ic::kHexagon; break;
        default: what = _("Generator"), name = u->engine.name, icon = ic::kEngine; break;
        }
        const ImU32 ico = l == kFocus ? c::kInk : *name ? (fixed ? c::kText2 : c::kGold) : c::kText3;
        if (p.kind == kPilot && u->pilot) Face(u->pilot, {q.x, q.y, rh * 1.05f, q.h}, 0);
        else Icon(kIcoS, icon, q.x + 32, q.cy(), ico);
        const float x = q.x + std::max(64.0f, p.kind == kPilot && u->pilot ? rh * 1.05f + 16 : 0);
        const char* none = p.kind == kPilot ? _("No pilot") : _("Empty");
        if (rh > 58) {
            Text(kMicro, x, q.cy() - 15, Ink2Of(l), what);
            Text(kRow, x, q.cy() + 12, InkOf(l == kCurrent ? kPlain : l, *name != 0), *name ? name : none, kL, q.r() - x - 90);
        } else {
            Text(kRow, x, q.cy(), InkOf(l == kCurrent ? kPlain : l, *name != 0), *name ? name : none, kL, q.w * 0.55f);
            if (tail.empty()) Text(kMicro, q.r() - 18, q.cy() + 1, Ink2Of(l), what, kRt);
        }
        if (!tail.empty()) {        // labeled as the figures beside it name it
            if (rh > 58) {
                Text(kMicro, q.r() - 18, q.cy() - 15, Ink2Of(l), StatWord(N_("Attack")), kRt);
                Text(kNum, q.r() - 18, q.cy() + 12, InkOf(l), tail.c_str(), kRt);
            } else {
                const float nw = Text(kNum, q.r() - 18, q.cy(), InkOf(l), tail.c_str(), kRt);
                Text(kMicro, q.r() - 18 - nw - 10, q.cy() + 1, Ink2Of(l), StatWord(N_("Attack")), kRt);
            }
        }
    }

    // ---- what fits the part
    const Part part = parts[size_t(g_part)];
    const std::vector<Choice> v = Choices(u, part);
    const auto choose = [&] {
        if (u->fixed) Toast(_("This A.G.W.S. can't be customized."), true);
        else if (part.kind >= kFrame) Toast(_("Frames and generators are upgraded in shops."), true);
        else if (part.kind == kAcc && a.equipment_hidden) Toast(_("Your equipment has been taken away."), true);
        else if (v.empty()) Toast(_("You have nothing for this slot."), true);
        else g_choosing = true, Eat(), Sfx(PM_SFX_OK);
    };
    if (act >= 0 && !g_choosing) choose();
    if (v.empty()) g_choosing = false;
    Panel(mid);
    R lin = mid.in(12, 12);
    R foot = lin.bottom(196, 8);
    const char *head = "", *text = "";
    switch (part.kind) {
    case kWeapon: head = u->slot[part.slot].name, text = u->slot[part.slot].desc; break;
    case kAmmo: head = u->slot[part.slot].ammo_name, text = u->slot[part.slot].ammo_desc; break;
    case kAcc: head = u->acc[part.slot].name, text = u->acc[part.slot].desc; break;
    case kFrame: head = u->frame.name, text = _("Frames are upgraded in shops."); break;
    case kEngine: head = u->engine.name, text = _("Generators are upgraded in shops."); break;
    default: head = u->pilot_name, text = u->pilot ? "" : _("It needs a pilot to be used in battle."); break;
    }
    const PmReply* pv = nullptr;
    if (v.empty()) Empty(lin, part.kind >= kFrame ? ic::kStorefront : ic::kPackage, part.kind >= kFrame ? _("Upgraded in shops") : _("You have nothing for this slot."));
    else {
        const bool focus = g_choosing;
        const int go = ListRun(g_list, lin, 52, int(v.size()), focus, [&](int i, const R& r, Look l) {
            const Choice& k = v[size_t(i)];
            const R q = r.in(0, 2);
            if (!focus) l = lin.has(ui.nav.mouse) && Over(r) ? kHover : kPlain;
            Slab(q, l);
            const ImU32 ico = l == kFocus ? c::kInk : k.ok ? c::kGold : c::kText3;
            Icon(kIcoS, k.icon, q.x + 30, q.cy(), ico);
            Text(kRow, q.x + 60, q.cy(), InkOf(l, k.ok), k.name, kL, q.w - 200);
            if (*k.note) Text(kLabel, q.r() - 22, q.cy(), Ink2Of(l), k.note, kRt);
            if (k.value) Num(kNum, q.r() - 76, q.cy(), InkOf(l, k.ok), k.value);
            if (k.stock) { char t[16]; std::snprintf(t, sizeof t, "x%d", k.stock); Text(kLabel, q.r() - 22, q.cy(), Ink2Of(l), t, kRt); }
        });
        if (g_list.clicked && !focus) choose();
        if (g_choosing) {
            const Choice& k = v[size_t(g_list.sel)];
            pv = Ask(CmdFor(u, part, k, true, LowBit(k.positions)));
            head = k.name, text = k.desc;
            if (pv && pv->code == PM_DENIED) text = pv->msg;
            if (pv && pv->code != PM_OK) pv = nullptr;
        }
        if (go >= 0) {
            const Choice k = v[size_t(go)];
            const int sound = part.kind == kPilot ? (k.id ? PM_AGWS_SFX_ASSIGN : PM_AGWS_SFX_REMOVE) : k.id ? PM_AGWS_SFX_EQUIP : PM_AGWS_SFX_UNEQUIP;
            std::vector<std::string> names;
            std::vector<int> pos;
            for (int i = 1; k.ok && i < PM_AGWS_POS_COUNT; ++i)
                if ((k.positions >> i) & 1) names.push_back(a.position_name[i]), pos.push_back(i);
            if (names.size() > 1) {
                Sfx(PM_SFX_OK);
                AskChoice(TS("Mount %s on", k.name), names, [u_id = u->id, part, k, pos, sound](int i) {
                    Run(CmdFor(Unit(u_id), part, k, false, pos[size_t(i)]), sound);
                });
            } else Run(CmdFor(u, part, k, false, LowBit(k.positions)), sound);
        }
    }
    Line(foot.x + 16, foot.y, foot.r() - 16, foot.y, c::kLine);
    foot = foot.in(20, 16);
    const int who = part.kind != kPilot ? 0 : g_choosing && !v.empty() ? v[size_t(g_list.sel)].id : u->pilot;
    if (who) PilotCard(foot, who, text);
    else {
        Text(kRowB, foot.x, foot.y + 14, c::kText, *head ? head : _("Empty"), kL, foot.w);
        Describe(kBody, foot.x, foot.y + 34, foot.w, c::kText2, text, 4);
    }

    // ---- the figures
    Panel(b);
    R st = b.in(12, 16);
    R top = st.top(94);
    Text(kHead, top.x + 14, top.y + 16, c::kText, u->name, kL, top.w - 28);
    Text(kLabel, top.x + 14, top.y + 58, c::kText2, StatWord(NC_("weight", "Load"), "weight"));
    const int load = pv ? pv->val[20] : u->load;
    Pips(top.r() - 14, top.y + 58, load, std::max(1, u->capacity), load > u->load ? c::kUp : c::kGold, 16);
    st.top(4);
    HpEp({st.x + 14, st.y, st.w - 28, 58}, u->id, u->hp, u->stat[PM_AGWS_HP], 0, 0);
    // (an A.G.W.S. has no EP of its own: its row is the pilot's, among the figures)
    st.top(70);
    const int rows = u->pilot || (pv && part.kind == kPilot) ? PM_AGWS_STATS : PM_AGWS_EP;
    const float h = std::min(46.0f, st.h / float(rows));
    for (int i = 0; i < rows; ++i) {
        const R q = st.top(h);
        StatRow(q, StatWord(kStat[i]), u->stat[i], pv ? pv->val[PM_AGWS_STATS + i] : u->stat[i]);
        Line(q.x + 14, q.b() - 1, q.r() - 14, q.b() - 1, c::kLine, 1);
    }

    if (g_choosing) {
        Hint(kOk, part.kind == kPilot ? _("Assign") : _("Equip"));
        Hint(kBack, _("Back"));
        if (Back() || Hit(kLeft)) g_choosing = false;
    } else if (part.kind < kFrame && !u->fixed) Hint(kOk, _("Change"));
    Hint(kNextSub, _("Next A.G.W.S."));
}

}  // namespace pcui
