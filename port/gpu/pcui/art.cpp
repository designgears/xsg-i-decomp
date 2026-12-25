/* The native PC UI's pictures.  See art.h. */
#include "art.h"

#include "../menu/menu_render.h"
#include "../gs_texture.h"
#include "ps2host/gs.h"
#include "pcui.h"
#include "sr.h"
#include "ui.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL_filesystem.h>
#endif

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unordered_map>
#include <vector>

namespace pcui {
namespace {

/* Where a picture is on the menu's page (1024 x 256, 8 bits a texel): end_print.c's uv tables and palettes,
   picked as menu_1.c MenuFaceEpidGet does. */
struct Src { int id, x, y, w, h; uint32_t clut; };
constexpr Src kSrc[] = {
    {1, 640, 0, 64, 93, 0xfe600},  {2, 576, 0, 64, 93, 0xfe300},  {3, 512, 0, 64, 93, 0xfe300},  {5, 576, 93, 64, 93, 0xfe700},
    {6, 704, 0, 64, 93, 0xfe600},  {7, 512, 93, 64, 93, 0xfe700}, {10, 704, 93, 64, 93, 0xfea00}, {11, 768, 0, 64, 93, 0xfeb00},
    {12, 640, 93, 64, 93, 0xfea00},
    // the A.G.W.S. share eight pictures; one is kept per picture (kAgws)
    {100, 768, 93, 63, 48, 0xfee00}, {101, 832, 93, 63, 48, 0xfee00}, {102, 896, 93, 63, 48, 0xfee00},
    {103, 960, 93, 63, 48, 0xfee00}, {104, 768, 141, 63, 48, 0xfee00}, {105, 832, 141, 63, 48, 0xfee00},
    {106, 896, 141, 63, 48, 0xfee00}, {107, 960, 141, 63, 48, 0xfee00},
};
constexpr int kN = int(sizeof kSrc / sizeof kSrc[0]);
constexpr int kAgws[16] = {102, 101, 106, 107, 102, 100, 103, 103, 103, 104, 105, 103, 103, 103, 103, 103};   // ids 17..32

struct Slot {
    Picture pic;
    std::vector<uint32_t> px;       // finished by the worker, not a texture yet
    uint32_t w = 0, h = 0;
};
Slot g_slot[kN];
std::mutex g_mu;                    // g_slot[].px
std::atomic<int> g_ready{0};
bool g_started;

}  // namespace

std::string CacheDir() {
#ifdef _WIN32
    std::string d = XsgWinDir("LOCALAPPDATA");
    if (d.empty()) return d;
    d += "/xsg";
    mkdir(d.c_str(), 0755);
    d += "/cache";
#else
    const char *x = std::getenv("XDG_CACHE_HOME"), *home = std::getenv("HOME");
    std::string d = x && *x ? std::string(x) + "/xsg" : home ? std::string(home) + "/.cache/xsg" : std::string();
    if (d.empty()) return d;
#endif
    mkdir(d.c_str(), 0755);
    return d;
}

namespace {

std::string AssetPath(const char* rel) {   // as ui/prompts.cpp finds the prompt icons
    struct stat st;
#ifdef XSG_ASSETS_DIR
    if (*XSG_ASSETS_DIR && stat((std::string(XSG_ASSETS_DIR "/") + rel).c_str(), &st) == 0) return std::string(XSG_ASSETS_DIR "/") + rel;
#endif
    if (const char* a = std::getenv("APPDIR"); a && *a) return std::string(a) + "/usr/share/xsg/" + rel;
#ifdef XSG_GPU_SDL
    if (const char* b = SDL_GetBasePath(); b && *b)
        for (const char* dir : {"../share/xsg/", "share/xsg/"})
            if (stat((std::string(b) + dir + rel).c_str(), &st) == 0) return std::string(b) + dir + rel;
#endif
    return rel;
}

/* The page as the GS would hold it: the file's one upload (32-bit, 512 x 128 at word 0xF0000). */
std::unique_ptr<ps2host::gs::Memory> LoadPage(const uint8_t* d, size_t size) {
    struct Entry { uint32_t pos, h; int32_t addr, qwords, offset; };
    int32_t n, first;
    if (size < 0x30 || std::memcmp(d, "XTX", 3)) return nullptr;
    std::memcpy(&n, d + 8, 4);
    std::memcpy(&first, d + 12, 4);
    auto m = std::make_unique<ps2host::gs::Memory>();
    for (int i = 0; i < n && i < 64; ++i) {
        Entry e;
        if (first < 0 || size_t(first) + size_t(i + 1) * sizeof e > size) return nullptr;
        std::memcpy(&e, d + first + size_t(i) * sizeof e, sizeof e);
        const uint32_t w = e.pos & 0xffff, bw = e.pos >> 16;
        const size_t words = size_t(w) * e.h, at = size_t(e.offset) + (size_t(e.qwords) - words / 4) * 16;   // its own VIF / GIF tags first
        if (!w || w > 1024 || e.h > 1024 || size_t(e.qwords) < words / 4 || at + words * 4 > size) return nullptr;
        std::vector<uint32_t> row(w);
        for (uint32_t y = 0; y < e.h; ++y) {
            std::memcpy(row.data(), d + at + size_t(y) * w * 4, size_t(w) * 4);
            m->WriteRun(uint32_t(e.addr + 0xF0000) >> 6, bw, 0, y, ps2host::gs::PSMCT32, row.data(), w);
        }
    }
    return m;
}

uint64_t Hash(const std::vector<uint32_t>& px) {
    uint64_t h = 1469598103934665603ull;
    for (uint32_t c : px) h = (h ^ c) * 1099511628211ull;
    return h;
}

void Work(std::vector<uint8_t> file) {
    const auto mem = LoadPage(file.data(), file.size());
    if (!mem) { std::fprintf(stderr, "[pcui] the menu's texture page is not readable; no portraits\n"); return; }
    const std::string dir = CacheDir();
    SrInit(AssetPath("sr/animevideov3-x4.f16"));
    std::vector<uint32_t> page;
    uint32_t page_clut = 0, pw = 0, ph = 0;
    int drawn = 0;
    for (int i = 0; i < kN; ++i) {
        const Src& s = kSrc[i];
        if (s.clut != page_clut) {   // end_print.c endPrintInfoSet's TEX0: PSMT8 at 0x3C00, 1024 x 256, this palette
            page = xsgtex::DecodeTexture(mem->data(), 0x2000000629343C00ull | uint64_t(s.clut >> 6) << 37, 0, &pw, &ph);
            page_clut = s.clut;
        }
        if (pw < 1024 || ph < 256) return;
        std::vector<uint32_t> px(size_t(s.w) * s.h);
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < s.w; ++x) {
                uint32_t c = page[size_t(s.y + y) * pw + size_t(s.x + x)];
                const uint32_t a = std::min(255u, (c >> 24) * 2);   // the GS' 0x80 is opaque
                px[size_t(y) * s.w + x] = (c & 0xffffff) | a << 24;
            }
        // finished before, on this machine?
        const uint32_t w = uint32_t(s.w) * 4, h = uint32_t(s.h) * 4;
        char name[64];
        std::snprintf(name, sizeof name, "/art1_%016llx.rgba", static_cast<unsigned long long>(Hash(px)));
        const std::string path = dir.empty() ? std::string() : dir + name;
        std::vector<uint32_t> hi(size_t(w) * h);
        FILE* f = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
        const bool cached = f && std::fread(hi.data(), 4, hi.size(), f) == hi.size();
        if (f) std::fclose(f);
        uint32_t ow = w, oh = h;
        if (!cached) {
            hi = SrUpscale4(px, s.w, s.h);
            ++drawn;
            if (hi.empty()) {   // no weights: the disc's own picture
                hi = px;
                ow = uint32_t(s.w);
                oh = uint32_t(s.h);
            } else if (!path.empty()) {
                const std::string tmp = path + ".tmp";
                if (FILE* o = std::fopen(tmp.c_str(), "wb")) {
                    const bool ok = std::fwrite(hi.data(), 4, hi.size(), o) == hi.size();
                    if (std::fclose(o) == 0 && ok) std::rename(tmp.c_str(), path.c_str());
                    else std::remove(tmp.c_str());
                }
            }
        }
        std::lock_guard<std::mutex> l(g_mu);
        g_slot[i].px = std::move(hi);
        g_slot[i].w = ow;
        g_slot[i].h = oh;
        g_ready++;
    }
    SrFree();
    std::fprintf(stderr, "[pcui] portraits ready (%d redrawn, %d from the cache)\n", drawn, kN - drawn);
}

Picture Of(int id) {
    for (int i = 0; i < kN; ++i)
        if (kSrc[i].id == id) return g_slot[i].pic;
    return {};
}

/* ------------------------------------------------------------- pictures of saves */
struct Wanted { uint64_t key; std::string path; int offset, w, h; bool small; };
struct Read { uint64_t key; uint32_t w, h; std::vector<uint32_t> px; };
struct Shown { Picture pic; double used = 0; };
std::mutex g_save_mu;               // the two queues and g_reader
std::deque<Wanted> g_wanted;
std::vector<Read> g_read;
bool g_reader;                      // the worker runs: until there is nothing left to read
std::unordered_map<uint64_t, Shown> g_shown;
std::vector<uint32_t> g_scene_px;   // sent when a menu opens, a texture when a page shows it
uint32_t g_scene_w, g_scene_h;
Picture g_scene;

std::vector<uint32_t> ReadPicture(const Wanted& q, uint32_t* ow, uint32_t* oh) {
    const size_t n = size_t(q.w) * size_t(q.h) * 3;
    std::vector<uint8_t> rgb(n);
    std::ifstream f(std::filesystem::u8path(q.path), std::ios::binary);
    if (!f.seekg(q.offset) || !f.read(reinterpret_cast<char*>(rgb.data()), std::streamsize(n))) return {};
    const int k = q.small && q.w >= 320 ? 2 : 1;   // no mipmaps here: a list's rows are a third of the size
    const int w = q.w / k, h = q.h / k;
    std::vector<uint32_t> px(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint32_t s[3] = {0, 0, 0};
            for (int v = 0; v < k; ++v)
                for (int u = 0; u < k; ++u)
                    for (int c = 0; c < 3; ++c) s[c] += rgb[(size_t(y * k + v) * size_t(q.w) + size_t(x * k + u)) * 3 + size_t(c)];
            const uint32_t d = uint32_t(k * k);
            px[size_t(y) * size_t(w) + size_t(x)] = s[0] / d | (s[1] / d) << 8 | (s[2] / d) << 16 | 0xff000000u;
        }
    *ow = uint32_t(w), *oh = uint32_t(h);
    return px;
}

void ReadSaves() {
    // a PS2 save's 128 x 112, shown large, is redrawn like the portraits: that takes a moment, so only when every picture
    // is there as it is, and the one looked at last first
    struct Tiny { uint64_t key; int w, h; std::vector<uint32_t> px; };
    std::vector<Tiny> redraw;
    bool used = false;
    for (;;) {
        Wanted q;
        bool read = false;
        {
            std::unique_lock<std::mutex> l(g_save_mu);
            if (!g_wanted.empty()) {
                q = std::move(g_wanted.back());   // what was scrolled to last is on the screen
                g_wanted.pop_back();
                read = true;
            } else if (redraw.empty()) {
                g_reader = false;
                l.unlock();
                if (used) SrFree();
                return;
            }
        }
        Read r{};
        if (read) {
            r.key = q.key;
            r.px = ReadPicture(q, &r.w, &r.h);
            if (!q.small && q.w <= 160 && !r.px.empty()) {
                if (redraw.size() >= 4) redraw.erase(redraw.begin());   // scrolled past long ago
                redraw.push_back({q.key, int(r.w), int(r.h), r.px});
            }
        } else {
            const Tiny t = std::move(redraw.back());
            redraw.pop_back();
            r = {t.key, uint32_t(t.w) * 4, uint32_t(t.h) * 4, SrUpscale4(t.px, t.w, t.h)};
            used = true;
        }
        std::lock_guard<std::mutex> l(g_save_mu);
        g_read.push_back(std::move(r));
    }
}

void SavesPump() {
    std::vector<Read> done;
    {
        std::lock_guard<std::mutex> l(g_save_mu);
        done.swap(g_read);
    }
    for (Read& r : done) {
        auto it = g_shown.find(r.key);
        if (it == g_shown.end() || r.px.empty()) continue;
        if (it->second.pic.tex) xsgmenu::RenderTextureFree(it->second.pic.tex);
        it->second.pic = {xsgmenu::RenderTexture(0, r.px.data(), r.w, r.h), float(r.w), float(r.h)};
    }
    for (auto it = g_shown.begin(); it != g_shown.end();) {
        if (ui.t - it->second.used < 3.0) { ++it; continue; }
        if (it->second.pic.tex) xsgmenu::RenderTextureFree(it->second.pic.tex);
        it = g_shown.erase(it);
    }
}

}  // namespace

