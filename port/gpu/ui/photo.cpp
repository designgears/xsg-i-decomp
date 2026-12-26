/* Photo mode's interface: see photo.h.
 *
 * The panel stands at the right, in the rows of the settings page (page_system.cpp Control); the camera is steered outside it.
 * Keyboard: WASD move, Q and E down and up, Z and C roll, Shift faster, Ctrl slower; the mouse turns while a button is held
 * outside the panel, the wheel zooms.  Gamepad: the left stick moves, the right one turns, the triggers go down and up, the
 * shoulder buttons zoom, L3 held is faster; the d-pad and the face buttons are the panel's. */
#include "photo.h"

#include "../engine/eg.h"
#include "../engine/eg_photo.h"
#include "../menu/cfg.h"
#include "../menu/menu.h"
#include "../pcui/app.h"
#include "../pcui/icons.h"
#include "../pcui/pcui.h"
#include "../xsg_input.h"
#include "prompts.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace xsgui {
using namespace pcui;
namespace photo = eg::photo;

namespace {

GpuSettings* g_set;
bool g_up;
double g_up_t = -1;            // -1: it has just opened
bool g_panel = true;           // the interface is shown
double g_panel_t;              // ... it was hidden then
int g_sel;
int g_speed = 1;               // Slow, Normal, Fast
int g_pace;                    // the game meanwhile: 0 stands still, 1 goes on, 2 goes on at a third of its speed
bool g_hide;                   // the party is left out
std::string g_drag;            // the slider the mouse holds

/* The steering this frame: held keys, the mouse's way while it turns, the wheel */
enum Held { kFwd, kBack_, kLeftK, kRightK, kDownK, kUpK, kRollL, kRollR, kFast, kSlow, kHelds };
bool g_held[kHelds];
int g_turn;                    // the mouse button that turns the camera, 0 none
float g_dx, g_dy, g_wheel;
bool g_pad_fast, g_pad_wide, g_pad_near;   // the gamepad's: L3 held, the shoulders (zoom out, in)
float g_px = 1;                // window pixels per unit, last frame
R g_panel_r, g_hint_r;         // where the interface was, last frame: the mouse there is the interface's

/* Taking the picture: 1 the double-sized one is being drawn, 2 and 3 it was written (wait for it), then the window's size again */
int g_take;
double g_take_t, g_flash_t = -10, g_said_t = -10;
std::string g_said;
bool g_later;                  // PhotoLater: open once the camp has closed ...
double g_later_t;              // ... if that is before then

constexpr double kZoomLo = 0.3, kZoomHi = 6;
constexpr float kRollMax = 45;      // degrees

/* ------------------------------------------------------------- the rows */
struct Row {
    enum Kind { kHead, kSlide, kChoice, kToggle, kAct } kind;
    const char* name;
    int steps = 0;                                 // kSlide: from end to end; kChoice: how many
    std::function<float()> get;                    // kSlide 0..1; kChoice, kToggle: which
    std::function<void(float)> set;
    std::function<std::string()> text;
    std::function<bool()> can = [] { return true; };
};

std::string Fmt(const char* f, double v) {
    char b[32];
    std::snprintf(b, sizeof b, f, v);
    return b;
}
double LogLerp(double a, double b, float t) { return a * std::pow(b / a, double(t)); }
float LogAt(double a, double b, double v) { return float(std::log(v / a) / std::log(b / a)); }

const char* const kLooks[] = {N_("None"), N_("Black and white"), N_("Sepia"), N_("Warm"), N_("Cool"), N_("Faded"), N_("Vivid")};
const char* const kSpeeds[] = {N_("Slow"), N_("Normal"), N_("Fast")};
const char* const kPaces[] = {N_("Stands still"), N_("Goes on"), N_("One-third speed")};

/* The grading is the renderer's: read, changed, given back */
template <class F>
void Grade(F f) {
    photo::Grade g = photo::Graded();
    f(g);
    photo::Set(g);
}

const std::vector<Row>& Rows() {
    static const std::vector<Row> rows = [] {
        std::vector<Row> r;
        const auto free = [] { return photo::Free(); };
        r.push_back({Row::kHead, N_("Camera")});
        r.push_back({Row::kSlide, N_("Zoom"), 40, [] { return LogAt(kZoomLo, kZoomHi, photo::Zoom()); },
                     [](float t) { photo::SetZoom(float(LogLerp(kZoomLo, kZoomHi, t))); },
                     [] { return Fmt("%.1f\xc3\x97", photo::Zoom()); }, free});
        // TR: Roll tilts the camera sideways
        r.push_back({Row::kSlide, N_("Roll"), 36, [] { return (photo::Roll() * 57.29578f + kRollMax) / (2 * kRollMax); },
                     [](float t) { photo::SetRoll((t * 2 - 1) * kRollMax / 57.29578f); },
                     [] {
                         const int d = int(std::lround(photo::Roll() * 57.29578f));
                         return d ? Fmt("%+.0f\xc2\xb0", d) : std::string("0\xc2\xb0");
                     }, free});
        r.push_back({Row::kChoice, N_("Camera speed"), 3, [] { return float(g_speed); }, [](float i) { g_speed = int(i); },
                     [] { return std::string(_(kSpeeds[g_speed])); }, free});
        r.push_back({Row::kToggle, N_("Hide party"), 2, [] { return g_hide ? 1.0f : 0.0f; },
                     [](float i) { g_hide = i > 0.5f, photo::Hide(g_hide); }, [] { return std::string(g_hide ? _("On") : _("Off")); }});
        r.push_back({Row::kHead, N_("Lens")});
        r.push_back({Row::kSlide, N_("Depth of field"), 20, [] { return photo::Graded().aperture; },
                     [](float t) { Grade([t](photo::Grade& g) { g.aperture = t; }); },
                     [] { const float a = photo::Graded().aperture; return a > 0 ? Fmt("%.0f%%", a * 100) : std::string(_("Off")); }});
        r.push_back({Row::kSlide, N_("Focus distance"), 48, [] { return LogAt(0.5, 60, photo::Graded().focus); },
                     [](float t) { Grade([t](photo::Grade& g) { g.focus = float(LogLerp(0.5, 60, t)); }); },
                     [] { const float f = photo::Graded().focus; return f < 10 ? TS("%.1f m", f) : TS("%.0f m", f); },
                     [] { return photo::Graded().aperture > 0; }});
        r.push_back({Row::kHead, N_("Color")});
        // TR: EV is the exposure value, the unit of the exposure
        r.push_back({Row::kSlide, N_("Exposure"), 40, [] { return (photo::Graded().exposure + 2) / 4; },
                     [](float t) { Grade([t](photo::Grade& g) { g.exposure = std::round(t * 40) / 10 - 2; }); },
                     [] { const float e = photo::Graded().exposure; return std::fabs(e) < 0.05f ? TS("0.0 EV") : TS("%+.1f EV", e); }});
        r.push_back({Row::kSlide, N_("Contrast"), 20, [] { return photo::Graded().contrast - 0.5f; },
                     [](float t) { Grade([t](photo::Grade& g) { g.contrast = 0.5f + t; }); },
                     [] { return Fmt("%.0f%%", photo::Graded().contrast * 100); }});
        r.push_back({Row::kSlide, N_("Saturation"), 20, [] { return photo::Graded().saturation / 2; },
                     [](float t) { Grade([t](photo::Grade& g) { g.saturation = t * 2; }); },
                     [] { return Fmt("%.0f%%", photo::Graded().saturation * 100); }});
        // TR: Look is the colour preset of the grade (a named look), not the act of looking
        r.push_back({Row::kChoice, N_("Look"), 7, [] { return float(photo::Graded().look); },
                     [](float i) { Grade([i](photo::Grade& g) { g.look = int(i); }); },
                     [] { return std::string(_(kLooks[std::clamp(photo::Graded().look, 0, 6)])); }});
        r.push_back({Row::kSlide, N_("Vignette"), 20, [] { return photo::Graded().vignette; },
                     [](float t) { Grade([t](photo::Grade& g) { g.vignette = t; }); },
                     [] { const float v = photo::Graded().vignette; return v > 0 ? Fmt("%.0f%%", v * 100) : std::string(_("Off")); }});
        r.push_back({Row::kHead, N_("Picture")});
        r.push_back({Row::kToggle, N_("Double size"), 2, [] { return xsgcfg::GetBool("display.photo_double") ? 1.0f : 0.0f; },
                     [](float i) { xsgcfg::Set("display.photo_double", i > 0.5f ? "1" : "0"); },
                     [] { return std::string(xsgcfg::GetBool("display.photo_double") ? _("On") : _("Off")); }});
        // the game going on under the free camera: what the camera sees is drawn anew with every step it sends
        // TR: Game is what the game does while the camera is free: it stands still, goes on, or goes on at a third of its speed
        r.push_back({Row::kChoice, N_("Game"), 3, [] { return float(g_pace); }, [](float i) { g_pace = int(i); },
                     [] { return std::string(_(kPaces[g_pace])); }});
        r.push_back({Row::kAct, N_("Step one frame"), 0, nullptr, [](float) {
                         if (g_set) __atomic_add_fetch(&g_set->photo_step, 1u, __ATOMIC_RELEASE);
                     }, [] { return std::string(); }, [] { return g_pace == 0; }});
        r.push_back({Row::kAct, N_("Reset camera"), 0, nullptr, [](float) { photo::Reset(); }, [] { return std::string(); }, free});
        return r;
    }();
    return rows;
}
bool Pick(int i) { return i >= 0 && i < int(Rows().size()) && Rows()[size_t(i)].kind != Row::kHead; }

void Step(const Row& r, int dir) {
    if (!r.can()) return;
    if (r.kind == Row::kSlide) r.set(std::clamp(std::round(r.get() * float(r.steps) + float(dir)) / float(r.steps), 0.0f, 1.0f));
    else if (r.kind == Row::kChoice) r.set(float(std::clamp(int(r.get()) + dir, 0, r.steps - 1)));
    else if (r.kind == Row::kToggle) r.set(dir > 0 ? 1.0f : 0.0f);
}
void Activate(const Row& r) {
    if (!r.can()) return;
    if (r.kind == Row::kToggle) r.set(r.get() > 0.5f ? 0.0f : 1.0f);
    else if (r.kind == Row::kChoice) r.set(float((int(r.get()) + 1) % r.steps));
    else if (r.kind == Row::kAct) r.set(0);
}

/* ------------------------------------------------------------- taking it */
void Snap() {
    const std::string path = xsgmenu::Screenshot();
    g_said = TS("Picture saved: %s", path.substr(path.find_last_of('/') + 1).c_str());
    g_said_t = g_flash_t = ui.t;
}
void Take() {
    if (g_take) return;
    if (!xsgcfg::GetBool("display.photo_double")) { Snap(); return; }
    photo::Enlarge(2);
    g_take = 1, g_take_t = ui.t;
}
/* The double-sized picture: once it is drawn the screenshot takes it (menu.cpp After, this frame); two frames on, the window's size */
void Taking() {
    if (g_take == 1 && photo::Made(2)) Snap(), g_take = 2;
    else if (g_take == 1 && ui.t - g_take_t > 3) g_take = 3;      // it never came: back to the window's size
    else if (g_take == 2) g_take = 3;
    else if (g_take == 3) photo::Enlarge(1), g_take = 0;
}

/* ------------------------------------------------------------- steering */
float Stick(int v) {
    const float dead = float(std::atoi(xsgcfg::Get("gamepad.deadzone").c_str())) / 32767.0f, x = float(v) / 32767.0f;
    const float a = std::fabs(x);
    if (a <= dead) return 0;
    return std::copysign((a - dead) / (1 - dead), x);
}
void Steer() {
    int ax[6] = {};
#ifdef XSG_GPU_SDL
    xsginput::PadAxes(ax);
#endif
    const float dt = std::min(ui.dt, 0.1f), zoom = photo::Zoom();
    float speed = (g_speed == 0 ? 0.35f : g_speed == 2 ? 3.0f : 1.0f) * 2.5f;
    if (g_held[kFast] || g_pad_fast) speed *= 4;
    if (g_held[kSlow]) speed *= 0.25f;
    const auto key = [](Held a, Held b) { return float(g_held[b]) - float(g_held[a]); };
    photo::Steer s;
    s.right = (key(kLeftK, kRightK) + Stick(ax[0])) * speed * dt;
    s.forward = (key(kBack_, kFwd) - Stick(ax[1])) * speed * dt;
    s.rise = (key(kDownK, kUpK) + std::max(0.0f, float(ax[5]) / 32767.0f) - std::max(0.0f, float(ax[4]) / 32767.0f)) * speed * dt;
    // turning slows with the zoom, so a narrow lens is as easy to aim
    const float look = 2.2f * dt / zoom, mouse = 0.0032f / zoom;
    s.yaw = Stick(ax[2]) * look + g_dx * mouse;
    s.pitch = Stick(ax[3]) * look + g_dy * mouse;
    s.roll = key(kRollL, kRollR) * 0.9f * dt;
    s.zoom = float(std::pow(1.12, double(g_wheel))) * std::pow(2.0f, (float(g_pad_near) - float(g_pad_wide)) * dt);
    g_dx = g_dy = g_wheel = 0;
    if (s.right || s.forward || s.rise || s.yaw || s.pitch || s.roll || s.zoom != 1) photo::Move(s);
}

/* ------------------------------------------------------------- drawing */
constexpr float kRowH = 43, kHeadH = 40, kW = 520;   // (43: all rows above Take picture)

void Slider(const R& q, float t, Look l, bool can, const char* key) {
    const bool focus = l == kFocus;
    const float e = Ease(Key(key, 4), std::clamp(t, 0.0f, 1.0f), 30);
    const R bar{q.x, q.cy() - 3, q.w, 6};
    const float grown = Ease(Key(key, 5), focus ? 1.0f : 0.0f, 22), rad = 8 + 3 * grown;
    Round(bar, focus ? Fade(c::kInk, 0.25f) : IM_COL32(255, 255, 255, 34), 3);
    Round({bar.x, bar.y, bar.w * e, bar.h}, focus ? c::kInk : can ? c::kGold : c::kText3, 3);
    Disc(bar.x + bar.w * e, q.cy(), rad, focus ? c::kInk : can ? c::kText : c::kText3);
    if (grown > 0.05f) Disc(bar.x + bar.w * e, q.cy(), rad * 0.45f * grown, c::kGold);
}

/* One row; the mouse on it */
void RowDraw(const Row& r, int i, const R& q, bool input) {
    const bool can = r.can(), over = input && g_drag.empty() && Over(q);
    if (over && ui.nav.click) g_sel = i;
    const Look l = i == g_sel ? kFocus : over ? kHover : kPlain;
    Slab(q, l);
    const ImU32 ink = InkOf(l, can), ink2 = Ink2Of(l, can);
    Text(kRow, q.x + 16, q.cy(), ink, _(r.name), kL, 200);
    const R ctl{q.x + 226, q.y, q.w - 226 - 18, q.h};
    const std::string s = r.text();
    switch (r.kind) {
    case Row::kSlide: {
        const R bar{ctl.x, ctl.y, ctl.w - 100, ctl.h};
        Slider(bar, r.get(), l, can, r.name);
        Text(kRow, ctl.r(), q.cy(), ink, s.c_str(), kRt);
        if (input && can && Clicked(bar.in(-10, 0))) g_drag = r.name;
        if (g_drag == r.name) r.set(std::clamp((ui.nav.mouse.x - bar.x) / bar.w, 0.0f, 1.0f));
        break;
    }
    case Row::kChoice: {
        const int at = int(r.get());
        const float tw = TextW(kRow, s.c_str()), show = Ease(Key(r.name, 2), l == kFocus || over ? 1.0f : 0.0f, 26), x = ctl.r() - 22;
        if (show > 0.02f) {
            Icon(kIcoS, ic::kCaretLeft, x - tw - 20, q.cy(), Fade(ink, show * (at > 0 ? 1.0f : 0.28f)));
            Icon(kIcoS, ic::kCaretRight, x + 12, q.cy(), Fade(ink, show * (at < r.steps - 1 ? 1.0f : 0.28f)));
        }
        Text(kRow, x, q.cy(), ink, s.c_str(), kRt);
        if (input && can && over && ui.nav.click) Step(r, ui.nav.mouse.x < x - tw * 0.5f ? -1 : 1);
        break;
    }
    case Row::kToggle: {
        const bool on = r.get() > 0.5f;
        const float t = Ease(Key(r.name, 1), on ? 1.0f : 0.0f, 24);
        const R sw{ctl.r() - 56, q.cy() - 14, 56, 28};
        Round(sw, l == kFocus ? Mix(Fade(c::kInk, 0.25f), c::kInk, t) : Mix(IM_COL32(255, 255, 255, 34), can ? c::kGold : c::kText3, t), 14);
        Disc(sw.x + 14 + 28 * t, sw.cy(), 10, l == kFocus ? Mix(c::kInk, c::kGold, t) : Mix(c::kText2, c::kInk, t));
        Text(kRow, sw.x - 16, q.cy(), on ? ink : ink2, s.c_str(), kRt);
        if (input && over && ui.nav.click) Activate(r);
        break;
    }
    case Row::kAct:
        Icon(kIcoS, ic::kCaretRight, ctl.r() - 4 - 10 * (1 - Ease(Key(r.name, 6), l == kFocus ? 1.0f : 0.0f, 22)), q.cy(), ink2);
        if (input && over && ui.nav.click) Activate(r);
        break;
    default: break;
    }
}

/* What steers the camera, for the device in use: one line, or two when the room left of the panel is too narrow */
float LegendItem(int pad, const char* keys, const char* label, float x, float y, bool draw) {
    const float x0 = x;
    if (pad >= 0) {
        const float w = PadButton(pad, x, y, 30, draw);
        x += w > 0 ? w + 6 : 0;
    } else {
        const std::string k = keys;
        for (size_t at = 0; at != std::string::npos;) {
            const size_t sp = k.find(' ', at);
            const std::string one = k.substr(at, sp == std::string::npos ? std::string::npos : sp - at);
            x += KeyCap(one.c_str(), x, y, 30, c::kText, draw) + 4;
            at = sp == std::string::npos ? sp : sp + 1;
        }
        x += 2;
    }
    if (*label) {
        if (draw) Text(kLabel, x + 4, y, c::kText2, _(label));
        x += TextW(kLabel, _(label)) + 32;
    }
    return x - x0;
}
#ifdef __APPLE__
constexpr const char* kCtrl = "Control";   // as a Mac's key says
#else
constexpr const char* kCtrl = "Ctrl";
#endif
void Legend(float x, float y, float room) {
    struct One { int pad; const char* key; const char* label; };
    static const One kKeys[] = {{-1, "W A S D", N_("Move")}, {-1, "Q E", N_("Down, up")}, {xsgui::kMouseLeft, nullptr, N_("Turn (hold)")},
                                {xsgui::kMouseWheel, nullptr, N_("Zoom")}, {-1, "Z C", N_("Roll")}, {-1, "Shift", N_("Faster")}, {-1, kCtrl, N_("Slower")}};
    static const One kPads[] = {{xsgui::kStickL, nullptr, N_("Move")}, {xsgui::kStickR, nullptr, N_("Turn")}, {xsgui::kLT, nullptr, ""},
                                {xsgui::kRT, nullptr, N_("Down, up")}, {xsgui::kLB, nullptr, ""}, {xsgui::kRB, nullptr, N_("Zoom")},
                                {xsgui::kPressL, nullptr, N_("Faster (hold)")}};
    const bool pad = ui.device == kPad;
    const One* all = pad ? kPads : kKeys;
    const int n = 7;
    float w = 0;
    for (int i = 0; i < n; ++i) w += LegendItem(all[i].pad, all[i].key, all[i].label, 0, 0, false);
    int split = n;                 // the second line starts here
    if (w > room) {
        float half = 0;
        for (split = 0; split < n && half < w * 0.5f; ++split) half += LegendItem(all[split].pad, all[split].key, all[split].label, 0, 0, false);
    }
    float at = x, line = split < n ? y - 40 : y;
    for (int i = 0; i < n; ++i) {
        if (i == split) at = x, line = y;
        at += LegendItem(all[i].pad, all[i].key, all[i].label, at, line, true);
    }
}

void Panel_(const R& p, bool input) {
    Panel(p);
    R in = p.in(22, 20);
    const R head = in.top(56, 6);
    Icon(kIcoM, ic::kImage, head.x + 20, head.cy(), c::kGold);
    Text(kHead, head.x + 50, head.cy(), c::kText, _("Photo mode"));
    Line(in.x, head.b() + 2, in.r(), head.b() + 2, c::kLine, 1.5f);
    const std::vector<Row>& rows = Rows();
    float y = in.y + 6;
    for (int i = 0; i < int(rows.size()); ++i) {
        const Row& r = rows[size_t(i)];
        if (r.kind == Row::kHead) {
            Heading(in.x + 16, y + kHeadH - 12, _(r.name));
            y += kHeadH;
            continue;
        }
        RowDraw(r, i, {in.x, y, in.w, kRowH - 2}, input);
        y += kRowH;
    }
    if (!photo::Free()) Text(kLabel, in.x + 16, y + 20, c::kText3, _("This camera cannot be moved."), kL, in.w - 32);
    const R take{in.x, p.b() - 20 - 58, in.w, 58};
    if (Button(take, _("Take picture"), false, true, ic::kImage) && input) Take();
}

void Notice() {
    const float age = float(ui.t - g_said_t), life = 2.6f;
    if (age > life || g_said.empty()) return;
    const float keep = ui.a, w = TextW(kRow, g_said.c_str()) + 92;
    ui.a *= std::min(1.0f, (life - age) / 0.3f);
    const R r{std::max(ui.side, ((g_panel_r.w > 0 ? g_panel_r.x : ui.W) - w) * 0.5f), 48 - (ui.motion ? (1 - Out(age / 0.18f)) * 14 : 0), w, 58};
    Fill(r, IM_COL32(20, 28, 46, 250), 12);
    Edge(r, 12);
    Fill({r.x, r.y, 5, r.h}, c::kUp);
    GradH({r.x + 5, r.y, 120, r.h}, Fade(c::kUp, 0.16f), Fade(c::kUp, 0));
    Icon(kIcoS, ic::kCheck, r.x + 34, r.cy(), c::kUp);
    Text(kRow, r.x + 60, r.cy(), c::kText, g_said.c_str());
    ui.a = keep;
}

}  // namespace

