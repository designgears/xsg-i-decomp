/* The game's whole pictures.  See art.h. */
#include "art.h"

#include "../menu/menu_render.h"
#include "../pcui/art.h"
#include "../pcui/sr.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <future>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace xsgui {
namespace {

// Catmull-Rom upscale by S, then a light unsharp mask; opaque
std::vector<uint32_t> Upscale(const uint32_t* src32, uint32_t w, uint32_t h, uint32_t S) {
    const uint8_t* src = reinterpret_cast<const uint8_t*>(src32);
    const uint32_t W = w * S, H = h * S;
    auto px = [&](int x, int y, int c) -> float {
        x = std::clamp(x, 0, int(w) - 1);
        y = std::clamp(y, 0, int(h) - 1);
        return c == 3 ? 255.0f : float(src[(size_t(y) * w + x) * 4 + c]);
    };
    auto cub = [](float t, float a, float b, float c, float d) {
        return b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
    };
    std::vector<float> up(size_t(W) * H * 4);
    for (uint32_t y = 0; y < H; ++y) {
        const float fy = (float(y) + 0.5f) / float(S) - 0.5f;
        const int iy = int(std::floor(fy));
        const float ty = fy - float(iy);
        for (uint32_t x = 0; x < W; ++x) {
            const float fx = (float(x) + 0.5f) / float(S) - 0.5f;
            const int ix = int(std::floor(fx));
            const float tx = fx - float(ix);
            for (int c = 0; c < 4; ++c) {
                float col[4];
                for (int j = 0; j < 4; ++j)
                    col[j] = cub(tx, px(ix - 1, iy - 1 + j, c), px(ix, iy - 1 + j, c), px(ix + 1, iy - 1 + j, c), px(ix + 2, iy - 1 + j, c));
                up[(size_t(y) * W + x) * 4 + c] = cub(ty, col[0], col[1], col[2], col[3]);
            }
        }
    }
    std::vector<uint32_t> out(size_t(W) * H);
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x) {
            uint32_t o = 0;
            for (int c = 0; c < 4; ++c) {
                float v = up[(size_t(y) * W + x) * 4 + c];
                if (c < 3) {
                    float blur = 0;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            const uint32_t xx = uint32_t(std::clamp(int(x) + dx, 0, int(W) - 1)), yy = uint32_t(std::clamp(int(y) + dy, 0, int(H) - 1));
                            blur += up[(size_t(yy) * W + xx) * 4 + c];
                        }
                    v += 0.6f * (v - blur / 9.0f);
                }
                o |= uint32_t(std::clamp(v, 0.0f, 255.0f) + 0.5f) << (8 * c);
            }
            out[size_t(y) * W + x] = o;
        }
    return out;
}

struct Pending { uint32_t w, h; std::future<std::vector<uint32_t>> px; };
std::unordered_map<uint32_t, Pending> g_pending;
std::unordered_map<uint32_t, uint64_t> g_hash;
std::unordered_map<uint32_t, ImTextureID> g_images;

/* The minigames' small drawings (cards, a table; ids from kNetFirst on) are enlarged by the art network (pcui/sr.h)
   instead: shown as the disc has them at once, the network's when it is done.  One worker does them one after the
   other, and the results are kept in the cache folder, so the next time they are there at once. */
constexpr uint32_t kNetFirst = 0x100;
struct Pic { uint32_t id = 0, w = 0, h = 0; uint64_t hash = 0; std::vector<uint32_t> px; };
std::unordered_map<uint32_t, Pic> g_raw;            // the disc's, for the next ArtImage
std::mutex g_net_mu;
std::deque<Pic> g_net_todo, g_net_done;
bool g_net_working;

