/* The native PC UI: a shop.  Buy, Sell and, where there is one, the counter that tunes A.G.W.S.: a list by kind, and
 * beside it what the thing under the focus is; of equipment, what it would change for everybody who can use it, so
 * that it can be bought and put on in one go. */
#include "aloud.h"
#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace pcui {
namespace {

enum Mode { kBuy, kSell, kTune, kModes };
enum { kFrames, kEngines, kRepairs, kWork };    // the tuning counter's kinds

int g_mode;
int g_kind[kModes];         // PM_SHOP_ITEMS.., at the tuning counter kFrames..
List g_list[kModes][PM_SHOP_TABS];
int g_who;                  // the card that has the focus; -1: it is on the list
int g_slot;                 // the slot looked at on that card; -1: the one the game picks
std::string g_then;         // what would be left after the thing under the focus, shown beside the money

const char* const kKindName[PM_SHOP_TABS] = {N_("Items"), N_("Weapons"), N_("Accessories"), N_("Ammo"), N_("A.G.W.S. weapons"), N_("A.G.W.S. accessories"),
                                             N_("A.G.W.S. ammo"), N_("A.G.W.S."), N_("Cards")};
const char* const kAgwsStat[PM_SHOP_AGWS_STATS] = {N_("Frame HP"), N_("Attack"), N_("Armor"), N_("Ether armor"), N_("Agility"), N_("Weapon agility")};

const char* WareIcon(int look, int packed) { return PM_CAT_OF(packed) == PM_CAT_KEY ? ic::kCards : LookIcon(look, packed); }     // key items here: card packs
std::string Cost(int v) { return Group(v) + " G"; }
/* A row's figures as they are read aloud: with what they are ("12 owned"), where they stand, so in their place in the line */
void SayOwned(float x, float y, int n) { AloudText({x - 1, y - 4, 1, 8}, TS("%s owned", Group(n).c_str()).c_str()); }
void SayCost(float x, float y, int v) { AloudText({x - 1, y - 4, 1, 8}, Cost(v).c_str()); }
std::string Bill(int price, int left) { return TS("Price: %s\nRemaining: %s", Cost(price).c_str(), Cost(left).c_str()); }

/* The entries of one kind: both lists are sorted by it. */
template <class T>
const T* Of(const T* v, int n, int kind, int* count) {
    int a = 0;
    while (a < n && v[a].tab != kind) ++a;
    int b = a;
    while (b < n && v[b].tab == kind) ++b;
    *count = b - a;
    return v + a;
}

const PmAgwsUnit& Machine(int id) { return S().agws.unit[std::clamp(id - 17, 0, PM_AGWS - 1)]; }

/* A person's head or a machine, cropped to the rectangle */
void Shot(int who, const R& r, float dim = 0) {
    if (who < 17) { Face(who, r, 0, dim); return; }
    const Picture p = AgwsPicture(who);
    if (!p.tex) { Icon(kIcoM, ic::kRobot, r.cx(), r.cy(), c::kText3); return; }
    const float part = (r.w / r.h) / (63.0f / 48);
    const ImVec2 a{part < 1 ? (1 - part) / 2 : 0, part > 1 ? (1 - 1 / part) / 2 : 0};
    const int g = int(255 * (1 - dim));
    Image(p.tex, r, a, {1 - a.x, 1 - a.y}, IM_COL32(g, g, g, 255));
}

/* ------------------------------------------------------------- the frame */
int Modes() { return S().shop.can_tune ? 3 : 2; }

void Top(const R& r) {
    static const char* const kName[kModes] = {N_("Buy"), N_("Sell"), N_("Tune")};
    const PmShop& st = S().shop;
    const int n = Modes(), was = g_mode;
    if (Hit(kPrev)) g_mode = (g_mode + n - 1) % n;
    if (Hit(kNext)) g_mode = (g_mode + 1) % n;
    // as the main menu's own tabs (pcui.cpp Header)
    float x = r.x + Text(kTitle, r.x, r.cy(), c::kText, st.name) + 48;
    x += Prompt(kPrev, x, r.cy(), 27) + 10;
    float ux = x, uw = 0;
    for (int i = 0; i < n; ++i) {
        const float w = TextW(kHead, _(kName[i]));
        const R q{x, r.y, w + 52, r.h + 7};
        const bool on = i == g_mode;
        if (Over(q) && !on) Fill(q, IM_COL32(255, 255, 255, 16));
        Text(kHead, q.cx(), r.cy(), on ? c::kGold : Over(q) ? c::kText : c::kText2, _(kName[i]), kC);
        if (on) ux = q.x + 26, uw = w;
        if (Clicked(q)) g_mode = i;
        x += q.w;
    }
    Prompt(kNext, x + 10, r.cy(), 27);
    ux = Ease(Key("shop x"), ux, 26), uw = Ease(Key("shop w"), uw, 26);
    GradV({ux - 10, r.y, uw + 20, r.h + 7}, Fade(c::kGold, 0), Fade(c::kGold, 0.13f));
    Fill({ux, r.b() + 3, uw, 4}, c::kGold);
    if (was != g_mode) Sfx(PM_SFX_MOVE), g_who = -1;
    if (Entered()) AloudPage(TS("%s, %s", st.name, Cost(st.money).c_str()));   // TR: a shop as it opens: its name, the money
    if (Entered() || was != g_mode) AloudPage(_(kName[g_mode]));
    Line(r.x, r.b() + 7, r.r(), r.b() + 7, c::kLine);
}
void Purse(const R& r) {
    const int money = S().shop.money;
    const int shown = money > 16000000 ? money : int(std::lround(Ease(Key("purse"), float(money), 9)));      // it runs to what there is now
    Num(kTitle, r.r(), r.cy(), c::kGold, shown, "G");
    if (!g_then.empty()) Text(kLabel, r.r() - TextW(kTitle, Group(money).c_str()) - 66, r.cy() + 8, c::kText2, g_then.c_str(), kRt);
}
void Left(int price) { g_then = price <= S().shop.money ? TS("After purchase: %s", Cost(S().shop.money - price).c_str()) : ""; }

/* The row of kinds: only those there is something of.  *cur ends on one of them. */
void Kinds(const R& r, const char* const* names, int all, uint32_t have, int* cur) {
    const char* shown[PM_SHOP_TABS];
    int of[PM_SHOP_TABS], n = 0, at = -1;
    float sum = 0;
    for (int i = 0; i < all; ++i) {
        if (!((have >> i) & 1)) continue;
        if (i == *cur) at = n;
        shown[n] = _(names[i]), of[n++] = i;
        sum += TextW(kLabel, _(names[i]));
    }
    if (!n) return;
    if (at < 0) at = 0;     // the last of its kind is gone
    const int was = at;
    if (Hit(kPrevSub)) at = (at + n - 1) % n;
    if (Hit(kNextSub)) at = (at + 1) % n;
    if (at != was) Sfx(PM_SFX_MOVE);
    float x = r.x;
    if (n > 1) x += Prompt(kPrevSub, x, r.cy(), 24) + 8;
    const float pad = std::clamp((r.w - 100 - sum) / float(n) * 0.5f - 2, 6.0f, 19.0f);
    Tabs({x, r.y, r.w, r.h}, shown, n, &at, kLabel, pad);
    if (n > 1) Prompt(kNextSub, TabsEnd() + 4, r.cy(), 24);
    if (at != was) g_who = -1;
    *cur = of[at];
}

/* A ware's row: as tall as its name at [display] text_size needs (Name) */
float RowH() {
    constexpr float kRowH = 52;
    return std::max(kRowH, std::round(kRowH + LineH(kRow) * (ReadK() - 1)));
}
/* What the scrollbar leaves of a list's width */
R Beside(R r, const R& area, int n) { if (float(n) * RowH() > area.h + 1) r.w -= 16; return r; }
template <class F>
int Rows(List& l, const R& area, int n, bool focus, F draw) {
    return ListRun(l, area, RowH(), n, focus, [&](int i, const R& r, Look look) { draw(i, r.in(0, 2), look); });
}
/* A ware's name in its row, at [display] text_size: what is read in a shop follows it, the figures beside it keep their columns */
void Name(float x, float mid, ImU32 col, const char* s, float maxw) {
    const TextScale big(ReadK());
    Text(kRow, x, mid, col, s, kL, maxw);
}

/* A list's columns, from the right: price, (wide) the price without the discount, how many are in the bag. */
struct Columns { float price, base, count, name; };
Columns Cols(const R& q, bool base) {
    const float p = q.r() - 24;
    const bool wide = base && q.w > 640;
    return {p, wide ? p - 112 : 0, p - (wide ? 224 : 118), q.w - 60 - (wide ? 290 : 184) - 34};
}

void Struck(float right, float mid, ImU32 col, int v) {
    const float w = Text(kLabel, right, mid, col, Group(v).c_str(), kRt);
    Line(right - w - 3, mid, right + 3, mid, col, 2);
}

/* A thing's icon, name and price, a line under the name, and its description.  They are cut off `in`. */
void Title(R& in, const char* icon, const char* name, const std::string& sub, int price, bool can, const char* desc, int base = 0, int discount = 0) {
    Fill({in.x, in.y, 60, 60}, c::kWell, 10);
    Icon(kIcoM, icon, in.x + 30, in.y + 30, c::kGold);
    float right = 0;
    if (price >= 0) {
        const std::string p = Group(price);
        Num(kHead, in.r(), in.y + 17, can ? c::kText : c::kDown, price, "G");
        right = TextW(kHead, p.c_str()) + 40;
        if (base > price) {
            char off[96];
            TF(off, sizeof off, "%d%% off", discount);
            const float w = TextW(kMicro, off) + 18;
            Chip(in.r() - w, in.y + 38, off, Fade(c::kUp, 0.22f), c::kUp);
            Struck(in.r() - w - 14, in.y + 51, c::kText3, base);
            right = std::max(right, w + TextW(kLabel, Group(base).c_str()) + 30);
        }
    }
    Text(kHead, in.x + 80, in.y + 17, c::kText, name, kL, in.w - 80 - right);
    Text(kLabel, in.x + 80, in.y + 51, c::kText2, sub.c_str(), kL, in.w - 80 - right);
    in.top(78);
    if (*desc) {               // at [display] text_size, in as many more lines as that needs
        const TextScale big(ReadK());
        in.top(Describe(kBody, in.x, in.y, in.w, c::kText, desc, int(std::ceil(3 * ReadK()))) + 16);
    }
}

std::string InBag(int owned, int worn) {
    std::string s = owned ? TS("Owned: %s", Group(owned).c_str()) : std::string(_("None owned"));
    if (worn) s += TS(", %s equipped", Group(worn).c_str());
    return s;
}

void Warn(const R& panel, const std::string& s) {
    const float y = panel.b() - 38;
    Icon(kIcoS, ic::kWarning, panel.x + 45, y, c::kWarn);
    Text(kLabel, panel.x + 70, y, c::kWarn, s.c_str(), kL, panel.w - 100);
}

void Fact(R& in, const char* name, const std::string& v, ImU32 col = c::kText) {
    const R q = in.top(46);
    Text(kLabel, q.x, q.cy(), c::kText2, name);
    Text(kNum, q.r(), q.cy(), col, v.c_str(), kRt);
    Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
}

/* How the party is, beside what may heal it */
void Condition(R r) {
    const PmItems& st = S().items;
    Target t[PM_ITEMS_PARTY];
    for (int i = 0; i < st.party_count; ++i) {
        const PmItemMember& m = st.party[i];
        t[i].id = m.id, t[i].name = m.name, t[i].hp = m.hp, t[i].hp_max = m.hp_max, t[i].ep = m.ep, t[i].ep_max = m.ep_max;
    }
    r.top(26);
    Heading(r.x, r.y + 12, _("Your party"), r.w);
    r.top(34);
    int none = -1;
    TargetGrid(r, t, st.party_count, &none, false, false, false);
}

/* ------------------------------------------------------------- who can use it */
/* What somebody has where the thing would go; "": nothing */
const char* InSlot(int who, int cat, int slot) {
    slot = std::clamp(slot, 0, 2);
    if (who < 17) {
        const PmCharsEquip& e = Member(who)->slot[cat == PM_CAT_WEAPON ? PM_CHARS_SLOT_WEAPON : cat == PM_CAT_AMMO ? PM_CHARS_SLOT_AMMO : PM_CHARS_SLOT_ACC1 + slot];
        return e.id ? e.name : "";
    }
    const PmAgwsUnit& u = Machine(who);
    if (cat == PM_CAT_ACC) return u.acc[slot].name;
    return cat == PM_CAT_AMMO ? u.slot[slot].ammo_name : u.slot[slot].name;
}

/* Why it cannot be put on, whatever it is; "": it can */
const char* Closed(int who, int cat, int slot) {
    if (S().chars.stolen) return _("Your equipment has been taken away.");
    if (who >= 17) return Machine(who).fixed ? _("This A.G.W.S. can't be customized.") : "";
    const PmCharsMember* m = Member(who);
    const PmCharsEquip& e = m->slot[cat == PM_CAT_WEAPON ? PM_CHARS_SLOT_WEAPON : cat == PM_CAT_AMMO ? PM_CHARS_SLOT_AMMO : PM_CHARS_SLOT_ACC1 + std::clamp(slot, 0, 2)];
    return !m->can_edit ? _("Not in the party right now.") : e.open ? "" : e.note;
}

/* The thing the cards are about */
struct Ware {
    int id = 0;
    const char *name = "", *weapon = "";    // weapon: what the ammo is for
    PmShopUsers users{};
    int better = 0;
};

std::string NoFit(const Ware& w, int who) {
    const int cat = PM_CAT_OF(w.id);
    if (cat == PM_CAT_AMMO) return *w.weapon ? TS("Needs the %s", w.weapon) : std::string(_("No compatible weapon"));
    if (cat == PM_CAT_WEAPON) return _("No free mount, or too heavy");
    return who < 17 ? _("Can't be equipped there") : _("Already equipped");
}

struct Card { int who; const char* name; bool has; const PmReply* pv; };

/* The skill an accessory would bring, and the one that would go with what it replaces (PM_SHOP_PREVIEW's msg) */
struct Skills { std::string gains, loses; };
Skills SkillsOf(const Card& k) {
    if (!k.pv) return {};
    const std::string s = k.pv->msg;
    const size_t nl = s.find('\n');
    if (nl == std::string::npos) return {};
    return {nl ? TS("Gains %s", s.substr(0, nl).c_str()) : "", nl + 1 < s.size() ? TS("Loses %s", s.substr(nl + 1).c_str()) : ""};
}
/* It is where it would go already. */
bool Worn(const Card& k, int packed) {
    return k.has && (k.who < 17 || !k.pv || !k.pv->val[PM_SHOP_PV_FITS] || k.pv->val[PM_SHOP_PV_OLD] == packed);
}

/* The stats that change, one after the other, over at most `lines` lines, then the skills */
void Changes(const R& r, const Card& k, int lines) {
    const int32_t *now = k.pv->val + PM_SHOP_PV_NOW, *with = k.pv->val + PM_SHOP_PV_WITH;
    const int n = k.who < 17 ? int(PM_SHOP_CHAR_STATS) : int(PM_SHOP_A_WAGL);      // WAGL does nothing in battle
    const Skills sk = SkillsOf(k);
    float x[PM_SHOP_CHAR_STATS + 2], w[PM_SHOP_CHAR_STATS + 2], at = 0;
    int line[PM_SHOP_CHAR_STATS + 2] = {}, i_of[PM_SHOP_CHAR_STATS + 2], m = 0, used = 0;
    for (int i = 0; i < n; ++i) {
        if (with[i] == now[i]) continue;
        const char* name = k.who < 17 ? S().chars.stat_short[i] : S().shop.agws_stat[i];
        w[m] = TextW(kLabel, name) + TextW(kNum, Group(now[i]).c_str()) + TextW(kNum, Group(with[i]).c_str()) + 58;
        if (at > 0 && at + w[m] > r.w) ++used, at = 0;
        if (used >= lines) break;
        x[m] = at, line[m] = used, i_of[m++] = i;
        at += w[m - 1] + 14;
    }
    for (int s = 0; s < 2; ++s) {
        const std::string& t = s ? sk.loses : sk.gains;
        if (t.empty()) continue;
        const float tw = TextW(kLabel, t.c_str());
        if (at > 0 && at + tw > r.w) ++used, at = 0;
        x[m] = at, line[m] = used, i_of[m++] = -1 - s;
        at += tw + 24;
    }
    if (!m) { Text(kLabel, r.x, r.cy(), c::kText3, _("No stat changes.")); return; }
    const int rows = line[m - 1] + 1;
    for (int j = 0; j < m; ++j) {
        const int i = i_of[j];
        const float y = r.cy() + (float(line[j]) - float(rows - 1) * 0.5f) * 36;
        float px = r.x + x[j];
        if (i < 0) { Text(kLabel, px, y, i == -1 ? c::kUp : c::kDown, (i == -1 ? sk.gains : sk.loses).c_str(), kL, r.w - x[j]); continue; }
        px += Text(kLabel, px, y, c::kText3, k.who < 17 ? S().chars.stat_short[i] : S().shop.agws_stat[i]) + 9;
        AloudText({px, y - 4, 1, 8}, AloudChange(now[i], with[i]).c_str());
        const AloudHush figures;
        px += Text(kNum, px, y, c::kText2, Group(now[i]).c_str()) + 5;
        Icon(kIcoS, ic::kArrowRight, px + 13, y, c::kText3);
        Text(kNum, px + 31, y, with[i] > now[i] ? c::kUp : c::kDown, Group(with[i]).c_str());
    }
}

/* Everybody who can use a thing, as cards with what it would change; the others in a line under them.  Returns the
   card activated (its index, by the way in `out`), or -1. */
int Cards(R r, const Ware& w, Card* out) {
    const PmShop& st = S().shop;
    const int cat = PM_CAT_OF(w.id), all = w.users.agws ? st.units : st.chars;
    const bool slots = w.users.agws || cat == PM_CAT_ACC;
    int others[PM_SHOP_CREW], n = 0, no = 0;
    for (int i = 0; i < all; ++i) {
        const int id = w.users.agws ? st.unit[i].id : st.chr[i].id, bit = w.users.agws ? 1 << (id - 17) : 1 << id;
        if (w.users.can & bit) out[n++] = {id, w.users.agws ? st.unit[i].name : st.chr[i].name, (w.users.has & bit) != 0, nullptr};
        else others[no++] = id;
    }
    if (!n) {
        g_who = -1;
        Empty(r, w.users.agws ? ic::kRobot : ic::kUsers,
              !w.users.agws ? _("No one in the party can use this.") : all ? _("None of your A.G.W.S. can use this.") : _("The party has no A.G.W.S. yet."));
        return -1;
    }
    if (g_who >= 0) {
        const int was = g_who = std::min(g_who, n - 1);
        if (Hit(kUp)) g_who = (g_who + n - 1) % n;
        if (Hit(kDown)) g_who = (g_who + 1) % n;
        if (g_who != was) g_slot = -1, Sfx(PM_SFX_MOVE);
    }
    Heading(r.x, r.y + 12, _("Stat changes"), r.w);
    r.top(34);
    if (no) {
        const R q = r.bottom(46, 12);
        const float tw = Text(kLabel, q.x, q.cy(), c::kText3, _("Can't use it")) + 16;
        for (int i = 0; i < no; ++i) Shot(others[i], {q.x + tw + float(i) * (w.users.agws ? 64.0f : 52.0f), q.y, w.users.agws ? 58.0f : 46.0f, q.h}, 0.55f);
    }
    // one or two get tall cards with all their stats, as long as the lines have room
    const float gap = 10, most = (r.h - gap * float(n - 1)) / float(n), aspect = w.users.agws ? 1.25f : 0.72f;
    const int stats = w.users.agws ? int(PM_SHOP_A_WAGL) : int(PM_SHOP_CHAR_STATS);
    float h = std::min(most, n == 1 ? 380.0f : 330.0f);
    const float wide = r.w - std::min(h * aspect, r.w * 0.34f) - 44;
    const int cols = wide > 620 && !w.users.agws ? 2 : 1, down = (stats + cols - 1) / cols;
    if (cols == 2) h = std::min(h, 330.0f);
    const float over = (h - 100) / float(down) >= 30 ? 90 : 58;     // name and status on two lines, or on one
    const bool tall = n <= 2 && (h - over - 10) / float(down) >= 28;
    if (!tall) h = std::min(most, 118.0f);
    int act = g_who >= 0 && Hit(kOk) ? g_who : -1;
    for (int i = 0; i < n; ++i) {
        Card& k = out[i];
        const R q{r.x, r.y + float(i) * (h + gap), r.w, h};
        if (Clicked(q)) {
            if (g_who == i) act = i;
            else g_who = i, g_slot = -1, Sfx(PM_SFX_MOVE);
        }
        const bool on = g_who == i;
        Cmd a{PM_SHOP_PREVIEW};
        a.arg[0] = w.id, a.arg[1] = k.who, a.arg[2] = on ? g_slot : -1;
        k.pv = Ask(a);
        if (on && slots && Hit(kAlt2) && k.pv) {
            g_slot = (k.pv->val[PM_SHOP_PV_SLOT] + 1) % 3;
            Sfx(PM_SFX_MOVE);
        }
        Fill(q, on || Over(q) ? c::kRaised : Fade(c::kRaised, 0.6f), 12);
        const float fw = std::min(h * (w.users.agws || tall ? aspect : 0.92f), q.w * 0.34f);
        Shot(k.who, {q.x, q.y, fw, q.h}, 0);
        const float x = q.x + fw + (tall ? 26 : 18), room = q.r() - x - 18;
        const bool fits = k.pv && k.pv->val[PM_SHOP_PV_FITS];
        std::string is;
        const char* shut = Closed(k.who, cat, k.pv ? k.pv->val[PM_SHOP_PV_SLOT] : 0);
        const bool worn = Worn(k, w.id);
        if (worn && !(on && g_slot >= 0)) is = _("Equipped");
        else if (*shut) is = shut;
        else if (k.pv && !fits) is = NoFit(w, k.who);
        else if (k.pv) {
            const char* old = InSlot(k.who, cat, k.pv->val[PM_SHOP_PV_SLOT]);
            // has: an A.G.W.S. that already wears one and is offered another for a second slot ("Owned" read as the unit)
            is = *old ? (k.has ? TS("Has one, replaces %s", old) : TS("Replaces %s", old)) : k.has ? std::string(_("Has one, empty slot")) : std::string(_("Empty slot"));
        }
        const bool plain = worn || !fits;
        auto status = [&](float sx, float y, float room_) {
            const float end = sx + room_;
            if (worn) Icon(kIcoS, ic::kCheck, sx + 11, y, c::kGold), sx += 28;
            return sx + Text(kLabel, sx, y, worn ? c::kGold : c::kText2, is.c_str(), kL, end - sx);
        };
        if (tall) {
            Text(kHead, x, q.y + 32, c::kText, k.name, kL, room);
            const bool two = over > 60;
            const float y = q.y + (two ? 67.0f : 34.0f), from = two ? x : x + TextW(kHead, k.name) + 20;
            float sx = status(from, y, x + room - from) + 16;
            if (!plain) {
                const Skills sk = SkillsOf(k);
                if (!sk.gains.empty()) sx += Text(kLabel, sx, y, c::kUp, sk.gains.c_str(), kL, x + room - sx) + 16;
                if (!sk.loses.empty()) Text(kLabel, sx, y, c::kDown, sk.loses.c_str(), kL, x + room - sx);
            }
            R rows{x - 14, q.y + over, room + 14, q.h - over - 10};
            const float cw = (rows.w - 20 * float(cols - 1)) / float(cols), ch = std::min(rows.h / float(down), 42.0f);
            // the stats only as large ([display] text_size) as a row keeps them off its lines: capitals 17.5 units at size 1, 12 free
            const TextRoom fit(std::max(1.0f, (ch - 12) / 17.5f));
            for (int s = 0; k.pv && s < stats; ++s) {
                const R e{rows.x + float(s / down) * (cw + 20), rows.y + float(s % down) * ch, cw, ch};
                StatRow(e, k.who < 17 ? S().chars.stat_name[s] : StatWord(kAgwsStat[s]), k.pv->val[PM_SHOP_PV_NOW + s], k.pv->val[(plain ? PM_SHOP_PV_NOW : PM_SHOP_PV_WITH) + s]);
                Line(e.x + 14, e.b() - 1, e.r() - 14, e.b() - 1, c::kLine, 1);
            }
        } else {
            const float left = std::floor(room * (room > 640 ? 0.42f : 0.44f));
            Text(kRowB, x, q.cy() - 15, c::kText, k.name, kL, left - 14);
            status(x, q.cy() + 17, left - 14);
            if (k.pv && !plain) Changes({x + left, q.y, room - left, q.h}, k, h > 110 ? 3 : 2);
        }
        if (on) Stroke(q.in(-2), c::kGold, 3, 13), AloudFrameFocus(q), AloudList(i, n, r);
    }
    return act;
}

/* ------------------------------------------------------------- doing it */
/* Puts one from the bag on somebody. */
void PutOn(int who, int packed, int slot, const std::string& done) {
    const int cat = PM_CAT_OF(packed), id = PM_ID_OF(packed);
    Cmd k{PM_CHARS_EQUIP};
    k.arg[0] = who;
    if (who < 17) {
        k.arg[1] = cat == PM_CAT_WEAPON ? PM_CHARS_SLOT_WEAPON : cat == PM_CAT_AMMO ? PM_CHARS_SLOT_AMMO : PM_CHARS_SLOT_ACC1 + slot;
        k.arg[2] = packed;
    } else {
        k.op = cat == PM_CAT_WEAPON ? PM_AGWS_EQUIP_WEAPON : cat == PM_CAT_AMMO ? PM_AGWS_LOAD_AMMO : PM_AGWS_EQUIP_ACC;
        k.arg[1] = slot;
        k.arg[2] = id;
        if (cat == PM_CAT_WEAPON) {     // on the mount the preview was made for: the slot's own, else the first free one
            const PmAgws& a = S().agws;
            int fit = 0, at = Machine(who).slot[slot].position;
            for (int i = 0; i < a.weapons; ++i) if (a.weapon[i].id == id) fit = a.weapon[i].fit[who - 17][slot];
            if (!((fit >> at) & 1)) for (at = 1; at < PM_AGWS_POS_R_ALT && !((fit >> at) & 1);) ++at;
            k.arg[2] = at, k.arg[3] = id;
        }
    }
    const int sound = who < 17 ? int(PM_SFX_OK) : int(PM_AGWS_SFX_EQUIP);
    Send(k, [sound, done](const PmReply& r) { if (r.code == PM_OK) Sfx(sound), Toast(done.c_str(), false); });
}

void Order(int packed, int n, std::function<void()> then) {
    Cmd k{PM_SHOP_BUY};
    k.arg[0] = packed, k.arg[1] = n;
    Send(k, [then](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK), then(); });
}

