/* What the player sees outside the menus.  See hud.h. */
#include "hud.h"

#include "../menu/cfg.h"
#include "../pcui/art.h"
#include "../pcui/icons.h"
#include "art.h"
#include "gpu_ipc.h"
#include "pm.h"
#include "pointer.h"
#include "prompts.h"

#include <algorithm>
#include <cmath>
#include <cstring>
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

float g_skip_vis;              // the skip prompt's opacity
R g_pic;                       // the game's picture (its 4:3 part), units

}  // namespace

void HudInit(void* shm_base) { g_shm = reinterpret_cast<HudShared*>(static_cast<uint8_t*>(shm_base) + XSG_GPU_HUD_OFF); }

bool HudPoll(uint32_t vsync, bool on) {
    hud = {};
    if (!on || !g_shm) return false;
    hud.text = Take(&g_shm->text, &g_text, vsync);
    hud.battle = Take(&g_shm->battle, &g_battle, vsync);
    hud.message = Take(&g_shm->message, &g_message, vsync);
    hud.result = Take(&g_shm->result, &g_result, vsync);
    hud.radar = Take(&g_shm->radar, &g_radar, vsync);
    hud.title = Take(&g_shm->title, &g_title, vsync);
    hud.pause = Take(&g_shm->pause, &g_pause, vsync);
    hud.print = Take(&g_shm->print, &g_print, vsync);
    hud.rg = Take(&g_shm->rg, &g_rg, vsync);
    hud.marks = Take(&g_shm->marks, &g_marks, vsync);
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
    if (hud.result) hud.battle = nullptr, hud.message = nullptr;
    return hud.text || hud.battle || hud.message || hud.result || hud.radar || hud.title || hud.pause || hud.print || hud.rg || hud.marks;
}
int HudPads() { return g_shm ? int(g_shm->back.pads) : 0; }
bool HudBackdrop() { return hud.result != nullptr; }
uint32_t HudFade() {
    if (!g_shm) return 0;
    const uint32_t at = __atomic_load_n(&g_shm->fade_frame, __ATOMIC_ACQUIRE), now = __atomic_load_n(&g_shm->frame, __ATOMIC_ACQUIRE);
    return int32_t(now - at) > 8 ? 0 : __atomic_load_n(&g_shm->fade, __ATOMIC_ACQUIRE);   // not drawn lately: no fade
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
    else PointerHit(a, b, kind, index);
}
bool Hovered(int kind, int index, bool* pressed) { return PointerHovered(kind, index, pressed); }
void Solid(const R& r) { PointerBlock({r.x * ui.s, r.y * ui.s}, {r.r() * ui.s, r.b() * ui.s}); }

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

void Advance(const R& box) {
    const float w = PromptPs2(PM_GLYPH_CIRCLE, 0, 0, 27, 0, false), bob = float(std::sin(ui.t * 4.5)) * 2.5f;
    PromptPs2(PM_GLYPH_CIRCLE, box.r() - 26 - w, box.b() - 30 + bob, 27, c::kText);
}