/* ------------------------------------------------------------- menu.cpp's */
void PhotoInit(void* settings) { g_set = static_cast<GpuSettings*>(settings); }
bool PhotoReady(bool before) { return eg::On() && photo::Ready(before); }
bool PhotoUp() { return g_up; }
void PhotoOpen(bool open) {
    if (open == g_up || (open && !PhotoReady())) return;
    g_up = open;
    photo::Open(open);
    std::fill(std::begin(g_held), std::end(g_held), false);
    g_turn = 0, g_dx = g_dy = g_wheel = 0, g_take = 0, g_drag.clear();
    if (!open) return;
    g_up_t = -1, g_panel = true, g_sel = 1, g_speed = 1, g_hide = false, g_pace = 0;
    ViewOpen();
}
void PhotoLater() {
    pcui::CloseMenu();
    g_later = true, g_later_t = -1;   // the game closes its camp itself, and it can't while photo mode holds it
}
void PhotoTick(double now) {
    if (!g_later) return;
    if (g_later_t < 0) g_later_t = now + 3;
    if (now > g_later_t) g_later = false;
    else if (!pcui::Active() && PhotoReady()) g_later = false, PhotoOpen(true);
}
bool PhotoTurning() { return g_up && g_turn != 0; }
int PhotoPace() { return g_up ? g_pace : 0; }

