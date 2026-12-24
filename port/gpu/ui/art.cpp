/* The game's whole pictures.  See art.h. */
#include "art.h"

#include "../menu/menu_render.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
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

}  // namespace

/* The 4x upscale takes ~240 ms: it runs on a worker, and the picture already shown stays until it is done.  The game
   sends the title's picture each time the title comes up: an unchanged one is not upscaled again. */
void ArtImageSet(uint32_t id, uint32_t w, uint32_t h, const void* rgba, uint32_t len) {
    if (!w || !h || len < w * h * 4) return;
    uint64_t hash = 0xcbf29ce484222325ull ^ (uint64_t(w) << 32 | h);
    const uint64_t* q = static_cast<const uint64_t*>(rgba);
    for (uint32_t i = 0; i < w * h / 2; ++i) hash = (hash ^ q[i]) * 0x100000001b3ull;
    auto old = g_hash.find(id);
    if (old != g_hash.end() && old->second == hash) return;
    g_hash[id] = hash;
    constexpr uint32_t S = 4;
    std::vector<uint32_t> src(static_cast<const uint32_t*>(rgba), static_cast<const uint32_t*>(rgba) + size_t(w) * h);
    g_pending[id] = Pending{w * S, h * S, std::async(std::launch::async, [src = std::move(src), w, h] { return Upscale(src.data(), w, h, S); })};
}

ImTextureID ArtImage(uint32_t id) {
    auto p = g_pending.find(id);
    if (p != g_pending.end() && p->second.px.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const std::vector<uint32_t> out = p->second.px.get();
        g_images[id] = ImTextureID(xsgmenu::RenderTexture(uint64_t(g_images[id]), out.data(), p->second.w, p->second.h));
        g_pending.erase(p);
    }
    auto it = g_images.find(id);
    return it == g_images.end() ? ImTextureID(0) : it->second;
}

void ArtImageDrop(uint32_t id) {
    auto it = g_images.find(id);
    if (it == g_images.end()) return;
    xsgmenu::RenderTextureFree(uint64_t(it->second));
    g_images.erase(it);
    g_hash.erase(id);
}

}  // namespace xsgui