std::string Refusal(int state, int price) {
    return state == PM_SHOP_FULL ? std::string(_("You can't carry any more of these.")) : TS("You need %s more.", Cost(price - S().shop.money).c_str());
}
void Refuse(int state, int price) { Toast(Refusal(state, price).c_str(), true); }
void SayRefused(int state, int price) { AloudWhy(Refusal(state, price)); }

/* Somebody was chosen to wear it.  stock: null when it comes from the bag anyway (Sell) */
void Wear(const Ware& w, const Card& k, const PmShopStock* stock) {
    if (!k.pv) return;
    const int cat = PM_CAT_OF(w.id), slot = k.pv->val[PM_SHOP_PV_SLOT], who = k.who, id = w.id;
    const bool fits = k.pv->val[PM_SHOP_PV_FITS] != 0;
    const std::string name = w.name, person = k.name;
    if (Worn(k, id)) { Toast(TS("%s already has this equipped.", person.c_str()).c_str(), true); return; }
    if (const char* shut = Closed(who, cat, slot); *shut) { Toast(shut, true); return; }
    if (!fits) { Toast((NoFit(w, who) + ".").c_str(), true); return; }
    const char* old = InSlot(who, cat, slot);
    const std::string back = *old ? TS("%s will be unequipped.", old) : "";
    const std::string done = who < 17 ? TS("Equipped %s on %s.", name.c_str(), person.c_str()) : TS("Equipped %s on the %s.", name.c_str(), person.c_str());
    if (!stock) { PutOn(who, id, slot, done); return; }
    const int price = stock->price, left = S().shop.money - price;
    const auto both = [=] { Order(id, 1, [=] { PutOn(who, id, slot, done); }); };
    if (stock->owned) {
        AskChoice(TS("%s for %s", name.c_str(), person.c_str()), {_("Equip the one you own"), TS("Buy another for %s and equip it", Cost(price).c_str())},
                  [=](int i) { if (i) both(); else PutOn(who, id, slot, done); }, 0, stock->state == PM_SHOP_OK ? 0 : 2);
        return;
    }
    if (stock->state != PM_SHOP_OK) { Refuse(stock->state, price); return; }
    AskYes(TS("Buy %s for %s?", name.c_str(), person.c_str()), Bill(price, left) + (back.empty() ? "" : "\n" + back), _("Buy and equip"), both);
}