std::string SrWeights() { return AssetPath("sr/animevideov3-x4.f16"); }

Picture SavePicture(uint64_t key, const std::string& path, int offset, int w, int h, bool small) {
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || offset < 0) return {};
    auto it = g_shown.find(key);
    if (it == g_shown.end()) {
        it = g_shown.emplace(key, Shown()).first;
        std::lock_guard<std::mutex> l(g_save_mu);
        g_wanted.push_back({key, path, offset, w, h, small});
        if (!g_reader) {
            g_reader = true;
            std::thread(ReadSaves).detach();
        }
    }
    it->second.used = ui.t;
    return it->second.pic;
}

void ScenePicture(const uint8_t* rgb, int w, int h) {
    g_scene_px.resize(size_t(w) * size_t(h));
    for (size_t i = 0; i < g_scene_px.size(); ++i)
        g_scene_px[i] = uint32_t(rgb[i * 3]) | uint32_t(rgb[i * 3 + 1]) << 8 | uint32_t(rgb[i * 3 + 2]) << 16 | 0xff000000u;
    g_scene_w = uint32_t(w);
    g_scene_h = uint32_t(h);
}

Picture Scene() {
    if (!g_scene_px.empty()) {
        g_scene = {xsgmenu::RenderTexture(g_scene.tex, g_scene_px.data(), g_scene_w, g_scene_h), float(g_scene_w), float(g_scene_h)};
        std::vector<uint32_t>().swap(g_scene_px);
    }
    return g_scene;
}

