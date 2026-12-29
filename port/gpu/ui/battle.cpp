/* The battle HUD.  See hud.h.
 *
 * Its parts stand where the game has them, whose tutorial names the places: the party along the top from the left, under
 * it the target; at the lower left the buttons with what each does now and, at the right of that, what it costs, or the
 * battle's menu; in the lower right corner the turns, whose it is leftmost, and left of them the event slot.  The game's
 * field from above is not there: the scene itself shows who stands where.  What a page of the tutorial speaks of is
 * framed while it does (Point). */
#include "hud.h"

#include "../pcui/app.h"
#include "../pcui/art.h"
#include "../pcui/clear.h"
#include "../pcui/color_safe.h"
#include "../pcui/help_text.h"
#include "../pcui/icons.h"
#include "../xsg_input.h"
#include "gpu_ipc.h"
#include "pm.h"
#include "prompts.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <unordered_map>

namespace xsgui {
using namespace pcui;

namespace {

constexpr float kFoot = 1080 - 36;                  // what stands at the bottom ends here
constexpr float kPrompts = kFoot - 14;              // the middle of the prompts at the foot
constexpr ImU32 kPhysical = IM_COL32(84, 138, 255, 255), kEther = IM_COL32(244, 78, 112, 255), kCommand = IM_COL32(74, 196, 128, 255);

const HudBattle& B() { return *hud.battle; }

const HudUnit* Unit(int key) {
    for (const HudUnit& u : B().party) if (u.key && u.key == key) return &u;
    for (const HudUnit& u : B().enemy) if (u.key && u.key == key) return &u;
    return nullptr;
}
int Foes() {
    int n = 0;
    for (const HudUnit& u : B().enemy) n += u.key != 0;
    return n;
}
const char* KindIcon(int kind) { return kind == HUD_KIND_MECH ? ic::kRobot : kind == HUD_KIND_GNOSIS ? ic::kSkull : ic::kUser; }
int KindGlyph(int kind, bool word) {
    const int g = kind == HUD_KIND_MECH ? PM_GLYPH_MECH : kind == HUD_KIND_GNOSIS ? PM_GLYPH_GNOSIS : PM_GLYPH_BIO;
    return word ? g : g + (PM_GLYPH_BIO1 - PM_GLYPH_BIO);
}

const char* StatIcon(int kind) {
    switch (kind) {
    case HUD_ST_STOP: return ic::kPause;
    case HUD_ST_SLOW: return ic::kClock;
    case HUD_ST_POISON: return ic::kSkull;
    case HUD_ST_DOWN: return ic::kArrowDown;
    case HUD_ST_SEAL: return ic::kLock;
    case HUD_ST_CONFUSED: return ic::kArrowsClockwise;
    case HUD_ST_SLEEP: return ic::kEye;
    case HUD_ST_CURSE: return ic::kWarning;
    case HUD_ST_UP: return ic::kArrowUp;
    case HUD_ST_FAST: return ic::kWind;
    case HUD_ST_AP: return ic::kLightning;
    case HUD_ST_GUARD: return ic::kShield;
    case HUD_ST_REVIVE: return ic::kHeart;
    case HUD_ST_DOUBLE: return ic::kPlus;
    default: return ic::kInfo;
    }
}

/* The slot's names and looks are the texts' too (ui.cpp Badge) */
const char* SlotIcon(int slot) {
    return slot == HUD_SLOT_CRITICAL ? ic::kCrosshair : slot == HUD_SLOT_BOOST ? ic::kLightning : slot == HUD_SLOT_POINTS ? ic::kStar : ic::kMinus;
}
ImU32 SlotColour(int slot) {
    return slot == HUD_SLOT_CRITICAL ? c::kCrit : slot == HUD_SLOT_BOOST ? c::kBoost : slot == HUD_SLOT_POINTS ? c::kPoints : c::kText3;
}

/* HP or EP as it runs down: what was just lost stays a moment, red. */
void Drain(const R& r, uint64_t key, float v, float max, ImU32 col) {
    Fill(r, IM_COL32(4, 7, 13, 190));
    if (max <= 0) return;
    const float now = std::clamp(Ease(key, v, 14) / max, 0.0f, 1.0f), was = std::clamp(Ease(key ^ 1, v, 2.6f) / max, 0.0f, 1.0f);
    if (was > now) Fill({r.x + r.w * now, r.y, r.w * (was - now), r.h}, safe::Lost());
    if (now <= 0) return;
    Fill({r.x, r.y, std::max(r.w * now, 2.0f), r.h}, col);
    if (r.h >= 7) Fill({r.x, r.y, r.w * now, r.h * 0.36f}, IM_COL32(255, 255, 255, 64));
}

/* ------------------------------------------------------------- what the tutorial speaks of */
bool Tells(const char* what) {
    return hud.message && (hud.message->kind == 2 || hud.message->style == 2) && (std::strstr(hud.message->text, what) || std::strstr(hud.message->title, what));
}
/* Four corners around it, breathing */
void Point(const R& at) {
    const float in = In(Key("point", int(at.x), int(at.y)), 0.25f), beat = ui.motion ? 0.5f + 0.5f * float(std::sin(ui.t * 4.2)) : 0.5f;
    const R r = at.in(-8 - 4 * beat - (1 - in) * 26);
    const ImU32 col = Fade(c::kGold, in * (0.65f + 0.35f * beat));
    const float n = std::min(26.0f, std::min(r.w, r.h) * 0.3f), th = 4;
    for (int i = 0; i < 4; ++i) {
        const bool right = i & 1, low = i & 2;
        Fill({right ? r.r() - n : r.x, low ? r.b() - th : r.y, n, th}, col);
        Fill({right ? r.r() - th : r.x, low ? r.b() - n : r.y, th, n}, col);
    }
}

/* ------------------------------------------------------------- the party */
constexpr float kTop = 30, kCardW = 316, kCardH = 128, kCardGap = 14, kFaceW = 98;

/* The states under a card, as many rows as they need; returns how many. */
int States(const HudUnit& u, float x, float y, float w) {
    float at = 0;
    int rows = u.nstat ? 1 : 0;
    for (int i = 0; i < u.nstat && i < HUD_STATS; ++i) {
        const HudStat& s = u.stat[i];
        char left[8] = "";     // the turns until it wears off
        if (s.turns > 0) std::snprintf(left, sizeof left, "%d", s.turns);
        const float lw = left[0] ? TextW(kMicro, left) + 8 : 0;
        const float cw = TextW(kMicro, s.name) + 38 + lw;
        if (at > 0 && at + cw > w) at = 0, y += 31, ++rows;
        const float in = In(Key("stat", u.key, s.kind * 100 + s.name[0]), 0.18f), keep = ui.a;
        ui.a *= in;
        const R r{x + at, y - (1 - in) * 8, cw, 27};
        const ImU32 col = s.good ? safe::Up() : safe::Down();
        Fill(r, IM_COL32(12, 18, 31, 232), 7);
        Fill({r.x, r.y, 3, r.h}, col);
        Icon(kIcoS, StatIcon(s.kind), r.x + 17, r.cy(), col);
        Text(kMicro, r.x + 32, r.cy() + 1, c::kText, s.name);
        if (left[0]) Text(kMicro, r.r() - 8, r.cy() + 1, col, left, kRt);
        ui.a = keep;
        at += cw + 5;
    }
    return rows;
}

/* What has just happened to somebody: a hit shakes the card, a cure lights it up */
struct Felt { int hp = -1; double hurt = -10, cured = -10; int boost = 0; double boosted = -10; };
std::unordered_map<int, Felt> g_felt;
int g_felt_in;                  // the battle they are of

void Chevron(const R& q, ImU32 col) {
    const float d = q.w * 0.46f;
    const ImVec2 up[4] = {{q.x, q.y}, {q.r() - d, q.y}, {q.r(), q.cy()}, {q.x + d, q.cy()}};
    const ImVec2 low[4] = {{q.x + d, q.cy()}, {q.r(), q.cy()}, {q.r() - d, q.b()}, {q.x, q.b()}};
    Poly(up, 4, col);
    Poly(low, 4, col);
}

void Card(const HudUnit& u, int i, R r, bool acts) {
    Felt& f = g_felt[u.key];
    if (f.hp >= 0 && u.hp < f.hp) f.hurt = ui.t;
    if (f.hp >= 0 && u.hp > f.hp) f.cured = ui.t;
    if (f.hp >= 0 && u.boost > f.boost) f.boosted = ui.t;
    f.hp = u.hp, f.boost = u.boost;
    const float hurt = float(ui.t - f.hurt), cured = float(ui.t - f.cured), full = float(ui.t - f.boosted);

    const float up = Ease(Key("raise", u.key), acts ? 1.0f : 0.0f, 18), in = In(Key("card", B().battle, i), 0.3f, 0.06f * float(i)), keep = ui.a;
    ui.a *= in;
    r.y += up * 8 - (1 - in) * 34;
    if (ui.motion && hurt < 0.6f) r.x += 9 * std::exp(-hurt * 8) * std::sin(hurt * 60);
    if (up > 0.02f) Stroke(r.in(-2), Fade(c::kGold, up), 3, 17);
    Fill(r, Mix(IM_COL32(12, 18, 31, 226), IM_COL32(26, 38, 66, 246), up), 16);
    GradH({r.x + kFaceW, r.y, r.w - kFaceW - 16, r.h}, Fade(Tint(u.id), 0.10f + 0.24f * up), Fade(Tint(u.id), 0));
    if (u.low && !u.dead)       // in the red: the whole card, beating slowly
        Fill(r, Fade(IM_COL32(196, 44, 34, 255), 0.26f + (ui.motion ? 0.14f * float(std::sin(ui.t * 4)) : 0)), 16);
    Solid(r);
    const R face{r.x, r.y, kFaceW, r.h};
    Face(u.id, face, 0, u.dead ? 0.75f : 0);
    Fill({r.x, r.y, 5, r.h}, Tint(u.id));
    if (u.agws) {
        Fill({face.x + 5, face.y, 32, 30}, IM_COL32(8, 13, 23, 220));
        Icon(kIcoS, ic::kRobot, face.x + 21, face.y + 15, c::kText);
    }
    const float x = face.r() + 14, w = r.r() - 16 - x;
    // the name, and the boosts to spend
    const float bolt = 20;
    Text(kLabel, x, r.y + 21, u.dead ? c::kText3 : acts ? c::kText : c::kText2, u.name, kL, w - bolt * float(std::max(u.boost_max, 0)) - 4);
    for (int k = 0; k < u.boost_max && k < 3; ++k) {
        const float bx = x + w - bolt * (float(u.boost_max - k) - 0.5f), lit = k < u.boost ? 1.0f : 0.0f;
        const float pop = k == u.boost - 1 && full < 0.5f && ui.motion ? 1 + 0.9f * std::exp(-full * 8) : 1;
        IconAt(ic::kLightning, bx, r.y + 20, 22 * pop, lit > 0 ? c::kBoost : IM_COL32(255, 255, 255, 40));
    }
    // HP
    char m[24];
    std::snprintf(m, sizeof m, "/ %s", Group(u.hp_max).c_str());
    const float mw = Text(kMicro, x + w, r.y + 54, c::kText3, m, kRt) + 7;
    const int hp = int(std::lround(Ease(Key("hpn", u.key), float(u.hp), 14)));
    const bool few = u.low || u.hp * 4 < u.hp_max;
    // TR: HP is hit points, the abbreviation on a card; Down is for a unit that has fallen
    const float hw = Text(kMicro, x, r.y + 54, u.dead ? c::kDown : c::kText2, u.dead ? _("Down") : _("HP"));
    if (u.low && !u.dead && safe::On()) Icon(kIcoS, ic::kWarning, x + hw + 16, r.y + 54, c::kWarn);    // the red wash's sign
    Num(kNum, x + w - mw, r.y + 51, few ? c::kWarn : c::kText, hp);
    Drain({x, r.y + 67, w, 9}, Key("hp", u.key), float(u.hp), float(u.hp_max), few ? c::kWarn : c::kHp);
    // EP and the points of this turn share the last line
    const float ew = 62, step = (w - ew - 20) / 6;
    // TR: EP is energy points, the abbreviation on a card
    Text(kMicro, x, r.y + 92, c::kText2, _("EP"));
    Num(kLabel, x + ew, r.y + 91, c::kText, int(std::lround(Ease(Key("epn", u.key), float(u.ep), 14))));
    Drain({x, r.y + 104, ew, 5}, Key("ep", u.key), float(u.ep), float(u.ep_max), c::kEp);
    for (int a = 0; a < 6; ++a) {
        const bool lit = a < u.ap;
        const R q{x + w - float(6 - a) * step + 2, r.y + 86, step - 1, 21};
        Chevron(q, IM_COL32(255, 255, 255, 28));
        const float on = Ease(Key("ap", u.key, a), lit ? 1.0f : 0.0f, 16);
        if (on > 0.02f) Chevron(q.in(0, (1 - on) * -5), Fade(acts ? c::kGold : c::kText2, on));
    }
    // the next boost, filling along the card's foot
    if (u.boost_max > 0) {
        const R g{face.r(), r.b() - 6, r.w - kFaceW - 16, 6};
        Fill(g, IM_COL32(4, 7, 13, 170));
        Fill({g.x, g.y, g.w * (u.boost >= u.boost_max ? 1.0f : Ease(Key("gauge", u.key), float(u.gauge) / 1000, 9)), g.h}, c::kBoost);
        if (full < 0.6f) Fill({g.x, g.y - 2, g.w, g.h + 2}, IM_COL32(255, 255, 255, int(230 * std::exp(-full * 6))));
    }
    if (hurt < 0.6f) Fill(r, IM_COL32(255, 70, 52, int(130 * std::exp(-hurt * 7))), 16);
    if (cured < 0.9f) Fill(r, IM_COL32(118, 240, 160, int(96 * std::exp(-cured * 4.5f))), 16);
    if (B().boosting) {         // held: the three attack buttons choose who goes next
        static const int kGlyph[3] = {PM_GLYPH_SQUARE, PM_GLYPH_TRIANGLE, PM_GLYPH_CIRCLE};
        static const int kMask[3] = {0x0080, 0x0010, 0x0020};
        if (!u.can_boost || i > 2) {
            Fill(r, IM_COL32(4, 7, 13, 150), 16);
        } else {
            const float b = In(Key("boosting", i), 0.14f);
            const R q{r.x, r.b() + 8 - (1 - b) * 14, r.w, 48};
            Fill(q, c::kBoost, 12);
            GradV({q.x, q.y, q.w, q.h * 0.55f}, IM_COL32(255, 255, 255, 60), IM_COL32(255, 255, 255, 0));
            const float pw = PromptPs2(kGlyph[i], q.x + 12, q.cy(), 34, c::kInk);
            Text(kRowB, q.x + 24 + pw, q.cy(), c::kInk, _("Boost"), kL, q.w - 40 - pw);
            Hot(q, GPU_MOUSE_UI_PROMPT, kMask[i]);
        }
    }
    ui.a = keep;
}

/* Returns where what is under the cards begins. */
float Party() {
    if (g_felt_in != B().battle) g_felt.clear(), g_felt_in = B().battle;
    int n = 0, at = 0, rows = 0;
    for (const HudUnit& u : B().party) n += u.key != 0;
    if (!n) return kTop;
    const float w = std::min(kCardW, (ui.W - 2 * ui.side - kCardGap * float(n - 1)) / float(n));
    bool gauge = false;
    for (int i = 0; i < HUD_PARTY; ++i) {
        const HudUnit& u = B().party[i];
        if (!u.key) continue;
        const R r{ui.side + float(at) * (w + kCardGap), kTop, w, kCardH};
        const bool acts = B().nturn > 0 && B().turn[0].key == u.key;
        Card(u, i, r, acts);
        int k = 0;
        if (!B().boosting) {
            k = States(u, r.x, r.b() + (acts ? 18 : 12), r.w);
            if (at < 2) rows = std::max(rows, k);     // the target stands under these
        } else if (at < 2 && u.can_boost) {
            rows = std::max(rows, 2);
        }
        Stands({r.x, r.y, r.w, r.h + (B().boosting ? 56.0f : k ? 18 + float(k) * 31 : 0.0f)});
        gauge = gauge || u.boost_max > 0;
        ++at;
    }
    if (gauge && (Tells("Boost Gauge") || Tells("Boost Count"))) Point({ui.side, kTop, float(n) * (w + kCardGap) - kCardGap, kCardH + 8});
    return kTop + kCardH + 22 + Ease(Key("under"), float(rows) * 31, 20);
}

/* Faster or slower than usual: an arrow up or down */
void Pace(int speed, float x, float y, float r, float in) {
    const float k = speed > 0 ? -1.0f : 1.0f, a = r * 0.5f * in, run = ui.motion ? 1.6f * k * float(std::sin(ui.t * (speed > 0 ? 7 : 2.4))) : 0;
    const ImU32 col = speed > 0 ? safe::Up() : safe::Down();
    Disc(x, y, (r + 2) * in, IM_COL32(4, 7, 13, 230));
    Ring(x, y, r * in, col, 1.5f);
    Tri({x - a, y + run - k * a * 0.62f}, {x + a, y + run - k * a * 0.62f}, {x, y + run + k * a}, col);
}

/* ------------------------------------------------------------- the target, under the party */
/* Its statuses beside its box, one a line: the chip as under a card, and what it does */
void TargetStates(const HudUnit& t, float x, float y) {
    for (int i = 0; i < t.nstat && i < HUD_STATS; ++i) {
        const HudStat& s = t.stat[i];
        char left[8] = "";
        if (s.turns > 0) std::snprintf(left, sizeof left, "%d", s.turns);
        const float lw = left[0] ? TextW(kMicro, left) + 8 : 0, cw = TextW(kMicro, s.name) + 38 + lw;
        const float in = In(Key("aim stat", t.key, s.kind * 100 + s.name[0]), 0.18f), keep = ui.a;
        ui.a *= in;
        const R r{x - (1 - in) * 8, y + float(i) * 31, cw, 27};
        const ImU32 col = s.good ? safe::Up() : safe::Down();
        Fill(r, IM_COL32(12, 18, 31, 232), 7);
        Fill({r.x, r.y, 3, r.h}, col);
        Icon(kIcoS, StatIcon(s.kind), r.x + 17, r.cy(), col);
        Text(kMicro, r.x + 32, r.cy() + 1, c::kText, s.name);
        if (left[0]) Text(kMicro, r.r() - 8, r.cy() + 1, col, left, kRt);
        const int k = std::clamp(s.kind, 0, int(std::size(help::kStatusLine)) - 1);
        std::string line = *help::kStatusLine[k] ? _(help::kStatusLine[k]) : "";
        // TR: after a status's line, from the count beside its chip: it goes down only at the end of the unit's own turns
        const std::string ends = s.turns >= 1 ? TNS(s.turns, "Ends after its next turn.", "Ends after %d of its turns.", s.turns) : std::string();
        if (!ends.empty()) line += (line.empty() ? "" : " ") + ends;
        if (!line.empty()) Text(kMicro, r.r() + 10, r.cy() + 1, c::kText2, line.c_str(), kL, ui.W * 0.6f - r.r());
        ui.a = keep;
    }
}

void Target(float a, float y) {
    const HudUnit* u = Unit(B().aim);
    static HudUnit last;           // it fades out as it was
    static bool can = true;
    if (u) last = *u, can = B().aim_can != 0;
    else if (!last.key) return;
    const float keep = ui.a;
    ui.a *= a;
    const HudUnit& t = last;
    const bool hp = t.hp >= 0;
    const float w = 474, in = In(Key("target", t.key), 0.14f);
    const R r{ui.side - (1 - in) * 14, y, w, hp ? 82.0f : 52.0f};
    if (u) Stands({r.x, r.y, r.w + (t.nstat ? 12 + ui.W * 0.6f - r.r() : 0), std::max(r.h, float(t.nstat) * 31)});
    const ImU32 side = t.enemy ? safe::Foe() : safe::Friend();
    Fill(r, IM_COL32(12, 18, 31, 226), 14);
    GradH({r.x, r.y, r.w * 0.6f, r.h}, Fade(side, 0.22f), Fade(side, 0));
    Edge(r, 14);
    Fill({r.x, r.y, 5, r.h}, side);
    float x = r.x + 20;
    if (t.enemy) x += PromptPs2(KindGlyph(t.kind, true), x, r.y + 27, 30, c::kText) + 12;
    float nw = can ? 0 : Text(kLabel, r.r() - 20, r.y + 27, c::kWarn, _("Out of reach"), kRt) + 14;
    if (t.speed) Pace(t.speed, r.r() - 20 - nw - 12, r.y + 27, 12, In(Key("aim speed", t.key, t.speed), 0.22f)), nw += 34;
    char name[64];
    if (t.enemy && Foes() > 1) std::snprintf(name, sizeof name, "%s %d", t.name, t.id);
    else std::snprintf(name, sizeof name, "%s", t.name);
    Text(kRowB, x, r.y + 27, c::kText, name, kL, r.r() - 20 - nw - x);
    if (hp) {
        char m[24];
        std::snprintf(m, sizeof m, "/ %s", Group(t.hp_max).c_str());
        const float mw = Text(kMicro, r.r() - 20, r.y + 58, c::kText3, m, kRt);
        Num(kNum, r.r() - 27 - mw, r.y + 56, c::kText, int(std::lround(Ease(Key("aimhpn", t.key), float(t.hp), 14))));
        const float figures = mw + 7 + TextW(kNum, Group(t.hp_max).c_str()) + 18;
        Drain({r.x + 20, r.y + 52, w - 40 - figures, 10}, Key("aimhp", t.key), float(t.hp), float(t.hp_max), side);
    }
    TargetStates(t, r.r() + 12, r.y);
    ui.a = keep;
    if (!u || !B().aim_seen) return;
    // the marker over it: an arc that turns, and the point
    const ImVec2 p = InPicture(float(B().aim_x), float(B().aim_y));
    const float land = In(Key("marker", t.key), 0.2f), bob = ui.motion ? float(std::sin(ui.t * 5)) * 4 - (1 - land) * 30 : 0, my = p.y - 34 + bob;
    const ImU32 dark = IM_COL32(4, 7, 13, 220), col = can ? c::kGold : c::kWarn;
    ui.a *= land;
    const float spin = ui.motion ? float(ui.t * 1.6) : 0, cy = my - 26;
    for (int k = 0; k < 3; ++k) {
        const float a0 = spin + float(k) * 2.0944f;
        for (int pass = 0; pass < 2; ++pass) {
            ui.dl->PathArcTo({p.x * ui.s, cy * ui.s}, 19 * ui.s, a0, a0 + 1.35f, 14);
            ui.dl->PathStroke(Fade(pass ? col : dark, ui.a), 0, (pass ? 4.0f : 8.0f) * ui.s);
        }
    }
    Disc(p.x, cy, 7.5f, dark);
    Disc(p.x, cy, 5, col);
    Tri({p.x - 23, my - 1}, {p.x + 23, my - 1}, {p.x, my + 31}, dark);
    Tri({p.x - 16, my + 3}, {p.x + 16, my + 3}, {p.x, my + 25}, col);
    ui.a = keep;
}

/* ------------------------------------------------------------- the turns, the event slot */
constexpr float kNow = 108, kNext_ = 70, kTile = 10, kGap = 20, kLine = kFoot - 18, kBase = kLine - 20, kDial = 45;    // the tiles stand on kBase

/* A tile leans to the right, the way time goes */
struct Lean {
    ImVec2 p[4];
    float cx, cy;
    Lean(float x, float y, float w, float h) : cx(x + w * 0.5f + h * 0.08f), cy(y + h * 0.5f) {
        const float s = h * 0.16f;
        p[0] = {x + s, y}, p[1] = {x + w + s, y}, p[2] = {x + w, y + h}, p[3] = {x, y + h};
    }
    void Outline(ImU32 col, float th) const {
        for (const ImVec2& q : p) ui.dl->PathLineTo({q.x * ui.s, q.y * ui.s});
        ui.dl->PathStroke(Fade(col, ui.a), ImDrawFlags_Closed, std::max(1.0f, th * ui.s));
    }
};

/* Somebody's turn.  size: the tile's height and width; now: it is this one's */
void Turn(const HudUnit& u, float x, float size, bool boosted, bool aimed, bool now) {
    const Lean t(x, kBase - size, size, size);
    const Lean shade(x + 4, kBase - size + 5, size, size);
    Poly(shade.p, 4, IM_COL32(4, 7, 13, 120));
    if (u.enemy) {
        const ImU32 col = u.kind == HUD_KIND_MECH ? c::kMech : u.kind == HUD_KIND_GNOSIS ? c::kGnosis : c::kBio;
        Poly(t.p, 4, IM_COL32(38, 24, 32, 250));
        const Lean low(x, kBase - size * 0.55f, size, size * 0.55f);
        Poly(low.p, 4, Fade(IM_COL32(150, 44, 48, 255), 0.45f));
        IconAt(KindIcon(u.kind), t.cx, t.cy - size * 0.03f, size * 0.6f, IM_COL32(240, 226, 226, 235));
        const Lean foot(x, kBase - 5, size, 5);
        Poly(foot.p, 4, col);
        PromptPs2(KindGlyph(u.kind, false), x + size - 21, kBase - 17, now ? 27.0f : 23.0f, c::kText);
        if (Foes() > 1) {
            char b[8];
            std::snprintf(b, sizeof b, "%d", u.id);
            Lit(now ? kNum : kLabel, x + size * 0.16f + (now ? 13 : 10), kBase - size + (now ? 19 : 15), c::kText, b, kC);
        }
    } else {
        Poly(t.p, 4, Mix(c::kInk, Tint(u.id), now ? 0.75f : 0.5f));
        const Picture p = Portrait(u.id);
        const float pw = size * 1.34f, ph = pw * 93 / 64;       // the eyes are 36 of 93 down in all of them
        const int v = now ? 255 : 214;
        if (p.tex) ImagePoly(p.tex, t.p, 4, {t.cx - pw * 0.5f, kBase - size + size * 0.46f - ph * 36 / 93, pw, ph}, IM_COL32(v, v, v, 255));
        else IconAt(ic::kUser, t.cx, t.cy, size * 0.5f, c::kText3);
        const Lean foot(x, kBase - 5, size, 5);
        Poly(foot.p, 4, Tint(u.id));
    }
    if (now) {
        t.Outline(c::kGold, 4);
        Lean(x - 5, kBase - size - 5, size + 10, size + 10).Outline(Fade(c::kGold, ui.motion ? 0.20f + 0.14f * float(std::sin(ui.t * 3.4)) : 0.25f), 4);
    } else {
        t.Outline(boosted ? c::kBoost : aimed ? c::kGold : IM_COL32(210, 226, 255, 90), boosted || aimed ? 3.0f : 1.5f);
    }
    if (boosted) {                              // it was taken with a boost
        const float r = now ? 16.0f : 13.0f, bx = t.p[1].x - r * 0.7f, by = kBase - size + r * 0.4f;
        Disc(bx, by, r + 2, IM_COL32(4, 7, 13, 220));
        Disc(bx, by, r, c::kBoost);
        IconAt(ic::kLightning, bx, by, r * 1.35f, c::kInk);
    }
    if (u.speed) {
        const float r = now ? 15.0f : 12.0f;
        Pace(u.speed, x + r * 0.75f, kBase - r * 0.8f, r, In(Key("speed", u.key, u.speed), 0.22f));
    }
    if (aimed) {                                // when the one under the cursor will act
        const float y = kBase - size - 12 + (ui.motion ? 2.5f * float(std::sin(ui.t * 5)) : 0);
        Tri({t.p[0].x + size * 0.5f - 11, y - 9}, {t.p[0].x + size * 0.5f + 11, y - 9}, {t.p[0].x + size * 0.5f, y + 5}, IM_COL32(4, 7, 13, 220));
        Tri({t.p[0].x + size * 0.5f - 8, y - 7}, {t.p[0].x + size * 0.5f + 8, y - 7}, {t.p[0].x + size * 0.5f, y + 2}, c::kGold);
    }
}

/* The event slot: a dial of the four, in the order they come.  It turns a step each turn, and what stands at its top counts. */
void Dial(float cx, float cy) {
    static int was = -1;
    static float steps;
    static double since = -10;
    const int now = B().slot & 3, paid = B().bonus;
    if (was < 0) steps = float(now);
    else if (now != was) steps += float((now - was) & 3), since = ui.t;
    was = now;
    const float turn = Ease(Key("dial"), steps, 9), land = ui.motion ? Out(float(ui.t - since) / 0.35f) : 1;
    const ImU32 col = SlotColour(now);
    if (now) Glow(cx, cy, kDial * 1.55f, kDial * 1.55f, Fade(col, 0.40f + (ui.motion ? 0.12f * float(std::sin(ui.t * 3)) : 0)));
    Disc(cx + 2, cy + 4, kDial + 5, IM_COL32(4, 7, 13, 96));
    Disc(cx, cy, kDial + 4, IM_COL32(9, 14, 27, 236));
    for (int k = 0; k < 4; ++k) {
        const float mid = (float(k) - turn) * 1.5707963f - 1.5707963f, half = 0.66f;
        const bool on = k == now;
        for (int pass = 0; pass < 2; ++pass) {
            ui.dl->PathArcTo({cx * ui.s, cy * ui.s}, (kDial - 2) * ui.s, mid - half, mid + half, 24);
            const ImU32 ink = k == HUD_SLOT_NONE ? IM_COL32(150, 166, 196, 255) : SlotColour(k);
            ui.dl->PathStroke(Fade(pass ? Fade(ink, on ? 1.0f : 0.42f) : IM_COL32(4, 7, 13, 200), ui.a), 0, (pass ? on ? 8.0f : 5.0f : 12.0f) * ui.s);
        }
    }
    if (now) IconAt(SlotIcon(now), cx, cy, 44 * (0.6f + 0.4f * land), Fade(col, land));
    else Text(kLabel, cx, cy, c::kText3, _("Event"), kC);
    char b[96];
    // TR: the %d is how many times over the points are paid
    TF(b, sizeof b, "Points x%d", paid > 1 ? paid : B().slot_mult);
    const char* name = now == HUD_SLOT_CRITICAL ? _("Critical up") : now == HUD_SLOT_BOOST ? _("Boost x3") : now == HUD_SLOT_POINTS ? b : "";
    if (*name) Lit(kRowB, cx, kLine, c::kText, name, kC);     // as large as the HUD's names: read from the couch
    if (paid) {                 // what it has just paid out
        const float t = float(Age(Key("paid", paid))), a = std::exp(-t * 3.2f);
        Ring(cx, cy, kDial + 60 * Out(t / 0.5f), Fade(paid == 1 ? c::kCrit : c::kPoints, a), 5);
        Disc(cx, cy, kDial - 7, Fade(IM_COL32_WHITE, 0.7f * std::exp(-t * 8)));
        Lit(kHead, cx, cy - kDial - 30 - 20 * Out(t / 0.4f), paid == 1 ? c::kCrit : c::kPoints, paid == 1 ? _("Critical!") : b, kC, 1 + 0.4f * std::exp(-t * 12));
    }
}

void Turns() {
    const int n = std::min(B().nturn, HUD_TURNS);
    if (n <= 0) return;
    const float wide = kNow + (n > 1 ? kGap - kTile : 0) + float(n - 1) * (kNext_ + kTile) + kNow * 0.16f, right = ui.W - ui.side;
    const float x0 = Ease(Key("turns x"), right - wide, 16), in = In(Key("turns", B().battle), 0.4f, 0.12f), keep = ui.a;
    ui.a *= in;
    const float dial = x0 - 30 - kDial;
    // the line they stand on, thinning out
    const float from = dial + kDial + 44;                   // beside the dial's own words
    GradH({from, kLine - 3, right - from, 7}, IM_COL32(6, 10, 20, 150), IM_COL32(6, 10, 20, 40));
    GradH({from, kLine - 1, right - from, 3}, IM_COL32(176, 206, 255, 230), IM_COL32(176, 206, 255, 90));

    // whose turn has just ended goes on to the left
    static HudUnit before, acting;
    static double gone = -10;
    if (const HudUnit* u = Unit(B().turn[0].key)) {
        if (acting.key && acting.key != u->key) before = acting, gone = ui.t;
        acting = *u;
    }
    if (const float t = float((ui.t - gone) / 0.22); ui.motion && t < 1 && before.key) {
        const float a = ui.a;
        ui.a *= (1 - t) * 0.8f;
        Turn(before, x0 - 70 * Out(t), kNow * (1 - 0.25f * t), false, false, false);
        ui.a = a;
    }
    for (int i = n - 1; i >= 0; --i) {
        const HudUnit* u = Unit(B().turn[i].key);
        if (!u) continue;
        int which = 0;                                      // a unit can stand there more than once
        for (int k = 0; k < i; ++k) which += B().turn[k].key == u->key;
        const bool now = i == 0, boosted = B().turn[i].boosted != 0;
        const float size = Ease(Key("tile size", u->key, which), now ? kNow : kNext_, 16);
        const float to = now ? 0 : kNow + kGap + float(i - 1) * (kNext_ + kTile), fresh = In(Key("tile", u->key, which), 0.28f, 0.03f * float(i)), a = ui.a;
        const float x = x0 + Ease(Key("tile x", u->key, which), to, 15) + (1 - fresh) * 70;
        ui.a *= fresh;
        Turn(*u, x, size, boosted, !now && B().aim == u->key && u->enemy, now);
        Solid({x, kBase - size, size, size});
        // on the line under it: what the slot will have for that turn
        const int slot = (B().slot + i) & 3;
        const float mx = x + size * 0.5f;
        if (now) {
            Disc(mx, kLine + 0.5f, 5, c::kGold);
        } else if (slot) {
            Disc(mx, kLine + 0.5f, 13, IM_COL32(9, 14, 27, 240));
            Ring(mx, kLine + 0.5f, 13, Fade(SlotColour(slot), 0.75f), 1.5f);
            IconAt(SlotIcon(slot), mx, kLine + 0.5f, 18, SlotColour(slot));
        } else {
            Disc(mx, kLine + 0.5f, 4, IM_COL32(170, 190, 224, 200));
        }
        ui.a = a;
    }
    // whose it is, by name
    const HudUnit& u = acting;
    char name[64];
    if (u.enemy && Foes() > 1) std::snprintf(name, sizeof name, "%s %d", u.name, u.id);
    else std::snprintf(name, sizeof name, "%s", u.name);
    const float come = In(Key("whose", u.key), 0.2f), a = ui.a;
    ui.a *= come;
    // over its tile, but within the screen: with one tile left a long name (Sophie Peithos) would run past the edge
    const float at = std::min(x0 + kNow * 0.16f, right - TextW(kRowB, name) - 4);
    Lit(kRowB, at - (1 - come) * 16, kBase - kNow - 24, u.enemy ? IM_COL32(255, 168, 154, 255) : c::kText, name);
    ui.a = a;
    Dial(dial, kBase - kDial - 4);
    Solid({dial - kDial, kBase - 2 * kDial - 4, 2 * kDial, 2 * kDial});
    if (Tells("Slot") || Tells("small slot")) Point({dial - kDial, kBase - 2 * kDial - 4, 2 * kDial, 2 * kDial + 30});
    else if (Tells("GTW")) Point({x0, kBase - kNow, right - x0, kNow + 32});
    ui.a = keep;
}

/* ------------------------------------------------------------- what can be done */
int MaskOf(int glyph) {   // the PS2 pad's bits
    return glyph == PM_GLYPH_SQUARE ? 0x0080 : glyph == PM_GLYPH_TRIANGLE ? 0x0010 : glyph == PM_GLYPH_CROSS ? 0x0040 : 0x0020;
}

int ActingAp() {
    const HudUnit* u = B().nturn > 0 ? Unit(B().turn[0].key) : nullptr;
    return u ? u->ap : 0;
}

constexpr float kRowGap = 7, kCap = 42;
/* A button's row: as high as its two lines need at their size ([display] text_size) */
float RowH() { return Step(kRowB, kMicro, 62); }

/* A figure over its unit, in the panel at a row's right */
void Cost(float x, float y, const char* unit, int v, ImU32 col) {
    char b[16];
    std::snprintf(b, sizeof b, "%d", v);
    Text(kNum, x, y + Step(kNum, kMicro, 22), col, b, kC);
    Text(kMicro, x, y + Step(kNum, kMicro, 46), c::kText3, unit, kC);
}

/* A button and what it does now.  caps: the room for the button's picture. */
void Move(const HudMove& m, const R& r, float caps, int i, bool costs) {
    const HudBattle& b = B();
    const int mask = MaskOf(m.glyph);
    const double hit = b.npressed && b.pressed[b.npressed - 1] == m.glyph ? Age(Key("press", b.npressed, m.glyph)) : 1;   // it was pressed just now
    const float down = ui.motion ? std::exp(-float(hit) * 11) : 0, keep = ui.a;
    const float in = In(Key("move", b.nturn > 0 ? b.turn[0].key : 0, i), 0.16f, 0.025f * float(i));
    ui.a *= in;
    const float slide = (1 - in) * -30;
    bool pressed = false;
    const bool over = m.can && Hovered(GPU_MOUSE_UI_PROMPT, mask, &pressed);
    const ImU32 col = safe::MoveKind(m.kind, m.kind == 2 ? kCommand : m.kind == 1 ? kEther : kPhysical);
    const float cw = PromptPs2(m.glyph, 0, 0, kCap, 0, false);
    const R q{r.x + slide, r.y, b.details ? r.w : caps + 24, r.h};
    Fill(q, IM_COL32(12, 18, 31, m.can ? 232 : 196), 13);
    const float light = Ease(Key("move over", i), over ? 1.0f : 0.0f, 20);
    if (m.can) GradH({q.x, q.y, q.w * 0.86f, q.h}, Fade(col, 0.42f + 0.16f * light), Fade(col, 0.02f));
    Edge(q, 13);
    Fill({q.x, q.y, 5, q.h}, m.can ? col : c::kText3);
    if (pressed) Fill(q, IM_COL32(255, 255, 255, 26), 13);
    if (down > 0.02f) Fill(q, Fade(c::kGold, 0.8f * down), 13);
    Solid(q);
    if (m.can) Hot(q, GPU_MOUSE_UI_PROMPT, mask);
    if (!m.can) ui.a *= 0.4f;
    PromptPs2(m.glyph, q.x + 14 + (caps - cw) * 0.5f, q.cy() + down * 5, kCap, c::kText);
    ui.a = keep * in;
    if (!b.details) { ui.a = keep; return; }
    const ImU32 ink = m.can ? c::kText : c::kText3;
    const float x = q.x + 14 + caps + 16;
    if (m.kind == 2) {
        Text(kRowB, x, q.cy(), ink, m.name, kL, q.w - 32);
        ui.a = keep;
        return;
    }
    float right = q.r() - 10;
    if (costs) {                // left to right: the ammunition left, EP, AP, as the tutorial reads them out
        const float cell = 56;
        const int lack = m.ap - ActingAp();
        // TR: AP is action points, the abbreviation under the cost of a move
        Cost(right - cell * 0.5f, q.y, _("AP"), m.ap, !m.can && lack > 0 ? c::kWarn : m.can ? c::kGold : c::kText3);
        right -= cell;
        if (m.ep > 0) Cost(right - cell * 0.5f, q.y, _("EP"), m.ep, m.can ? c::kEp : c::kText3), right -= cell;
        if (const float aw = std::max(cell, TextW(kMicro, _("Ammo")) + 14); m.ammo >= 0)   // the word is wider than its number at 150
            Cost(right - aw * 0.5f, q.y, _("Ammo"), m.ammo, !m.ammo ? c::kWarn : m.can ? c::kText : c::kText3), right -= aw;
        Line(right - 4, q.y + 12, right - 4, q.b() - 12, IM_COL32(255, 255, 255, 30), 1.5f);
        right -= 14;
    }
    Text(kRowB, x, q.y + Step(kRowB, kMicro, 21), ink, m.name, kL, right - x);
    std::string how = _(m.reach);   // English from the game (hud.c)
    for (const char* t : {m.type, m.element}) if (*t) how += std::string(xsg_lang_sep()) + _(t);
    char s[96];
    if (const int lack = m.ap - ActingAp(); !m.can && lack > 0) TF(s, sizeof s, "%d AP short", lack), how = s;
    else if (!m.can && m.out_of_reach) how = _("Out of reach");
    else if (!m.can && !m.ammo) how = _("Empty");
    if (*m.mount) how = std::string(m.mount) + "  \xc2\xb7  " + how;   // which arm or shoulder, also before "Empty": two may carry the same gun
    Text(kMicro, x, q.y + Step(kRowB, kMicro, 46), m.can ? c::kText2 : c::kText3, how.c_str(), kL, right - x);
    ui.a = keep;
}

/* [game] auto_battle's button, L3: no text of the game names it, so it has no PM_GLYPH_ */
constexpr int kAutoMask = 0x0200;
float AutoGlyph(float x, float cy, float h, bool draw) {
    if (ui.device == kMouse) return 0;   // a word to click, as the prompts beside it
    if (ui.device == kPad && PromptFamily() != 3)
        for (auto& [btn, m] : xsginput::PadBinds())
            if (m == kAutoMask)
                if (const float w = PadButton(xsginput::PromptOfPadButton(btn), x, cy, h, draw)) return w;
    const std::string key = xsginput::KeyNameFor(kAutoMask);
    return KeyCap(key.empty() ? "\xe2\x80\x93" : key.c_str(), x, cy, h, c::kText, draw);
}
/* As PromptLabel; while it plays, lit, with what takes the fight back */
void AutoPrompt(float x) {
    const bool on = B().auto_on != 0;
    const char* label = _("Auto battle");
    const float gw = AutoGlyph(0, 0, 25, false);
    const R r{x, kPrompts - PillH() * 0.5f, gw + (gw > 0 ? 9 : 0) + TextW(kLabel, label) + 21, PillH()};
    const bool over = Hovered(GPU_MOUSE_UI_PROMPT, kAutoMask);
    Fill(r, over ? IM_COL32(36, 50, 78, 235) : c::kPanel, 8);
    const float w = AutoGlyph(x + 10, kPrompts, 25, true);
    Text(kLabel, x + 10 + w + (w > 0 ? 9 : 0), kPrompts, on ? c::kGold : over ? c::kText : c::kText2, label);
    Hot(r, GPU_MOUSE_UI_PROMPT, kAutoMask);
    if (on) Text(kLabel, r.r() + 16, kPrompts, c::kText2, _("Press any button to take over"));
}

void Moves() {
    const HudBattle& b = B();
    static const int kOrder[4] = {PM_GLYPH_SQUARE, PM_GLYPH_TRIANGLE, PM_GLYPH_CIRCLE, PM_GLYPH_CROSS};
    float caps = 0;
    for (int g : kOrder) caps = std::max(caps, PromptPs2(g, 0, 0, kCap, 0, false));
    const float row = RowH(), top = kFoot - 48 - 4 * (row + kRowGap), w = caps + 30 + 412;
    int i = 0;
    for (int g : kOrder)
        for (int k = 0; k < b.moves && k < HUD_MOVES; ++k)
            if (b.move[k].glyph == g) {
                Move(b.move[k], {ui.side, top + float(i) * (row + kRowGap), w, row}, caps, i, true);
                ++i;
            }
    if (Tells("Button Display Panel")) Point({ui.side, top, w, float(i) * (row + kRowGap) - kRowGap});
    // the shoulder buttons
    const float at = ui.side + PromptLabel(PM_GLYPH_L1, ui.side, kPrompts, b.details ? _("Hide names") : _("Show names"), 0x0004) + 12;
    const float at2 = at + PromptLabel(PM_GLYPH_R1, at, kPrompts, _("Boost"), 0x0008, b.boosting != 0) + 12;
    if (b.auto_can) AutoPrompt(at2);

    // over them: the combination so far, and the techs that this turn's points still reach with what to press for them
    float y = top - 16;
    if (b.npressed) {
        const float cell = 46;
        for (int k = 0; k < 3; ++k) {
            const R q{ui.side + float(k) * (cell + 8), y - cell, cell, cell};
            Fill(q, IM_COL32(12, 18, 31, 226), 8);
            if (k >= b.npressed) { Stroke(q, k == b.npressed ? Fade(c::kGold, 0.55f) : c::kLine, 2, 8); continue; }
            Stroke(q, c::kGold, 2, 8);
            const float pop = 1 + (ui.motion ? 0.5f * std::exp(-float(Age(Key("chain", k, b.pressed[k]))) * 14) : 0);
            const float full = PromptPs2(b.pressed[k], 0, 0, 32, 0, false), h = std::min(32.0f, 32 * 40 / full) * pop;
            PromptPs2(b.pressed[k], q.cx() - PromptPs2(b.pressed[k], 0, 0, h, 0, false) * 0.5f, q.cy(), h, c::kText);
        }
        y -= cell + 14;
    }
    // each tech once, by the first way to it that is open now
    const HudCombo* way[HUD_COMBOS];
    int n = 0;
    for (int k = 0; b.details && k < b.ncombo && k < HUD_COMBOS; ++k) {
        const HudCombo& o = b.combo[k];
        bool open = o.ap <= ActingAp();
        for (int m = 0; m < b.moves && m < HUD_MOVES; ++m) if (b.move[m].glyph == o.glyph[0] && !b.move[m].can) open = false;
        for (int j = 0; j < n; ++j) if (!std::strcmp(way[j]->name, o.name)) open = false;
        if (open) way[n++] = &o;
    }
    if (!n) return;
    float keys = 0;
    for (int k = 0; k < n; ++k) {
        float kw = 0;
        for (int g = 0; g < way[k]->n && g < 3; ++g) kw += PromptPs2(way[k]->glyph[g], 0, 0, 27, 0, false) + 6;
        keys = std::max(keys, kw);
    }
    const float line = 38, h = float(n) * line + 40;
    const R r{ui.side, y - h, w, h};
    GradH({r.x, r.y, r.w, r.h}, IM_COL32(12, 18, 31, 226), IM_COL32(12, 18, 31, 0));
    Fill({r.x, r.y, 5, r.h}, c::kGold);
    Text(kMicro, r.x + 20, r.y + 20, c::kGold, _("Tech Attacks"));
    for (int k = 0; k < n; ++k) {
        const float in = In(Key("way", b.npressed, k), 0.14f, 0.03f * float(k)), keep = ui.a, mid = r.y + 36 + line * (float(k) + 0.5f);
        ui.a *= in;
        float x = r.x + 20 - (1 - in) * 16;
        const float names = x + keys + 12;
        for (int g = 0; g < way[k]->n && g < 3; ++g) x += PromptPs2(way[k]->glyph[g], x, mid, 27, c::kText) + 6;
        Text(kRow, names, mid, c::kText, way[k]->name);
        ui.a = keep;
    }
}

/* The two prompts under a list, at the left like the buttons it stands for. */
void Foot(const char* ok) {
    const float at = ui.side + PromptLabel(PM_GLYPH_CIRCLE, ui.side, kPrompts, ok, 0x0020) + 12;
    PromptLabel(PM_GLYPH_CROSS, at, kPrompts, _("Back"), 0x0040);
}

/* The battle's menu, where the buttons were */
void Menu() {
    static const struct { const char *name, *icon; int ap; } kCmd[] = {   // ap: what it takes; the tutorial says so
        {N_("Ether"), ic::kSparkle, 4}, {N_("Items"), ic::kFirstAidKit, 3}, {N_("Move"), ic::kSwap, 2}, {N_("Board the A.G.W.S."), ic::kRobot, 4},
        {N_("Leave the A.G.W.S."), ic::kSignOut, 0}, {N_("Guard"), ic::kShield, 2}, {N_("Act twice"), ic::kLightning, 6}};
    float names = 0;   // as wide as the longest at its size ([display] text_size)
    for (const auto& c : kCmd) names = std::max(names, TextW(kRow, _(c.name)));
    const float row_h = std::max(58.0f, LineH(kRow) + 26), h = 5 * row_h + 16;
    const R box{ui.side, kFoot - 48 - h, std::max(420.0f, names + 160), h};
    Panel(box);
    Solid(box);
    for (int i = 0; i < 5; ++i) {
        const auto& m = B().menu_row[i];
        const auto& cmd = kCmd[std::clamp(m.label, 0, 6)];
        const float in = In(Key("command", i), 0.15f, 0.025f * float(i)), keep = ui.a;
        ui.a *= in;
        const R r{box.x + 8 - (1 - in) * 26, box.y + 8 + float(i) * row_h, box.w - 16, row_h - 4};
        const bool can = m.can != 0, sel = i == B().menu_sel;
        const Look l = sel ? kFocus : Hovered(GPU_MOUSE_UI_BATTLE_CMD, i) ? kHover : kPlain;
        Slab(r, l);
        Icon(kIcoS, cmd.icon, r.x + 28, r.cy(), sel ? InkOf(l, can) : can ? kCommand : c::kText3);
        Text(kRow, r.x + 56, r.cy(), InkOf(l, can), _(cmd.name));
        if (!can && B().menu_why[i][0])   // a greyed one (the cursor passes it by) says why, where its cost was
            Text(kLabel, r.r() - 18, r.cy(), Fade(c::kWarn, 0.8f), B().menu_why[i], kRt);
        else if (cmd.ap) {
            const float uw = Text(kMicro, r.r() - 18, r.cy() + 2, Ink2Of(l, can), "AP", kRt);
            char b[8];
            std::snprintf(b, sizeof b, "%d", cmd.ap);
            Text(kNum, r.r() - 24 - uw, r.cy(), sel ? InkOf(l, can) : can ? c::kGold : c::kText3, b, kRt);
        }
        Hot(r, GPU_MOUSE_UI_BATTLE_CMD, i);
        ui.a = keep;
    }
    Foot(_("Choose"));
}

/* Ether or items under the party, in the game's own two columns; what the chosen one does at the lower left */
void Entries(float y) {
    static float scroll;
    const HudBattle& b = B();
    const int cols = std::clamp(b.list_cols, 1, 2), rows = (b.list_n + cols - 1) / cols, seen = 6;
    const float w = 410 * float(cols) + 36, row_h = 54;
    const int shown = std::clamp(rows, 1, seen);
    const float body = float(shown) * row_h, in = In(Key("entries", b.list), 0.16f), keep = ui.a;
    ui.a *= in;
    const R box{ui.side, y - (1 - in) * 18, w, body + 72};
    Panel(box);
    Solid(box);
    Icon(kIcoS, b.list == 1 ? ic::kSparkle : ic::kFirstAidKit, box.x + 32, box.y + 31, c::kGold);
    Text(kHead, box.x + 54, box.y + 31, c::kText, b.list == 1 ? _("Ether") : _("Items"));
    const float cw = (box.w - 28) / float(cols);
    for (int k = 0; k < cols; ++k) Text(kMicro, box.x + 14 + cw * float(k + 1) - 18, box.y + 38, c::kText3, b.list == 1 ? _("EP") : _("Owned"), kRt);
    const R area{box.x + 14, box.y + 60, box.w - 28, body};
    const float sel_y = float(b.list_sel / cols) * row_h, room = std::max(0.0f, float(rows) * row_h - body);
    static float want;
    want = std::clamp(want, sel_y + row_h * 2 - body, sel_y - row_h);
    if (body < row_h * 3) want = 0;
    want = std::clamp(want, 0.0f, room);
    if (Age(Key("list", b.list)) < 0.02) scroll = want = std::clamp(sel_y - body * 0.5f, 0.0f, room);
    scroll = ui.motion ? scroll + (want - scroll) * (1 - std::exp(-26 * ui.dt)) : want;
    if (std::fabs(want - scroll) < 0.5f) scroll = want;
    PushClip(area);
    for (int i = 0; i < b.list_n; ++i) {
        const HudEntry& e = b.entry[i];
        const R r{area.x + float(i % cols) * cw + 2, area.y + float(i / cols) * row_h - scroll, cw - 4, row_h - 4};
        if (r.b() < area.y || r.y > area.b()) continue;
        const Look l = i == b.list_sel ? kFocus : Hovered(GPU_MOUSE_UI_BATTLE_LIST, i) ? kHover : kPlain;
        Slab(r, l);
        char n[16];
        std::snprintf(n, sizeof n, "%d", e.count);
        const float nw = Text(kNum, r.r() - 16, r.cy(), l == kFocus ? InkOf(l, e.can != 0) : !e.can ? c::kText3 : b.list == 1 ? c::kEp : c::kText2, n, kRt);
        Text(kRow, r.x + 18, r.cy(), InkOf(l, e.can != 0), e.name, kL, r.w - 48 - nw);
        if (r.y >= area.y - 2 && r.b() <= area.b() + 6) Hot(r, GPU_MOUSE_UI_BATTLE_LIST, i);
    }
    PopClip();
    if (room > 0) {
        const float bh = body * body / (body + room);
        Fill({box.r() - 9, area.y, 4, body}, c::kWell);
        Fill({box.r() - 9, area.y + (body - bh) * scroll / room, 4, bh}, c::kText3);
    }
    if (b.list_sel >= 0 && b.list_sel < b.list_n && b.list_sel < HUD_LIST) {
        const float hw = std::min(w, 760.0f), text = Describe(kBody, 0, 0, hw - 52, 0, b.help, 3, false), h = 66 + text;
        const R r{ui.side, kFoot - 48 - h, hw, h};
        Panel(r);
        Fill({r.x, r.y, 5, r.h - 18}, c::kGold);
        // a greyed one says why, as the menus' items do
        const float ww = b.list_why[0] ? Text(kLabel, r.r() - 26, r.y + 29, c::kWarn, b.list_why, kRt) + 14 : 0;
        Text(kRowB, r.x + 26, r.y + 29, c::kText, b.entry[b.list_sel].name, kL, hw - 52 - ww);
        Describe(kBody, r.x + 26, r.y + 52, hw - 52, c::kText2, b.help, 3);
    }
    Foot(C_("verb", "Use"));
    ui.a = keep;
}

/* ------------------------------------------------------------- numbers over the units */
void Numbers() {
    for (const HudNumber& n : B().number) {
        if (!n.key) continue;
        const ImVec2 p = InPicture(float(n.x), float(n.y));
        const float t = float(Age(Key("num", n.key))), keep = ui.a;
        ui.a *= std::min(1.0f, t / 0.05f) * std::clamp(float(n.left) / 7, 0.0f, 1.0f);
        const float rise = 58 * (1 - std::exp(-t * 7)), y = p.y - rise;
        // the word says why it is so much, or so little; the number's size says it too
        static const char* const kTag[] = {nullptr, N_("Critical"), N_("Blocked"), N_("Status"), N_("Revived"), N_("Weak")};
        const bool strong = n.tag == HUD_TAG_CRITICAL || n.tag == HUD_TAG_WEAK;
        const float k = (n.kind == HUD_NUM_MISS ? 0.62f : strong ? 1.2f : n.tag == HUD_TAG_BLOCK ? 0.8f : 1) *
                        (1 + (ui.motion ? 0.35f * std::exp(-t * 16) : 0));   // it lands
        const ImU32 col = n.kind == HUD_NUM_HEAL ? c::kUp : n.kind == HUD_NUM_EP ? c::kEp : n.kind == HUD_NUM_MISS ? c::kText2 : c::kText;
        const std::string s = n.kind == HUD_NUM_MISS ? _("Miss") : (n.kind == HUD_NUM_HEAL && n.value >= 0 ? "+" : "") + Group(n.value);
        Lit(kTitle, p.x, y, col, s.c_str(), kC, k);
        if (n.tag > 0 && n.tag < 6) Lit(kHead, p.x, y - 24 - 30 * k, strong ? c::kCrit : c::kText2, _(kTag[n.tag]), kC, strong ? 1.1f : 0.85f);
        ui.a = keep;
    }
}

}  // namespace

void BattleDraw() {
    const float keep = ui.a;
    ui.a *= Smooth(float(Age(Key("battle", B().battle)) / 0.35));
    Numbers();
    const float under = Party();
    Target(Ease(Key("aim"), B().aim && Unit(B().aim) && !B().list ? 1.0f : 0.0f, 20), under);
    Turns();
    if (B().list) Entries(under);
    else if (B().menu) Menu();
    else if (B().moves >= 0) Moves();
    else if (B().auto_on) AutoPrompt(ui.side);
    ui.a = keep;
}

}  // namespace xsgui