void NetWork() {
    const std::string dir = pcui::CacheDir();
    pcui::SrInit(pcui::AssetPath("sr/animevideov3-x4.f16"));
    for (;;) {
        Pic p;
        {
            std::lock_guard<std::mutex> l(g_net_mu);
            if (g_net_todo.empty()) { g_net_working = false; break; }
            p = std::move(g_net_todo.front());
            g_net_todo.pop_front();
        }
        char name[64];
        std::snprintf(name, sizeof name, "/art2_%016llx.rgba", static_cast<unsigned long long>(p.hash));
        const std::string path = dir.empty() ? std::string() : dir + name;
        std::vector<uint32_t> hi(size_t(p.w) * p.h * 16);
        FILE* f = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
        const bool cached = f && std::fread(hi.data(), 4, hi.size(), f) == hi.size();
        if (f) std::fclose(f);
        if (!cached) {
            hi = pcui::SrUpscale4(p.px, int(p.w), int(p.h));
            if (hi.empty()) continue;           // no weights: the disc's picture stays
            const std::string tmp = path + ".tmp";
            if (!path.empty())
                if (FILE* o = std::fopen(tmp.c_str(), "wb")) {
                    const bool ok = std::fwrite(hi.data(), 4, hi.size(), o) == hi.size();
                    if (std::fclose(o) == 0 && ok) std::rename(tmp.c_str(), path.c_str());
                    else std::remove(tmp.c_str());
                }
        }
        p.px = std::move(hi);
        p.w *= 4, p.h *= 4;
        std::lock_guard<std::mutex> l(g_net_mu);
        g_net_done.push_back(std::move(p));
    }
    pcui::SrFree();
}

void Show(uint32_t id, const uint32_t* px, uint32_t w, uint32_t h) {
    g_images[id] = ImTextureID(xsgmenu::RenderTexture(uint64_t(g_images[id]), px, w, h));
}

}  // namespace

/* The 4x upscale takes ~240 ms: it runs on a worker, and the picture already shown stays until it is done.  The game
   sends the title's picture each time the title comes up: an unchanged one is not upscaled again. */
void ArtImageSet(uint32_t id, uint32_t w, uint32_t h, const void* rgba, uint32_t len) {
    if (!w || !h || len < w * h * 4) return;
    if (id == 1) return TitleTake(w, h, rgba);
    uint64_t hash = 0xcbf29ce484222325ull ^ (uint64_t(w) << 32 | h);
    const uint64_t* q = static_cast<const uint64_t*>(rgba);
    for (uint32_t i = 0; i < w * h / 2; ++i) hash = (hash ^ q[i]) * 0x100000001b3ull;
    auto old = g_hash.find(id);
    if (old != g_hash.end() && old->second == hash) return;
    g_hash[id] = hash;
    if (id >= kNetFirst) {
        Pic p{id, w, h, hash, std::vector<uint32_t>(static_cast<const uint32_t*>(rgba), static_cast<const uint32_t*>(rgba) + size_t(w) * h)};
        for (uint32_t& c : p.px) c |= 0xff000000u;  // opaque, as the bicubic path makes them
        g_raw[id] = p;
        std::lock_guard<std::mutex> l(g_net_mu);
        g_net_todo.push_back(std::move(p));
        if (!g_net_working) {
            g_net_working = true;
            std::thread(NetWork).detach();
        }
        return;
    }
    constexpr uint32_t S = 4;
    std::vector<uint32_t> src(static_cast<const uint32_t*>(rgba), static_cast<const uint32_t*>(rgba) + size_t(w) * h);
    g_pending[id] = Pending{w * S, h * S, std::async(std::launch::async, [src = std::move(src), w, h] { return Upscale(src.data(), w, h, S); })};
}

ImTextureID ArtImage(uint32_t id) {
    if (id >= kNetFirst) {
        std::deque<Pic> done;
        {
            std::lock_guard<std::mutex> l(g_net_mu);
            done.swap(g_net_done);
        }
        for (const Pic& d : done) {
            auto h = g_hash.find(d.id);
            if (h != g_hash.end() && h->second == d.hash) Show(d.id, d.px.data(), d.w, d.h), g_raw.erase(d.id);
        }
        auto r = g_raw.find(id);
        if (r != g_raw.end() && !g_images.count(id)) Show(id, r->second.px.data(), r->second.w, r->second.h);
    }
    auto p = g_pending.find(id);
    if (p != g_pending.end() && p->second.px.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const std::vector<uint32_t> out = p->second.px.get();
        g_images[id] = ImTextureID(xsgmenu::RenderTexture(uint64_t(g_images[id]), out.data(), p->second.w, p->second.h));
        g_pending.erase(p);
    }
    auto it = g_images.find(id);
    return it == g_images.end() ? ImTextureID(0) : it->second;
}

bool ArtImageHas(uint32_t id) { return g_hash.count(id) != 0; }

void ArtImageDrop(uint32_t id) {
    g_raw.erase(id);
    g_hash.erase(id);
    auto it = g_images.find(id);
    if (it == g_images.end()) return;
    xsgmenu::RenderTextureFree(uint64_t(it->second));
    g_images.erase(it);
}

}  // namespace xsgui
