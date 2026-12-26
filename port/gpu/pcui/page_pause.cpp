/* The native PC UI: the pause page.  Esc (F1, the pad's View) over a running game shows a short list first, as PC games
 * do: Resume, Settings, Controls, photo mode and the ways out, with the story's current goal beside it.  Settings opens the
 * settings (page_system.cpp) and Back there comes back here.  Controls shows every key and button at a glance, as they
 * are bound now, with the way to change them.  Help is the menu's Help page (page_help.cpp).
 *
 * Load shows the saves with only loading (page_save.cpp, PM_SAVE_CTX_PAUSE): the game, held still under the system screen,
 * lists them when asked and goes back to the title to start one, as the menu's Saves page and F9 do (pm_system.c).  Not
 * with the classic UI: its title starts no such load. */
#include "pause.h"

#include "app.h"
#include "pcui.h"

#include "../menu/cfg.h"
#include "../ui/photo.h"
#include "../ui/prompts.h"
#include "../xsg_input.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <map>
#include <vector>

namespace pcui {
namespace {

enum View { kList, kControls, kLoad, kHelp };
View g_view;
bool g_listed;                  // Load: the game has listed the saves for it
int g_at;                       // the list's focus
double g_t = -10;               // when the view came in
PauseGo g_go;

struct Way { const char* name; const char* icon; void (*act)(); bool gap; };

std::vector<Way> Ways() {
    std::vector<Way> w = {
        {N_("Resume"), ic::kPlay, CloseMenu, false},
        {N_("Settings"), ic::kGearSix, [] { g_go = PauseGo::kSettings; }, false},
        {N_("Controls"), ic::kGameController, [] { g_view = kControls, g_t = ui.t; }, false},
        {N_("Help"), ic::kBookOpen, [] { g_view = kHelp, g_t = ui.t; }, false},
    };
    if (!InTheater() && xsgcfg::ModernUi())     // the classic UI loads from its memory cards, at the title
        w.push_back({N_("Load"), ic::kFolderOpen, [] {
                         g_view = kLoad, g_t = ui.t, g_listed = false;
                         Send(Cmd{PM_SAVE_REFRESH}, [](const PmReply& r) {
                             if (r.code != PM_OK) { g_view = kList, g_t = ui.t; return; }   // its reason is said (a toast)
                             g_listed = true;
                             SavesFresh();
                         });
                     }, false});
    if (xsgui::PhotoReady()) w.push_back({N_("Photo mode"), ic::kImage, [] { CloseMenu(); xsgui::PhotoOpen(true); }, false});
    if (RestartPending()) w.push_back({N_("Restart now"), ic::kArrowsClockwise, RestartNow, false});
    w.push_back({InTheater() ? N_("Back to the Theater") : N_("Quit to title"), ic::kHouse, QuitToTitle, true});
    w.push_back({N_("Quit to desktop"), ic::kSignOut, QuitDesktop, false});
    return w;
}

/* The story's goal, quiet, beside the list: what to go back to */
void Goal(const R& r) {
    PmLogHud h{};
    if (!LinkGoal(&h) || !h.title[0]) return;
    const float tw = r.w - 56 - 28, ph = Para(kBody, 0, 0, tw, 0, h.text, 6, false);
    const R c{r.x, r.y, r.w, 104 + ph + 22};
    Fill(c, IM_COL32(20, 28, 46, 200), 12);
    Edge(c, 12);
    Fill({c.x, c.y, 4, c.h}, c::kGold);
    Icon(kIcoS, ic::kFlag, c.x + 30, c.y + 32, c::kGold);
    Text(kMicro, c.x + 56, c.y + 32, c::kText2, _("Current goal"));
    Text(kRowB, c.x + 56, c.y + 72, c::kText, h.title, kL, tw);
    Para(kBody, c.x + 56, c.y + 98, tw, c::kText2, h.text, 6);
}

PauseGo Menu(const R& body) {
    const std::vector<Way> w = Ways();
    const int n = int(w.size());
    if (Entered()) g_at = 0;
    g_at = std::clamp(g_at, 0, n - 1);
    const int was = g_at;
    if (Hit(kUp)) g_at = (g_at + n - 1) % n;
    if (Hit(kDown)) g_at = (g_at + 1) % n;
    if (g_at != was) Sfx(PM_SFX_MOVE);
    int act = Hit(kOk) ? g_at : -1;

    constexpr float kW = 440, kRowH = 66, kGap = 8;
    float y = body.y + 48;
    for (int i = 0; i < n; ++i) {
        if (w[size_t(i)].gap) { Line(body.x + 20, y + 12, body.x + kW - 20, y + 12, c::kLine); y += 26; }
        const float in = In(Key("pause way", i), 0.2f, 0.03f * float(i)), keep = ui.a;
        ui.a *= in;
        const R q{body.x + (1 - in) * 16, y, kW, kRowH};
        y += kRowH + kGap;
        if (Clicked(q)) g_at = act = i;
        const Look l = g_at == i ? kFocus : Over(q) ? kHover : kPlain;
        Slab(q, l);
        Icon(kIcoS, w[size_t(i)].icon, q.x + 32, q.cy(), InkOf(l));
        Text(kRowB, q.x + 64, q.cy(), InkOf(l), _(w[size_t(i)].name), kL, q.w - 80);
        ui.a = keep;
    }
    const float gx = body.x + kW + 80;
    if (body.r() - gx >= 420) Goal({gx, body.y + 48, std::min(680.0f, body.r() - gx), 0});
    Hint(kOk, _("Choose"));
    Hint(kBack, _("Resume"));
    g_go = PauseGo::kStay;
    if (act >= 0) Sfx(PM_SFX_OK), w[size_t(act)].act();
    return g_go;
}

/* ------------------------------------------------------------- the controls at a glance */
constexpr uint32_t kSceUp = 0x1000, kSceRight = 0x2000, kSceDown = 0x4000, kSceLeft = 0x8000;   // SCE_PAD

struct Ctl {
    const char* name;
    std::vector<uint32_t> masks;        // the game's buttons, as bound now; empty: keys and pad below
    const char* keys = "";              // the port's own keys, tabs between them
    int pad = -1;                       // ... and its pad button (xsgui::PromptButton), -1 none
    int word = -1;                      // a pad button with no picture (a touchpad, a paddle): its name (SDL_GamepadButton)
};

float Cap(const std::string& k, float x, float cy, bool draw) { return KeyCap(k.c_str(), x, cy, 32, c::kText, draw); }

/* The keys of a row, right-aligned at x; returns their width */
float KeysOf(const Ctl& c, float x, float cy) {
    std::vector<std::string> k;
    for (const uint32_t m : c.masks)
        if (const std::string n = xsginput::KeyNameFor(m); !n.empty()) k.push_back(n);
    for (const char* s = c.keys; *s;) {
        const char* e = s;
        while (*e && *e != '\t') ++e;
        k.emplace_back(s, size_t(e - s));
        s = *e ? e + 1 : e;
    }
    float w = 0;
    for (size_t i = 0; i < k.size(); ++i) w += Cap(k[i], 0, 0, false) + (i ? 6 : 0);
    float at = x - w;
    for (size_t i = 0; i < k.size(); ++i) at += Cap(k[i], at, cy, true) + 6;
    return w;
}
/* Its gamepad buttons, centred on cx; returns their width. A row's own pad picture (the stick, the whole
   d-pad) stands for all its masks: four d-pad arms side by side would not fit the column. */
float PadOf(const Ctl& c, float cx, float cy, bool draw = true) {
    std::vector<int> b;
    if (c.pad < 0)
        for (const uint32_t m : c.masks)
            if (const int p = xsginput::PadButtonFor(m); p >= 0) b.push_back(xsginput::PromptOfPadButton(p));
    if (c.pad >= 0) b.push_back(c.pad);
    if (b.empty() && c.word >= 0) {
        const std::string n = xsginput::PadLabel(c.word);
        const float w = Cap(n, 0, 0, false);
        return draw ? Cap(n, cx - w * 0.5f, cy, true) : w;
    }
    if (b.empty()) {
        if (draw) Text(kLabel, cx, cy, c::kText3, "\xe2\x80\x93", kC);
        return 0;
    }
    const int was = xsgui::PromptFamily();     // the pad's pictures also while the keyboard is in use
    if (was == 3) xsgui::PromptForce(xsginput::Layout());
    float w = 0;
    for (const int p : b) w += PadButton(p, 0, 0, 32, false) + 4;
    float at = cx - (w - 4) * 0.5f;
    if (draw)
        for (const int p : b) at += PadButton(p, at, cy, 32) + 4;
    if (was == 3) xsgui::PromptForce(-1);
    return w - 4;
}
int PadFor(int sdl) { return sdl >= 0 ? xsginput::PromptOfPadButton(sdl) : -1; }
/* The key bound to one of the port's actions (xsg_input.h kAct), "" none; the pause screen's is F1 when it has none */
const char* KeyOf(uint32_t act) {
    static std::map<uint32_t, std::string> names;     // (each row's name stays where it is while it is drawn)
    std::string& n = names[act];
    n = xsginput::KeyNameFor(xsginput::kAct | act);
    if (n.empty() && act == xsginput::kPauseMenu) n = "F1";
    return n.c_str();
}

void Block(const R& r, const char* title, const std::vector<Ctl>& rows, int index) {
    const float in = In(Key("pause block", index), 0.2f, 0.05f * float(index)), keep = ui.a;
    ui.a *= in;
    const R p{r.x, r.y + (1 - in) * 14, r.w, r.h};
    Panel(p);
    const float kx = p.r() - 128, px = p.r() - 58;
    Text(kHead, p.x + 26, p.y + 40, c::kText, _(title), kL, kx - p.x - 160);
    Text(kMicro, kx, p.y + 42, c::kText3, _("Keyboard"), kRt);
    Text(kMicro, px, p.y + 42, c::kText3, _("Controller"), kC);
    float y = p.y + 82;
    for (const Ctl& c : rows) {
        Line(p.x + 22, y, p.r() - 22, y, Fade(c::kLine, 0.6f), 1);
        const float cy = y + 27;
        // Three pad pictures (Attack) are wider than their column: they keep to the panel, the keys move left
        const float pw = PadOf(c, px, cy, false), pc = std::min(px, p.r() - 24 - pw * 0.5f);
        const float kw = KeysOf(c, std::min(kx, pc - pw * 0.5f - 16), cy);
        Text(kRow, p.x + 26, cy, c::kText, _(c.name), kL, std::min(kx, pc - pw * 0.5f - 16) - kw - p.x - 44);
        PadOf(c, pc, cy);
        y += 54;
    }
    ui.a = keep;
}

PauseGo Controls(const R& body) {
    const uint32_t circle = xsginput::TargetMask("CIRCLE"), cross = xsginput::TargetMask("CROSS"), square = xsginput::TargetMask("SQUARE"),
                   triangle = xsginput::TargetMask("TRIANGLE");
    std::vector<Ctl> field = {
        {N_("Move"), {kSceUp, kSceLeft, kSceDown, kSceRight}, "", xsgui::kStickL},
        {N_("Talk, look, confirm"), {circle}},
        {N_("Cancel"), {cross}},
        {N_("Menu"), {triangle}},
        {N_("Skip a cutscene (hold)"), {triangle}},
        {N_("Walk slowly (hold)"), {xsginput::TargetMask("R2")}},
        {N_("Shoot"), {square}},
        {N_("Large map"), {}, KeyOf(xsginput::kLargeMap), PadFor(xsginput::ActPad(xsginput::kLargeMap))},
        {N_("Current goal"), {}, KeyOf(xsginput::kGoal), PadFor(xsginput::ActPad(xsginput::kGoal))},
    };
    if (xsgcfg::Get("game.quick_heal") != "off")
        field.push_back({N_("Heal the party"), {}, KeyOf(xsginput::kQuickHeal), PadFor(xsginput::ActPad(xsginput::kQuickHeal))});
    if (xsgcfg::Get("game.camera") == "free") field.push_back({N_("Turn the camera"), {}, "\xe2\x86\x90\t\xe2\x86\x92", xsgui::kStickR});
    std::vector<Ctl> fight = {
        {N_("Attack"), {circle, triangle, square}},
        {N_("Choose a target"), {kSceLeft, kSceRight}, "", xsgui::kPadAll},
        {N_("Battle menu, end turn"), {cross}},
        {N_("Boost (hold)"), {xsginput::TargetMask("R1")}},
        {N_("Show attack names"), {xsginput::TargetMask("L1")}},
    };
    if (xsgcfg::GetBool("game.auto_battle")) fight.push_back({N_("Auto battle"), {xsginput::TargetMask("L3")}});
    const int turbo = xsginput::ActPad(xsginput::kFastForward);
    const std::vector<Ctl> any = {
        {N_("Pause, settings"), {}, KeyOf(xsginput::kPauseMenu), xsgui::kBack},
        {N_("Fast-forward"), {}, KeyOf(xsginput::kFastForward), PadFor(turbo), turbo},
        {N_("Quick save"), {}, "F5"},
        {N_("Quick load"), {}, "F9"},
        {N_("Screenshot"), {}, KeyOf(xsginput::kScreenshot), PadFor(xsginput::ActPad(xsginput::kScreenshot))},
        {N_("Fullscreen"), {}, "F11"},
    };
    const float gap = 20, w = (body.w - 2 * gap) / 3, h = 82 + 54 * float(std::max({field.size(), fight.size(), any.size()})) + 18;
    Block({body.x, body.y + 12, w, h}, N_("Exploring"), field, 0);
    Block({body.x + w + gap, body.y + 12, w, h}, N_("In battle"), fight, 1);
    Block({body.x + 2 * (w + gap), body.y + 12, w, h}, N_("Anywhere"), any, 2);

    const char* label = _("Change keys and buttons");
    const R b{body.x, std::min(body.b() - 66, body.y + 12 + h + 28), std::max(420.0f, TextW(kRow, label) + 120), 62};
    g_go = PauseGo::kStay;
    if (Button(b, label, true, true, ic::kKeyboard)) g_go = PauseGo::kBindings;
    Hint(kOk, _("Change bindings"));
    Hint(kBack, _("Back"));
    if (Back()) g_view = kList, g_t = ui.t;
    return g_go;
}

PauseGo Help(const R& body) {
    PageHelp(body);
    Hint(kBack, _("Back"));
    if (Back()) g_view = kList, g_t = ui.t;
    return PauseGo::kStay;
}

PauseGo Load(const R& body) {
    if (g_listed) PageSave(body);
    else Text(kRow, body.x, body.y + 60, c::kText3, _("Reading the saves\xe2\x80\xa6"));
    Hint(kBack, _("Back"));
    if (Back()) g_view = kList, g_t = ui.t;
    return PauseGo::kStay;
}

}  // namespace

PauseGo PausePage(const R& body) {
    if (Entered()) g_view = kList, g_t = ui.t;
    const float come = Smooth(float(ui.t - g_t) / 0.16f), keep = ui.a;
    ui.a *= come;
    const R b{body.x + (1 - come) * (g_view == kList ? -18.0f : 18.0f), body.y, body.w, body.h};
    const PauseGo go = g_view == kList ? Menu(b) : g_view == kControls ? Controls(b) : g_view == kHelp ? Help(b) : Load(b);
    ui.a = keep;
    if (go != PauseGo::kStay) g_view = kList;
    return go;
}

void PauseBack() {
    g_view = kList, g_t = ui.t, g_at = 1;
}

/* The first controls, by the device in use: what a new game needs before its hints */
float FirstControls(const R& r) {
    const bool pad = ui.device == kPad, mouse = ui.device == kMouse;
    struct One { const char* name; int glyph; const char* key; int button; bool scene = false; };   // scene: the cutscene's two buttons
    const int turbo = xsginput::ActPad(xsginput::kFastForward);
    std::vector<One> rows = {
        {N_("Move"), pad ? PM_GLYPH_LSTICK : PM_GLYPH_DPAD, nullptr, -1},
        {N_("Talk, look, confirm"), PM_GLYPH_CIRCLE, nullptr, -1},
        {N_("Menu"), PM_GLYPH_TRIANGLE, nullptr, -1},
        {N_("Pause and settings"), 0, KeyOf(xsginput::kPauseMenu), xsgui::kBack},
    };
    if (mouse) {   // the mouse's own ways, as the field's hints show them; the keys stay for what it has no button for
        const std::string walk = xsgcfg::Get("mouse.field");
        if (walk != "off") rows[0] = {walk == "click" ? N_("Move: click the floor") : N_("Move: hold the button"), 0, nullptr, xsgui::kMouseLeft};
        rows[1] = {N_("Talk, look, confirm"), 0, nullptr, xsgui::kMouseLeft};
        rows[2] = {N_("Menu and settings"), 0, nullptr, xsgui::kMouseMiddle};   // (its System page; Esc, the pause, has no button)
        rows[3] = {N_("Back"), 0, nullptr, xsgui::kMouseRight};
        rows.push_back({N_("Pause or fast-forward a cutscene"), 0, nullptr, -1, true});   // the buttons beside Hold to skip (hud.cpp SkipDraw)
    }
    const std::string turbo_word = pad && turbo >= 0 ? xsginput::PadLabel(turbo) : KeyOf(xsginput::kFastForward);   // a button with no picture: its name
    if (!mouse && ((!pad && !turbo_word.empty()) || turbo >= 0)) rows.push_back({N_("Fast-forward"), 0, turbo_word.c_str(), turbo >= 0 ? xsginput::PromptOfPadButton(turbo) : -1});
    // a pad picture can be missing (no pad's pictures yet): then the key, or the PS2 glyph's own key
    auto glyph = [&](const One& o, float cy, bool draw) {
        float w = 0;
        if (o.scene) {
            if (draw) IconAt(ic::kPause, r.x + 15, cy, 30, c::kText), IconAt(ic::kPlay, r.x + 52, cy, 26, c::kText),
                      IconAt(ic::kPlay, r.x + 64, cy, 26, c::kText);   // as the buttons draw them
            return 78.0f;
        }
        if (o.glyph) w = PromptPs2(o.glyph, r.x, cy, 38, c::kText, draw);
        else if ((pad || (mouse && o.button >= xsgui::kMouseLeft)) && o.button >= 0) w = PadButton(o.button, r.x, cy, 38, draw);
        return w > 0 || !o.key ? w : KeyCap(o.key, r.x, cy, 38, c::kText, draw);
    };
    const bool force = pad && xsgui::PromptFamily() == 3;     // a pad in use whose kind is not known yet
    if (force) xsgui::PromptForce(xsginput::Layout());
    float col = 48;     // the names start in one column after the widest glyph (four keys for Move)
    for (const One& o : rows) col = std::max(col, glyph(o, r.y, false));
    float y = r.y;
    for (const One& o : rows) {
        const float cy = y + 26;
        glyph(o, cy, true);
        Text(kRow, r.x + col + 24, cy, c::kText, _(o.name), kL, r.w - col - 24);
        y += 58;
    }
    if (force) xsgui::PromptForce(-1);
    return y - r.y;
}

float PauseButton(float x, float cy, float h, bool draw) {
    if (ui.device != kPad) return KeyCap(KeyOf(xsginput::kPauseMenu), x, cy, h, c::kText, draw);
    const bool force = xsgui::PromptFamily() == 3;     // a pad in use whose kind is not known yet
    if (force) xsgui::PromptForce(xsginput::Layout());
    const float w = PadButton(xsgui::kBack, x, cy, h, draw);
    if (force) xsgui::PromptForce(-1);
    return w > 0 ? w : KeyCap(KeyOf(xsginput::kPauseMenu), x, cy, h, c::kText, draw);
}

const char* PauseTitle() { return g_view == kControls ? _("Controls") : g_view == kLoad ? _("Load") : g_view == kHelp ? _("Help") : _("Paused"); }

}  // namespace pcui