/* The cards of equipment under a title, and the way to them and back */
void Fitting(const R& r, const Ware& w, const PmShopStock* stock) {
    Card card[PM_SHOP_CREW];
    const bool any = w.users.can != 0;
    if (any && g_who < 0 && (Hit(kAlt) || Hit(kRight))) {
        const PmShop& st = S().shop;
        g_who = 0, g_slot = -1;
        for (int i = 0, n = 0; i < (w.users.agws ? st.units : st.chars); ++i) {     // the first who gains by it
            const int bit = w.users.agws ? 1 << (st.unit[i].id - 17) : 1 << st.chr[i].id;
            if (!(w.users.can & bit)) continue;
            if (w.better & bit) { g_who = n; break; }
            ++n;
        }
        Sfx(PM_SFX_OK);
        ui.nav.hit[kRight] = false;
    }
    const int act = Cards(r, w, card);
    if (act >= 0) Wear(w, card[act], stock);
    if (g_who >= 0) {
        Hint(kOk, stock ? _("Buy and equip") : _("Equip"));
        if (w.users.agws || PM_CAT_OF(w.id) == PM_CAT_ACC) Hint(kAlt2, _("Another slot"));
        Hint(kBack, _("Back"));
        if (Back() || Hit(kLeft)) g_who = -1;
    } else if (any) Hint(kAlt, stock ? _("Buy and equip") : _("Equip"));
}