float PromptW(int glyph, const char* label) { return PromptPs2(glyph, 0, 0, 25, 0, false) + TextW(kLabel, label) + 30; }
float PromptLabel(int glyph, float x, float mid, const char* label, int mask, bool on) {
    const R r{x, mid - 17, PromptW(glyph, label), 34};
    const bool over = mask && Hovered(GPU_MOUSE_UI_PROMPT, mask);
    Fill(r, over ? IM_COL32(36, 50, 78, 235) : c::kPanel, 8);
    const float w = PromptPs2(glyph, x + 10, mid, 25, c::kText);
    Text(kLabel, x + 19 + w, mid, on ? c::kGold : over ? c::kText : c::kText2, label);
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

/* ------------------------------------------------------------- the field's radar */
void RadarDraw() {
    const HudRadar& m = *hud.radar;
    const float keep = ui.a, rad = 98, cx = ui.W - kEdge - rad, cy = 1080 - kEdge - rad;
    const float beat = 0.5f + 0.5f * float(std::sin(ui.t * 7));
    if (m.alert) {   // an enemy has noticed her
        const char* const text = "Enemies alerted";
        const float w = TextW(kLabel, text) + 68;
        const R r{ui.W - kEdge - w, cy - rad - 62, w, 46};
        Fill(r, c::kPanel, 12);
        Fill({r.x, r.y, 4, r.h}, c::kDown);
        ui.a = keep * (0.55f + 0.45f * beat);
        Icon(kIcoS, ic::kWarning, r.x + 30, r.cy(), c::kDown);
        ui.a = keep;
        Text(kLabel, r.x + 50, r.cy(), c::kText, text);
    }
    if (m.alpha <= 0) return;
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
    for (int i = 0; i < std::min(m.n, HUD_BLIPS); ++i) {
        const auto& b = m.blip[i];
        const float x = float(b.x) / 1000 * rad, y = float(b.y) / 1000 * rad;
        if (x * x + y * y > (rad - 8) * (rad - 8)) continue;
        const ImU32 col = b.kind == HUD_BLIP_PERSON ? c::kHp : c::kDown;
        const float pulse = b.kind == HUD_BLIP_BOSS ? 1.25f + 0.25f * float(std::sin(ui.t * 9)) : 1;
        arrow(cx + x, cy + y, float(b.angle) / 1000, 8.5f * pulse, col);
    }
    arrow(cx, cy, float(m.angle) / 1000, 11, c::kText);
    ui.a = keep;
}

/* ------------------------------------------------------------- hold to skip */
namespace {
void Setup(const HudFrame& f) {
    Begin(f.dl, f.w, f.h, f.fb, f.now, Nav(), PromptFamily() != 3 ? kPad : PointerVisible() ? kMouse : kKeyboard);
    g_pic = {f.gx / ui.s, f.gy / ui.s, f.gw / ui.s, f.gh / ui.s};
}

void SkipDraw() {
    // for 3 s after any input, or while held: the scene is not covered while it plays (#8)
    const uint32_t st = PointerSkip();
    const float target = (st & 0x2ff) ? 1.0f : 0.0f;
    g_skip_vis += std::clamp(target - g_skip_vis, -ui.dt / 0.6f, ui.dt / 0.2f);
    if (g_skip_vis <= 0) return;
    ui.a = g_skip_vis;
    const float held = float(st & 0xff) / 255, pw = PromptPs2(PM_GLYPH_TRIANGLE, 0, 0, 27, 0, false), tw = TextW(kLabel, "Hold to skip");
    const float w = pw + tw + 58;
    const R r{ui.W - kEdge - w, kEdge, w, 50};      // the top corner: subtitles are at the foot
    Fill(r, c::kPanel, 12);
    if (Hovered(GPU_MOUSE_UI_SKIP, 0)) Fill(r, IM_COL32(255, 255, 255, 20), 12);
    auto label = [&](ImU32 col) {
        PromptPs2(PM_GLYPH_TRIANGLE, r.x + 18, r.cy(), 27, col);
        Text(kLabel, r.x + 28 + pw, r.cy(), col, "Hold to skip");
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

void MovieCaption() {
    const auto lines = Wrap(kTalk, PointerCaption().c_str(), ui.W - 160);
    for (size_t i = 0; i < lines.size(); ++i) Lit(kTalk, ui.W * 0.5f, 74 + float(i) * 48, c::kText, lines[i].c_str(), kC);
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
    if (hud.title) TitleDraw();
    if (hud.rg) AgwsDraw();
    if (hud.marks) MarksDraw();
    if (hud.print) PrintDraw();
    if (hud.radar) RadarDraw();
    if (hud.battle) BattleDraw();
    if (hud.message) MessageDraw();
    if (hud.text) TextDraw();
    if (hud.result) ResultDraw();
    if (hud.pause) PauseDraw();
    End();
    if (g_seen.size() > 256)
        for (auto it = g_seen.begin(); it != g_seen.end();) it = f.now - it->second.last > 1 ? g_seen.erase(it) : std::next(it);
}

}  // namespace xsgui
