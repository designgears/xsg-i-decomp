/* The native PC UI: Ether.  Two views of one character: what they know (set it for battle, cast it now), and
 * the tree it grows on, where E.Pts buy the next one or teach one to somebody else. */
#include "aloud.h"
#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace pcui {
namespace {

int g_view;                 // 0 the list, 1 the tree
List g_list;
int g_target = -1;          // casting: the card with the focus
int g_node;                 // the tree: the Ether under the focus

const PmEtherChar* Char(int id) {
    static const PmEtherChar none = {};
    const PmEther& e = S().ether;
    for (int i = 0; i < e.party_count && i < PM_ETHER_PARTY; ++i)
        if (e.party[i].id == id) return &e.party[i];
    return &none;
}
const char* KindIcon(int kind) { return kind == PM_ETHER_KIND_HEAL ? ic::kHeart : kind == PM_ETHER_KIND_SUPPORT ? ic::kShieldStar : ic::kFire; }

const char* WhyCast(int why) {
    switch (why) {
    case PM_ETHER_WHY_NOT_SET: return _("Equip this Ether to cast it.");
    case PM_ETHER_WHY_BATTLE: return _("Can only be used in battle.");
    case PM_ETHER_WHY_EP: return _("Not enough EP.");
    case PM_ETHER_WHY_HP_FULL: return _("HP is already full.");
    default: return "";
    }
}

/* The strip over both views: the character's EP, E.Pts, and the weight of what is set */
void Strip(const R& r, const PmEtherChar* ch) {
    Panel(r);
    float x = r.x + 28;
    Text(kHead, x, r.cy(), c::kText, ch->name);
    x += std::max(190.0f, TextW(kHead, ch->name) + 40);
    // TR: EP, the character's Ether points: what casting an Ether costs
    Text(kLabel, x, r.y + 28, c::kText2, _("EP"));
    char m[96];
    std::snprintf(m, sizeof m, "/ %d", ch->ep_max);
    const float mw = Text(kMicro, x + 220, r.y + 30, c::kText3, m, kRt);
    Num(kNum, x + 213 - mw, r.y + 28, c::kText, ch->ep);
    Bar({x, r.y + 50, 220, 7}, Key("ether-ep", ch->id), float(ch->ep), float(ch->ep_max), c::kEp);
    float rx = r.r() - 28;
    Num(kHead, rx, r.cy(), c::kGold, ch->pts);
    rx -= std::max(60.0f, TextW(kHead, Group(ch->pts).c_str())) + 14;
    // TR: E.Pts, the Ether points: what learns the next Ether or teaches one
    rx -= Text(kLabel, rx, r.cy() + 2, c::kText2, _("E.Pts"), kRt) + 48;
    const int mx = std::max(1, S().ether.wt_max);
    Pips(rx, r.cy(), ch->wt, mx, c::kGold, 12);
    rx -= float(mx) * 16 + 14;
    TF(m, sizeof m, "Weight %d / %d", ch->wt, mx);
    Text(kLabel, rx, r.cy(), c::kText2, m, kRt);
}

void Numbers(R& in, const PmEtherDef& d, int ep) {
    const struct { const char* n; int v; } f[2] = {{N_("EP cost"), ep}, {N_("Weight"), d.wt}};
    const float cw = (in.w - 24) / 2;
    for (int i = 0; i < 2; ++i) {
        const R q{in.x + float(i) * (cw + 24), in.y, cw, 42};
        Text(kLabel, q.x, q.cy(), c::kText2, _(f[i].n));
        Num(kNum, q.r(), q.cy(), c::kText, f[i].v);
        Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
    }
    in.top(62);
}

void Known(R b, const PmEtherChar* ch) {
    const PmEther& st = S().ether;
    R left = b.left(std::floor(b.w * 0.47f), 24);
    Panel(left);
    std::vector<int> ids;
    for (int i = 1; i < PM_ETHERS; ++i) if (ch->e[i].known) ids.push_back(i);
    if (ids.empty()) {
        Empty(left, ic::kSparkle, _("No Ether learned yet."));
        Panel(b);
        return;
    }
    const int act = ListRun(g_list, left.in(12, 12), 52, int(ids.size()), g_target < 0, [&](int i, const R& r, Look l) {
        const PmEtherDef& d = st.ether[ids[size_t(i)]];
        const PmEtherEntry& e = ch->e[ids[size_t(i)]];
        const R q = r.in(0, 2);
        Slab(q, l);
        Icon(kIcoS, KindIcon(d.kind), q.x + 30, q.cy(), l == kFocus ? c::kInk : e.slot ? c::kGold : c::kText3);
        Text(kRow, q.x + 60, q.cy(), l == kPlain && !e.slot ? c::kText2 : InkOf(l), d.name, kL, q.w - 330);
        const ImU32 ink = Ink2Of(l);
        Num(kNum, q.r() - 176, q.cy(), ink, e.ep, _("EP"));
        Pips(q.r() - 86, q.cy(), d.wt, d.wt, l == kFocus ? c::kInk : e.slot ? c::kGold : c::kText3, 8);
        if (e.slot) Icon(kIcoS, ic::kCheckCircle, q.r() - 40, q.cy(), l == kFocus ? c::kInk : c::kGold), AloudText({q.r() - 50, q.cy() - 4, 20, 8}, _("equipped"));
        else Ring(q.r() - 40, q.cy(), 9, l == kFocus ? c::kInk : c::kText3, 1.5f);
    });
    if (g_list.clicked) g_target = -1;
    const int id = ids[size_t(g_list.sel)];
    const PmEtherDef& d = st.ether[id];
    const PmEtherEntry& e = ch->e[id];

    Panel(b);
    R in = b.in(36, 30);
    Fill({in.x, in.y, 60, 60}, c::kWell, 10);
    Icon(kIcoM, KindIcon(d.kind), in.x + 30, in.y + 30, c::kGold);
    Text(kHead, in.x + 80, in.y + 17, c::kText, d.name, kL, in.w - 80);
    char sub[96];
    if (d.owner != ch->id && d.owner) TF(sub, sizeof sub, "Learned from %s", Member(d.owner)->name);
    else if (e.slot) TF(sub, sizeof sub, "Equipped, slot %d", e.slot);
    else TF(sub, sizeof sub, "Not equipped");
    Text(kLabel, in.x + 80, in.y + 50, c::kText2, sub);
    in.top(84);
    in.top(Describe(kBody, in.x, in.y, in.w, c::kText, d.desc) + 18);
    Numbers(in, d, e.ep);

    const bool field = d.field_use != PM_ETHER_FIELD_NONE;
    if (field) {
        const bool all = d.field_use == PM_ETHER_FIELD_ALL;
        Heading(in.x, in.y + 12, all ? _("Affects everyone") : d.field_use == PM_ETHER_FIELD_SELF ? _("Cast on self") : _("Cast on"), in.w);
        in.top(34);
        Target t[PM_ETHER_PARTY];
        int n = 0;
        for (int i = 0; i < st.party_count && n < 6; ++i) {
            const PmEtherChar& m = st.party[i];
            if (d.field_use == PM_ETHER_FIELD_SELF && m.id != ch->id) continue;
            Target& k = t[n++];
            k.id = m.id, k.name = m.name, k.hp = m.hp, k.hp_max = m.hp_max, k.ep = m.ep, k.ep_max = m.ep_max;
            k.can = m.hp < m.hp_max;
        }
        if (g_target >= 0) {
            g_target = std::min(g_target, n - 1);
            Cmd k{PM_ETHER_CAST};
            k.arg[0] = ch->id;
            k.arg[1] = id;
            k.arg[2] = t[g_target].id;
            k.arg[PM_ETHER_ARG_TRY] = 1;
            const PmReply* pv = Ask(k);
            for (int j = 0; pv && pv->code == PM_OK && j < pv->val[3] && j < 6; ++j)
                for (int i = 0; i < n; ++i)
                    if (t[i].id == pv->val[4 + 3 * j]) t[i].hp_after = float(pv->val[6 + 3 * j]);
            for (int i = 0; pv && pv->code == PM_OK && i < n; ++i)
                if (t[i].id == ch->id) t[i].ep_after = float(pv->val[2]);
        }
        const int hit = TargetGrid(in, t, n, &g_target, all, false, e.why_cast == PM_ETHER_WHY_OK);
        if (hit >= 0) {
            Cmd k{PM_ETHER_CAST};
            k.arg[0] = ch->id;
            k.arg[1] = id;
            k.arg[2] = t[hit].id;
            Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
        }
    }
    if (e.why_cast != PM_ETHER_WHY_OK && *WhyCast(e.why_cast)) {
        const float y = b.b() - 40;
        Icon(kIcoS, ic::kInfo, b.x + 49, y, c::kText3);
        Text(kLabel, b.x + 74, y, c::kText3, WhyCast(e.why_cast), kL, b.w - 110);
    }

    if (g_target >= 0) {
        Hint(kOk, _("Cast"));
        Hint(kBack, _("Back"));
        if (Back() || e.why_cast != PM_ETHER_WHY_OK) g_target = -1;
        return;
    }
    Hint(kOk, e.slot ? _("Unequip") : _("Equip"));
    if (act >= 0) {
        Cmd k{e.slot ? PM_ETHER_UNSET : PM_ETHER_SET};
        k.arg[0] = ch->id;
        k.arg[1] = ids[size_t(act)];
        Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
    }
    if (field) {
        Hint(kAlt, _("Cast"));
        if (Hit(kAlt)) {
            if (e.why_cast == PM_ETHER_WHY_OK) g_target = 0, Sfx(PM_SFX_OK);
            else Toast(WhyCast(e.why_cast), true);
        }
    }
}

/* ------------------------------------------------------------- the tree */
void Learn(const PmEtherChar* ch, int id) {   // buys `id` from its parent
    const PmEther& st = S().ether;
    const PmEtherDef &d = st.ether[id], &p = st.ether[d.parent];
    char t[160];
    TF(t, sizeof t, "%s keeps %s and learns this Ether.\nCost: %d E.Pts (%d remaining).", ch->name, p.name, p.evolve_pts, ch->pts - p.evolve_pts);
    const int who = ch->id, from = d.parent;
    AskYes(d.revealed ? TS("Evolve into %s?", d.name) : std::string(_("Evolve this Ether?")), t, _("Evolve"), [who, from, id] {
        Cmd k{PM_ETHER_EVOLVE};
        k.arg[0] = who, k.arg[1] = from, k.arg[2] = id;
        Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
    });
}
void Teach(const PmEtherChar* ch, int id) {
    const PmEther& st = S().ether;
    std::vector<std::string> names;
    std::vector<int> who;
    uint32_t dim = 0;
    for (int i = 0; i < st.party_count; ++i) {
        const PmEtherChar& m = st.party[i];
        if (m.id == ch->id || !m.usable) continue;
        if (m.e[id].known) dim |= 1u << names.size();
        names.push_back(m.e[id].known ? TS("%s (knows it)", m.name) : std::string(m.name));
        who.push_back(m.id);
    }
    const int from = ch->id;
    char t[128];
    TF(t, sizeof t, "Transfer %s to (%d E.Pts)", st.ether[id].name, st.ether[id].transfer_pts);
    AskChoice(t, names, [who, from, id](int i) {
        Cmd k{PM_ETHER_TRANSFER};
        k.arg[0] = from, k.arg[1] = id, k.arg[2] = who[size_t(i)];
        Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
    }, 0, dim);
}

void Tree(R b, const PmEtherChar* ch) {
    const PmEther& st = S().ether;
    R foot = b.bottom(196, 18);
    Panel(b);
    std::vector<int> ids;
    int x0 = 1 << 20, x1 = -(1 << 20), y0 = 1 << 20, y1 = -(1 << 20);
    for (int i = 1; i < PM_ETHERS; ++i)
        if (ch->e[i].drawn) {
            ids.push_back(i);
            x0 = std::min(x0, ch->e[i].x), x1 = std::max(x1, ch->e[i].x);
            y0 = std::min(y0, ch->e[i].y), y1 = std::max(y1, ch->e[i].y);
        }
    if (ids.empty()) {
        Empty(b, ic::kTreeStructure, st.tree_ready ? _("No Ether here yet.") : _("The tree could not be read from the disc."));
        Panel(foot);
        return;
    }
    bool here = false;
    for (int i : ids) here |= i == g_node;
    if (!here) g_node = ids[0];

    // the PS2's columns are 57 apart and its rows 72: as wide and as tall as the panel allows
    const R in = b.in(30, 26);
    const float nw = std::clamp(in.w / (float(x1 - x0) / 57 + 1) - 26, 100.0f, 210.0f), nh = 58;
    const float cx = x1 > x0 ? std::min((in.w - nw) / float(x1 - x0), 300.0f / 57) : 0;
    const float cy = y1 > y0 ? std::min((in.h - nh) / float(y1 - y0), 104.0f / 72) : 0;
    const float ox = in.x + (in.w - nw - cx * float(x1 - x0)) * 0.5f, oy = in.y + (in.h - nh - cy * float(y1 - y0)) * 0.5f;
    auto at = [&](int i) { return R{ox + cx * float(ch->e[i].x - x0), oy + cy * float(ch->e[i].y - y0), nw, nh}; };

    for (int i : ids)      // links under the nodes
        for (int k : st.ether[i].child)
            if (k && ch->e[k].drawn == 1 && ch->e[i].drawn == 1) {
                const R a = at(i), d = at(k);
                const ImU32 col = ch->e[k].known ? Fade(c::kGold, 0.75f) : ch->e[k].next ? c::kText3 : c::kLine;
                const float mx = (a.r() + d.x) * 0.5f;
                Line(a.r(), a.cy(), mx, a.cy(), col, 2);
                Line(mx, a.cy(), mx, d.cy() + (d.cy() > a.cy() ? 2 : 0), col, 2);
                Line(mx, d.cy(), d.x, d.cy(), col, 2);
            }

    // the nearest node in the direction pressed
    for (Btn way : {kUp, kDown, kLeft, kRight})
        if (Hit(way)) {
            const R f = at(g_node);
            int best = 0;
            float bd = 1e9f;
            for (int i : ids) {
                if (i == g_node) continue;
                const R q = at(i);
                const float dx = q.cx() - f.cx(), dy = q.cy() - f.cy();
                const float along = way == kLeft ? -dx : way == kRight ? dx : way == kUp ? -dy : dy;
                const float off = std::fabs(way == kLeft || way == kRight ? dy : dx);
                if (along < 8) continue;
                const float s = along + off * 2.5f;
                if (s < bd) bd = s, best = i;
            }
            if (best) g_node = best, Sfx(PM_SFX_MOVE);
        }

    bool act = Hit(kOk);
    for (int i : ids) {
        const PmEtherDef& d = st.ether[i];
        const PmEtherEntry& e = ch->e[i];
        const R q = at(i);
        if (Clicked(q)) {
            if (g_node == i) act = true;
            else g_node = i, Sfx(PM_SFX_MOVE);
        }
        const bool on = g_node == i;
        const Look l = on ? kFocus : Over(q) ? kHover : kPlain;
        Fill(q, e.known ? c::kRaised : c::kWell, 10);
        Slab(q, l, 10);
        if (!on) Stroke(q, e.known ? Fade(c::kGold, 0.55f) : e.next ? c::kText3 : c::kLine, 1.5f, 10);
        Icon(kIcoS, d.revealed ? KindIcon(d.kind) : ic::kLock, q.x + 22, q.cy(), on ? c::kInk : e.known ? c::kGold : c::kText3);
        Text(kLabel, q.x + 42, q.cy(), InkOf(l, e.known || e.next), d.revealed ? d.name : _("Unknown"), kL, q.w - 50);
    }

    // the one under the focus
    Panel(foot);
    const PmEtherDef& d = st.ether[g_node];
    const PmEtherEntry& e = ch->e[g_node];
    R f = foot.in(36, 26);
    R side = f.right(420, 40);
    Text(kHead, f.x, f.y + 14, c::kText, d.revealed ? d.name : _("Undiscovered Ether"));
    if (d.revealed) Describe(kBody, f.x, f.y + 44, f.w, c::kText2, d.desc, 3);
    else Text(kBody, f.x, f.y + 58, c::kText3, _("Evolve the previous Ether to reveal this one."));
    auto fact = [&](const char* n, int v, const char* unit) {
        const R q = side.top(38);
        Text(kLabel, q.x, q.cy(), c::kText2, n);
        Num(kNum, q.r(), q.cy(), c::kText, v, unit);
    };
    if (d.revealed) {
        fact(_("EP cost"), d.ep, "");
        fact(_("Weight"), d.wt, "");
    }
    if (e.known) {
        const PmEtherDef& own = d;
        if (own.transfer_pts && own.owner == ch->id) {
            fact(_("Transfer cost"), own.transfer_pts, _("E.Pts"));
            Hint(kOk, _("Transfer"));
            if (act) {
                if (e.why_transfer == PM_ETHER_WHY_OK) Teach(ch, g_node);
                else Toast(e.why_transfer == PM_ETHER_WHY_PTS ? _("Not enough E.Pts.") : e.why_transfer == PM_ETHER_WHY_ALONE ? _("There is no one to transfer it to.")
                           : _("Everyone already knows this Ether."), true);
            }
        } else if (act) {
            Toast(own.owner != ch->id ? _("Only its original owner can transfer it.") : _("This Ether can't be transferred."), true);
        }
    } else {
        const int price = d.parent ? st.ether[d.parent].evolve_pts : 0;
        if (price) fact(_("Evolve cost"), price, _("E.Pts"));
        if (e.next) Hint(kOk, _("Evolve"));
        if (act) {
            if (!e.next) Toast(_("Evolve the previous Ether first."), true);
            else if (price > ch->pts) Toast(_("Not enough E.Pts."), true);
            else Learn(ch, g_node);
        }
    }
}

}  // namespace

void PageEther(const R& body) {
    R b = body;
    if (Entered()) g_target = -1;
    if (g_target < 0) {
        if (MemberColumn(b.left(196, 24))) g_list = List();
    } else {
        const R col = b.left(196, 24);
        ui.block = true;       // casting: the column only shows whose
        MemberColumn(col);
        ui.block = false;
    }
    const PmEtherChar* ch = Char(g_member);
    if (!ch->usable) { Panel(b); Empty(b, ic::kSparkle, _("This character can't use Ether.")); return; }
    R top = b.top(48, 14);
    static const char* const kViews[] = {N_("Ether list"), N_("Ether tree")};
    if (g_target < 0) Views(top, kViews, 2, &g_view);
    else Tabs(top, kViews, 2, &g_view, kLabel, 18);
    Strip(b.top(76, 18), ch);
    if (g_view == 0) Known(b, ch);
    else g_target = -1, Tree(b, ch);
    Hint(kNextSub, _("Next character"));
}

}  // namespace pcui