/* ------------------------------------------------------------- Buy */
/* An A.G.W.S. for sale beside those the party has */
void Compare(R r, const PmShopStock& s) {
    const PmShop& st = S().shop;
    Heading(r.x, r.y + 12, st.units ? _("Compared with yours") : _("Stats"), r.w);
    r.top(38);
    const int n = st.units + 1;
    const float label = 190, w = std::min((r.w - label) / float(n), 170.0f), h = std::min(w * 48 / 63, 96.0f);
    const R head = r.top(h + 44);
    for (int i = 0; i < n; ++i) {
        const int id = i ? st.unit[i - 1].id : PM_ID_OF(s.id);
        const R q{r.r() - float(n - i) * w + 8, head.y, w - 8, h};
        Fill(q, c::kWell);
        Shot(id, q, i ? 0.3f : 0);
        if (!i) Fill({q.x, q.b(), q.w, 3}, c::kGold);
        Text(kLabel, q.r(), q.b() + 24, i ? c::kText2 : c::kText, i ? st.unit[i - 1].name : s.name, kRt, q.w);
    }
    for (int a = 0; a < PM_SHOP_AGWS_STATS; ++a) {
        const R q = r.top(std::min(44.0f, r.h / float(PM_SHOP_AGWS_STATS - a)));
        Text(kLabel, q.x, q.cy(), c::kText2, StatWord(kAgwsStat[a]));
        for (int i = 0; i < n; ++i)
            Num(kNum, r.r() - float(n - 1 - i) * w, q.cy(), i ? c::kText2 : c::kText, i ? Machine(st.unit[i - 1].id).stat[a] : s.effect[a]);
        Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
    }
}