void PhotoDraw(const HudFrame& f) {
    if (!eg::On()) { PhotoOpen(false); return; }
    g_px = f.h / 1080.0f;
    ViewBegin(f.dl, f.w, f.h, f.fb, f.now);
    if (g_up_t < 0) g_up_t = ui.t;
    Steer();
    Taking();
    if (Hit(kAlt)) Take();
    if (Hit(kAlt2)) g_panel = !g_panel, g_panel_t = ui.t, g_drag.clear();
    if (Hit(kMenu)) photo::Reset();

    // the camera's flash: the window only, the picture has none
    if (const float fl = float(ui.t - g_flash_t); ui.motion && fl < 0.3f) Fill({0, 0, ui.W, ui.H}, IM_COL32(255, 255, 255, int(110 * (1 - fl / 0.3f))));

    const float come = Smooth(float(ui.t - g_up_t) / 0.18f), shown = Ease(Key("photo panel"), g_panel ? 1.0f : 0.0f, 16) * come;
    const float keep = ui.a;
    const R p{ui.W - ui.side - kW + (1 - shown) * (kW + ui.side + 8), 40, kW, 1000};
    g_panel_r = shown > 0.02f ? p : R{};
    const bool input = g_panel && shown > 0.9f;
    if (input) {
        const int n = int(Rows().size()), was = g_sel;
        for (int d : {Hit(kUp) ? -1 : 0, Hit(kDown) ? 1 : 0})
            if (d) do g_sel = (g_sel + d + n) % n; while (!Pick(g_sel));
        if (g_sel != was) g_drag.clear();
        const Row& r = Rows()[size_t(g_sel)];
        if (const int dir = Hit(kLeft) ? -1 : Hit(kRight) ? 1 : 0) Step(r, dir);
        if (Hit(kOk)) Activate(r);
    }
    if (!ui.nav.held) g_drag.clear();
    if (shown > 0.02f) {
        ui.a = keep * shown;
        Panel_(p, input);
        ui.a = keep;
    }

    // the hints at the foot, and what steers; hidden, they say how the interface comes back and go
    const float foot = g_panel ? shown : std::max(0.0f, 1 - float(ui.t - g_panel_t - 1.6) / 0.4f);
    if (foot > 0.02f) {
        ui.a = keep * foot * come;
        if (g_panel) Legend(ui.side, 966, p.x - ui.side - 24);
        Hint(kAlt, _("Take picture"));
        Hint(kAlt2, g_panel ? _("Hide interface") : _("Show interface"));
        if (g_panel) Hint(kMenu, _("Reset camera"));
        Hint(pcui::kBack, _("Close"));
        g_hint_r = {ui.side - 8, 1008, std::max(0.0f, p.x - ui.side - 16), 44};
        HintsDraw(g_hint_r);
        ui.a = keep;
    } else {
        g_hint_r = {};
    }
    Notice();
    if (Hit(pcui::kBack)) PhotoOpen(false);
    End();
}