void ArtClosed() {
    BookClosed();
    for (auto& [key, s] : g_shown)
        if (s.pic.tex) xsgmenu::RenderTextureFree(s.pic.tex);
    g_shown.clear();
    if (g_scene.tex) xsgmenu::RenderTextureFree(g_scene.tex);
    g_scene = {};
    std::vector<uint32_t>().swap(g_scene_px);
    std::lock_guard<std::mutex> l(g_save_mu);
    g_wanted.clear();
}

void ArtPage(const void* xtx, size_t size) {
    if (g_started || !size) return;
    g_started = true;
    const uint8_t* p = static_cast<const uint8_t*>(xtx);
    std::thread(Work, std::vector<uint8_t>(p, p + size)).detach();
}

void ArtPump() {
    SavesPump();
    BookPump();
    if (g_ready.load() == 0) return;
    std::lock_guard<std::mutex> l(g_mu);
    for (Slot& s : g_slot)
        if (!s.px.empty()) {
            s.pic.tex = xsgmenu::RenderTexture(0, s.px.data(), s.w, s.h);
            s.pic.w = float(s.w);
            s.pic.h = float(s.h);
            std::vector<uint32_t>().swap(s.px);
        }
    g_ready = 0;
}

Picture Portrait(int member) { return Of(member == 4 || member == 8 || member == 9 ? 12 : member); }
Picture AgwsPicture(int id) { return id >= 17 && id <= 32 ? Of(kAgws[id - 17]) : Picture{}; }

}  // namespace pcui