void Buy(R b) {
    const PmShop& st = S().shop;
    if (!st.can_buy) { Panel(b); Empty(b, ic::kStorefront, *st.why_not_buy ? st.why_not_buy : _("Nothing for sale here.")); return; }
    uint32_t have = 0;
    for (int i = 0; i < st.stocks; ++i) have |= 1u << st.stock[i].tab;
    int& kind = g_kind[kBuy];
    Kinds(b.top(48, 20), kKindName, PM_SHOP_TABS, have, &kind);
    int n;
    const PmShopStock* v = Of(st.stock, st.stocks, kind, &n);
    if (!n) return;

    const R left = b.left(std::floor(b.w * 0.44f), 24);
    Panel(left);
    R in = left.in(12, 12);
    const R line = in.top(38), head = Beside(line, in, n);
    int off = 0;
    bool gain = false;
    for (int i = 0; i < n; ++i) off = std::max(off, v[i].discount), gain |= v[i].better != 0;
    const Columns hc = Cols(head, off != 0);
    float x = head.x + 14;
    if (off) {
        char t[96];
        TF(t, sizeof t, "%d%% off", off);
        x += Chip(x, head.y + 6, t, Fade(c::kUp, 0.22f), c::kUp) + 12;
    }
    if (gain) {
        Icon(kIcoS, ic::kArrowUp, x + 10, head.cy(), c::kUp);
        Text(kMicro, x + 26, head.cy() + 1, c::kText3, _("Upgrade for someone"), kL, hc.count - 70 - x - 26);
    }
    if (kind != PM_SHOP_AGWS_UNITS) Text(kMicro, hc.count, head.cy() + 1, c::kText3, _("Owned"), kRt);
    Text(kMicro, hc.price, head.cy() + 1, c::kText3, _("Price"), kRt);

    List& l = g_list[kBuy][kind];
    const int was = l.sel;
    const int act = Rows(l, in, n, g_who < 0, [&](int i, const R& r, Look look) {
        const PmShopStock& s = v[i];
        const R& q = r;
        const Columns c = Cols(q, off != 0);
        const bool can = s.state == PM_SHOP_OK;
        Slab(q, look);
        Icon(kIcoS, WareIcon(s.look, s.id), q.x + 30, q.cy(), look == kFocus ? c::kInk : can ? c::kGold : c::kText3);
        Name(q.x + 60, q.cy(), InkOf(look, can), s.name, c.name);
        if (s.better) Icon(kIcoS, ic::kArrowUp, c.count - 60, q.cy(), look == kFocus ? c::kInk : c::kUp);
        {
            const AloudHush figures;   // read as SayOwned, SayCost
            if (kind != PM_SHOP_AGWS_UNITS && s.owned) Num(kLabel, c.count, q.cy(), Ink2Of(look), s.owned);
            if (c.base > 0 && s.base_price > s.price) Struck(c.base, q.cy(), Ink2Of(look, false), s.base_price);
            Num(kNum, c.price, q.cy(), InkOf(look, can), s.price);
        }
        if (look != kFocus) return;
        if (kind != PM_SHOP_AGWS_UNITS && s.owned) SayOwned(c.count, q.cy(), s.owned);
        SayCost(c.price, q.cy(), s.price);
        if (!can) SayRefused(s.state, s.price);
    });
    if (l.sel != was || l.clicked) g_who = -1;
    const PmShopStock& s = v[l.sel];
    if (g_who < 0) Hint(kOk, _("Buy"));
    if (s.state == PM_SHOP_OK) Left(s.price);

    Panel(b);
    R d = b.in(32, 28);
    const bool unit = kind == PM_SHOP_AGWS_UNITS, worn = kind >= PM_SHOP_WEAPONS && kind <= PM_SHOP_AGWS_AMMO;
    std::string sub = unit ? std::string(_("A.G.W.S. unit")) : InBag(s.owned, s.users.equipped);
    if (*s.ammo_name) sub += TS(", ammo: %s", s.ammo_name);
    if (*s.weapon_name) sub += TS(", for %s", s.weapon_name);
    if (*s.skill) sub += TS(", skill: %s", s.skill);
    Title(d, WareIcon(s.look, s.id), s.name, sub, s.price, s.state != PM_SHOP_POOR, s.desc, s.base_price, s.discount);
    const bool warn = s.state != PM_SHOP_OK;
    if (warn) d.bottom(34);
    if (worn) {
        Ware w;
        w.id = s.id, w.name = s.name, w.weapon = s.weapon_name, w.users = s.users, w.better = s.better;
        Fitting(d, w, &s);
    } else if (unit) {
        Compare(d, s);
    } else {
        Line(d.x, d.y, d.r(), d.y, c::kLine, 1);
        Fact(d, _("Owned"), TS("%s of %s", Group(s.owned).c_str(), Group(PM_SHOP_STACK).c_str()));
        Fact(d, _("You can buy"), Group(s.max_buy), s.max_buy ? c::kText : c::kText3);
        Fact(d, _("Sell price"), s.no_sale ? std::string(_("Can't be sold")) : Cost(s.sell_price));
        if (kind == PM_SHOP_ITEMS) Condition(d);
    }
    if (warn) Warn(b, s.state == PM_SHOP_FULL ? std::string(_("You can't carry any more of these.")) : TS("You need %s more.", Cost(s.price - st.money).c_str()));

    if (act < 0) return;
    g_who = -1;
    if (warn) { Refuse(s.state, s.price); return; }
    const int id = s.id, price = s.price, money = st.money;
    const std::string name = s.name;
    if (unit) {
        AskYes(TS("Buy the %s?", name.c_str()), Bill(price, money - price) + "\n" + _("It joins your party right away."), _("Buy"),
               [=] { Order(id, 1, [=] { Toast(TS("The %s has joined your party.", name.c_str()).c_str(), false); }); });
        return;
    }
    AskCount(TS("Buy %s", name.c_str()), _("Buy"), s.max_buy, [=](int k) { return TS("%s   (%s remaining)", Cost(price * k).c_str(), Cost(money - price * k).c_str()); },
             [=](int k) { Order(id, k, [=] { Toast(TS("Bought %s x %s.", Group(k).c_str(), name.c_str()).c_str(), false); }); });
}

