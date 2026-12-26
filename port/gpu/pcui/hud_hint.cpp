/* The native PC UI: a short hint the first time a control is of use ([game] hints): moving, talking, the menu, the large map,
 * pause, the third-person camera, and in a fight choosing a target.  One at a time, small, at the foot of the field.
 *
 * Each one is done once the player has done what it says, shown or not: who finds a control alone never reads its hint.
 * Done ones stay done in settings.ini ([game] hints_done, a bit each).  One that is ignored goes after a while and comes
 * back later, three times at most.  A hint waits for the field to be the player's (pm_log.h PmLogHud.field: no event,
 * talk, fight, minigame or window), and for no dialog and no page of the game's own tutorial; the fight's waits for the
 * choice of an attack. */
#include "app.h"
#include "clear.h"
#include "pcui.h"

#include "../menu/cfg.h"
#include "../ui/hud.h"
#include "../ui/prompts.h"
#include "../xsg_input.h"

#include <SDL3/SDL_gamepad.h>

#include <algorithm>
#include <cstdlib>
#include <string>

namespace pcui {
namespace {

/* In the order they come: each waits for the ones before it, but the fight's, which has a place of its own */
enum Tip { kMove, kLook, kTalk, kMenu, kMap, kPause, kTarget, kShort, kTips };   // (their bits are kept: new ones at the end)
constexpr float kWait[kTips] = {4, 2, 8, 20, 20, 25, 1.5f, 30};   // seconds of the field (the choice of an attack) before it shows
constexpr float kLife = 12, kIn = 0.3f, kOut = 0.4f, kDoneFor = 1.1f;
constexpr int kTries = 3;
constexpr float kFoot = 150, kH = 64;                     // the card's foot above the window's, its height

constexpr uint32_t kPadArrows = 0xf000, kCircle = 0x0020;   // SCE_PAD: up, right, down, left; the confirm button

uint32_t g_done;
bool g_loaded;
int g_tip = -1;
double g_t0, g_done_t = -1;      // when it came, when it was done while showing
int g_tries[kTips];
double g_calm;                   // how long the field (the fight's choice) has been the player's
bool g_have;
uint32_t g_was_buttons;
double g_look_x, g_look_y;
double g_talk_t = -100;          // confirm pressed in the field
int g_aim;                       // the enemy last under the target cursor

bool IsDone(int t) { return g_done >> t & 1; }
void SetDone(int t) {
    if (IsDone(t)) return;
    g_done |= 1u << t;
    xsgcfg::Set("game.hints_done", std::to_string(g_done));
}

int Enemies(const HudBattle& b) {
    int n = 0;
    for (const HudUnit& u : b.enemy) n += u.key && !u.dead;
    return n;
}

/* What the player can do now, and what they have just done */
struct Now { bool field, fight; };

Now Watch(double now) {
    PmLogHud h{};
    const bool linked = LinkGoal(&h);
    const bool free_ = !Active() && !xsgui::MapUp() && !xsgui::hud.text && !xsgui::hud.message;
    Now n{linked && h.field && free_ && !xsgui::hud.battle, false};
    const HudBattle* b = xsgui::hud.battle;
    n.fight = b && free_ && b->moves >= 0 && b->aim && !b->list && !b->menu && Enemies(*b) >= 2;

    uint8_t st[4];
    const uint32_t buttons = xsginput::Given(st), pressed = buttons & ~g_was_buttons;
    g_was_buttons = buttons;
    const auto off = [](uint8_t v) { return std::abs(int(v) - 0x80) > 0x30; };
    if (n.field && (off(st[2]) || off(st[3]) || (buttons & kPadArrows))) SetDone(kMove);
    if (n.field && (pressed & kCircle)) g_talk_t = now;
    if (linked && !h.field && now - g_talk_t < 1.5 && S().core.screen == PM_SCREEN_NONE) SetDone(kTalk);   // it began a talk or a look
    if (S().core.screen == PM_SCREEN_CAMP) SetDone(kMenu);
    if (xsgui::MapUp()) SetDone(kMap);
    if (S().core.screen == PM_SCREEN_SYSTEM && S().core.arg) SetDone(kPause);
    double lx, ly;
    xsginput::LookSums(&lx, &ly);
    if (n.field && xsginput::Looking() && (lx != g_look_x || ly != g_look_y || off(st[0]) || off(st[1]))) SetDone(kLook);
    g_look_x = lx, g_look_y = ly;
    if (b && b->aim) {
        bool enemy = false;
        for (const HudUnit& u : b->enemy) enemy = enemy || (u.key == b->aim);
        if (enemy && g_aim && b->aim != g_aim) SetDone(kTarget);
        if (enemy) g_aim = b->aim;
    }
    if (!b) g_aim = 0;
    return n;
}

/* The tip may come now */
bool Fits(int t, const Now& n) {
    switch (t) {
    case kTarget: return n.fight;
    case kLook: return n.field && xsginput::Looking();
    case kMap: return n.field && xsgui::MapReady() && (ui.device != kPad || xsginput::ActPad(xsginput::kLargeMap) >= 0);
    case kShort: return n.field && ui.device == kPad && xsginput::ViewShortcuts();   // View and the d-pad, on a pad only
    default: return n.field;
    }
}
bool Waits(int t) {             // for one before it
    for (int i = 0; i < t && t != kTarget; ++i)
        if (i != kTarget && !IsDone(i) && (i != kLook || xsginput::Looking()) && (i != kMap || xsgui::MapReady())) return true;
    return false;
}

/* The mouse walks and uses things (port/docs/MOUSE.md), unless the third-person camera has it */
bool MouseWay() { return ui.device == kMouse && !xsginput::Looking(); }

const char* Says(int t) {
    switch (t) {
    case kMove: return MouseWay() ? _("Hold to walk. Click people and things to use them. Right-click shoots") : _("Move");
    case kLook: return ui.device == kPad ? _("Look around") : _("Look around. The wheel zooms");
    case kTalk: return _("Talk to people, look at things");
    case kMenu: return _("Menu: party, equipment, items, saves");
    case kMap: return MouseWay() ? _("Map of the area: click the small map") : _("Map of the area");   // pointer.cpp: the minimap takes a click
    case kPause: return _("Pause and settings");
    case kTarget: return _("Choose another target");
    // TR: View held, then a direction of the d-pad; the arrows are the d-pad's
    case kShort: return _("Hold, then \xe2\x86\x91 goal, \xe2\x86\x93 heal, \xe2\x86\x90 quick save, \xe2\x86\x92 fast-forward");
    default: return "";
    }
}

/* The buttons or keys it is about, at x; returns their width */
float Keys(int t, float x, float cy, float h, bool draw) {
    const ImU32 col = c::kText;
    const bool pad = ui.device == kPad;
    const bool force = pad && xsgui::PromptFamily() == 3;     // a pad in use whose kind is not known yet
    if (force) xsgui::PromptForce(xsginput::Layout());
    float w = 0;
    const auto glyph = [&](int g) { w += PromptPs2(g, x + w, cy, h, col, draw) + h * 0.18f; };
    switch (t) {
    case kMove:
    case kTalk:
    case kMenu:
        if (MouseWay()) {   // left: walk, talk, use; middle: the menu
            w += PadButton(t == kMenu ? xsgui::kMouseMiddle : xsgui::kMouseLeft, x, cy, h, draw) + h * 0.18f;
            break;
        }
        glyph(t == kMove ? (pad ? PM_GLYPH_LSTICK : PM_GLYPH_DPAD) : t == kTalk ? PM_GLYPH_CIRCLE : PM_GLYPH_TRIANGLE);
        break;
    case kLook:
        if (pad) glyph(PM_GLYPH_RSTICK);
        else {
            if (draw) Icon(kIcoS, ic::kMouse, x + h * 0.5f, cy, col);
            w += h + h * 0.18f;
        }
        break;
    case kMap: {
        const int b = xsginput::ActPad(xsginput::kLargeMap);
        const float k = pad && b >= 0 ? PadButton(xsginput::PromptOfPadButton(b), x, cy, h, draw)
                        : MouseWay() ? PadButton(xsgui::kMouseLeft, x, cy, h, draw) : 0;
        w += (k > 0 ? k : KeyCap(xsginput::KeyNameFor(xsginput::kAct | xsginput::kLargeMap).c_str(), x, cy, h, col, draw)) + h * 0.18f;
        break;
    }
    case kPause: {
        const float k = pad ? PadButton(xsgui::kBack, x, cy, h, draw) : 0;
        const std::string esc = xsginput::KeyNameFor(xsginput::kAct | xsginput::kPauseMenu);
        w += (k > 0 ? k : KeyCap(esc.empty() ? "F1" : esc.c_str(), x, cy, h, col, draw)) + h * 0.18f;
        break;
    }
    case kShort:
        if (const float k = PadButton(xsgui::kBack, x, cy, h, draw); k > 0) w += k;
        else w += KeyCap(xsginput::PadLabel(SDL_GAMEPAD_BUTTON_BACK).c_str(), x, cy, h, col, draw);   // Share, Create
        if (draw) Text(kRow, x + w + h * 0.3f, cy, c::kText2, "+", kC);
        w += h * 0.6f;
        glyph(PM_GLYPH_DPAD);
        break;
    case kTarget:
        if (pad) glyph(PM_GLYPH_DPAD);
        else glyph(PM_GLYPH_LEFT), glyph(PM_GLYPH_RIGHT);
        break;
    default: break;
    }
    if (force) xsgui::PromptForce(-1);
    return std::max(0.0f, w - h * 0.18f);
}

/* How far it is in, 0..1 */
float Shows(double now) {
    if (g_tip < 0) return 0;
    const float age = float(now - g_t0);
    const float end = g_done_t >= 0 ? float(g_done_t - g_t0) + kDoneFor : kLife;
    if (age > end) return 0;
    if (!ui.motion) return 1;
    return std::clamp(std::min(age / kIn, (end - age) / kOut), 0.0f, 1.0f);
}

}  // namespace

bool HintUp(double now) {
    ui.t = now;
    if (!xsgcfg::GetBool("game.hints") || !xsgcfg::ModernUi()) return g_have = false;
    if (!g_loaded) g_loaded = true, g_done = uint32_t(std::strtoul(xsgcfg::Get("game.hints_done").c_str(), nullptr, 10));
    const Now n = Watch(now);
    const bool any = n.field || n.fight;
    g_calm = any ? g_calm + ui.dt : 0;
    if (g_tip >= 0) {
        if (IsDone(g_tip) && g_done_t < 0) g_done_t = now;
        if (!Fits(g_tip, n) && g_done_t < 0) {          // cut short: it comes again
            if (now - g_t0 < kLife * 0.5) --g_tries[g_tip];
            g_tip = -1;
        } else if (Shows(now) <= 0 && now - g_t0 > kIn) {
            if (g_done_t < 0 && g_tries[g_tip] >= kTries) SetDone(g_tip);   // ignored thrice: it does not nag
            g_tip = -1;
            g_calm = 0;
        }
    }
    if (g_tip < 0)
        for (int t = 0; t < kTips; ++t)
            if (!IsDone(t) && !Waits(t) && Fits(t, n) && g_calm >= kWait[t]) {
                g_tip = t, g_t0 = now, g_done_t = -1, ++g_tries[t];
                break;
            }
    g_have = g_tip >= 0 && Fits(g_tip, n);
    return g_have;
}

void HintDraw() {
    if (!g_have) return;
    const float k = Shows(ui.t);
    if (k <= 0) return;
    const char* say = Says(g_tip);
    const float kh = 36, kw = Keys(g_tip, 0, 0, kh, false), tw = TextW(kRow, say);
    const float w = 4 + 26 + kw + 20 + tw + 30, x = (ui.W - w) * 0.5f, y = 1080 - kFoot - kH;
    const R spot{x - 12, y - 12, w + 24, kH + 24};
    const Place p = Clear(Key("clear hint"), &spot);
    if (p.held) g_t0 = std::max(g_t0, ui.t - kIn);     // waiting for the text: its time does not run
    const float keep = ui.a;
    ui.a *= k * p.show;
    const R r{x, y + (ui.motion ? (1 - Out(k)) * 18 : 0), w, kH};
    Fill(r, IM_COL32(20, 28, 46, 236), 12);
    Edge(r, 12);
    const float done = g_done_t >= 0 ? Smooth(float(ui.t - g_done_t) / 0.25f) : 0;
    Fill({r.x, r.y, 4, r.h}, Mix(c::kGold, c::kUp, done));
    const float kx = r.x + 4 + 26;
    if (done < 1) {
        const float a = ui.a;
        ui.a *= 1 - done;
        Keys(g_tip, kx, r.cy(), kh, true);
        ui.a = a;
    }
    if (done > 0) {
        const float a = ui.a;
        ui.a *= done;
        Icon(kIcoS, ic::kCheckCircle, kx + kw * 0.5f, r.cy(), c::kUp);
        ui.a = a;
    }
    Text(kRow, kx + kw + 20, r.cy(), done > 0 ? Mix(c::kText, c::kText2, done) : c::kText, say);
    ui.a = keep;
}

void HintShortcutUsed() { SetDone(kShort); }

void HintsAgain() {
    g_done = 0, g_loaded = true, g_tip = -1, g_calm = 0;
    for (int& t : g_tries) t = 0;
    xsgcfg::Set("game.hints_done", "0");
}

}  // namespace pcui
