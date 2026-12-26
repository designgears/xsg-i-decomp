/* The native PC UI: Items.  The inventory by kind on the left; on the right what the thing is, who can use it,
 * and for a consumable the party to use it on, with what it will do shown on the bars beforehand. */
#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace pcui {
namespace {

List g_list[PM_TABS];
List g_seg;
int g_tab;
int g_target = -1;          // the party row that has the focus: a consumable is about to be used
bool g_segments;            // the Segment File is open

const char* const kTab[PM_TABS] = {N_("Items"), N_("Key items"), N_("Weapons"), N_("Accessories"), N_("Ammo"), N_("A.G.W.S. weapons"), N_("A.G.W.S. parts"),
                                   N_("A.G.W.S. ammo")};

struct Fact { const char* name; int v; const char* suffix; };

std::vector<Fact> Facts(const PmItem& it) {
    std::vector<Fact> f;
    // (the stat words follow the disc's: link.h StatWord)
    auto add = [&](const char* n, int v, const char* s = "") { if (v) f.push_back({StatWord(n), v, s}); };
    add(N_("Attack"), it.attack);
    add(N_("Defense"), it.defense);
    add(N_("Ether defense"), it.ether_defense);
    add(N_("Strength"), it.adds.str);
    add(N_("Vitality"), it.adds.vit);
    add(N_("Ether attack"), it.adds.eatk);
    add(N_("Ether defense"), it.adds.edef);
    add(N_("Dexterity"), it.adds.dex);
    add(N_("Evasion"), it.adds.eva);
    add(N_("Agility"), it.adds.agl);
    add(N_("Max HP"), it.adds.hp_pct, "%");
    add(N_("Max EP"), it.adds.ep_pct, "%");
    if (it.weight)   // TR: Load: how heavy an item is, of what a character or an A.G.W.S. can carry (not loading a game)
        f.push_back({StatWord(NC_("weight", "Load"), "weight"), it.weight, ""});
    add(N_("WAGL"), it.wagl);
    return f;
}

void Segments(const R& body) {
    const PmItems& st = S().items;
    R b = body;
    R left = b.left(b.w * 0.46f, 24);
    int found = 0, open = 0;
    for (const PmSegment& s : st.segment) found += s.address != 0, open += s.opened != 0;
    Panel(left);
    R in = left.in(20, 16);
    Heading(in.x + 4, in.y + 16, _("Segment File"));
    char sum[64];
    // TR: the first %d: the segment addresses found, the second: all of them, the third: the opened ones
    TF(sum, sizeof sum, "%d of %d found, %d opened", found, PM_ITEMS_SEGMENTS, open);
    Text(kLabel, in.r() - 4, in.y + 16, c::kText2, sum, kRt);
    in.top(40);
    ListRun(g_seg, in, 46, PM_ITEMS_SEGMENTS, true, [&](int i, const R& r, Look l) {
        const PmSegment& s = st.segment[i];
        Slab(r.in(0, 2), l);
        char n[96];
        TF(n, sizeof n, "Segment Address %d", i + 1);
        Text(kRow, r.x + 18, r.cy(), InkOf(l, s.address != 0), s.address ? n : _("Not found yet"));
        const char* state = s.opened ? _("Opened") : s.address && s.decoder ? _("Decoder found") : s.decoder ? _("Decoder only") : "";
        Text(kLabel, r.r() - 22, r.cy(), Ink2Of(l, true), state, kRt);
    });
    Panel(b);
    R d = b.in(36, 32);
    const PmSegment& s = st.segment[g_seg.sel];
    char n[96];
    TF(n, sizeof n, "Segment Address %d", g_seg.sel + 1);
    Text(kHead, d.x, d.y + 16, c::kText, n);
    d.top(62);
    auto row = [&](const char* icon, const char* label, const char* value, bool have) {
        Icon(kIcoS, icon, d.x + 13, d.y + 14, have ? c::kGold : c::kText3);
        Text(kLabel, d.x + 42, d.y + 14, c::kText3, label);
        const float h = Para(kRow, d.x + 42, d.y + 30, d.w - 42, have ? c::kText : c::kText3, value);
        d.top(h + 62);
    };
    row(ic::kMapPin, _("Location"), s.address ? s.location : _("Not found yet."), s.address != 0);
    row(ic::kKey, _("Decoder"), s.decoder ? _("Found.") : _("Not found yet."), s.decoder != 0);
    row(ic::kPackage, _("Contents"), s.opened ? s.item : _("Not opened yet."), s.opened != 0);
    if (s.opened && s.item_desc[0]) Para(kBody, d.x + 42, d.y - 24, d.w - 42, c::kText2, s.item_desc);
    Hint(kBack, _("Back"));
    if (Back()) g_segments = false;
}

/* The party (or the A.G.W.S.) as targets of `it`, with what it would do to them. */
void Targets(const R& r0, const PmItem& it) {
    const PmItems& st = S().items;
    const bool agws = it.use == PM_USE_AGWS, all = it.use == PM_USE_ALL;
    const int n = agws ? st.agws_count : st.party_count;
    R r = r0;
    Heading(r.x, r.y + 12, all ? _("Affects everyone") : _("Use on"), r.w);
    r.top(34);
    if (!n) return;
    const PmReply* pv = nullptr;
    if (g_target >= 0) {   // asked of the game itself
        g_target = std::min(g_target, n - 1);
        Cmd k{PM_ITEMS_PREVIEW};
        k.arg[0] = it.packed;
        k.arg[1] = agws ? st.agws[g_target].id : st.party[g_target].id;
        pv = Ask(k);
        if (pv && pv->code != PM_OK) pv = nullptr;
    }
    Target t[PM_ITEMS_PARTY];
    for (int i = 0; i < n; ++i) {
        t[i].can = (it.targets >> i) & 1;
        if (agws) t[i].id = st.agws[i].id, t[i].name = st.agws[i].name, t[i].hp = st.agws[i].hp, t[i].hp_max = st.agws[i].hp_max;
        else {
            const PmItemMember& m = st.party[i];
            t[i].id = m.id, t[i].name = m.name, t[i].hp = m.hp, t[i].hp_max = m.hp_max, t[i].ep = m.ep, t[i].ep_max = m.ep_max;
        }
        for (int k = 0; pv && k < pv->val[0] && k < 6; ++k)
            if (pv->val[3 + 3 * k] == t[i].id) t[i].hp_after = float(pv->val[4 + 3 * k]), t[i].ep_after = agws ? -1 : float(pv->val[5 + 3 * k]);
    }
    if (pv && pv->val[21] != pv->val[22]) {   // points or a skill level
        char b[96];
        std::snprintf(b, sizeof b, "%d  \xe2\x86\x92  %d", pv->val[21], pv->val[22]);
        Text(kNum, r.r(), r0.y + 12, c::kUp, b, kRt);
    }
    const int act = TargetGrid(r, t, n, &g_target, all, agws, (it.flags & PM_ITEM_NOW) != 0);
    if (act >= 0) {
        Cmd k{PM_ITEMS_USE};
        k.arg[0] = it.packed;
        k.arg[1] = t[act].id;
        const std::string name = it.name;
        Send(k, [name](const PmReply& a) {
            if (a.code != PM_OK) return;
            Sfx(PM_SFX_OK);
            if (!a.val[2]) Toast(TS("%s had no effect.", name.c_str()).c_str(), false);
            if (!a.val[1]) g_target = -1;       // that was the last one
        });
    }
}

void Detail(const R& r, const PmItem& it) {
    Panel(r);
    R in = r.in(36, 30);
    Fill({in.x, in.y, 60, 60}, c::kWell, 10);
    Icon(kIcoM, ItemIcon(it), in.x + 30, in.y + 30, c::kGold);
    Text(kHead, in.x + 80, in.y + 17, c::kText, it.name, kL, in.w - 80);
    char own[96];
    TF(own, sizeof own, "Owned: %d", it.count);
    float x = in.x + 80 + Text(kLabel, in.x + 80, in.y + 50, c::kText2, own);
    if (it.sell) {
        const std::string s = TS("Sell price: %s G", Group(it.sell).c_str());
        Text(kLabel, x + 24, in.y + 50, c::kText3, s.c_str());
    }
    in.top(84);
    in.top(Describe(kBody, in.x, in.y, in.w, c::kText, it.desc) + 20);

    const std::vector<Fact> f = Facts(it);
    if (!f.empty()) {
        const float cw = (in.w - 24) / 2;
        for (size_t i = 0; i < f.size(); ++i) {
            const R q{in.x + float(i % 2) * (cw + 24), in.y + float(i / 2) * 40, cw, 40};
            Text(kLabel, q.x, q.cy(), c::kText2, f[i].name);
            char v[24];
            std::snprintf(v, sizeof v, "%s%d%s", f[i].v > 0 && PM_CAT_OF(it.packed) == PM_CAT_ACC ? "+" : "", f[i].v, f[i].suffix);
            Text(kNum, q.r(), q.cy(), c::kText, v, kRt);
            Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
        }
        in.top(float((f.size() + 1) / 2) * 40 + 24);
    }
    if (it.chars) {
        Heading(in.x, in.y + 12, PM_CAT_OF(it.packed) == PM_CAT_AMMO ? _("Ammo for") : _("Can be equipped by"), in.w);
        FaceRow(in.x, in.y + 66, 64, it.chars, 0);
        in.top(120);
    }
    if (it.agws) {
        const PmAgws& a = S().agws;
        std::string who;
        for (int i = 0; i < PM_AGWS; ++i)
            if (((it.agws >> i) & 1) && a.unit[i].owned) who += (who.empty() ? "" : xsg_lang_sep()) + std::string(a.unit[i].name);
        Heading(in.x, in.y + 12, _("Compatible A.G.W.S."), in.w);
        Para(kRow, in.x, in.y + 34, in.w, who.empty() ? c::kText3 : c::kText, who.empty() ? _("None of your A.G.W.S.") : who.c_str());
        in.top(90);
    }
    if (it.use != PM_USE_NONE) Targets(in, it);
    else if (it.flags & PM_ITEM_BATTLE_ONLY) {
        Icon(kIcoS, ic::kInfo, in.x + 13, in.y + 14, c::kText3);
        Text(kLabel, in.x + 38, in.y + 14, c::kText3, _("Can only be used in battle."));
    }
    if (it.why && !(it.flags & PM_ITEM_NOW)) {
        const float y = r.b() - 40;
        Icon(kIcoS, ic::kWarning, r.x + 49, y, c::kWarn);
        Text(kLabel, r.x + 74, y, c::kWarn, S().items.why_text[it.why], kL, r.w - 110);
    }
}

}  // namespace