/* ------------------------------------------------------------- Sell */
void Sell(R b) {
    const PmShop& st = S().shop;
    if (!st.can_sell) { Panel(b); Empty(b, ic::kBackpack, _("You have nothing to sell.")); return; }
    uint32_t have = 0;
    for (int i = 0; i < st.sells; ++i) have |= 1u << st.sell[i].tab;
    int& kind = g_kind[kSell];
    Kinds(b.top(48, 20), kKindName, PM_SHOP_TABS, have, &kind);
    int n;
    const PmShopSell* v = Of(st.sell, st.sells, kind, &n);
    if (!n) return;

    const R left = b.left(std::floor(b.w * 0.44f), 24);
    Panel(left);
    R in = left.in(12, 12);
    const R line = in.top(38), head = Beside(line, in, n);
    const Columns hc = Cols(head, false);
    Text(kMicro, hc.count, head.cy() + 1, c::kText3, _("Owned"), kRt);
    Text(kMicro, hc.price, head.cy() + 1, c::kText3, _("Price each"), kRt);
    List& l = g_list[kSell][kind];
    const int was = l.sel;
    const int act = Rows(l, in, n, g_who < 0, [&](int i, const R& r, Look look) {
        const PmShopSell& s = v[i];
        const R& q = r;
        const Columns c = Cols(q, false);
        const bool can = s.state == PM_SHOP_OK;
        Slab(q, look);
        Icon(kIcoS, WareIcon(s.look, s.id), q.x + 30, q.cy(), look == kFocus ? c::kInk : can ? c::kGold : c::kText3);
        Name(q.x + 60, q.cy(), InkOf(look, can), s.name, c.name);
        {
            const AloudHush figures;
            Num(kLabel, c.count, q.cy(), Ink2Of(look, can), s.owned);
            if (can) Num(kNum, c.price, q.cy(), InkOf(look), s.price);
        }
        if (!can) Text(kLabel, c.price, q.cy(), Ink2Of(look, false), _("Can't be sold"), kRt);
        if (look != kFocus) return;
        SayOwned(c.count, q.cy(), s.owned);
        if (can) SayCost(c.price, q.cy(), s.price);
    });
    if (l.sel != was || l.clicked) g_who = -1;
    const PmShopSell& s = v[l.sel];

    Panel(b);
    R d = b.in(32, 28);
    const bool can = s.state == PM_SHOP_OK, worn = kind >= PM_SHOP_WEAPONS && kind <= PM_SHOP_AGWS_AMMO;
    if (g_who < 0 && can) Hint(kOk, _("Sell"));
    if (g_who < 0 && can) g_then = TS("After sale: %s", Cost(std::min(st.money + s.price, PM_SHOP_MONEY_MAX)).c_str());
    Title(d, WareIcon(s.look, s.id), s.name, InBag(s.owned, s.users.equipped), can ? s.price : -1, true, s.desc);
    if (!can) d.bottom(34);
    if (worn) {
        Ware w;
        w.id = s.id, w.name = s.name, w.users = s.users;
        Fitting(d, w, nullptr);
    } else if (can) {
        Line(d.x, d.y, d.r(), d.y, c::kLine, 1);
        Fact(d, _("Price each"), Cost(s.price));
        Fact(d, _("Price for all"), Cost(s.price * s.owned));
        if (kind == PM_SHOP_ITEMS) Condition(d);
    }
    if (!can) Warn(b, _("This item can't be sold."));

    if (act < 0) return;
    g_who = -1;
    if (!can) { Toast(_("This item can't be sold."), true); return; }
    const int id = s.id, price = s.price, money = st.money;
    const std::string name = s.name;
    AskCount(TS("Sell %s", name.c_str()), _("Sell"), std::min(s.owned, int(PM_SHOP_STACK)),
             [=](int k) { return TS("+%s   (total %s)", Cost(price * k).c_str(), Cost(std::min(money + price * k, PM_SHOP_MONEY_MAX)).c_str()); },
             [=](int k) {
                 Cmd c{PM_SHOP_SELL};
                 c.arg[0] = id, c.arg[1] = k;
                 Send(c, [=](const PmReply& r) {
                     if (r.code != PM_OK) return;
                     Sfx(PM_SFX_OK);
                     Toast(TS("Sold %s x %s for %s.", Group(k).c_str(), name.c_str(), Cost(r.val[1]).c_str()).c_str(), false);
                 });
             });
}