bool PhotoEvent(const SDL_Event& e) {
#ifdef XSG_GPU_SDL
    auto mine = [](float x, float y) { const ImVec2 u{x / g_px, y / g_px}; return g_panel_r.has(u) || g_hint_r.has(u); };
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        static const struct { SDL_Scancode sc; Held h; } kKeys[] = {
            {SDL_SCANCODE_W, kFwd}, {SDL_SCANCODE_S, kBack_}, {SDL_SCANCODE_A, kLeftK}, {SDL_SCANCODE_D, kRightK},
            {SDL_SCANCODE_Q, kDownK}, {SDL_SCANCODE_E, kUpK}, {SDL_SCANCODE_Z, kRollL}, {SDL_SCANCODE_C, kRollR},
            {SDL_SCANCODE_LSHIFT, kFast}, {SDL_SCANCODE_RSHIFT, kFast}, {SDL_SCANCODE_LCTRL, kSlow}, {SDL_SCANCODE_RCTRL, kSlow},
        };
        for (auto& k : kKeys)
            if (k.sc == e.key.scancode) { g_held[k.h] = e.type == SDL_EVENT_KEY_DOWN; return true; }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (g_turn || (e.button.button != SDL_BUTTON_LEFT && e.button.button != SDL_BUTTON_RIGHT)) break;
        if (mine(e.button.x, e.button.y)) {
            if (e.button.button == SDL_BUTTON_RIGHT) return true;    // not Back: the right button turns, and closing is a key's
            break;
        }
        g_turn = e.button.button;
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == g_turn) { g_turn = 0; return true; }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (!g_turn) break;
        g_dx += e.motion.xrel, g_dy += e.motion.yrel;
        return true;
    case SDL_EVENT_MOUSE_WHEEL:
        if (mine(e.wheel.mouse_x, e.wheel.mouse_y)) break;
        g_wheel += e.wheel.y;
        return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        std::fill(std::begin(g_held), std::end(g_held), false);
        g_turn = 0;
        break;
    default: break;
    }
