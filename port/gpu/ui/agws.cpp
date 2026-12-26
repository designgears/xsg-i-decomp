/* The A.G.W.S. Battle: its title, what each key does, the choice of a machine and its weapons, the fight.  See hud.h.
 *
 * The machine to choose is the game's own model, in the middle of the picture; the lists stand beside it.  In the fight
 * everything sits against the window's edges but the sights, which are on the target. */
#include "hud.h"

#include "../menu/cfg.h"
#include "../pcui/app.h"
#include "../pcui/color_safe.h"
#include "../pcui/icons.h"
#include "../xsg_input.h"
#include "art.h"
#include "gpu_ipc.h"
#include "pm.h"
#include "prompts.h"

#include <algorithm>
#include <functional>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace xsgui {
using namespace pcui;

namespace {

const HudRg& G() { return *hud.rg; }

constexpr float kTop = 92, kFoot = 1080 - 40;       // the page's name; the prompts' line
constexpr int kTabs = 100;                          // XSG_UI_RG: 100 + a slot

const char* const kSlot[3] = {N_("Left hand"), N_("Right hand"), N_("Both hands")};
const char* KindIcon(int kind) {
    return kind == HUD_ARM_BLADE ? ic::kSword : kind == HUD_ARM_SHIELD ? ic::kShield : kind == HUD_ARM_BEAM ? ic::kLightning : kind == HUD_ARM_GUN ? ic::kCrosshair : ic::kHandFist;
}

/* ------------------------------------------------------------- what does it: a key, a mouse button, the pad's button */
/* The mouse with one of its buttons down: 1 left, 2 right, 3 middle; 0: the whole mouse moves */
float MouseGlyph(int button, float x, float cy, float h, bool draw) {
    static const int kPic[] = {kMouseMove, kMouseLeft, kMouseRight, kMouseMiddle};
    return PadButton(kPic[button], x, cy, h, draw);
}
/* The prompts' family is the pad's here: for a column beside the keys', and for the second player */
struct AsPad {
    const Device was = ui.device;
    AsPad() { ui.device = kPad; if (PromptFamily() == 3) PromptForce(xsginput::Layout()); }
    ~AsPad() { ui.device = was; PromptForce(-1); }
};
int MaskGlyph(uint32_t mask) {
    static const struct { uint32_t m; int g; } k[] = {{1, PM_GLYPH_L2}, {2, PM_GLYPH_R2}, {4, PM_GLYPH_L1}, {8, PM_GLYPH_R1},
                                                      {0x10, PM_GLYPH_TRIANGLE}, {0x20, PM_GLYPH_CIRCLE}, {0x40, PM_GLYPH_CROSS}};
    for (auto& e : k) if (e.m == mask) return e.g;
    return 0;
}
int MouseOf(int act) { return act == HUD_DO_LEFT ? 1 : act == HUD_DO_RIGHT ? 2 : act == HUD_DO_BOTH ? 3 : 0; }
float KeyOf(int act, float x, float cy, float h, ImU32 col, bool draw = true) {
    const std::string key = xsginput::KeyNameFor(xsginput::kFight | uint32_t(act));
    return KeyCap(key.empty() ? "\xe2\x80\x93" : key.c_str(), x, cy, h, col, draw);
}
float PadOf(int act, float x, float cy, float h, ImU32 col, bool draw = true) {
    const AsPad pad;
    return PromptPs2(MaskGlyph(xsginput::FightPad(xsginput::kFight | uint32_t(act))), x, cy, h, col, draw);
}
/* The one to show in the fight */
float DoesIt(int act, bool pad, float x, float cy, float h, ImU32 col, bool draw = true) {
    if (G().two_sticks) {
        const int g = act == HUD_DO_LEFT ? PM_GLYPH_L1 : act == HUD_DO_RIGHT ? PM_GLYPH_R1 : 0;
        if (g) return PromptPs2(g, x, cy, h, col, draw);
        if (act != HUD_DO_BOTH) return 0;
        const float w = PromptPs2(PM_GLYPH_L1, x, cy, h, col, draw) + 5;
        return w + PromptPs2(PM_GLYPH_R1, x + w, cy, h, col, draw);
    }
    if (pad) return PadOf(act, x, cy, h, col, draw);
    if (MouseOf(act) && xsginput::FightByMouse()) return MouseGlyph(MouseOf(act), x, cy, h, draw);
    return KeyOf(act, x, cy, h, col, draw);
}

/* ------------------------------------------------------------- pieces */
void Back_(ImU32 col = IM_COL32(6, 9, 16, 255)) { Fill({0, 0, ui.W, ui.H}, col); }

/* The prompts at the foot, against the right edge */
struct Foot {
    float right = ui.page.r();
    void operator()(int glyph, const char* label, int mask) {
        right -= PromptW(glyph, label);
        PromptLabel(glyph, right, kFoot - 12, label, mask);
        right -= 16;
    }
};

/* what: a text in lower case, its first letter capitalised when it stands alone (an ASCII one; the others as they are) */
const char* Whose(char* b, size_t n, const char* what) {
    if (G().players < 2) {
        std::snprintf(b, n, "%s", what);
        if (what[0] >= 'a' && what[0] <= 'z') b[0] = char(b[0] - 32);
        return b;
    }
    TF(b, n, "Player %d: %s", G().player + 1, what);
    return b;
}

/* ------------------------------------------------------------- the title */
void Title() {
    struct Entry { const char *name, *icon, *what; };
    static const Entry kEntry[HUD_RG_ROWS] = {
        {N_("Fight"), ic::kSword, N_("Defeat four opponents in a row, best of three rounds each.")},
        {N_("Fight (hard mode)"), ic::kSkull, N_("The same opponents with better pilots and fixed weapons.")},
        {N_("Two players"), ic::kUsers, N_("Split-screen versus for two players.")},
        {N_("Controls"), ic::kGameController, N_("View the controls.")},
        {N_("Exit"), ic::kSignOut, N_("Return to the game.")}};
    Back_(IM_COL32(0, 0, 0, 255));
    const float in = float(G().fade) / 1000;
    if (const ImTextureID pic = ArtImage(2)) {      // the machine on the left, fading out to the right by itself
        const float w = 1440;
        Image(pic, {ui.scene, 0, w, ui.H}, {0, 0}, {1, 1}, IM_COL32(int(230 * in), int(230 * in), int(230 * in), 255));
        // (its picture is cut off at its left side: hidden by the window's edge, or else faded out)
        if (ui.scene > 1) GradH({ui.scene - 1, 0, 260, ui.H}, IM_COL32(0, 0, 0, 255), IM_COL32(0, 0, 0, 0));
    }
    const float keep = ui.a, x = std::max(ui.W * 0.5f, 690.0f), w = 460, h = 58;
    ui.a *= in * Smooth(float(Age(Key("rg title")) / 0.15));
    TextAt(kTitle, 1.35f, x, 330, c::kText, _("A.G.W.S. Battle"));
    int n = 0;
    for (int i = 0; i < HUD_RG_ROWS; ++i) n += G().rows >> i & 1;
    const R box{x, 412, w, float(n) * h + 16};
    Panel(box);
    Solid(box);
    float y = box.y + 10;
    for (int i = 0; i < HUD_RG_ROWS; ++i) {
        if (!(G().rows >> i & 1)) continue;
        const R r{box.x + 10, y, w - 20, h - 4};
        const bool can = i != HUD_RG_ROW_TWO || xsgui::HudPads() > 0;
        const Look l = i == G().sel ? kFocus : Hovered(GPU_MOUSE_UI_RG, i) ? kHover : kPlain;
        Slab(r, l);
        Icon(kIcoS, kEntry[i].icon, r.x + 32, r.cy(), Ink2Of(l, can));
        Text(kRow, r.x + 62, r.cy(), InkOf(l, can), _(kEntry[i].name));
        Hot(r, GPU_MOUSE_UI_RG, i);
        y += h;
    }
    const int s = std::clamp(G().sel, 0, HUD_RG_ROWS - 1);
    const bool lone = s == HUD_RG_ROW_TWO && xsgui::HudPads() == 0;
    Para(kBody, x + 2, box.b() + 22, std::min(560.0f, ui.W - x - 60), lone ? c::kWarn : c::kText2,
         lone ? _("Connect a controller for the second player.") : _(kEntry[s].what), 2);
    Foot f;
    f(PM_GLYPH_CROSS, _("Exit"), 0x0040);
    f(PM_GLYPH_CIRCLE, _("Choose"), 0x0020);
    ui.a = keep;
}

/* ------------------------------------------------------------- what each key does */

/* The pairs of buttons of the tank controls, as whole sentences with places for their pictures */
template <class G, class P> void Both(G& glued, P& ps2) {
    // TR: %s, %s: two buttons' pictures (L1, R1), pressed together
    glued(_("%s and %s"), [&] { ps2(PM_GLYPH_L1); }, [&] { ps2(PM_GLYPH_R1); });
}
template <class G, class P> void Throw(G& glued, P& ps2) {
    // TR: four buttons' pictures: L1 and L2 together, or R1 and R2 together
    glued(_("%s and %s, or %s and %s"), [&] { ps2(PM_GLYPH_L1); }, [&] { ps2(PM_GLYPH_L2); }, [&] { ps2(PM_GLYPH_R1); }, [&] { ps2(PM_GLYPH_R2); });
}

void Controls() {
    struct Does { const char *name, *note; int act; const char* sticks; };
    static const Does kDoes[] = {
        {N_("Walk"), "", 0, N_("Both sticks in one direction")},
        {N_("Turn"), "", HUD_DO_TURN_LEFT, N_("One stick up, the other down")},
        {N_("Left weapon"), "", HUD_DO_LEFT, ""},
        {N_("Right weapon"), "", HUD_DO_RIGHT, ""},
        {N_("Combined weapon"), N_("If this slot is empty, some pairs of weapons have a combined attack."), HUD_DO_BOTH, ""},
        {N_("Boost"), N_("Tap to dash. Hold to keep boosting while the booster lasts."), HUD_DO_BOOST, ""},
        {N_("Jump"), N_("Also turns you toward the opponent."), HUD_DO_JUMP, N_("The sticks apart")},
        {N_("Brake"), "", HUD_DO_BRAKE, N_("The sticks together")},
        {N_("Drop weapon"), N_("You move faster without its weight. Empty weapons are dropped when you fire them."), HUD_DO_THROW, ""},
        {N_("Pause"), "", -1, ""}};
    static int flips = -1;                          // the game counts the presses that change the controls (rg_help.c)
    if (flips >= 0 && flips != G().sel) xsgcfg::Set("game.agws_controls", G().two_sticks ? "pc" : "sticks");
    flips = G().sel;
    Back_();
    const float keep = ui.a, in = float(G().fade) / 1000;
    ui.a *= in * Smooth(float(Age(Key("rg controls")) / 0.12));
    const R page = ui.page;
    Text(kTitle, page.x, kTop, c::kText, _("Controls"));
    const bool sticks = G().two_sticks != 0;
    constexpr float row = 76;
    const int n = int(std::size(kDoes));
    const R box{page.x, 150, page.w, row * float(n) + 64};
    Panel(box);
    const float c1 = box.x + box.w * 0.52f, c2 = box.x + box.w * 0.78f;
    Text(kLabel, c1, box.y + 32, c::kText3, sticks ? _("Keyboard") : _("Keyboard and mouse"));
    Text(kLabel, c2, box.y + 32, c::kText3, _("Controller"));
    float y = box.y + 56;
    for (const Does& d : kDoes) {
        const float mid = y + row * 0.5f, name = *d.note ? mid - 14 : mid, h = 30;
        Line(box.x + 24, y, box.r() - 24, y, c::kLine);
        Text(kRow, box.x + 28, name, c::kText, _(d.name));
        if (*d.note) Text(kLabel, box.x + 28, mid + 17, c::kText2, _(d.note), kL, c1 - box.x - 48);
        float x = c1;
        auto cap = [&](const char* s) { x += KeyCap(s, x, mid, h, c::kText) + 7; };
        auto ps2 = [&](int g) { x += PromptPs2(g, x, mid, h, c::kText) + 7; };
        auto word = [&](const char* s) { x += Text(kLabel, x + 2, mid, c::kText2, s) + 12; };
        // a sentence with places for the buttons' pictures (%s, or %1$s %2$s to put them in another order): its words
        // between the pictures, in the sentence's order
        auto glued = [&](const char* pattern, auto&&... draw) {
            const std::function<void()> slot[] = {draw...};
            std::string piece;
            int next = 0;
            auto flush = [&] {
                size_t a = piece.find_first_not_of(' '), b = piece.find_last_not_of(' ');
                if (a != std::string::npos) word(piece.substr(a, b - a + 1).c_str());
                piece.clear();
            };
            for (const char* p = pattern; *p; ++p) {
                int at = -1;
                if (p[0] == '%' && p[1] == 's') at = next++, ++p;
                else if (p[0] == '%' && p[1] >= '1' && p[1] <= '9' && p[2] == '$' && p[3] == 's') at = p[1] - '1', p += 3;
                else if (p[0] == '%' && p[1] == '%') piece += '%', ++p;
                else piece += *p;
                if (at < 0) continue;
                flush();
                if (at < int(sizeof...(draw))) slot[at]();
            }
            flush();
        };
        // the keyboard and the mouse
        const Device was = ui.device;
        ui.device = kKeyboard;
        if (d.act == 0 && !sticks) {
            for (int g : {PM_GLYPH_UP, PM_GLYPH_LEFT, PM_GLYPH_DOWN, PM_GLYPH_RIGHT}) ps2(g);
        } else if (d.act < 0) {
            ps2(PM_GLYPH_START);
        } else if (sticks) {
            if (d.act == HUD_DO_LEFT) ps2(PM_GLYPH_L1);
            else if (d.act == HUD_DO_RIGHT) ps2(PM_GLYPH_R1);
            else if (d.act == HUD_DO_BOTH) Both(glued, ps2);
            else if (d.act == 0) for (int g : {PM_GLYPH_UP, PM_GLYPH_LEFT, PM_GLYPH_DOWN, PM_GLYPH_RIGHT}) ps2(g);
            else if (d.act == HUD_DO_THROW) Throw(glued, ps2);
            // TR: %s, %s: two keys' pictures
            else if (d.act == HUD_DO_BOOST) glued(_("%s or %s"), [&] { cap(xsginput::KeyNameFor(0x0200).c_str()); }, [&] { cap(xsginput::KeyNameFor(0x0400).c_str()); });
            else word(_("Only with two sticks"));
        } else if (d.act == HUD_DO_TURN_LEFT) {
            auto keys = [&] { x += KeyOf(HUD_DO_TURN_LEFT, x, mid, h, c::kText) + 7; x += KeyOf(HUD_DO_TURN_RIGHT, x, mid, h, c::kText) + 7; };
            // TR: the first %s: the mouse's picture; the second: the two keys that turn
            if (xsgcfg::GetBool("mouse.enabled")) glued(_("%s moved, or %s"), [&] { x += MouseGlyph(0, x, mid, h, true) + 8; }, keys);
            else keys();
        } else if (d.act == HUD_DO_THROW) {
            // TR: %s: the picture of the key that drops; the weapon's button is the one that fires it
            glued(_("%s and the weapon's button"), [&] { x += KeyOf(d.act, x, mid, h, c::kText) + 7; });
        } else {
            auto key = [&] { x += KeyOf(d.act, x, mid, h, c::kText) + 7; };
            // TR: %s, %s: a mouse button's picture, then a key's
            if (MouseOf(d.act) && xsgcfg::GetBool("mouse.enabled")) glued(_("%s or %s"), [&] { x += MouseGlyph(MouseOf(d.act), x, mid, h, true) + 8; }, key);
            else key();
        }
        // the gamepad
        x = c2;
        ui.device = was;
        const AsPad pad;
        if (sticks && *d.sticks) word(_(d.sticks));
        else if (d.act == 0) word(_("Left stick"));
        else if (d.act == HUD_DO_TURN_LEFT) word(_("Right stick"));
        else if (d.act < 0) ps2(PM_GLYPH_START);
        else if (sticks) {
            if (d.act == HUD_DO_LEFT) ps2(PM_GLYPH_L1);
            else if (d.act == HUD_DO_RIGHT) ps2(PM_GLYPH_R1);
            else if (d.act == HUD_DO_BOTH) Both(glued, ps2);
            else if (d.act == HUD_DO_BOOST) word(_("Click a stick, hold both to keep going"));
            else Throw(glued, ps2);
        } else {
            auto button = [&] { x += PadOf(d.act, x, mid, h, c::kText) + 7; };
            if (d.act == HUD_DO_THROW) glued(_("%s and the weapon's button"), button);
            else button();
        }
        y += row;
    }
    Text(kBody, box.x + 2, box.b() + 34, c::kText2,
         sticks ? _("The original PS2 controls: each stick drives one side, like a tank.")
                : _("You can change the keys in Settings, Controls."), kL, ui.page.w * 0.5f);
    Foot f;
    f(PM_GLYPH_CROSS, _("Back"), 0x0040);
    f(PM_GLYPH_SQUARE, sticks ? _("Switch to modern controls") : _("Switch to tank controls"), 0x0080);
    ui.a = keep;
}

/* ------------------------------------------------------------- choosing a machine */
void Figure(float x, float w, float mid, const char* name, const char* value, float part, uint64_t key, float ghost = -1) {
    Text(kLabel, x, mid, c::kText2, _(name));
    Text(kNum, x + w, mid, c::kText, value, kRt);
    // every row's bar starts past the longest label, which grows with [display] text_size and on a small screen
    const float at = std::max(150.0f, TextW(kLabel, _("Boost duration")) + 16);
    Bar({x + at, mid - 4, w - at - 130, 8}, key, part, 1, c::kText2, ghost);
}

void Machine() {
    const float keep = ui.a;
    ui.a *= Smooth(float(Age(Key("rg choose")) / 0.12));
    char b[48];
    Text(kTitle, ui.page.x, kTop, c::kText, Whose(b, sizeof b, _("choose your A.G.W.S.")));
    const float x = ui.page.x, w = std::min(InPicture(296 * 16, 0).x - x, 800.0f), h = 84;
    const R box{x, 150, w, h * HUD_RG_FRAMES + 16};
    Panel(box);
    Solid(box);
    float best[5] = {};
    for (const HudRgFrame& f : G().frame) {
        const float v[5] = {float(f.armor), float(f.speed), float(f.boost), float(f.fuel), float(f.turn)};
        for (int i = 0; i < 5; ++i) best[i] = std::max(best[i], v[i]);
    }
    for (int i = 0; i < HUD_RG_FRAMES; ++i) {
        const HudRgFrame& f = G().frame[i];
        const R r{box.x + 8, box.y + 8 + float(i) * h, w - 16, h - 4};
        const Look l = i == G().sel ? kFocus : f.have && Hovered(GPU_MOUSE_UI_RG, i) ? kHover : kPlain;
        Slab(r, l);
        const R pic{r.x + 8, r.y + 6, 89, r.h - 12};
        const Picture p = f.have ? AgwsPicture(f.id) : Picture{};
        Fill(pic, IM_COL32(8, 13, 23, 235));
        if (p.tex) {                                // cropped to its place, never stretched
            const float part = std::min(1.0f, (pic.h / pic.w) / (48.0f / 63));
            Image(p.tex, pic, {0, (1 - part) * 0.5f}, {1, 1 - (1 - part) * 0.5f});
        } else {
            Icon(kIcoM, f.have ? ic::kRobot : ic::kLock, pic.cx(), pic.cy(), c::kText3);
        }
        Text(kRowB, pic.r() + 22, r.cy(), InkOf(l, f.have != 0), f.have ? f.name : _("Locked"), kL, r.r() - pic.r() - 40);
        if (f.have) Hot(r, GPU_MOUSE_UI_RG, i);
    }
    const HudRgFrame& f = G().frame[std::clamp(G().sel, 0, HUD_RG_FRAMES - 1)];
    const R stat{x, box.b() + 14, w, 5 * 42 + 26};
    Panel(stat);
    float y = stat.y + 34;
    char v[24];
    auto line = [&](const char* name, float now, float top, const char* fmt, double shown) {
        std::snprintf(v, sizeof v, fmt, shown);
        Figure(stat.x + 24, w - 48, y, name, v, top > 0 ? now / top : 0, Key(name));
        y += 42;
    };
    line(N_("Armor"), float(f.armor), best[0], "%.0f", f.armor);
    line(N_("Speed"), float(f.speed), best[1], "%.0f km/h", f.speed);
    line(N_("Boost"), float(f.boost), best[2], "%.0f km/h", f.boost);
    line(N_("Boost duration"), float(f.fuel), best[3], "%.1f s", f.fuel / 10.0);
    line(N_("Turn speed"), float(f.turn), best[4], "%.0f\xc2\xb0/s", f.turn);
    Foot ft;
    ft(PM_GLYPH_CROSS, _("Back"), 0x0040);
    ft(PM_GLYPH_CIRCLE, _("Choose weapons"), 0x0020);
    ui.a = keep;
}

/* ------------------------------------------------------------- choosing the weapons */
std::string Damage(const HudRgArm& a) {
    if (a.damage < 0) return "";
    char b[24];
    std::snprintf(b, sizeof b, a.damage % 10 ? "%.1f" : "%.0f", a.damage / 10.0);
    return b;
}

void Arms() {
    static float scroll;
    const float keep = ui.a;
    ui.a *= Smooth(float(Age(Key("rg arm")) / 0.12));
    char b[96];
    const HudRgFrame& me = G().frame[0];
    std::snprintf(b, sizeof b, "%s", me.name);
    if (G().players > 1) TF(b, sizeof b, "Player %d: %s", G().player + 1, me.name);
    Text(kTitle, ui.page.x, kTop, c::kText, b);
    // the machine stands at about x 121 of the game's 512, its hands and what they hold out to about 205: the panel begins past them
    const float x = std::max(InPicture(240 * 16, 0).x, ui.page.r() - 1080), w = ui.page.r() - x;
    // the three places, each with what it has: the shoulder buttons go through them
    const float tw = (w - 20) / 3;
    for (int i = 0; i < 3; ++i) {
        const HudRgArm& a = G().worn[i];
        const R r{x + float(i) * (tw + 10), 150, tw, 88};
        const bool on = i == G().slot;
        Fill(r, on ? c::kRaised : c::kPanel, 12);
        if (on) Fill({r.x, r.y, 4, r.h}, c::kGold);
        else if (Hovered(GPU_MOUSE_UI_RG, kTabs + i)) Slab(r, kHover, 12);
        const ImU32 bad = c::kWarn;
        Text(kLabel, r.x + 20, r.y + 28, on ? c::kText : c::kText2, kSlot[i]);
        Text(kRowB, r.x + 20, r.y + 60, a.clash ? bad : a.kind ? c::kText : c::kText3, a.kind ? a.model : _("Empty"), kL, r.w - 40);
        Icon(kIcoS, KindIcon(a.kind), r.r() - 28, r.cy(), a.clash ? bad : on ? c::kText : c::kText3);
        Hot(r, GPU_MOUSE_UI_RG, kTabs + i);
    }
    // what the slot can take
    const int n = G().narm, sel = std::clamp(G().sel, 0, std::max(0, n - 1));
    constexpr float row = 50;
    const R box{x, 250, w, 536};
    Panel(box);
    Solid(box);
    const float right = box.r() - 34, cw = 104, cr[3] = {right - 2 * cw, right - cw, right};
    static const char* const kCol[3] = {N_("Damage"), N_("Rounds"), N_("Weight")};
    for (int i = 0; i < 3; ++i) Text(kMicro, cr[i], box.y + 26, c::kText3, _(kCol[i]), kRt);
    const R area{box.x + 10, box.y + 44, w - 28, 9 * row + 32};
    const float room = std::max(0.0f, float(n) * row - area.h), at = float(sel) * row;
    const float want = std::clamp(std::clamp(scroll, at + row * 2 - area.h, at - row), 0.0f, room);
    static int slot = -1;
    scroll = slot != G().slot ? std::clamp(at - area.h * 0.5f, 0.0f, room) : Ease(Key("rg arms scroll"), want, 30);
    slot = G().slot;
    PushClip(area);
    for (int i = 0; i < n; ++i) {
        const HudRgArm& a = G().arm[i];
        const R r{area.x, area.y + float(i) * row - scroll, area.w, row - 4};
        if (r.b() < area.y || r.y > area.b()) continue;
        const Look l = i == sel ? kFocus : Hovered(GPU_MOUSE_UI_RG, i) ? kHover : kPlain;
        Slab(r, l);
        const bool ok = !a.clash;
        const ImU32 ink = l == kFocus ? c::kInk : ok ? c::kText : c::kText3, ink2 = l == kFocus ? c::kInk : ok ? c::kText2 : c::kText3;
        if (ok) Icon(kIcoS, KindIcon(a.kind), r.x + 24, r.cy(), ink2);
        if (a.kind) {
            Text(kRowB, r.x + 50, r.cy(), ink, a.model, kL, 150);
            Text(kRow, r.x + 206, r.cy(), ink2, a.name, kL, cr[0] - 84 - r.x - 206);
            Text(kNum, cr[0], r.cy(), ink2, Damage(a).c_str(), kRt);
            char v[16];
            std::snprintf(v, sizeof v, "%d", a.rounds);
            if (a.rounds >= 0) Text(kNum, cr[1], r.cy(), ink2, v, kRt);
            std::snprintf(v, sizeof v, "%d", a.weight);
            Text(kNum, cr[2], r.cy(), ink2, v, kRt);
        } else {
            Text(kRow, r.x + 50, r.cy(), ink, _("Empty"));
        }
        if (!ok) Icon(kIcoS, ic::kWarning, r.x + 24, r.cy(), l == kFocus ? c::kInk : c::kWarn);
        if (r.y >= area.y - 4 && r.b() <= area.b() + 6) Hot(r, GPU_MOUSE_UI_RG, i);
    }
    PopClip();
    if (room > 0) {
        const float bh = area.h * area.h / (area.h + room);
        Fill({box.r() - 11, area.y, 4, area.h}, c::kWell);
        Fill({box.r() - 11, area.y + (area.h - bh) * scroll / room, 4, bh}, c::kText3);
    }
    // what the chosen one means, and what all of it does to the machine
    const R info{x, box.b() + 12, w, 172};
    Panel(info);
    const HudRgArm& a = G().arm[sel];
    std::string what;
    if (a.clash) {
        for (int i = 0; i < 3; ++i)   // (two at most: the slots other than this one)
            if (a.clash >> i & 1 && i != G().slot) what = what.empty() ? std::string(G().worn[i].model) : TS("%s and %s", what.c_str(), G().worn[i].model);
        what = TS("Can't be combined with the %s, which will be removed.", what.c_str());
    } else {
        static const char* const kWhat[] = {N_("An empty slot weighs nothing."), N_("Fires while you hold its button."), N_("Beam weapon. Damage is per second."),
                                            N_("Melee weapon with unlimited use."), N_("Blocks attacks from the front while held.")};
        what = a.steady ? _(kWhat[2]) : a.kind == HUD_ARM_BEAM ? _("You stand still while it fires.") : _(kWhat[a.kind == HUD_ARM_BLADE ? 3 : a.kind == HUD_ARM_SHIELD ? 4 : a.kind ? 1 : 0]);
        if (!a.kind && G().slot == 2) what = _("Leave this empty to use the combined attack some pairs of weapons have.");
    }
    Para(kBody, info.x + 24, info.y + 16, w - 48, a.clash ? c::kWarn : c::kText2, what.c_str(), 2);
    int load = 0;
    for (const HudRgArm& o : G().worn) load += o.weight;
    const float k = me.weight > 0 ? float(me.weight) / float(me.weight + load) : 1;
    char v[24];
    std::snprintf(v, sizeof v, "%.0f km/h", float(me.speed) * k);
    Figure(info.x + 24, w - 48, info.b() - 62, N_("Speed"), v, k, Key("rg speed"));
    std::snprintf(v, sizeof v, "%.0f km/h", float(me.boost) * k);
    Figure(info.x + 24, w - 48, info.b() - 26, N_("Boost"), v, k, Key("rg boost"));
    Foot f;
    f(PM_GLYPH_CROSS, _("Back"), 0x0040);
    bool clash = false;
    for (const HudRgArm& o : G().worn) clash |= o.clash != 0;
    f(PM_GLYPH_CIRCLE, clash ? _("Equip") : G().players > 1 && !G().player ? _("Ready") : _("Fight"), 0x0020);
    f(PM_GLYPH_R1, _("Next slot"), 0x0008);
    ui.a = keep;
}

/* ------------------------------------------------------------- the fight */
void Drain(const R& r, uint64_t key, float v, bool right, ImU32 col) {   // what was just lost stays a moment, red
    Fill(r, IM_COL32(4, 7, 13, 190));
    const float now = std::clamp(Ease(key, v, 18), 0.0f, 1.0f), was = std::clamp(Ease(key ^ 1, v, 2.6f), 0.0f, 1.0f);
    auto part = [&](float a, float b, ImU32 cc) { if (b > a) Fill({right ? r.r() - r.w * b : r.x + r.w * a, r.y, r.w * (b - a), r.h}, cc); };
    part(now, was, safe::Lost());
    part(0, now, col);
}

/* One machine's name, armor and rounds, from the edge inwards */
void Side(int i, const R& r, bool right) {
    const HudRgSide& s = G().side[i];
    Fill(r, IM_COL32(12, 18, 31, 200), right ? 0 : 14);
    Fill({right ? r.r() - 5 : r.x, r.y, 5, r.h}, i ? safe::Foe() : safe::Friend());
    const float part = s.armor_max > 0 ? float(s.armor) / float(s.armor_max) : 0, pad = 20;
    const bool low = part < 0.25f;
    const float edge = right ? r.r() - pad : r.x + pad, in = right ? r.x + pad : r.r() - pad;
    Text(kRowB, edge, r.y + 27, c::kText, s.name, right ? kRt : kL, r.w - 150);
    char v[16];
    std::snprintf(v, sizeof v, "%d", (s.armor + 9) / 10);
    const float vw = Text(kNum, in, r.y + 26, low ? c::kWarn : c::kText, v, right ? kL : kRt);
    if (low && safe::On()) Icon(kIcoS, ic::kWarning, right ? in + vw + 16 : in - vw - 16, r.y + 26, c::kWarn);   // the bar's red, as a sign
    Drain({r.x + pad, r.y + 50, r.w - 2 * pad, 14}, Key("rg armor", i), part, right, low ? c::kWarn : i ? IM_COL32(236, 214, 170, 255) : c::kHp);
    for (int k = 0; k < 2; ++k) {                   // two rounds win
        const float x = right ? r.r() - pad - float(k) * 34 - 28 : r.x + pad + float(k) * 34;
        const bool on = k < s.wins, now = on && k == s.wins - 1 && s.won && std::fmod(ui.t, 0.5) < 0.25;
        Fill({x, r.b() + 7, 28, 9}, on && !now ? c::kGold : IM_COL32(4, 7, 13, 170));
        if (!on) Stroke({x, r.b() + 7, 28, 9}, IM_COL32(255, 255, 255, 70), 1.2f);
    }
}

void Gun(const HudRgGun& g, const R& r, int act, bool pad) {
    const bool empty = g.have && g.left <= 0;
    Fill(r, IM_COL32(12, 18, 31, 200), 12);
    const float mid = r.y + 27;
    const float pw = DoesIt(act, pad, r.x + 14, mid, 25, g.have ? c::kText : c::kText3);
    char v[24] = "";
    if (g.full > 0) std::snprintf(v, sizeof v, "%d", int(float(g.left) * float(g.full) / 1000 + 0.5f));
    else if (g.full < 0) TF(v, sizeof v, "%d%%", (g.left + 5) / 10);
    const bool low = g.left < 250 && g.full;
    float vw = empty ? 0 : Text(kNum, r.r() - 14, mid, low ? c::kWarn : c::kText, v, kRt);
    if (low && !empty && safe::On()) Icon(kIcoS, ic::kWarning, r.r() - 30 - vw, mid, c::kWarn), vw += 32;   // the red, as a sign (as the armour's)
    Text(kLabel, r.x + 24 + pw, mid, !g.have ? c::kText3 : empty ? c::kWarn : g.ready ? c::kText : c::kText2, !g.have ? _("Empty") : empty ? _("Empty") : g.model, kL,
         r.w - 44 - pw - vw);
    const R bar{r.x + 14, r.y + 52, r.w - 28, 7};
    if (g.have && g.full) Drain(bar, Key("rg gun", act, int(r.x)), float(g.left) / 1000, false, g.left < 250 ? c::kWarn : c::kEp);
    else Fill(bar, IM_COL32(255, 255, 255, 14));
    if (g.aimed && !empty) Fill({r.x, r.y - 3, r.w, 3}, IM_COL32(96, 240, 140, 255));   // it has the target: as its mark on the sights
}

/* An arc, in units */
void Arc(ImVec2 o, float rad, float a0, float a1, ImU32 col, float th) {
    ui.dl->PathArcTo({o.x * ui.s, o.y * ui.s}, rad * ui.s, a0, a1, 0);
    ui.dl->PathStroke(Fade(col, ui.a), 0, th * ui.s);
}
ImVec2 Polar(ImVec2 o, float a, float r) { return {o.x + std::cos(a) * r, o.y + std::sin(a) * r}; }

/* The sights: on the target, or at the edge of what can be aimed at, pointing to where it is */
void Sights(const HudRgView& v, int who, const R& on) {
    constexpr float kPi = 3.14159265f;
    const float nearness = float(v.nearness) / 1000, show = Ease(Key("rg sights", who), v.seen || v.dazed ? 1.0f : 0.0f, 12);
    if (show < 0.01f) return;
    const ImVec2 mid(on.cx(), on.cy());
    ImVec2 at = InPicture(float(v.x), float(v.y));
    if (v.behind) at = {2 * mid.x - at.x, 2 * mid.y - at.y};
    const float rx = on.w * 0.5f - 150, ry = 312, dx = at.x - mid.x, dy = at.y - mid.y;
    const float far = std::sqrt(dx * dx / (rx * rx) + dy * dy / (ry * ry));
    const bool out = far > 1 || v.behind;
    if (out && far > 0) at = {mid.x + dx / far, mid.y + dy / far};
    if (v.dazed) {                                  // chaff, a disturbance: they wander
        at.x += float(std::sin(ui.t * 23 + who)) * 60;
        at.y += float(std::cos(ui.t * 31)) * 44;
    }
    const float keep = ui.a, k = 1.25f - 0.25f * show;   // they close in on it
    ui.a *= show;
    const ImU32 dark = IM_COL32(2, 8, 4, 120), green = IM_COL32(86, 240, 128, 235), dim = IM_COL32(86, 240, 160, 130);
    const float tilt = (nearness - 0.5f) * kPi * 0.5f, big = 104 * k, ring = big * (0.52f + 0.30f * nearness);
    for (int pass = 0; pass < 2; ++pass) {
        const ImU32 g = pass ? green : dark, d = pass ? dim : dark;
        const float th = pass ? 3.0f : 7.0f;
        for (int q = 0; q < 2; ++q) {               // two long arcs with a hook at each end, turning as it comes closer
            const float a = tilt + float(q) * kPi + kPi * 0.5f, half = kPi * 0.28f;
            Arc(at, big, a - half, a + half, g, th);
            for (float s : {-1.0f, 1.0f}) {
                const ImVec2 e = Polar(at, a + s * half, big), f = Polar(at, a + s * (half + 0.05f), big - 12);
                ui.dl->AddLine({e.x * ui.s, e.y * ui.s}, {f.x * ui.s, f.y * ui.s}, Fade(g, ui.a), th * ui.s);
            }
        }
        Arc(at, ring, 0, kPi * 2, g, th);
        for (int q = 0; q < 4; ++q) Arc(at, big * 0.80f, float(q) * kPi * 0.5f + 0.22f, float(q + 1) * kPi * 0.5f - 0.22f, d, th * 0.6f);
    }
    // a wedge for each weapon that has it: left, right, above and below for the one of both hands; dark while it reloads
    const float beat = float(std::sin(ui.t * 11)) * 8;
    auto wedge = [&](float a, bool ready) {
        const ImVec2 tip = Polar(at, a, big * 0.98f + 10 + beat), l = Polar(tip, a - 0.38f, 40), r = Polar(tip, a + 0.38f, 40);
        const ImVec2 ot = Polar(tip, a + kPi, 5), ol = Polar(l, a - 1.9f, 4), orr = Polar(r, a + 1.9f, 4);
        Tri(ot, ol, orr, dark);
        Tri(tip, l, r, ready ? IM_COL32(110, 255, 140, 245) : IM_COL32(60, 120, 76, 200));
    };
    if (v.gun[0].aimed && v.gun[0].left > 0) wedge(kPi, v.gun[0].ready);
    if (v.gun[1].aimed && v.gun[1].left > 0) wedge(0, v.gun[1].ready);
    if (v.gun[2].aimed && v.gun[2].left > 0) wedge(-kPi * 0.5f, v.gun[2].ready), wedge(kPi * 0.5f, v.gun[2].ready);
    // in the middle a marker, or an arrow to where it went
    const float a = out ? std::atan2(dy, dx) : -kPi * 0.5f, push = out ? 6 + beat * 0.6f : 0;
    const ImVec2 o = Polar(at, a, push), tip = Polar(o, a, 20), l = Polar(o, a + 2.5f, 17), r = Polar(o, a - 2.5f, 17);
    Tri(Polar(o, a, 26), Polar(o, a + 2.5f, 23), Polar(o, a - 2.5f, 23), IM_COL32(20, 8, 0, 130));
    Tri(tip, l, r, IM_COL32(255, 146, 60, out ? 255 : 210));
    ui.a = keep;
}

void Pilot(int who, const R& on, bool pad) {
    const HudRgView& v = G().view[who];
    const bool two = G().players > 1;
    const float gw = two ? (on.w - 2 * 16 - 16) / 3 : ui.W < 1700 ? 236.0f : 270.0f, gh = 72, y = 1080 - 40 - gh;
    const float x1 = on.r() - (two ? 16 : ui.side), x0 = x1 - 3 * gw - 16;
    // in the order of the hands: left, both, right
    static const int kOrder[3] = {0, 2, 1}, kAct[3] = {HUD_DO_LEFT, HUD_DO_RIGHT, HUD_DO_BOTH};
    for (int i = 0; i < 3; ++i) Gun(v.gun[kOrder[i]], {x0 + float(i) * (gw + 8), y, gw, gh}, kAct[kOrder[i]], pad);
    const R b{on.x + (two ? 16 : ui.side), two ? y - 84 : y, two ? 300.0f : ui.W < 1700 ? 320.0f : 380.0f, gh};
    Fill(b, IM_COL32(12, 18, 31, 200), 12);
    const float mid = b.y + 27, pw = DoesIt(HUD_DO_BOOST, pad, b.x + 14, mid, 25, c::kText);
    const float lx = b.x + (pw > 0 ? 24 : 14) + pw, lw = Text(kLabel, lx, mid, c::kText, _("Boost"));
    char s[24];
    std::snprintf(s, sizeof s, "%d", v.speed);
    const float uw = Text(kMicro, b.r() - 14, mid + 2, c::kText2, "km/h", kRt);
    Text(kNum, b.r() - 20 - uw, mid, c::kText, s, kRt);
    // below a fifth it does not start again (rg_robot.c _InitDashStatus)
    const float fuel = float(v.fuel) / 1000;
    const R bar{b.x + 14, b.y + 52, b.w - 28, 7};
    Fill(bar, IM_COL32(4, 7, 13, 190));
    Fill({bar.x, bar.y, bar.w * std::clamp(Ease(Key("rg fuel", who), fuel, 24), 0.0f, 1.0f), bar.h}, fuel < 0.2f ? c::kWarn : c::kText);
    Fill({bar.x + bar.w * 0.2f, bar.y - 2, 2, bar.h + 4}, IM_COL32(4, 7, 13, 255));
    if (fuel < 0.2f && safe::On()) Icon(kIcoS, ic::kWarning, lx + lw + 18, mid, c::kWarn);   // the bar's red, as a sign (as the armour's)
}

std::string Clock(int hundredths, bool fine) {
    char b[24];
    if (fine) std::snprintf(b, sizeof b, "%d:%02d.%02d", hundredths / 6000, hundredths / 100 % 60, hundredths % 100);
    else std::snprintf(b, sizeof b, "%d:%02d", (hundredths + 99) / 6000, (hundredths + 99) / 100 % 60);
    return b;
}

/* The words over the fight, and the times under them */
void Said() {
    const HudRg& g = G();
    char b[96];
    auto big = [](const char* s, float cx, float y, ImU32 col, float k) { Lit(kTitle, cx, y, col, s, kC, k); };
    const float in = float(Age(Key("rg say", g.say_at, g.say))), k = 1.9f * (1 + 0.5f * std::exp(-in * 16)), keep = ui.a;
    const float y = g.table == 2 ? 236 : g.table ? 320 : 400;
    ui.a *= std::min(1.0f, in / 0.06f);
    switch (g.say) {
    case HUD_RG_SAY_ROUND1: case HUD_RG_SAY_ROUND2: case HUD_RG_SAY_ROUND3:
        TF(b, sizeof b, "Round %d", g.say - HUD_RG_SAY_ROUND1 + 1);
        big(b, ui.W * 0.5f, y, c::kText, k);
        break;
    case HUD_RG_SAY_READY: big(_("Ready"), ui.W * 0.5f, y, c::kText, k); break;
    case HUD_RG_SAY_FIGHT: big(_("Fight"), ui.W * 0.5f, y, c::kGold, k * 1.15f); break;
    case HUD_RG_SAY_WON: big(_("You win"), ui.W * 0.5f, y, c::kGold, k); break;
    case HUD_RG_SAY_LOST: big(_("You lose"), ui.W * 0.5f, y, c::kText, k); break;
    case HUD_RG_SAY_DRAW: big(_("Draw"), ui.W * 0.5f, y, c::kText, k); break;
    case HUD_RG_SAY_OVER: big(g.players > 1 ? _("Game over") : _("Defeated"), ui.W * 0.5f, y, c::kText, k); break;
    case HUD_RG_SAY_TIME: big(_("Time up"), ui.W * 0.5f, y, c::kText, k); break;
    case HUD_RG_SAY_STAGE:
        TF(b, sizeof b, "Opponent %d of 4 defeated", g.stage + 1);
        big(b, ui.W * 0.5f, y, c::kGold, k * 0.8f);
        break;
    case HUD_RG_SAY_ALL: big(g.hard ? _("All opponents defeated (hard mode)") : _("All opponents defeated"), ui.W * 0.5f, y, c::kGold, k * 0.8f); break;
    case HUD_RG_SAY_WON_LOST: case HUD_RG_SAY_LOST_WON: {
        const bool first = g.say == HUD_RG_SAY_WON_LOST;
        const float l = InPicture(128 * 16, 0).x, r = InPicture(384 * 16, 0).x;
        big(_("You win"), first ? l : r, y, c::kGold, k * 0.8f);
        big(_("You lose"), first ? r : l, y, c::kText, k * 0.8f);
        break;
    }
    default: break;
    }
    ui.a = keep;
    if (g.table) {
        const int n = std::clamp(g.ntable, 0, 4), rows = g.table == 2 ? n + 1 : 1;
        const R r{(ui.W - 620) * 0.5f, y + 90, 620, 74 + float(rows) * 52};
        ui.a *= Smooth(float(Age(Key("rg table", g.table)) / 0.2));
        Panel(r);
        Text(kLabel, r.x + 330, r.y + 34, c::kText3, _("Time"), kRt);
        Text(kLabel, r.r() - 32, r.y + 34, c::kText3, _("Damage taken"), kRt);
        int time = 0, damage = 0;
        for (int i = 0; i < rows; ++i) {
            const bool sum = i == n;
            const float at = r.y + 82 + float(i) * 52;
            if (!sum) time += g.table_time[i], damage += g.table_damage[i];
            if (sum) Line(r.x + 28, at - 27, r.r() - 28, at - 27, c::kLine);
            TF(b, sizeof b, "Opponent %d", g.table == 2 ? i + 1 : g.stage + 1);
            Text(kRow, r.x + 32, at, sum ? c::kText : c::kText2, sum ? _("Total") : b);
            Text(kNum, r.x + 330, at, sum ? c::kGold : c::kText, Clock(sum ? time : g.table_time[i], true).c_str(), kRt);
            Text(kNum, r.r() - 32, at, sum ? c::kGold : c::kText, Group(sum ? damage : g.table_damage[i]).c_str(), kRt);
        }
        ui.a = keep;
    }
    if (g.table || g.say == HUD_RG_SAY_OVER) {
        const char* go = _("Continue");
        PromptLabel(PM_GLYPH_CIRCLE, (ui.W - PromptW(PM_GLYPH_CIRCLE, go)) * 0.5f, g.table == 2 ? 800 : 640, go, 0x0020);
    }
}

void Paused() {
    static const struct { const char *name, *icon; } kRow_[HUD_RG_PAUSE_ROWS] = {{N_("Resume"), ic::kPlay}, {N_("Settings"), ic::kGearSix}, {N_("Quit fight"), ic::kSignOut}};
    const float keep = ui.a, in = Smooth(float(Age(Key("rg pause")) / 0.12));
    Fill({0, 0, ui.W, ui.H}, IM_COL32(4, 7, 13, int(120 * in)));
    ui.a *= in;
    const R r{(ui.W - 480) * 0.5f, 360, 480, 124 + 58 * HUD_RG_PAUSE_ROWS + 14};
    Panel(r);
    Solid(r);
    Text(kTitle, r.cx(), r.y + 66, c::kText, _("Paused"), kC);
    for (int i = 0; i < HUD_RG_PAUSE_ROWS; ++i) {
        const R q{r.x + 20, r.y + 124 + float(i) * 58, r.w - 40, 54};
        const Look l = i == G().pause_sel ? kFocus : Hovered(GPU_MOUSE_UI_RG, i) ? kHover : kPlain;
        Slab(q, l);
        Icon(kIcoS, kRow_[i].icon, q.x + 32, q.cy(), Ink2Of(l));
        Text(kRow, q.x + 62, q.cy(), InkOf(l), _(kRow_[i].name));
        Hot(q, GPU_MOUSE_UI_RG, i);
    }
    ui.a = keep;
}

void Fight() {
    const HudRg& g = G();
    const bool two = g.players > 1;
    const R all{0, 0, ui.W, ui.H};
    const float mid = InPicture(256 * 16, 0).x;
    const R half[2] = {{InPicture(0, 0).x, 0, mid - InPicture(0, 0).x, ui.H}, {mid, 0, InPicture(512 * 16, 0).x - mid, ui.H}};
    if (two) Fill({mid - 2, 0, 4, ui.H}, IM_COL32(0, 0, 0, 255));
    const float sw = two ? half[0].w - 120 : std::min(560.0f, ui.W * 0.5f - 160), y = 32;
    for (int i = 0; i < g.players && i < 2; ++i) {
        const R on = two ? half[i] : all;
        if (two) ui.dl->PushClipRect({on.x * ui.s, 0}, {on.r() * ui.s, ui.H * ui.s}, true);
        if (!g.table && g.say != HUD_RG_SAY_WON && g.say != HUD_RG_SAY_LOST) Sights(g.view[i], i, on);
        if (two) ui.dl->PopClipRect();
        Pilot(i, on, two && i ? true : ui.device == kPad);
    }
    const float edge = two ? half[0].x + 16 : ui.side;
    Side(0, {edge, y, sw, 80}, false);
    Side(1, {ui.W - edge - sw, y, sw, 80}, true);
    const bool late = g.time <= 1000;
    const R t{(ui.W - 150) * 0.5f, y, 150, 80};
    Fill(t, IM_COL32(12, 18, 31, 200), 14);
    TextAt(kHead, 1.15f, t.cx(), two ? t.cy() : t.y + 32, late ? c::kWarn : c::kText, Clock(g.time, false).c_str(), kC);
    if (!two) {
        char b[96];
        TF(b, sizeof b, "Opponent %d / 4", g.stage + 1);
        Text(kMicro, t.cx(), t.y + 63, c::kText2, b, kC);
    }
    if (g.say || g.table) Said();
    if (g.paused) Paused();
}

}  // namespace

bool HudFighting() {
    if (!hud.rg || G().screen != HUD_RG_FIGHT || G().paused || G().table || G().two_sticks) return false;
    return G().say != HUD_RG_SAY_OVER;
}
int HudPlayers() { return (hud.rg && G().players > 1) || (hud.marks && hud.marks->players > 1) ? 2 : 1; }

void AgwsDraw() {
    switch (G().screen) {
    case HUD_RG_TITLE: Title(); break;
    case HUD_RG_CONTROLS: Controls(); break;
    case HUD_RG_CHOOSE: Machine(); break;
    case HUD_RG_ARM: Arms(); break;
    case HUD_RG_FIGHT: Fight(); break;
    default: break;
    }
}

}  // namespace xsgui