void PageItems(const R& body) {
    const PmItems& st = S().items;
    if (Entered()) g_target = -1, g_segments = false;
    if (g_segments) { Segments(body); return; }

    R b = body;
    R tabs = b.top(48, 20);
    uint32_t dim = 0;
    for (int i = 0; i < PM_TABS; ++i) if (!st.tab_count[i]) dim |= 1u << i;
    if (g_target < 0) {
        const int was = g_tab;
        if (Hit(kPrevSub)) g_tab = (g_tab + PM_TABS - 1) % PM_TABS;
        if (Hit(kNextSub)) g_tab = (g_tab + 1) % PM_TABS;
        if (was != g_tab) Sfx(PM_SFX_MOVE);
    }
    float x = tabs.x + Prompt(kPrevSub, tabs.x, tabs.cy(), 24) + 8;
    if (Tabs({x, tabs.y, tabs.w, tabs.h}, kTab, PM_TABS, &g_tab, kLabel, 17, dim)) g_target = -1;
    x = TabsEnd();
    Prompt(kNextSub, x + 4, tabs.cy(), 24);

    R left = b.left(std::floor(b.w * 0.42f), 24);
    const int n = st.tab_count[g_tab];
    const PmItem* items = st.item + st.tab_first[g_tab];
    Panel(left);
    if (!n) {
        Empty(left, CatIcon(PM_PACK(g_tab == PM_TAB_KEY ? PM_CAT_KEY : g_tab == PM_TAB_ITEMS ? PM_CAT_ITEM : PM_CAT_WEAPON, 1)),
              st.equipment_stolen && g_tab > PM_TAB_KEY ? _("Your equipment has been taken away.") : _("No items."));
        Panel(b);
        return;
    }
    // the order the player chose for this tab (it is kept in the save)
    static std::vector<int> order;
    order.resize(size_t(n));
    for (int i = 0; i < n; ++i) order[size_t(i)] = i;
    const int sort = st.sort[g_tab];
    if (sort == PM_SORT_COUNT) std::stable_sort(order.begin(), order.end(), [&](int p, int q) { return items[p].count > items[q].count; });
    if (sort == PM_SORT_NAME) std::stable_sort(order.begin(), order.end(), [&](int p, int q) { return std::strcmp(items[p].name, items[q].name) < 0; });

    List& l = g_list[g_tab];
    const int act = ListRun(l, left.in(12, 12), 52, n, g_target < 0, [&](int i, const R& r, Look look) {
        const PmItem& it = items[order[size_t(i)]];
        const bool on = g_tab > PM_TAB_KEY || (it.flags & PM_ITEM_NOW) || !(it.flags & PM_ITEM_MENU);
        const bool usable = g_tab > PM_TAB_KEY || (it.flags & PM_ITEM_NOW);
        const R q = r.in(0, 2);
        Slab(q, look);
        Icon(kIcoS, ItemIcon(it), q.x + 30, q.cy(), look == kFocus ? c::kInk : usable ? c::kGold : c::kText3);
        Text(kRow, q.x + 60, q.cy(), look == kFocus ? InkOf(look, usable) : on && usable ? InkOf(look) : c::kText2, it.name, kL, q.w - 150);
        Num(kNum, q.r() - 24, q.cy(), Ink2Of(look), it.count);
    });
    if (l.clicked) g_target = -1;
    const PmItem& it = items[order[size_t(l.sel)]];
    // equipment: who can put it on now, and where the page for that is
    std::vector<int> wearers;
    if (g_tab > PM_TAB_KEY && it.chars)
        for (int i = 0; i < S().chars.n_item; ++i)
            if (S().chars.item[i].id == it.packed)
                for (int m = 1; m < PM_CHARS; ++m) if (S().chars.item[i].can[m]) wearers.push_back(m);
    bool machine = false;       // an A.G.W.S. of the party's takes it
    for (int i = 0; i < PM_AGWS; ++i) machine |= ((it.agws >> i) & 1) && S().agws.unit[i].owned;
    if (act >= 0 && g_target < 0 && g_tab > PM_TAB_KEY) {
        if (machine) GoPage(kPgAgws);
        else if (it.agws) Toast(_("None of your A.G.W.S. can use this."), true);
        else if (wearers.empty()) Toast(_("No one can equip this right now."), true);
        else if (wearers.size() == 1) EquipWith(wearers[0], it.packed);
        else {
            std::vector<std::string> names;
            for (int m : wearers) names.push_back(Member(m)->name);
            int first = 0;
            for (size_t i = 0; i < wearers.size(); ++i) if (wearers[i] == g_member) first = int(i);
            AskChoice(TS("Equip %s on", it.name), names, [wearers, id = it.packed](int i) { EquipWith(wearers[size_t(i)], id); }, first);
            Sfx(PM_SFX_OK);
        }
    } else if (act >= 0 && g_target < 0) {
        if (PM_CAT_OF(it.packed) == PM_CAT_KEY && (it.flags & PM_ITEM_MENU)) {
            Cmd k{PM_ITEMS_USE_KEY};
            k.arg[0] = it.packed;
            if (it.flags & PM_ITEM_MINIGAME) AskYes(it.name, _("Leave the menu and start playing?"), C_("verb", "Play"), [k] { Send(k); });
            else Send(k, [](const PmReply& r) { if (r.code == PM_OK && r.val[0] == PM_KEY_SEGMENT) g_segments = true, Sfx(PM_SFX_OK); });
        } else if (it.use != PM_USE_NONE && (it.flags & PM_ITEM_NOW)) {
            g_target = 0;
            for (int i = 0; i < PM_ITEMS_PARTY; ++i) if ((it.targets >> i) & 1) { g_target = i; break; }
            Eat();
            Sfx(PM_SFX_OK);
        } else if (it.why) Toast(st.why_text[it.why], true);
        else Toast(it.flags & PM_ITEM_BATTLE_ONLY ? _("This item can only be used in battle.") : _("This item can't be used."), true);
    }
    Detail(b, it);
    if (g_target >= 0) {
        Hint(kOk, C_("verb", "Use"));
        Hint(kBack, _("Back"));
        if (Back()) g_target = -1;
        return;
    }
    if ((it.flags & PM_ITEM_NOW) || PM_CAT_OF(it.packed) == PM_CAT_KEY) Hint(kOk, PM_CAT_OF(it.packed) == PM_CAT_KEY ? C_("verb", "Open") : C_("verb", "Use"));
    if (g_tab > PM_TAB_KEY && (machine || !wearers.empty())) Hint(kOk, machine ? _("Equip on A.G.W.S.") : C_("verb", "Equip"));
    if (g_tab == PM_TAB_ITEMS && AnybodyHurt()) {
        Hint(kAlt2, _("Heal party"));
        if (Hit(kAlt2)) HealParty();
    }
    static const char* const kSort[PM_SORTS] = {N_("Sort by: Type"), N_("Sort by: Quantity"), N_("Sort by: Name")};
    Hint(kAlt, _(kSort[std::clamp(sort, 0, PM_SORTS - 1)]));
    if (Hit(kAlt)) {
        Cmd k{PM_ITEMS_SET_SORT};
        k.arg[0] = g_tab;
        k.arg[1] = (sort + 1) % PM_SORTS;
        Send(k);
        Sfx(PM_SFX_MOVE);
    }
}

}  // namespace pcui