#endif
    return pcui::Event(e);
}

void PhotoPad(uint32_t b) {
#ifdef XSG_GPU_SDL
    g_pad_fast = b >> SDL_GAMEPAD_BUTTON_LEFT_STICK & 1;
    g_pad_wide = b >> SDL_GAMEPAD_BUTTON_LEFT_SHOULDER & 1, g_pad_near = b >> SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER & 1;
    // the shoulders, the triggers and the sticks' buttons are the camera's; the rest works the panel
    const uint32_t camera = (1u << SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) | (1u << SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) | kPadLT | kPadRT |
                            (1u << SDL_GAMEPAD_BUTTON_LEFT_STICK) | (1u << SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    pcui::PadInput(b & ~camera, 0, 0);
#else
    (void)b;
#endif
}

void PhotoPreview(const char* s) {
    if (std::strncmp(s, "photo", 5)) return;
    s += 5;
    photo::Steer st;
    if (!*s) PhotoOpen(!g_up);
    else if (!std::strcmp(s, " take")) Take();
    else if (!std::strcmp(s, " ui")) g_panel = !g_panel, g_panel_t = ui.t;
    else if (!std::strcmp(s, " reset")) photo::Reset();
    else if (float e; std::sscanf(s, " exposure=%f", &e) == 1) Grade([e](photo::Grade& g) { g.exposure = e; });
    else if (std::sscanf(s, " game=%d", &g_pace) == 1) g_pace = std::clamp(g_pace, 0, 2);
    else if (std::sscanf(s, " steer=%f/%f/%f/%f/%f/%f/%f/%f", &st.right, &st.up, &st.forward, &st.rise, &st.yaw, &st.pitch, &st.roll, &st.zoom) >= 1)
        photo::Move(st);
}

}  // namespace xsgui
