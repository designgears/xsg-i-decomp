/* The title screen of the modern UI.  See hud.h (TitleScreen) and art.h (TitleTake).
 *
 * Its ground is the disc's picture, which title.c sends each time the title comes up (512 x 448, the logo and the copyright lines on it):
 * - The art upscaler (pcui/sr.h) draws it four times as large on a worker, once per PC: the result is kept in the cache folder.  Until it is
 *   there, the quick bicubic one of art.cpp is shown, and the sharp one fades in over it.
 * - Its ground changes only from side to side: a white light in the middle, blue-grey at the rims.  On a window wider than 4:3 the rims are
 *   drawn wider, so that they reach the window's edges with no seam while the logo keeps its size and place.
 * - The US disc's copyright lines are too small to come out of the upscaler readable: on that picture (known by its checksum) they are painted
 *   out with the ground and set in type at their place.  Any other picture keeps its own.
 * - Under the end of the logo stands this version's own mark, REDUX (port/assets/title, drawn for it), and a light runs over it now and then.
 * Over it: the dust the PS2's title blows outwards (title.c particle_reset), the menu, and the version. */
#include "hud.h"

#include "../menu/menu.h"
#include "../menu/menu_render.h"
#include "../bye.h"
#include "../pcui/app.h"
#include "../pcui/art.h"
#include "../pcui/icons.h"
#include "../pcui/sr.h"
#include "../pcui/update.h"
#include "art.h"
#include "gpu_ipc.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <future>
#include <string>
#include <vector>