/* ------------------------------------------------------------- Tune */
void Run(int op, int id, const std::string& done) {
    Cmd k{op};
    k.arg[0] = id;
    Send(k, [done](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_AGWS_SFX_EQUIP), Toast(done.c_str(), false); });
}

/* The machine a part or a repair is for: its picture and name over the rest */
void MachineHead(R& in, int id, const char* name, const char* sub) {
    const float h = std::min(in.h * 0.32f, 250.0f);
    const R r = in.top(h, 18);
    const R pic{r.x, r.y, h * 63 / 48, h};
    Fill(pic, c::kWell);
    Shot(id, pic);
    const float x = pic.r() + 26, w = r.r() - x;
    Text(kHead, x, r.y + 22, c::kText, name, kL, w);
    const TextScale big(ReadK());      // what fits beside the picture
    Para(kBody, x, r.y + 48, w, c::kText2, sub, std::max(1, std::min(int(std::ceil(5 * ReadK())), int((h - 48) / LineH(kBody)))));
}

void Parts(const R& left, const R& b, int kind) {
    const PmShop& st = S().shop;
    // the party's own machines first: the counter sells parts for the others all the same
    std::vector<const PmShopPart*> v;
    for (int own = 1; own >= 0; --own)
        for (int i = 0; i < st.parts; ++i)
            if (st.part[i].unit_owned == own && (PM_CAT_OF(st.part[i].id) == PM_CAT_FRAME) == (kind == kFrames)) v.push_back(&st.part[i]);
    Panel(left);
    Panel(b);
    if (v.empty()) { Empty(left, ic::kEngine, _("None for sale")); return; }
    R in = left.in(12, 12);
    const R line = in.top(38), head = Beside(line, in, int(v.size()));
    Text(kMicro, head.r() - 24, head.cy() + 1, c::kText3, _("Price"), kRt);
    const float at = head.x + 60 + (head.w - 60) * 0.52f;
    Text(kMicro, at, head.cy() + 1, c::kText3, _("Compatible with"));
    const int act = Rows(g_list[kTune][kind], in, int(v.size()), true, [&](int i, const R& r, Look look) {
        const PmShopPart& p = *v[size_t(i)];
        const R& q = r;
        const bool can = p.state == PM_SHOP_OK && p.unit_owned && !p.installed;
        Slab(q, look);
        Icon(kIcoS, CatIcon(p.id), q.x + 30, q.cy(), look == kFocus ? c::kInk : can ? c::kGold : c::kText3);
        Name(q.x + 60, q.cy(), InkOf(look, can), p.name, at - q.x - 72);
        Text(kLabel, at, q.cy(), Ink2Of(look, p.unit_owned != 0), p.unit_name, kL, q.r() - 24 - 110 - at);
        if (p.installed) Text(kLabel, q.r() - 24, q.cy(), look == kFocus ? c::kInk : c::kGold, _("Installed"), kRt);
        else Num(kNum, q.r() - 24, q.cy(), InkOf(look, can), p.price);
    });
    const PmShopPart& p = *v[size_t(g_list[kTune][kind].sel)];
    const char* what = kind == kFrames ? _("frame") : _("generator");
    const char* now = "";
    for (int i = 0; i < st.units; ++i) if (st.unit[i].id == p.unit) now = kind == kFrames ? st.unit[i].frame_name : st.unit[i].engine_name;

    R d = b.in(32, 28);
    const bool poor = p.state != PM_SHOP_OK;
    Title(d, CatIcon(p.id), p.name, p.installed ? std::string(_("Installed now")) : *now ? TS("Replaces %s", now) : std::string(kind == kFrames ? _("Frame") : _("Generator")),
          p.price, !poor, "");
    std::string warn;
    if (poor && !p.installed) warn = TS("You need %s more.", Cost(p.price - st.money).c_str());
    if (!p.unit_owned) warn = TS("You don't have the %s.", p.unit_name);
    if (!warn.empty()) d.bottom(34);
    MachineHead(d, p.unit, p.unit_name, !p.unit_owned ? _("You don't have the A.G.W.S. this part is made for.")
                                        : p.installed ? _("This part is already installed.")
                                        : *now ? _("The current part is replaced and can't be sold.") : "");
    Cmd a{PM_SHOP_PREVIEW};
    a.arg[0] = p.id;
    const PmReply* pv = Ask(a);
    for (int i = 0; pv && i < PM_SHOP_AGWS_STATS; ++i) {
        const R q = d.top(std::min(46.0f, d.h / float(PM_SHOP_AGWS_STATS - i)));
        StatRow({q.x - 14, q.y, q.w + 28, q.h}, StatWord(kAgwsStat[i]), pv->val[PM_SHOP_PV_NOW + i], pv->val[PM_SHOP_PV_WITH + i]);
        Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
    }
    if (!warn.empty()) Warn(b, warn);
    if (!p.installed) Left(p.price);
    Hint(kOk, _("Install"));
    if (act < 0) return;
    if (poor) { Refuse(PM_SHOP_POOR, p.price); return; }
    const std::string name = p.name, unit = p.unit_name, cost = Bill(p.price, st.money - p.price);
    const int id = p.id;
    const auto fit = [=] { Run(PM_SHOP_TUNE, id, TS("Installed %s in the %s.", name.c_str(), unit.c_str())); };
    if (p.installed) AskYes(_("Buy the same part again?"), TS("The %s already has this %s, so nothing will change.\n%s", unit.c_str(), what, cost.c_str()), _("Buy anyway"), fit, true);
    else if (!p.unit_owned)
        AskYes(TS("You don't have the %s", unit.c_str()), TS("The %s will be in it once you get this A.G.W.S.\n%s", what, cost.c_str()),
               _("Buy anyway"), fit, true);
    else AskYes(TS("Install %s?", name.c_str()), cost + (*now ? TS("\nReplaces %s, which is lost.", now) : std::string()), _("Install"), fit);
}

