/* What the player sees outside the menus.  See hud.h. */
#include "hud.h"

#include "../engine/eg_book.h"
#include "../menu/cfg.h"
#include "../pcui/color_safe.h"
#include "../pcui/aloud.h"
#include "../pcui/art.h"
#include "../pcui/clear.h"
#include "../pcui/icons.h"
#include "art.h"
#include "gpu_ipc.h"
#include "inspect.h"
#include "pm.h"
#include "pointer.h"
#include "prompts.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <unordered_map>

namespace xsgui {
using namespace pcui;

HudNow hud;

namespace {

HudShared* g_shm;
HudText g_text;
HudBattle g_battle;
HudMessage g_message;
HudResult g_result;
HudRadar g_radar;
HudTitle g_title;
HudPause g_pause;
HudPrint g_print;
HudRg g_rg;
HudMarks g_marks;
HudPoker g_poker;
HudCasino g_casino;
HudXenocard g_xeno;

/* A part's last whole copy; false: it is not on the screen now.  The game runs a few vblanks ahead of the renderer (the
   command ring), a good deal more when uncapped; at 30 frames a second it republishes every other vblank. */
template <class T>
const T* Take(const T* src, T* dst, uint32_t vsync) {
    for (int tries = 0; tries < 8; ++tries) {
        const uint32_t s = __atomic_load_n(&src->h.seq, __ATOMIC_ACQUIRE);
        if (s & 1) continue;
        if (s != dst->h.seq) {
            T copy;
            std::memcpy(static_cast<void*>(&copy), const_cast<const T*>(src), sizeof copy);
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if (__atomic_load_n(&src->h.seq, __ATOMIC_RELAXED) != s) continue;
            *dst = copy;
        }
        dst->h.frame = src->h.frame;   // a held part is kept fresh without being written again (hud.c)
        break;
    }
    const int32_t age = int32_t(vsync - dst->h.frame);
    return dst->h.frame && age <= 4 && age >= -2000 ? dst : nullptr;
}

struct Seen { double born, last; };
std::unordered_map<uint64_t, Seen> g_seen;
double g_drawn;                // the clock of the last HudDraw

/* The places in the picture that the game published, lately; and those of the picture that is shown (HudPicture). */
struct Mark { int32_t key, x, y; };
struct Marks_ { uint32_t frame; std::vector<Mark> v; };
std::deque<Marks_> g_places;
uint32_t g_older, g_newer;
float g_between;
constexpr int32_t kAim = 1 << 24, kSight = 1 << 25;   // above the keys of units and numbers

void Remember(uint32_t frame, const HudBattle* b, const HudRg* r) {
    const bool fresh = g_places.empty() || g_places.back().frame != frame;
    if (!fresh) g_places.pop_back();
    // hud.c projects the numbers after it has published, so they stand where their figures were a step before
    if (b && fresh && !g_places.empty()) for (const HudNumber& n : b->number) if (n.key) g_places.back().v.push_back({n.key, n.x, n.y});
    Marks_ m{frame, {}};
    if (b && b->aim_seen) m.v.push_back({kAim | b->aim, b->aim_x, b->aim_y});
    if (r) for (int i = 0; i < 2; ++i) if (r->view[i].seen) m.v.push_back({kSight | i, r->view[i].x, r->view[i].y});
    g_places.push_back(std::move(m));
    if (g_places.size() > 8) g_places.pop_front();
}
/* Where it is in the picture shown, from the last two steps that say (ahead of them too, as the picture goes);
   false: it is not there yet. */
bool Then(int32_t key, int32_t* x, int32_t* y) {
    const Mark *a = nullptr, *b = nullptr;
    uint32_t fa = 0, fb = 0;
    for (const Marks_& p : g_places) {
        if (int32_t(p.frame - g_newer) > 0) break;
        for (const Mark& m : p.v)
            if (m.key == key) a = b, fa = fb, b = &m, fb = p.frame;
    }
    if (!b) return false;
    float u;
    if (!a || std::abs(a->x - b->x) + std::abs(a->y - b->y) > 160 * 16 || !HudMoment(fa, fb, &u)) a = b, u = 0;   // alone, or set somewhere else
    *x = a->x + int32_t(float(b->x - a->x) * u);
    *y = a->y + int32_t(float(b->y - a->y) * u);
    return true;
}

float g_skip_vis;              // the skip prompt's opacity
R g_pic;                       // the game's picture (its 4:3 part), units
bool g_turbo_on;               // fast-forward is on

}  // namespace

void HudInit(void* shm_base) {
    g_shm = reinterpret_cast<HudShared*>(static_cast<uint8_t*>(shm_base) + XSG_GPU_HUD_OFF);
    MinimapInit(shm_base);
    InspectInit(shm_base);
}

bool HudPoll(uint32_t vsync, bool on) {
    static uint32_t drawn_at;
    TextLog(drawn_at);        // the frame before, drawn or not, at the game's frame of its text (the picture's runs behind)
    hud = {};
    if (!on || !g_shm) return false;
    hud.text = Take(&g_shm->text, &g_text, vsync);
    drawn_at = g_text.h.frame;
    hud.battle = Take(&g_shm->battle, &g_battle, vsync);
    eg::book::Want(hud.battle);
    hud.message = Take(&g_shm->message, &g_message, vsync);
    hud.result = Take(&g_shm->result, &g_result, vsync);
    hud.radar = Take(&g_shm->radar, &g_radar, vsync);
    hud.title = Take(&g_shm->title, &g_title, vsync);
    hud.pause = Take(&g_shm->pause, &g_pause, vsync);
    hud.print = Take(&g_shm->print, &g_print, vsync);
    hud.rg = Take(&g_shm->rg, &g_rg, vsync);
    hud.marks = Take(&g_shm->marks, &g_marks, vsync);
    hud.poker = Take(&g_shm->poker, &g_poker, vsync);
    if (PokerWants(hud.poker != nullptr)) __atomic_add_fetch(&g_shm->casino_art, 1u, __ATOMIC_RELEASE);
    hud.casino = Take(&g_shm->casino, &g_casino, vsync);
    if (CasinoWants(hud.casino)) __atomic_add_fetch(&g_shm->casino_art, 1u, __ATOMIC_RELEASE);
    hud.xeno = Take(&g_shm->xeno, &g_xeno, vsync);
    if (hud.xeno && hud.xeno->screen == HUD_XC_NONE) hud.xeno = nullptr;   // the game's own pictures (its menus) are up
    XenoPoll(g_shm, hud.xeno);
    if (!hud.rg) ArtImageDrop(2);
    if (hud.text) {            // the two buttons beside the text, as the game counts them
        static int log = -1, autos = -1;
        LogTake(*hud.text);
        if (log >= 0 && hud.text->log != log) LogOpen(true);
        if (autos >= 0 && hud.text->autos != autos) xsgcfg::Set("game.text_auto", xsgcfg::GetBool("game.text_auto") ? "0" : "1");
        log = hud.text->log;
        autos = hud.text->autos;
    }
    if (hud.radar && hud.radar->alpha <= 0 && !hud.radar->alert) hud.radar = nullptr;
    const bool map = MinimapPoll(vsync);
    if (hud.result) hud.battle = nullptr, hud.message = nullptr;
    // remembered while nothing is between two steps too: a test's shot between them (HudPicture) needs the steps before it
    if (hud.battle || hud.rg) Remember(hud.battle ? hud.battle->h.frame : hud.rg->h.frame, hud.battle, hud.rg);
    if (g_older && (hud.battle || hud.rg)) {
        static HudBattle battle;
        static HudRg rg;
        if (hud.battle) {
            battle = *hud.battle;
            hud.battle = &battle;
            if (battle.aim_seen) Then(kAim | battle.aim, &battle.aim_x, &battle.aim_y);
            for (HudNumber& n : battle.number) if (n.key) Then(n.key, &n.x, &n.y);
        }
        if (hud.rg) {
            rg = *hud.rg;
            hud.rg = &rg;
            for (int i = 0; i < 2; ++i) if (rg.view[i].seen) Then(kSight | i, &rg.view[i].x, &rg.view[i].y);
        }
    }
    return hud.text || hud.battle || hud.message || hud.result || hud.radar || hud.title || hud.pause || hud.print || hud.rg || hud.marks || hud.poker || hud.casino || hud.xeno ||
           map;
}
void HudPicture(uint32_t older, uint32_t newer, float t) {
    if (!older) g_places.clear();
    g_older = older, g_newer = newer, g_between = t;
}
bool HudMoment(uint32_t a, uint32_t b, float* u) {
    if (!g_older || a == b) return false;
    const float at = float(int32_t(g_older - a)) + float(int32_t(g_newer - g_older)) * g_between;
    *u = std::min(at / float(int32_t(b - a)), 3.0f);
    return true;
}
int HudPads() { return g_shm ? int(g_shm->back.pads) : 0; }
bool HudLooking() {
    if (!g_shm) return false;
    const uint32_t at = __atomic_load_n(&g_shm->look_frame, __ATOMIC_ACQUIRE), now = __atomic_load_n(&g_shm->frame, __ATOMIC_ACQUIRE);
    return at && int32_t(now - at) <= 6;
}
bool HudBackdrop() { return hud.result != nullptr || MapUp(); }
// (the second logo's edges are clouds: TitleScreen)
int HudLogo() { return !hud.title ? 0 : hud.title->logo == 1 ? 1 : hud.title->logo == 3 || hud.title->over ? 2 : 0; }
uint32_t HudFade() {
    if (!g_shm) return 0;
    const uint32_t at = __atomic_load_n(&g_shm->fade_frame, __ATOMIC_ACQUIRE), now = __atomic_load_n(&g_shm->frame, __ATOMIC_ACQUIRE);
    return int32_t(now - at) > 8 ? 0 : __atomic_load_n(&g_shm->fade, __ATOMIC_ACQUIRE);   // not drawn lately: no fade
}
uint32_t HudOwnFade() {
    if (!g_shm) return 0;
    const uint32_t at = __atomic_load_n(&g_shm->fade_frame, __ATOMIC_ACQUIRE), now = __atomic_load_n(&g_shm->frame, __ATOMIC_ACQUIRE);
    return int32_t(now - at) > 8 ? 0 : __atomic_load_n(&g_shm->fade_own, __ATOMIC_ACQUIRE);
}

/* ------------------------------------------------------------- pieces */
ImVec2 InPicture(float x16, float y16) {
    return {g_pic.x + x16 / 16 * g_pic.w / 512, g_pic.y + y16 / 16 * g_pic.h / 448};
}

float Lit(Type t, float x, float mid, ImU32 col, const char* s, Align al, float k) {
    const ImU32 dark = IM_COL32(4, 7, 13, 225);
    const float o = std::clamp(LineH(t) * k * 0.05f, 1.4f, 3.2f), d = o * 0.71f;
    const float at[9][2] = {{o, 0}, {-o, 0}, {0, o}, {0, -o}, {d, d}, {-d, d}, {d, -d}, {-d, -d}, {0, o * 1.9f}};
    for (auto& p : at) TextAt(t, k, x + p[0], mid + p[1], Fade(dark, float((col >> 24) & 255) / 255), s, al);
    return TextAt(t, k, x, mid, col, s, al);
}

double Age(uint64_t key) {
    auto it = g_seen.find(key);
    if (it == g_seen.end() || ui.t - it->second.last > 0.25) it = g_seen.insert_or_assign(key, Seen{ui.t, ui.t}).first;
    it->second.last = ui.t;
    return ui.t - it->second.born;
}

void Hot(const R& r, int kind, int index) {
    const ImVec2 a(r.x * ui.s, r.y * ui.s), b(r.r() * ui.s, r.b() * ui.s);
    if (kind == GPU_MOUSE_UI_SETTINGS) PointerSettings(a, b);   // the window's own screen, not the game's
    else if (kind == GPU_MOUSE_UI_TURBO) PointerTurbo(a, b);    // xsg-gpu's fast-forward
    else PointerHit(a, b, kind, index);
}
bool Hovered(int kind, int index, bool* pressed) { return PointerHovered(kind, index, pressed); }
void Solid(const R& r) { PointerBlock({r.x * ui.s, r.y * ui.s}, {r.r() * ui.s, r.b() * ui.s}); }

float TextK() { return ReadK(); }

std::vector<std::string> Wrap(Type t, const char* s, float w) {
    std::vector<std::string> out;
    for (const char* p = s ? s : ""; *p;) {
        const char* nl = std::strchr(p, '\n');
        std::string left(p, nl ? size_t(nl - p) : std::strlen(p));
        while (TextW(t, left.c_str()) > w) {   // the last space that still fits
            size_t cut = left.size();
            while ((cut = left.rfind(' ', cut - 1)) != std::string::npos && cut > 0)
                if (TextW(t, left.substr(0, cut).c_str()) <= w) break;
            if (cut == std::string::npos || !cut) break;
            out.push_back(left.substr(0, cut));
            left.erase(0, cut + 1);
        }
        out.push_back(left);
        p = nl ? nl + 1 : p + std::strlen(p);
    }
    return out;
}

std::vector<std::string> WrapEven(Type t, const char* s, float w) {
    std::vector<std::string> best = Wrap(t, s, w);
    if (best.size() < 2) return best;
    float lo = w * 0.5f, hi = w;
    for (int i = 0; i < 7; ++i) {
        const float mid = (lo + hi) * 0.5f;
        std::vector<std::string> v = Wrap(t, s, mid);
        bool fits = v.size() <= best.size();
        for (auto& l : v) fits = fits && TextW(t, l.c_str()) <= mid + 0.5f;
        if (fits) hi = mid, best = std::move(v);
        else lo = mid;
    }
    return best;
}

void TurnLine(const R& box, int turn) {
    if (turn <= 0) return;
    static float at;           // it goes on between the game's pictures, and starts anew with a page
    const float to = float(turn) / 1000;
    at = to < at || !ui.motion ? to : at + (to - at) * (1 - std::exp(-14.0f * ui.dt));
    Fill({box.x, box.b() - 3, (box.w - 22) * at, 3}, Fade(c::kGold, 0.85f));       // up to the cut corner
}
/* A prompt's button with the mouse in use is the mouse's own way: a left click for CIRCLE, a right click for
   CROSS; a clickable prompt of another button is a word to click, not a key the hand is not on. */
static float PromptGlyph(int glyph, float x, float cy, float h, ImU32 col, bool clickable, bool draw = true) {
    if (ui.device == kMouse && (glyph == PM_GLYPH_CIRCLE || glyph == PM_GLYPH_CROSS))
        return PadButton(glyph == PM_GLYPH_CIRCLE ? xsgui::kMouseLeft : xsgui::kMouseRight, x, cy, h, draw, col);
    if (ui.device == kMouse && clickable) return 0;
    return PromptPs2(glyph, x, cy, h, col, draw);
}
void Advance(const R& box, int turn) {
    TurnLine(box, turn);
    Hot(box, GPU_MOUSE_UI_PROMPT, 0x0020);   // a click on the box turns it, even where a click elsewhere picks (a fight's targets)
    const float w = PromptGlyph(PM_GLYPH_CIRCLE, 0, 0, 27, 0, false, false), bob = float(std::sin(ui.t * 4.5)) * 2.5f;
    PromptGlyph(PM_GLYPH_CIRCLE, box.r() - 26 - w, box.b() - 30 + bob, 27, c::kText, false);
}

static float PromptWide(int glyph, const char* label, int mask) {
    const float g = PromptGlyph(glyph, 0, 0, 25, 0, mask != 0, false);
    return g + (g > 0 ? 9 : 0) + TextW(kLabel, label) + 21;
}
float PromptW(int glyph, const char* label) { return PromptWide(glyph, label, 1); }
float PromptLabel(int glyph, float x, float mid, const char* label, int mask, bool on) {
    const R r{x, mid - PillH() * 0.5f, PromptWide(glyph, label, mask), PillH()};
    const bool over = mask && Hovered(GPU_MOUSE_UI_PROMPT, mask);
    Fill(r, over ? IM_COL32(36, 50, 78, 235) : c::kPanel, 8);
    const float w = PromptGlyph(glyph, x + 10, mid, 25, c::kText, mask != 0);
    Text(kLabel, x + 10 + w + (w > 0 ? 9 : 0), mid, on ? c::kGold : over ? c::kText : c::kText2, label);
    if (mask) Hot(r, GPU_MOUSE_UI_PROMPT, mask);
    return r.w;
}

int MemberNamed(const char* name) {
    static const struct { const char* name; int id; } kWho[] = {{"chaos", 1}, {"KOS-MOS", 2}, {"Shion", 3}, {"Ziggy", 5}, {"MOMO", 6}, {"Jr.", 7}};
    for (auto& w : kWho) if (!std::strcmp(name, w.name)) return w.id;
    return 0;
}
bool HudTalking() {
    if (!hud.text || hud.text->choice.on) return false;
    for (const HudWin& w : hud.text->win) if (w.kind) return true;
    return false;
}

bool HudMinigame() { return hud.xeno || hud.casino || hud.poker; }

/* ------------------------------------------------------------- the field's radar */
void RadarDraw() {
    const HudRadar& m = *hud.radar;
    const float keep = ui.a, rad = 98, cx = ui.W - ui.side - rad, cy = 1080 - kEdge - rad;
    const float beat = 0.5f + 0.5f * float(std::sin(ui.t * 7));
    R map;
    const bool minimap = MinimapShown(&map);    // it has the radar's people and enemies in it
    const char* const text = _("Enemies alerted");
    const float w = TextW(kLabel, text) + 68;
    const bool below = minimap && map.y < 540;
    const R banner{minimap ? (map.x < ui.W * 0.5f ? map.x : map.r() - w) : ui.W - ui.side - w,
                   minimap ? (below ? map.b() + 16 : map.y - 62) : cy - rad - 62, w, 46};
    const R disc{cx - rad, cy - rad, rad * 2, rad * 2};
    auto both = [](const R& a, const R& b) {
        const float x = std::min(a.x, b.x), y = std::min(a.y, b.y);
        return R{x, y, std::max(a.r(), b.r()) - x, std::max(a.b(), b.b()) - y};
    };
    const R spot = !m.alert ? disc : minimap ? banner : both(banner, disc);
    const Place clear = pcui::Clear(Key("clear radar"), &spot);
    if (clear.show <= 0) return;
    pcui::Stands(spot);
    ui.a *= clear.show;
    if (m.alert) {   // an enemy has noticed her
        const R& r = banner;
        Fill(r, c::kPanel, 12);
        Fill({r.x, r.y, 4, r.h}, c::kDown);
        ui.a = keep * clear.show * (0.55f + 0.45f * beat);
        Icon(kIcoS, ic::kWarning, r.x + 30, r.cy(), c::kDown);
        ui.a = keep * clear.show;
        Text(kLabel, r.x + 50, r.cy(), c::kText, text);
    }
    if (m.alpha <= 0 || minimap || MinimapHolds()) {
        ui.a = keep;
        return;
    }
    ui.a *= float(m.alpha) / 128;
    Disc(cx, cy, rad, IM_COL32(8, 13, 23, 150));
    if (m.alert) Ring(cx, cy, rad, IM_COL32(255, 122, 104, int(110 + 120 * beat)), 3);
    else Ring(cx, cy, rad, IM_COL32(255, 255, 255, 46), 2);
    Ring(cx, cy, rad * 0.5f, c::kLine, 1.5f);
    auto arrow = [](float x, float y, float a, float s, ImU32 col) {   // points the way it faces; screen y runs with the world's z
        const float dx = std::sin(a), dy = std::cos(a);
        Tri({x + dx * s, y + dy * s}, {x - dx * s * 0.75f + dy * s * 0.72f, y - dy * s * 0.75f - dx * s * 0.72f},
            {x - dx * s * 0.75f - dy * s * 0.72f, y - dy * s * 0.75f + dx * s * 0.72f}, col);
    };
    const float yaw = float(m.yaw) / 1000, co = std::cos(yaw), si = std::sin(yaw);
    for (int i = 0; i < std::min(m.n, HUD_BLIPS); ++i) {
        const auto& b = m.blip[i];
        const float x = (float(b.x) * co - float(b.y) * si) / 1000 * rad, y = (float(b.x) * si + float(b.y) * co) / 1000 * rad;
        if (x * x + y * y > (rad - 8) * (rad - 8)) continue;
        const ImU32 col = b.kind == HUD_BLIP_PERSON ? safe::Friend() : safe::Foe();
        const float pulse = b.kind == HUD_BLIP_BOSS ? 1.25f + 0.25f * float(std::sin(ui.t * 9)) : 1;
        arrow(cx + x, cy + y, float(b.angle) / 1000 - yaw, 8.5f * pulse, col);
        if (b.kind != HUD_BLIP_PERSON && safe::On()) Ring(cx + x, cy + y, 11.5f * pulse, col, 1.5f);   // a shape beside the colour
    }
    arrow(cx, cy, float(m.angle) / 1000 - yaw, 11, c::kText);
    ui.a = keep;
}

/* ------------------------------------------------------------- hold to skip */
namespace {
void Setup(const HudFrame& f) {
    Begin(f.dl, f.w, f.h, f.fb, f.now, Nav(), PromptFamily() != 3 ? kPad : PointerVisible() ? kMouse : kKeyboard);
    g_pic = {f.gx / ui.s, f.gy / ui.s, f.gw / ui.s, f.gh / ui.s};
    g_turbo_on = f.turbo;
}

void SkipDraw() {
    // for 3 s after any input, or while held: the scene is not covered while it plays (#8)
    const uint32_t st = PointerSkip();
    const float target = (st & 0x2ff) ? 1.0f : 0.0f;
    g_skip_vis = ui.motion ? g_skip_vis + std::clamp(target - g_skip_vis, -ui.dt / 0.6f, ui.dt / 0.2f) : target;
    if (g_skip_vis <= 0) return;
    const char* const say = xsgcfg::Get("game.skip") == "press" ? _("Press to skip") : _("Hold to skip");   // [game] skip
    auto glyph = [](float x, float cy, ImU32 col, bool draw) {   // the mouse holds the left button on it
        return ui.device == kMouse ? PadButton(xsgui::kMouseLeft, x, cy, 27, draw, col) : PromptPs2(PM_GLYPH_TRIANGLE, x, cy, 27, col, draw);
    };
    const float held = float(st & 0xff) / 255, pw = glyph(0, 0, 0, false), tw = TextW(kLabel, say);
    const float w = pw + tw + 58;
    // the mouse has no Esc or Tab: a pause button (START, the game's own pause, whose card has Resume and Skip cutscene) and
    // fast-forward's, square ones before the chip
    const bool mouse = ui.device == kMouse;
    const float extra = mouse ? 2 * (50 + 10) : 0, all = w + extra;
    const R spots[2] = {{ui.W - ui.side - all, kEdge, all, 50}, {ui.W - ui.side - all, 1080 - kEdge - 50, all, 50}};   // the top corner: subtitles are mostly at the foot
    const Place clear = pcui::Clear(Key("clear skip"), spots, 2);
    if (clear.show <= 0) return;
    pcui::Stands(spots[clear.at]);
    ui.a = g_skip_vis * clear.show;
    const R& at = spots[clear.at];
    const R r{at.x + extra, at.y, w, 50};
    if (mouse) {
        const R pause{at.x, at.y, 50, 50}, fast{at.x + 60, at.y, 50, 50};
        Fill(pause, c::kPanel, 12);
        if (Hovered(GPU_MOUSE_UI_PROMPT, 0x0800)) Fill(pause, IM_COL32(255, 255, 255, 20), 12);
        Icon(kIcoS, ic::kPause, pause.cx(), pause.cy(), c::kText);
        Hot(pause, GPU_MOUSE_UI_PROMPT, 0x0800);
        Fill(fast, g_turbo_on ? c::kGold : c::kPanel, 12);   // gold while it runs, as the held skip fills
        if (Hovered(GPU_MOUSE_UI_TURBO, 0)) Fill(fast, IM_COL32(255, 255, 255, 20), 12);
        for (float dx : {-6.0f, 6.0f}) Icon(kIcoS, ic::kPlay, fast.cx() + dx, fast.cy(), g_turbo_on ? c::kInk : c::kText);
        Hot(fast, GPU_MOUSE_UI_TURBO, 0);
    }
    Fill(r, c::kPanel, 12);
    if (Hovered(GPU_MOUSE_UI_SKIP, 0)) Fill(r, IM_COL32(255, 255, 255, 20), 12);
    auto label = [&](ImU32 col) {
        glyph(r.x + 18, r.cy(), col, true);
        Text(kLabel, r.x + 28 + pw, r.cy(), col, say);
    };
    label(c::kText);
    if (held > 0) {   // the gold slab fills from the left, its ink with it
        PushClip({r.x, r.y, r.w * held, r.h});
        Fill(r, c::kGold, 12);
        label(c::kInk);
        PopClip();
    }
    Hot(r, GPU_MOUSE_UI_SKIP, 0);
    ui.a = 1;
}

// a door or a terminal under the hand has no outline: a small tag beside the pointer says what a click does
void UseTag() {
    ImVec2 at;
    const uint32_t use = PointerUse(&at);
    static float in;
    static uint32_t last;
    if (use) last = use;
    in = ui.motion ? std::clamp(in + (use ? 8.0f : -10.0f) * ui.dt, 0.0f, 1.0f) : use ? 1.0f : 0.0f;
    if (!last || in <= 0) return;
    const char* word = last == 1 ? C_("verb", "Open") : C_("verb", "Use");
    const float w = TextW(kLabel, word) + 26, h = std::max(30.0f, LineH(kLabel) + 6), px = at.x / ui.s, py = at.y / ui.s;
    // below and right of the hand; at the screen's right or bottom edge on its other side, never under it
    const float x = px + 22 + w > ui.W - 8 ? px - 12 - w : px + 22, y = py + 30 + h > ui.H - 8 ? py - 12 - h : py + 30;
    const float keep = ui.a;
    ui.a *= in;
    const R r{std::max(8.0f, x), std::max(8.0f, y), w, h};
    Round(r, IM_COL32(8, 13, 24, 214), 8);
    Fill({r.x, r.y + 7, 3, r.h - 14}, c::kGold);
    Text(kLabel, r.x + 14, r.cy(), c::kText, word);
    ui.a = keep;
}

void MovieCaption() {
    const float k = TextK();
    const auto lines = Wrap(kTalk, PointerCaption().c_str(), (ui.W - 160) / k);
    float tw = 0;
    for (const std::string& s : lines) tw = std::max(tw, TextW(kTalk, s.c_str()) * k);
    const R block{(ui.W - tw) * 0.5f - 36, 74 - 24 * k - 10, tw + 72, 48 * k * float(lines.size()) + 20};
    if (!lines.empty()) Said(block);
    if (xsgcfg::GetBool("display.subtitle_backing") && !lines.empty()) Round(block, IM_COL32(4, 7, 13, 170), 14);
    for (size_t i = 0; i < lines.size(); ++i) Lit(kTalk, ui.W * 0.5f, 74 + float(i) * 48 * k, c::kText, lines[i].c_str(), kC, k);
}
}  // namespace

bool HudOverPoll() {
    const bool on = (PointerSkip() & 0x100) != 0 && !hud.title;      // a lost battle leaves it on: the title has its own rows
    if (!on) g_skip_vis = 0;   // skipped, or the scene ended: gone at once, and the next one fades in
    LogCaption(PointerCaption());
    return on || !PointerCaption().empty();
}
void HudOverDraw(const HudFrame& f) {
    Setup(f);
    if ((PointerSkip() & 0x100) && !hud.title) SkipDraw();
    if (!PointerCaption().empty()) MovieCaption();
    End();
}

/* ------------------------------------------------------------- the frame */
void HudDraw(const HudFrame& f) {
    Setup(f);
    ArtPump();
    if (f.now - g_drawn > 2) g_seen.clear();
    g_drawn = f.now;
    if (hud.poker) PokerDraw();
    if (hud.casino) CasinoDraw();
    if (hud.xeno) XenoDraw();
    if (hud.title) TitleDraw();
    if (hud.rg) AgwsDraw();
    if (hud.marks) MarksDraw();
    if (hud.print && !hud.casino && !hud.xeno) PrintDraw();     // the casino's and card table's screens write what the game prints in their own places
    MinimapDraw();
    UseTag();
    if (hud.radar) RadarDraw();
    if (hud.battle) BattleDraw();
    if (hud.message) MessageDraw();
    if (hud.text) TextDraw();
    if (hud.result) ResultDraw();
    if (hud.pause) PauseDraw();
    AloudHud();
    End();
    if (g_seen.size() > 256)
        for (auto it = g_seen.begin(); it != g_seen.end();) it = f.now - it->second.last > 1 ? g_seen.erase(it) : std::next(it);
}

}  // namespace xsgui