namespace xsgui {
using namespace pcui;

namespace {
constexpr int kW = 512, kH = 448, kS = 4;
constexpr uint32_t kQuick = 11;                             // ArtImageSet's id for the bicubic picture
constexpr uint64_t kUsPicture = 0xe8fb68bfd58f44edull;      // the US disc's, as the game decodes it
constexpr int kLinesTop = 382, kLinesEnd = 418;             // its copyright lines' rows, and a little round them

uint64_t Fnv(const std::vector<uint32_t>& px) {
    uint64_t h = 1469598103934665603ull;
    for (uint32_t c : px) h = (h ^ c) * 1099511628211ull;
    return h;
}

struct Shown {
    uint64_t hash = 0;           // of the disc's picture as it came, 0: none yet
    int u0 = 0, u1 = kW;         // the columns of the logo and the lines; beside them only the ground
    bool typed = false;          // the copyright lines are painted out: set them in type
    ImTextureID sharp = 0;
    double sharp_at = -1;        // when the sharp one came, for its fade
    std::future<std::vector<uint32_t>> work;
} g;

std::string Cached(uint64_t hash) {
    const std::string dir = CacheDir();
    char name[48];
    std::snprintf(name, sizeof name, "/title1_%016llx.rgba", static_cast<unsigned long long>(hash));
    return dir.empty() ? std::string() : dir + name;
}

/* The upscaler's picture, from the cache folder or made now (and kept there) */
std::vector<uint32_t> Sharpen(std::vector<uint32_t> px, uint64_t hash) {
    const std::string path = Cached(hash);
    std::vector<uint32_t> out(size_t(kW) * kH * kS * kS);
    if (FILE* f = path.empty() ? nullptr : std::fopen(path.c_str(), "rb")) {
        const bool ok = std::fread(out.data(), 4, out.size(), f) == out.size();
        std::fclose(f);
        if (ok) return out;
    }
    SrInit(AssetPath("sr/animevideov3-x4.f16"));
    const auto t0 = std::chrono::steady_clock::now();
    out = SrUpscale4(px, kW, kH);
    SrFree();
    if (out.empty()) return out;   // no weights: the bicubic one stays
    std::fprintf(stderr, "[title] the title's picture redrawn in %.1f s\n",
                 std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    if (!path.empty()) {
        const std::string tmp = path + ".tmp";
        if (FILE* o = std::fopen(tmp.c_str(), "wb")) {
            const bool ok = std::fwrite(out.data(), 4, out.size(), o) == out.size();
            if (std::fclose(o) == 0 && ok) std::rename(tmp.c_str(), path.c_str());
            else std::remove(tmp.c_str());
        }
    }
    return out;
}

/* The ground, column by column: the middle value of each (the logo covers less than half of any) */
std::vector<uint32_t> Profile(const std::vector<uint32_t>& px) {
    std::vector<uint32_t> prof(kW);
    std::vector<uint8_t> v(kH);
    for (int x = 0; x < kW; ++x) {
        uint32_t c = 0xff000000u;
        for (int k = 0; k < 3; ++k) {
            for (int y = 0; y < kH; ++y) v[size_t(y)] = uint8_t(px[size_t(y) * kW + size_t(x)] >> (8 * k));
            std::nth_element(v.begin(), v.begin() + kH / 2, v.end());
            c |= uint32_t(v[kH / 2]) << (8 * k);
        }
        prof[size_t(x)] = c;
    }
    return prof;
}
int Off(uint32_t a, uint32_t b) {
    int d = 0;
    for (int k = 0; k < 3; ++k) d += std::abs(int((a >> (8 * k)) & 255) - int((b >> (8 * k)) & 255));
    return d;
}

/* One side's rim, u from `from` to `to` (columns of the picture), drawn from x0 to x1 on the window: the closer to the window's edge,
   the wider; at the picture's side of it as wide as the picture is there, so the light runs on without a bend. */
void Rim(ImTextureID tex, float from, float to, float near_x, float far_x, float sx, float y, float h) {
    constexpr int kStrips = 24;
    const float span = to - from, extra = far_x - (near_x + span * sx);   // what the rim must cover beyond its own width
    auto at = [&](float u) {
        const float k = (u - from) / span;
        return near_x + (u - from) * sx + extra * k * k;
    };
    for (int i = 0; i < kStrips; ++i) {
        const float p = from + span * float(i) / kStrips, q = from + span * float(i + 1) / kStrips;
        float x0 = at(p), x1 = at(q), v0 = p / kW, v1 = q / kW;
        if (x0 > x1) std::swap(x0, x1), std::swap(v0, v1);   // the left rim, drawn from the picture outwards
        Image(uint64_t(tex), {x0, y, x1 - x0, h}, {v0, 0}, {v1, 1});
    }
}
void Ground(ImTextureID tex) {
    const ImVec2 a = InPicture(0, 0), b = InPicture(kW * 16, kH * 16);
    const float sx = (b.x - a.x) / kW, h = b.y - a.y;
    const float u0 = float(g.u0), u1 = float(g.u1);
    Image(uint64_t(tex), {a.x + u0 * sx, a.y, (u1 - u0) * sx, h}, {u0 / kW, 0}, {u1 / kW, 1});
    if (u0 > 0) Rim(tex, u0, 0, a.x + u0 * sx, 0, sx, a.y, h);
    if (u1 < kW) Rim(tex, u1, kW, a.x + u1 * sx, ui.W, sx, a.y, h);
}

/* ------------------------------------------------------------- the dust */
struct Mote { float x, y, vx, vy, size, glow, aim; };
std::vector<Mote> g_dust;
uint32_t g_seed = 0x9e3779b9u;
float Rnd() {   // 0..1
    g_seed = g_seed * 1664525u + 1013904223u;
    return float(g_seed >> 8) / 16777216.0f;
}
/* As particle_reset: every other one leaves the light to the left, the others to the right, faster the further from the middle line
   they start, and the further from it the more they climb or sink.  Half the PS2's speed: a calmer ground for the menu. */
void Spawn(Mote& m, bool right, float sx, float ax) {
    const float pu = right ? 416 + Rnd() * 128 : -32 + Rnd() * 128, pv = Rnd() * kH;
    const float speed = (8 + Rnd() * 128) / 16 * 60 * 0.5f;   // pixels of the picture a second
    m.x = ax + pu * sx;
    m.y = pv * 1080.0f / kH;
    m.vx = (right ? speed : -speed) * sx;
    m.vy = std::floor((pv - 224) / 32) * speed / 16 * 1080.0f / kH;
    m.size = (1 + Rnd() * 4) * sx;
    m.glow = 0;
    m.aim = Rnd();
}
void Dust() {
    if (!ui.motion) return;   // standing still they would be specks on the picture
    const ImVec2 a = InPicture(0, 0), b = InPicture(kW * 16, kH * 16);
    const float sx = (b.x - a.x) / kW;
    if (g_dust.empty()) {
        g_dust.resize(256);
        for (size_t i = 0; i < g_dust.size(); ++i) {
            Spawn(g_dust[i], i & 1, sx, a.x);
            const float t = Rnd() * 3;   // as if it had been blowing a while
            g_dust[i].x += g_dust[i].vx * t, g_dust[i].y += g_dust[i].vy * t;
        }
    }
    const float dt = ui.dt;
    for (size_t i = 0; i < g_dust.size(); ++i) {
        Mote& m = g_dust[i];
        m.x += m.vx * dt, m.y += m.vy * dt;
        if (m.x < -20 || m.x > ui.W + 20 || m.y < -20 || m.y > 1100) Spawn(m, i & 1, sx, a.x);
        if (Rnd() < dt * 8) m.aim = Rnd();   // the PS2 gives each a new brightness every picture: here it twinkles more slowly
        m.glow += (m.aim - m.glow) * std::min(1.0f, dt * 10);
        Disc(m.x, m.y, 0.6f + m.size * 0.16f, IM_COL32(255, 255, 255, int(24 + 120 * m.glow)));
    }
}

/* ------------------------------------------------------------- the menu */
std::string Played(int s) {
    char b[24];
    std::snprintf(b, sizeof b, "%d:%02d", s / 3600, s / 60 % 60);
    return b;
}

/* At the foot, after a run that had no end of its own (bye.h): what Continue goes on from.  Until the title is left. */
void Unclean(const HudTitle& m) {
    static auto last = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    if (now - last > std::chrono::seconds(1)) xsgbye::Seen();   // the title was left (a game played) and came back
    last = now;
    if (!xsgbye::Unclean()) return;
    const std::string say = !m.have_save ? std::string(_("The game did not close properly last time."))
                            : m.month    ? TS("The game did not close properly last time. Continue goes on from your newest save (%s).",
                                              SaveWhen(m.year, m.month, m.day, m.hour, m.minute).c_str())
                                         : std::string(_("The game did not close properly last time. Continue goes on from your newest save."));
    const float w = TextW(kLabel, say.c_str()) + 70;
    const R r{(ui.W - w) * 0.5f, ui.H - 58, w, 42};   // under the disc's own lines
    Fill(r, IM_COL32(20, 29, 45, 210), 12);
    Icon(kIcoS, ic::kInfo, r.x + 26, r.cy(), c::kGold);
    Text(kLabel, r.x + 46, r.cy(), c::kText, say.c_str());
}

void Menu(const HudTitle& m) {
    struct Row { const char *name, *icon; };
    const bool card = m.have_save && m.where[0];   // Continue says where it goes on
    const Row rows[HUD_TITLE_ROWS] = {{N_("New game"), ic::kPlay},
                                      m.have_save ? Row{N_("Continue"), ic::kFolderOpen} : Row{N_("Import save"), ic::kDownloadSimple},
                                      {N_("Theater"), ic::kMonitor},
                                      {N_("Settings"), ic::kGearSix},
                                      {N_("Quit"), ic::kSignOut}};
    constexpr float w = 460, h = 52, tall = 88;
    float total = 16;
    for (int i = 0; i < HUD_TITLE_ROWS; ++i) total += i == HUD_TITLE_CONTINUE && card ? tall : h;
    const float in = In(Key("title box"), 0.3f, 0.05f), keep = ui.a;
    ui.a *= in;
    const R box{(ui.W - w) * 0.5f, 590 + (1 - in) * 10, w, total};
    // frosted glass in the art's own light, the rows in dark ink: the other screens' dark panel sat on the white like a hole.  A soft
    // shadow lifts it off the ground; the gold row is the menus' own
    constexpr ImU32 kTitleInk = IM_COL32(20, 29, 45, 255), kTitleInk2 = IM_COL32(64, 78, 102, 255);
    Glow(box.cx(), box.b() - 10, w * 0.66f, 60, IM_COL32(20, 34, 52, 46));
    Fill(box, IM_COL32(250, 252, 255, 178), 18);
    GradV({box.x, box.y, box.w, box.h * 0.5f}, IM_COL32(255, 255, 255, 90), IM_COL32(255, 255, 255, 0));
    Stroke(box, IM_COL32(20, 34, 52, 46), 1.5f, 18);
    ui.a = keep;
    float y = box.y + 10;
    for (int i = 0; i < HUD_TITLE_ROWS; ++i) {
        const bool two = i == HUD_TITLE_CONTINUE && card;
        const float rh = two ? tall : h, fly = In(Key("title row", i), 0.22f, 0.12f + 0.05f * float(i));
        ui.a = keep * fly;
        const R r{box.x + 10 - (1 - fly) * 30, y, w - 20, rh - 4};
        y += rh;
        const Look l = i == m.sel ? kFocus : Hovered(GPU_MOUSE_UI_TITLE, i) ? kHover : kPlain;
        if (l == kHover) Fill(r, IM_COL32(20, 34, 52, 22), 9);      // the menus' light hover would not show on the glass
        else Slab(r, l);
        const ImU32 ink = l == kFocus ? InkOf(l) : kTitleInk, ink2 = l == kFocus ? Ink2Of(l) : kTitleInk2;
        const float mid = two ? r.y + 24 : r.cy();
        Icon(kIcoS, rows[i].icon, r.x + 32, mid, ink2);
        Text(kRow, r.x + 62, mid, ink, _(rows[i].name));
        if (two) {
            float right = r.r() - 12;
            if (m.thumb_w > 0 && m.thumb_h > 0) {   // the picture the save keeps of its place
                const float th = r.h - 16, aspect = m.thumb_w * 112 == m.thumb_h * 128 ? 4.0f / 3 : float(m.thumb_w) / float(m.thumb_h);
                const R pic{right - th * aspect, r.y + 8, th * aspect, th};
                const Picture p = SavePicture(Key("title save", m.thumb_offset) ^ Key(m.thumb), m.thumb, m.thumb_offset, m.thumb_w, m.thumb_h, true);
                Fill(pic, c::kWell);
                if (p.tex) Image(p.tex, pic);
                right = pic.x - 14;
            }
            const std::string played = Played(m.play_seconds);
            const float pw = Text(kLabel, right, r.y + 60, ink2, played.c_str(), kRt);
            Icon(kIcoS, ic::kClock, right - pw - 16, r.y + 60, ink2);
            Text(kLabel, r.x + 62, r.y + 60, ink2, m.where, kL, right - pw - 40 - (r.x + 62));
        }
        Hot(r, GPU_MOUSE_UI_TITLE, i);
    }
    ui.a = keep;
    Unclean(m);
}

/* The lines the US disc's picture has, where it has them */
void Lines() {
    const ImVec2 a = InPicture(0, 0), b = InPicture(kW * 16, kH * 16);
    const float cx = (a.x + b.x) * 0.5f, k = (b.y - a.y) / kH;
    const ImU32 ink = IM_COL32(92, 96, 104, 255);
    Text(kBody, cx, a.y + 391 * k, ink, "Xenosaga\xe2\x84\xa2 EPISODE I Der Wille zur Macht &", kC);
    Text(kBody, cx, a.y + 406 * k, ink, "\xc2\xa9 2001 NAMCO LTD., ALL RIGHTS RESERVED", kC);
}

/* ------------------------------------------------------------- the mark */
constexpr float kMarkX = 172, kMarkY = 450, kMarkW = 350, kMarkH = 167.4f;   // from the logo's middle and top, 1080 lines high

/* One of its pictures, halved until it is at most twice as wide as `want` pixels: the menus' textures have no smaller copies */
ImTextureID MarkPicture(const char* file, float want) {
    int w = 0, h = 0, n = 0;
    unsigned char* raw = stbi_load(AssetPath(file).c_str(), &w, &h, &n, 4);
    if (!raw) {
        std::fprintf(stderr, "[title] %s cannot be read: %s\n", file, stbi_failure_reason());
        return 0;
    }
    std::vector<uint8_t> px(raw, raw + size_t(w) * size_t(h) * 4);
    stbi_image_free(raw);
    for (; w % 2 == 0 && h % 2 == 0 && float(w) > want * 2; w /= 2, h /= 2)
        for (int y = 0; y < h / 2; ++y)
            for (int x = 0; x < w / 2; ++x) {
                const uint8_t* a = &px[(size_t(y) * 2 * size_t(w) + size_t(x) * 2) * 4];
                const uint8_t* q[4] = {a, a + 4, a + size_t(w) * 4, a + size_t(w) * 4 + 4};
                int alpha = 0, c[3] = {};
                for (const uint8_t* e : q) {
                    alpha += e[3];
                    for (int k = 0; k < 3; ++k) c[k] += e[k] * e[3];
                }
                uint8_t* to = &px[(size_t(y) * size_t(w / 2) + size_t(x)) * 4];   // behind what is still to be read
                for (int k = 0; k < 3; ++k) to[k] = uint8_t(alpha ? c[k] / alpha : 255);
                to[3] = uint8_t(alpha / 4);
            }
    std::vector<uint32_t> out(size_t(w) * size_t(h));
    std::memcpy(out.data(), px.data(), out.size() * 4);
    return ImTextureID(xsgmenu::RenderTexture(0, out.data(), uint32_t(w), uint32_t(h)));
}

void Mark() {
    static ImTextureID mark, light;
    static float made = 0;
    const ImVec2 a = InPicture(0, 0), b = InPicture(kW * 16, kH * 16);
    const float k = (b.y - a.y) / 1080, wide = kMarkW * k * ui.s;   // in pixels of the window
    if (made != wide) {                                              // the first time, and in a window of another size
        made = wide;
        for (ImTextureID* t : {&mark, &light})
            if (*t) xsgmenu::RenderTextureFree(uint64_t(*t));
        mark = MarkPicture("title/redux.png", wide), light = MarkPicture("title/redux_light.png", wide);
    }
    if (!mark) return;
    const uint64_t key = Key("title mark");
    const float in = In(key, 0.45f, 0.35f), keep = ui.a;
    const R r{(a.x + b.x) * 0.5f + (kMarkX + (1 - in) * 36) * k, a.y + kMarkY * k, kMarkW * k, kMarkH * k};
    ui.a *= in;
    Image(uint64_t(mark), r);
    // the light: a band as slanted as the letters, over them every eight seconds
    const float at = float(std::fmod(Since(key), 8.0)) - 1.0f;
    if (light && ui.motion && at > 0 && at < 1) {
        constexpr int kStrips = 180;                      // each as slanted as the letters (0.25 across for 1 down)
        const float lean = r.h * 0.25f, w = r.w + lean, mid = -0.2f + 1.4f * at;
        for (int i = 0; i < kStrips; ++i) {
            const float d = ((float(i) + 0.5f) / kStrips - mid) / 0.07f, glow = std::exp(-d * d);
            if (glow < 0.01f) continue;
            const float x0 = r.x + w * float(i) / kStrips, x1 = r.x + w * float(i + 1) / kStrips;
            const ImVec2 strip[4] = {{x0, r.y}, {x1, r.y}, {x1 - lean, r.b()}, {x0 - lean, r.b()}};
            ImagePoly(uint64_t(light), strip, 4, r, IM_COL32(255, 255, 255, int(190 * glow)));
        }
    }
    ui.a = keep;
}

}  // namespace

void TitleTake(uint32_t w, uint32_t h, const void* rgba) {
    if (w != kW || h != kH) return;
    std::vector<uint32_t> px(static_cast<const uint32_t*>(rgba), static_cast<const uint32_t*>(rgba) + size_t(w) * h);
    for (uint32_t& c : px) c |= 0xff000000u;
    const uint64_t hash = Fnv(px);
    if (hash == g.hash) return;   // the same as last time: it is there
    g.hash = hash;
    // where the logo and the lines are: what lies off the ground of its column
    const std::vector<uint32_t> prof = Profile(px);
    g.u0 = kW, g.u1 = 0;
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x)
            if (Off(px[size_t(y) * kW + size_t(x)], prof[size_t(x)]) > 30) g.u0 = std::min(g.u0, x), g.u1 = std::max(g.u1, x + 1);
    if (g.u0 >= g.u1) g.u0 = kW / 2, g.u1 = kW / 2;
    g.typed = hash == kUsPicture;
    if (g.typed)
        for (int y = kLinesTop; y < kLinesEnd; ++y)
            for (int x = 0; x < kW; ++x) px[size_t(y) * kW + size_t(x)] = prof[size_t(x)];
    if (g.sharp) xsgmenu::RenderTextureFree(uint64_t(g.sharp));
    g.sharp = 0;
    g.sharp_at = -1;
    const std::string cached = Cached(hash);
    if (FILE* f = cached.empty() ? nullptr : std::fopen(cached.c_str(), "rb")) std::fclose(f);   // read on the worker at once
    else ArtImageSet(kQuick, w, h, px.data(), w * h * 4);   // the first time on this PC: something to show for the seconds it takes
    g.work = std::async(std::launch::async, Sharpen, std::move(px), hash);
}

void TitleScreen(const HudTitle& m) {
    if (m.logo) {              // the logos before it: the renderer runs namco's white on to the sides (HudLogo)
        if (m.logo == 2) {     // the clouds' hard 4:3 edges fade into the black beside them
            const float l = InPicture(0, 0).x, r = InPicture(kW * 16, 0).x, w = 140;
            if (l > 1) GradH({l, 0, w, ui.H}, IM_COL32(0, 0, 0, 255), IM_COL32(0, 0, 0, 0)), GradH({r - w, 0, w, ui.H}, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 255));
        }
        return;
    }
    if (g.work.valid() && g.work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const std::vector<uint32_t> px = g.work.get();
        if (!px.empty()) {
            g.sharp = ImTextureID(xsgmenu::RenderTexture(0, px.data(), kW * kS, kH * kS));
            g.sharp_at = ui.t;
        }
    }
    const ImTextureID quick = ArtImage(kQuick);
    const float sharp = !g.sharp ? 0 : ui.motion && quick ? Smooth(float(ui.t - g.sharp_at) / 0.6f) : 1;
    if (sharp >= 1 && quick) ArtImageDrop(kQuick);   // 14 MB that are not shown any more
    if (sharp < 1 && quick) Ground(quick);
    if (sharp > 0) {
        const float keep = ui.a;
        ui.a *= sharp;
        Ground(g.sharp);
        ui.a = keep;
    }
    if (g.typed && (quick || g.sharp)) Lines();
    if (quick || g.sharp) Mark();
    Dust();
    Menu(m);
    // what this is: the version, in an ink that reads on the white light and on the blue-grey rim alike (at 4:3 it lies across both)
    const std::string v = TS("Version %s", xsgmenu::Version().c_str());
    Text(kMicro, ui.W - ui.side, 1080 - kEdge, IM_COL32(34, 44, 60, 200), v.c_str(), kRt);
    pcui::UpdatePoll();
    if (const std::string n = pcui::UpdateNew(); !n.empty())
        Text(kLabel, ui.W - ui.side, 1080 - kEdge - 30, IM_COL32(34, 44, 60, 255), TS("%s is available: Settings, About", n.c_str()).c_str(), kRt);
    const float black = std::clamp(float(m.fade) / 128, 0.0f, 1.0f);
    if (black > 0) Fill({0, 0, ui.W, ui.H}, IM_COL32(0, 0, 0, int(255 * black)));
}

}  // namespace xsgui