void Repairs(const R& left, const R& b) {
    const PmShop& st = S().shop;
    Panel(left);
    Panel(b);
    if (!st.units) return;
    R in = left.in(12, 12);
    int broken = 0;
    for (int i = 0; i < st.units; ++i) broken += st.unit[i].fhp < st.unit[i].fhp_max;
    const float row = 92;
    List& l = g_list[kTune][kRepairs];
    const int act = ListRun(l, in, row, st.units, true, [&](int i, const R& r, Look look) {
        const PmShopUnit& u = st.unit[i];
        const R q = r.in(0, 3);
        const bool can = u.repair == PM_SHOP_OK;
        Slab(q, look);
        Shot(u.id, {q.x, q.y, q.h * 1.25f, q.h}, look == kFocus ? 0 : 0.25f);
        const float x = q.x + q.h * 1.25f + 20;
        Text(kRow, x, q.y + 24, InkOf(look), u.name, kL, q.r() - x - 150);
        if (u.repair == PM_SHOP_FULL) Text(kLabel, q.r() - 24, q.y + 24, Ink2Of(look), _("Undamaged"), kRt);
        else Num(kNum, q.r() - 24, q.y + 24, InkOf(look, can), PM_SHOP_REPAIR_PRICE, "G");
        const std::string hp = Group(u.fhp) + " / " + Group(u.fhp_max);
        const float hw = Text(kMicro, q.r() - 24, q.y + 61, Ink2Of(look), hp.c_str(), kRt);
        const R bar{x, q.y + 57, q.r() - 24 - hw - 14 - x, 7};
        const float full = float(std::max(1, u.fhp_max));
        if (look == kFocus) {
            Fill(bar, Fade(c::kInk, 0.25f));
            Fill({bar.x, bar.y, bar.w * std::clamp(float(u.fhp) / full, 0.0f, 1.0f), bar.h}, c::kInk);
        } else Bar(bar, Key("repair", u.id), float(u.fhp), full, u.fhp * 4 <= u.fhp_max ? c::kWarn : c::kHp);
    });
    const PmShopUnit& u = st.unit[l.sel];
    R d = b.in(32, 28);
    if (u.repair == PM_SHOP_POOR) d.bottom(34);
    MachineHead(d, u.id, u.name, u.repair == PM_SHOP_FULL ? _("The frame is undamaged.") : _("Fully restores Frame HP for 100 G."));
    HpEp({d.x, d.y, d.w, 58}, u.id + 100, u.fhp, u.fhp_max, 0, 0, u.repair == PM_SHOP_FULL ? -1 : float(u.fhp_max));
    d.top(74);
    Line(d.x, d.y, d.r(), d.y, c::kLine, 1);
    Fact(d, _("Frame"), *u.frame_name ? u.frame_name : _("None"));
    Fact(d, _("Generator"), *u.engine_name ? u.engine_name : _("None"));
    if (u.repair == PM_SHOP_POOR) Warn(b, TS("You need %s more.", Cost(PM_SHOP_REPAIR_PRICE - st.money).c_str()));

    if (u.repair != PM_SHOP_FULL) Left(PM_SHOP_REPAIR_PRICE), Hint(kOk, _("Repair"));
    if (act >= 0) {
        const std::string name = u.name;
        const int id = u.id;
        if (u.repair == PM_SHOP_FULL) Toast(TS("The %s is undamaged.", name.c_str()).c_str(), true);
        else if (u.repair == PM_SHOP_POOR) Refuse(PM_SHOP_POOR, PM_SHOP_REPAIR_PRICE);
        else AskYes(TS("Repair the %s?", name.c_str()), Bill(PM_SHOP_REPAIR_PRICE, st.money - PM_SHOP_REPAIR_PRICE), _("Repair"),
                    [=] { Run(PM_SHOP_REPAIR, id, TS("The %s has been repaired.", name.c_str())); });
    }
    if (broken < 2) return;
    Hint(kAlt, _("Repair all"));
    if (!Hit(kAlt)) return;
    const int cost = broken * PM_SHOP_REPAIR_PRICE;
    if (cost > st.money) { Refuse(PM_SHOP_POOR, cost); return; }
    char dm[64];
    TFN(dm, sizeof dm, broken, "%d A.G.W.S. is damaged.\n", "%d A.G.W.S. are damaged.\n", broken);
    AskYes(_("Repair all A.G.W.S.?"), std::string(dm) + Bill(cost, st.money - cost), _("Repair"), [] {
        const PmShop& now = S().shop;
        for (int i = 0; i < now.units; ++i) if (now.unit[i].repair == PM_SHOP_OK) Run(PM_SHOP_REPAIR, now.unit[i].id, _("All A.G.W.S. have been repaired."));
    });
}

void Tune(R b) {
    static const char* const kName[kWork] = {N_("Frames"), N_("Generators"), N_("Repairs")};
    const PmShop& st = S().shop;
    uint32_t have = st.units ? 1u << kRepairs : 0;
    for (int i = 0; i < st.parts; ++i) have |= PM_CAT_OF(st.part[i].id) == PM_CAT_FRAME ? 1u << kFrames : 1u << kEngines;
    int& kind = g_kind[kTune];
    Kinds(b.top(48, 20), kName, kWork, have, &kind);
    const R left = b.left(std::floor(b.w * 0.44f), 24);
    if (kind == kRepairs) Repairs(left, b);
    else Parts(left, b, kind);
}

}  // namespace

void PageShop(const R& body) {
    const PmShop& st = S().shop;
    if (Entered()) {
        g_mode = st.can_buy || !st.can_sell ? kBuy : kSell;
        g_who = -1;
        for (int m = 0; m < kModes; ++m) {
            g_kind[m] = 0;
            for (List& l : g_list[m]) l = List();
        }
    }
    if (g_mode >= Modes()) g_mode = kBuy;
    R b = body;
    const R top = b.top(64, 28);
    Top(top);
    g_then.clear();
    if (g_mode == kBuy) Buy(b);
    else if (g_mode == kSell) Sell(b);
    else Tune(b);
    Purse(top);
    Hint(kBack, _("Leave"));
}

}  // namespace pcui
