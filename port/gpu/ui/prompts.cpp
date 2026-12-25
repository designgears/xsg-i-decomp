/* Pictures of buttons.  See prompts.h. */
#include "prompts.h"

#include "../deck.h"
#include "../menu/cfg.h"
#include "../menu/menu_render.h"
#include "../xsg_input.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <cstdlib>
#include <sys/stat.h>
#ifdef XSG_GPU_SDL
#include <SDL3/SDL_filesystem.h>
#endif

#ifndef XSG_PROMPTS_DIR
#define XSG_PROMPTS_DIR "assets/prompts"
#endif

namespace xsgui {
namespace {
const char* const kFamily[] = {"xbox", "playstation", "nintendo", "keyboard", "deck"};
const char* const kButton[] = {"south", "east", "west", "north", "lb", "rb", "lt", "rt", "back", "start", "l3", "r3", "ls", "rs",
                               "dpad", "up", "down", "left", "right", "left", "right", "middle", "move", "wheel"};
bool g_have_pad;
int g_force = -1;

/* A picture as it is on the disk, and as textures at the sizes it is shown at: made for a size, each stays as sharp as
   text; the graphics card's own reduction of a 96 pixel picture to 30 is a blur or a flicker. */
struct Pic {
    int w = 0, h = 0;                        // 0: there is none
    std::vector<float> px;                   // r, g, b times alpha, alpha
    std::unordered_map<int, ImTextureID> at; // by height
};
std::unordered_map<std::string, Pic> g_cache;   // "family/style/button"

Pic& Load(const std::string& rel) {
    auto it = g_cache.find(rel);
    if (it != g_cache.end()) return it->second;
    Pic& pic = g_cache[rel];
    // the pictures: the source tree's (a build run in place; empty in packaged builds), else an
    // AppImage's copy, else next to the executable: <dir of xsg-gpu>/../share/xsg/prompts (the
    // Windows zip: gpu\xsg-gpu.exe, share\xsg\prompts) or <dir>/prompts (port/packaging)
    static const std::string dir = [] {
        struct stat st;
        if (*XSG_PROMPTS_DIR && stat(XSG_PROMPTS_DIR, &st) == 0) return std::string(XSG_PROMPTS_DIR);
        if (const char* a = std::getenv("APPDIR"); a && *a) return std::string(a) + "/usr/share/xsg/prompts";
#ifdef XSG_GPU_SDL
        if (const char* b = SDL_GetBasePath(); b && *b) {
            for (const char* rel : {"../share/xsg/prompts", "share/xsg/prompts", "prompts"}) {
                const std::string d = std::string(b) + rel;
                if (stat(d.c_str(), &st) == 0) return d;
            }
        }
#endif
        return std::string(XSG_PROMPTS_DIR);
    }();
    const std::string path = dir + "/" + rel + ".png";
    int w = 0, h = 0, n = 0;
    if (unsigned char* px = stbi_load(path.c_str(), &w, &h, &n, 4)) {
        pic.w = w;
        pic.h = h;
        pic.px.resize(size_t(w) * size_t(h) * 4);
        for (size_t i = 0; i < pic.px.size(); i += 4) {
            const float a = float(px[i + 3]) / 255;
            for (size_t c = 0; c < 3; ++c) pic.px[i + c] = float(px[i + c]) / 255 * a;
            pic.px[i + 3] = a;
        }
        stbi_image_free(px);
    }
    return pic;
}

/* What pixels of a line of n make pixel i of m, and how much of each: a cubic (Catmull-Rom) as wide as the reduction. */
struct Tap { int from; std::vector<float> k; };
std::vector<Tap> Taps(int n, int m) {
    const float step = float(n) / float(m), wide = std::max(step, 1.0f);
    std::vector<Tap> t(static_cast<size_t>(m));
    for (int i = 0; i < m; ++i) {
        const float c = (float(i) + 0.5f) * step - 0.5f;
        const int a = std::max(0, int(std::ceil(c - 2 * wide))), b = std::min(n - 1, int(std::floor(c + 2 * wide)));
        Tap& q = t[size_t(i)];
        q.from = a;
        float sum = 0;
        for (int j = a; j <= b; ++j) {
            const float x = std::fabs(float(j) - c) / wide;
            q.k.push_back(x < 1 ? 1.5f * x * x * x - 2.5f * x * x + 1 : x < 2 ? -0.5f * x * x * x + 2.5f * x * x - 4 * x + 2 : 0);
            sum += q.k.back();
        }
        for (float& k : q.k) k /= sum;
    }
    return t;
}

ImTextureID At(Pic& pic, int size) {
    if (!pic.h || size < 1) return 0;
    auto it = pic.at.find(size);
    if (it != pic.at.end()) return it->second;
    const int w = std::max(1, pic.w * size / pic.h), h = size;
    const auto tx = Taps(pic.w, w), ty = Taps(pic.h, h);
    std::vector<float> row(size_t(w) * size_t(pic.h) * 4);
    for (int y = 0; y < pic.h; ++y)
        for (int x = 0; x < w; ++x)
            for (size_t c = 0; c < 4; ++c) {
                float v = 0;
                const Tap& t = tx[size_t(x)];
                for (size_t k = 0; k < t.k.size(); ++k) v += t.k[k] * pic.px[(size_t(y) * size_t(pic.w) + size_t(t.from) + k) * 4 + c];
                row[(size_t(y) * size_t(w) + size_t(x)) * 4 + c] = v;
            }
    std::vector<uint32_t> out(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float v[4] = {};
            const Tap& t = ty[size_t(y)];
            for (size_t k = 0; k < t.k.size(); ++k)
                for (size_t c = 0; c < 4; ++c) v[c] += t.k[k] * row[((size_t(t.from) + k) * size_t(w) + size_t(x)) * 4 + c];
            const float a = std::clamp(v[3], 0.0f, 1.0f);
            uint32_t p = uint32_t(a * 255 + 0.5f) << 24;
            for (int c = 0; c < 3; ++c) p |= uint32_t(std::clamp(a > 0.002f ? v[c] / a : 0.0f, 0.0f, 1.0f) * 255 + 0.5f) << (c * 8);
            out[size_t(y) * size_t(w) + size_t(x)] = p;
        }
    return pic.at[size] = ImTextureID(xsgmenu::RenderTexture(0, out.data(), uint32_t(w), uint32_t(h)));
}

Pic* Find(int button) {
    if (button < 0 || button >= kPromptCount) return nullptr;
    const int f = PromptFamily();
    const bool mouse = button >= kMouseLeft;
    if (!mouse && f == 3) return nullptr;
    std::string style = xsgcfg::Get("display.prompt_style"), fam = mouse ? "mouse" : kFamily[f];
    if (f == 4 && !mouse) {   // the Deck: an Xbox pad's A B X Y, View and Menu, a PlayStation's L1 to R3, as grey as its own
        const bool ps = button == kLB || button == kRB || button == kLT || button == kRT || button == kPressL || button == kPressR;
        fam = ps ? "playstation" : "xbox";
        if (style == "default") style = "white";
    }
    if (style == "white" || style == "outline")
        if (Pic& p = Load(fam + "/" + style + "/" + kButton[button]); p.h) return &p;
    Pic& p = Load(fam + "/default/" + kButton[button]);
    return p.h ? &p : nullptr;
}
}  // namespace

void PromptsFrame(bool have_pad) { g_have_pad = have_pad; }

void PromptForce(int family) { g_force = family; }

int PromptFamily() {
    if (g_force >= 0) return g_force;
    const std::string p = xsgcfg::Get("display.prompts");
    for (int i = 0; i < 5; ++i)
        if (p == kFamily[i]) return i;
    if (!g_have_pad) return 3;
    const int l = xsginput::Layout();
    return l == xsginput::kXbox && xsgdeck::IsDeck() ? 4 : l;   // its own controls come as an Xbox pad
}

bool PromptIcon(int button) { return Find(button) != nullptr; }

bool PromptDraw(ImDrawList* dl, int button, ImVec2 c, float h, float alpha, float fb, ImU32 tint) {
    Pic* pic = Find(button);
    const int size = int(std::lround(h * fb));
    const ImTextureID id = pic ? At(*pic, size) : 0;
    if (!id) return false;
    const float a = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha, w = float(std::max(1, pic->w * size / pic->h));
    const ImVec2 at(std::floor(c.x * fb - w * 0.5f + 0.5f) / fb, std::floor(c.y * fb - float(size) * 0.5f + 0.5f) / fb);   // pixel on pixel
    dl->AddImage(id, at, ImVec2(at.x + w / fb, at.y + float(size) / fb), ImVec2(0, 0), ImVec2(1, 1),
                 (tint & 0x00ffffffu) | ImU32(float(tint >> 24) * a + 0.5f) << 24);
    return true;
}

}  // namespace xsgui
