/*
 * The skies, drawn better (sky.h).
 *
 * The game's skies are 8-bit pictures of 32 to 256 texels on a dome: one texel is 5 to 90 pixels wide on the screen.  What is made of
 * them, a few megabytes in up to some 20 ms, on threads of their own as soon as the batch is known (engine/eg_ahead.h):
 *   painted skies   four times the size by a cubic, without the steps and the noise of their palette, and once more without the
 *                   clouds; the shader lets wisps of cloud work on the difference of the two
 *   star fields     every bright texel is a star: where it is, how bright, which colour; the shader draws points
 *   views           the same enlargement, along the edges in them
 * The wisps come out of one tileable texture of noise, made here as well.
 */
#include "sky.h"

#include "device.hpp"
#include "engine/eg_ahead.h"
#include "engine/eg_upload.h"
#include "menu/cfg.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace xsgsky {
namespace {

enum Kind : int { KEPT, STARS, CLOUDS, DOME, PICTURE, PLAIN, NIGHT };     // sky.glsl
struct Line { Kind kind; bool round; float x, z, pole, detail, wide, tall; };
const Line kLines[] = {
#define XSG_SKY(texture, block, kind, round, x, z, pole, detail, wide, tall) {kind, round != 0, x, z, pole, detail, wide, tall},
#include "sky_kinds.h"
#undef XSG_SKY
};

Vulkan::Device* g_dev;

/* sky.glsl SkyConst */
struct Const { float inv[4][4], eye[4], move[4], region[4], look[4], amount[4], drift[4]; };

/* ---------------------------------------------------------------- pictures */
struct Rgb { float c[3]; };
struct Pic {
    int w = 0, h = 0;
    std::vector<Rgb> px;
    bool rs = false, rt = false;    // it repeats along s, t
    Pic() = default;
    Pic(int w_, int h_, bool rs_, bool rt_) : w(w_), h(h_), px(size_t(w_) * size_t(h_)), rs(rs_), rt(rt_) {}
    static int Fold(int i, int n, bool r) { return r ? ((i % n) + n) % n : std::clamp(i, 0, n - 1); }
    const Rgb& At(int x, int y) const { return px[size_t(Fold(y, h, rt)) * size_t(w) + size_t(Fold(x, w, rs))]; }
    Rgb& Here(int x, int y) { return px[size_t(y) * size_t(w) + size_t(x)]; }
};

/* Single texels for which the palette had no fitting colour (orange ones in cf2560's clouds): no channel is beyond all eight around it */
Pic Fit(const Pic& a) {
    Pic o = a;
    for (int j = 0; j < a.h; ++j)
        for (int i = 0; i < a.w; ++i)
            for (int c = 0; c < 3; ++c) {
                float lo = 255, hi = 0;
                for (int k = 0; k < 9; ++k)
                    if (k != 4) lo = std::min(lo, a.At(i + k % 3 - 1, j + k / 3 - 1).c[c]), hi = std::max(hi, a.At(i + k % 3 - 1, j + k / 3 - 1).c[c]);
                o.Here(i, j).c[c] = std::clamp(a.At(i, j).c[c], lo, hi);
            }
    return o;
}
/* The palette's noise and steps away: smoothed as far as a texel may have been rounded, and no further */
Pic Clean(const Pic& a, float most, int steps) {
    Pic x = a, n = a;
    for (int s = 0; s < steps; ++s) {
        for (int j = 0; j < a.h; ++j)
            for (int i = 0; i < a.w; ++i)
                for (int k = 0; k < 3; ++k) {
                    const float mid = (x.At(i - 1, j).c[k] + x.At(i + 1, j).c[k] + x.At(i, j - 1).c[k] + x.At(i, j + 1).c[k]) / 4, was = a.At(i, j).c[k];
                    n.Here(i, j).c[k] = std::clamp(x.At(i, j).c[k] + (mid - x.At(i, j).c[k]) * 0.8f, was - most, was + most);
                }
        std::swap(x, n);
    }
    return x;
}

/* `by` times the size.  soft: a B-spline, which has no corners left at all; else Catmull-Rom, sharpened by its distance from that, but
   never lighter or darker than what lies around */
Pic Enlarge(const Pic& a, int by, bool soft) {
    std::vector<std::array<float, 4>> cubic(static_cast<size_t>(by)), spline(static_cast<size_t>(by));
    std::vector<int> from(static_cast<size_t>(by));
    for (int i = 0; i < by; ++i) {
        const float p = (float(i) + 0.5f) / float(by) - 0.5f, f = p - std::floor(p);
        from[size_t(i)] = int(std::floor(p));
        cubic[size_t(i)] = {f * (-0.5f + f * (1 - 0.5f * f)), 1 + f * f * (-2.5f + 1.5f * f), f * (0.5f + f * (2 - 1.5f * f)), f * f * (-0.5f + 0.5f * f)};
        const float g = 1 - f;
        spline[size_t(i)] = {g * g * g / 6, (3 * f * f * f - 6 * f * f + 4) / 6, (3 * g * g * g - 6 * g * g + 4) / 6, f * f * f / 6};
    }
    const auto grow = [&](const Pic& s, const std::vector<std::array<float, 4>>& w, bool across) {
        Pic o(across ? s.w * by : s.w, across ? s.h : s.h * by, s.rs, s.rt);
        for (int j = 0; j < o.h; ++j)
            for (int i = 0; i < o.w; ++i) {
                const int k = across ? i : j, at = k / by + from[size_t(k % by)];
                const auto& q = w[size_t(k % by)];
                Rgb v = {};
                for (int n = 0; n < 4; ++n) {
                    const Rgb& p = across ? s.At(at + n - 1, j) : s.At(i, at + n - 1);
                    for (int c = 0; c < 3; ++c) v.c[c] += p.c[c] * q[size_t(n)];
                }
                o.Here(i, j) = v;
            }
        return o;
    };
    const Pic smooth = grow(grow(a, spline, true), spline, false);
    if (soft) return smooth;
    Pic o = grow(grow(a, cubic, true), cubic, false);
    std::vector<Rgb> lo(a.px.size()), hi(a.px.size());
    for (int j = 0; j < a.h; ++j)
        for (int i = 0; i < a.w; ++i) {
            Rgb l = a.At(i, j), h = l;
            for (int y = -1; y <= 1; ++y)
                for (int x = -1; x <= 1; ++x)
                    for (int c = 0; c < 3; ++c) l.c[c] = std::min(l.c[c], a.At(i + x, j + y).c[c]), h.c[c] = std::max(h.c[c], a.At(i + x, j + y).c[c]);
            lo[size_t(j) * size_t(a.w) + size_t(i)] = l, hi[size_t(j) * size_t(a.w) + size_t(i)] = h;
        }
    for (int j = 0; j < o.h; ++j)
        for (int i = 0; i < o.w; ++i) {
            const size_t k = size_t(j / by) * size_t(a.w) + size_t(i / by);
            for (int c = 0; c < 3; ++c) {
                float& v = o.Here(i, j).c[c];
                v = std::clamp(2 * v - smooth.At(i, j).c[c], lo[k].c[c] - 4, hi[k].c[c] + 4);
            }
        }
    return o;
}

/* Twice the size with the new texels taken along the edges, not across them (directional cubic interpolation) */
Pic Double(const Pic& a) {
    Pic o(a.w * 2, a.h * 2, a.rs, a.rt);
    const auto lum = [](const Rgb& p) { return p.c[0] * 0.3f + p.c[1] * 0.59f + p.c[2] * 0.11f; };
    /* one of the two ways across, or both, by how much changes along each */
    const auto pick = [](const Rgb& p, const Rgb& q, float along_p, float along_q) {
        const float wp = 1 / (1 + std::pow(along_p, 5.0f)), wq = 1 / (1 + std::pow(along_q, 5.0f)), k = wp / (wp + wq);
        const float t = along_p > 1.15f * along_q ? 0.0f : along_q > 1.15f * along_p ? 1.0f : k;
        Rgb v;
        for (int c = 0; c < 3; ++c) v.c[c] = std::clamp(p.c[c] * t + q.c[c] * (1 - t), 0.0f, 255.0f);
        return v;
    };
    const auto cubic = [](const Rgb& p0, const Rgb& p1, const Rgb& p2, const Rgb& p3) {
        Rgb v;
        for (int c = 0; c < 3; ++c) v.c[c] = (9 * (p1.c[c] + p2.c[c]) - p0.c[c] - p3.c[c]) / 16;
        return v;
    };
    for (int j = 0; j < a.h; ++j)
        for (int i = 0; i < a.w; ++i) o.Here(2 * i, 2 * j) = a.At(i, j);
    for (int j = 0; j < a.h; ++j)       // in the middle of four
        for (int i = 0; i < a.w; ++i) {
            float down = 0, up = 0;
            for (int y = -1; y <= 1; ++y)
                for (int x = -1; x <= 1; ++x) {
                    down += std::fabs(lum(a.At(i + x, j + y)) - lum(a.At(i + x + 1, j + y + 1)));
                    up += std::fabs(lum(a.At(i + x + 1, j + y)) - lum(a.At(i + x, j + y + 1)));
                }
            o.Here(2 * i + 1, 2 * j + 1) = pick(cubic(a.At(i - 1, j - 1), a.At(i, j), a.At(i + 1, j + 1), a.At(i + 2, j + 2)),
                                                cubic(a.At(i + 2, j - 1), a.At(i + 1, j), a.At(i, j + 1), a.At(i - 1, j + 2)), down, up);
        }
    for (int j = 0; j < o.h; ++j)       // between two
        for (int i = 0; i < o.w; ++i) {
            if (((i + j) & 1) == 0) continue;
            float across = 0, down = 0;
            for (int k = -1; k <= 1; k += 2) {
                across += std::fabs(lum(o.At(i - 1, j + 2 * k)) - lum(o.At(i + 1, j + 2 * k))) + std::fabs(lum(o.At(i - 2, j + k)) - lum(o.At(i, j + k))) +
                          std::fabs(lum(o.At(i, j + k)) - lum(o.At(i + 2, j + k)));
                down += std::fabs(lum(o.At(i + 2 * k, j - 1)) - lum(o.At(i + 2 * k, j + 1))) + std::fabs(lum(o.At(i + k, j - 2)) - lum(o.At(i + k, j))) +
                        std::fabs(lum(o.At(i + k, j)) - lum(o.At(i + k, j + 2)));
            }
            across += std::fabs(lum(o.At(i - 1, j)) - lum(o.At(i + 1, j))), down += std::fabs(lum(o.At(i, j - 1)) - lum(o.At(i, j + 1)));
            o.Here(i, j) = pick(cubic(o.At(i - 3, j), o.At(i - 1, j), o.At(i + 1, j), o.At(i + 3, j)), cubic(o.At(i, j - 3), o.At(i, j - 1), o.At(i, j + 1), o.At(i, j + 3)),
                                across, down);
        }
    return o;
}
/* ... which leaves every texel where its corner was: half a new one (and once more a quarter) to the side */
Pic Centred(const Pic& a, float by) {
    Pic o = a;
    const int whole = int(std::floor(by));
    const float f = by - float(whole);
    for (int j = 0; j < a.h; ++j)
        for (int i = 0; i < a.w; ++i)
            for (int c = 0; c < 3; ++c) {
                const int x = i - whole, y = j - whole;
                const float p = a.At(x, y).c[c] * (1 - f) + a.At(x - 1, y).c[c] * f, q = a.At(x, y - 1).c[c] * (1 - f) + a.At(x - 1, y - 1).c[c] * f;
                o.Here(i, j).c[c] = p * (1 - f) + q * f;
            }
    return o;
}

Pic Blur(const Pic& a, float across, float down) {
    const auto pass = [](const Pic& s, float sigma, bool x) {
        const int r = std::max(1, int(3 * sigma));
        std::vector<float> k(size_t(2 * r + 1));
        float sum = 0;
        for (int i = -r; i <= r; ++i) sum += k[size_t(i + r)] = std::exp(-float(i * i) / (2 * sigma * sigma));
        Pic o = s;
        for (int j = 0; j < s.h; ++j)
            for (int i = 0; i < s.w; ++i) {
                Rgb v = {};
                for (int n = -r; n <= r; ++n) {
                    const Rgb& p = x ? s.At(i + n, j) : s.At(i, j + n);
                    for (int c = 0; c < 3; ++c) v.c[c] += p.c[c] * k[size_t(n + r)] / sum;
                }
                o.Here(i, j) = v;
            }
        return o;
    };
    return pass(pass(a, across, true), down, false);
}

/* ---------------------------------------------------------------- noise */
constexpr int kNoise = 512;
/* Tileable, as loud at each size as clouds are: waves of all lengths with random phases, the short ones weaker by a power law.  Two
   at a time, the real and the imaginary part */
void Waves(std::vector<std::complex<float>>& v, float power, uint32_t seed) {
    constexpr int n = kNoise;
    v.assign(size_t(n) * n, {});
    uint64_t s = seed * 0x9e3779b97f4a7c15ull;
    const auto unit = [&] {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        return (float(s >> 40) + 0.5f) / 16777216.0f;
    };
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const float fx = float(x < n / 2 ? x : x - n), fy = float(y < n / 2 ? y : y - n), k = std::sqrt(fx * fx + fy * fy);
            const float r = std::sqrt(-2 * std::log(unit())), a = 6.2831853f * unit();
            if (k >= 1) v[size_t(y) * n + size_t(x)] = std::polar(r * std::pow(k, -power / 2), a);
        }
    const auto line = [](std::complex<float>* p, size_t step) {      // radix 2, in place
        for (int i = 1, j = 0; i < n; ++i) {
            int bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(p[size_t(i) * step], p[size_t(j) * step]);
        }
        for (int len = 2; len <= n; len <<= 1) {
            const std::complex<float> turn = std::polar(1.0f, 6.2831853f / float(len));
            for (int i = 0; i < n; i += len) {
                std::complex<float> w = 1;
                for (int k = 0; k < len / 2; ++k, w *= turn) {
                    std::complex<float>&a = p[size_t(i + k) * step], &b = p[size_t(i + k + len / 2) * step];
                    const std::complex<float> t = b * w;
                    b = a - t, a += t;
                }
            }
        }
    };
    for (int y = 0; y < n; ++y) line(&v[size_t(y) * n], 1);
    for (int x = 0; x < n; ++x) line(&v[size_t(x)], n);
}
std::vector<uint32_t> MakeNoise() {
    std::vector<uint32_t> out(size_t(kNoise) * kNoise);
    std::vector<std::complex<float>> v;
    for (int pair = 0; pair < 2; ++pair) {
        Waves(v, pair ? 2.6f : 3.2f, uint32_t(pair + 1));
        double sum[2] = {};
        for (const auto& c : v) sum[0] += double(c.real()) * c.real(), sum[1] += double(c.imag()) * c.imag();
        const float k[2] = {float(1 / (6 * std::sqrt(sum[0] / double(v.size())))), float(1 / (6 * std::sqrt(sum[1] / double(v.size()))))};
        for (size_t i = 0; i < v.size(); ++i)
            for (int c = 0; c < 2; ++c) {
                const float q = std::clamp((c ? v[i].imag() : v[i].real()) * k[c] + 0.5f, 0.0f, 1.0f);
                out[i] |= uint32_t(q * 255 + 0.5f) << (16 * pair + 8 * c);
            }
    }
    return out;
}

/* ---------------------------------------------------------------- what is made of a texture */
struct Image { uint32_t w = 0, h = 0; VkFormat format = VK_FORMAT_UNDEFINED; std::vector<uint32_t> px; };
Image Ten(const Pic& p) {       // ten bits a colour: what is smooth stays so
    Image o = {uint32_t(p.w), uint32_t(p.h), VK_FORMAT_A2B10G10R10_UNORM_PACK32, {}};
    for (const Rgb& v : p.px) {
        uint32_t q = 3u << 30;
        for (int c = 0; c < 3; ++c) q |= uint32_t(std::clamp(v.c[c] / 255, 0.0f, 1.0f) * 1023 + 0.5f) << (10 * c);
        o.px.push_back(q);
    }
    return o;
}
/* The stars of a texture (sky.glsl SkyStars): img[1] where in its texel each one is (0.5: the middle) and a third of how bright it is,
   img[2] its colour, and in its alpha which of the eight around have one; img[0] what is left without them */
void Stars(const Pic& a, Image* img) {
    const auto top = [](const Rgb& p) { return std::max({p.c[0], p.c[1], p.c[2]}); };
    const size_t n = a.px.size(), across = size_t(a.w) + 4;
    std::vector<float> tops(across * (size_t(a.h) + 4));       // of each texel and two beyond the edges, as At finds them: once, not 34 times
    for (int j = -2; j < a.h + 2; ++j)
        for (int i = -2; i < a.w + 2; ++i) tops[size_t(j + 2) * across + size_t(i + 2)] = top(a.At(i, j));
    const auto top_at = [&](int i, int j) { return tops[size_t(j + 2) * across + size_t(i + 2)]; };
    std::vector<float> ground(n);
    Pic back = a;
    for (int j = 0; j < a.h; ++j) {    // the middle of the 25 around: texels are whole numbers to 255, so counted as the row goes, not sorted
        int count[256] = {}, m = 0, below = 0;      // below: how many are less than m
        const auto put = [&](int i, int by) {
            for (int y = -2; y <= 2; ++y) {
                const int v = int(top_at(i, j + y));
                count[v] += by, below += v < m ? by : 0;
            }
        };
        for (int x = -2; x <= 2; ++x) put(x, 1);
        for (int i = 0; i < a.w; ++i) {
            if (i) put(i - 3, -1), put(i + 2, 1);
            while (below > 12) below -= count[--m];
            while (below + count[m] <= 12) below += count[m++];
            ground[size_t(j) * size_t(a.w) + size_t(i)] = float(m);
            for (float& c : back.Here(i, j).c) c = std::min(c, float(m));
        }
    }
    img[0] = Ten(Blur(back, 1.6f, 1.6f));
    img[1] = img[2] = {uint32_t(a.w), uint32_t(a.h), VK_FORMAT_R8G8B8A8_UNORM, std::vector<uint32_t>(n)};
    uint32_t seed = 1;
    const auto unit = [&seed] { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; };
    for (int j = 0; j < a.h; ++j)
        for (int i = 0; i < a.w; ++i) {
            const size_t at = size_t(j) * size_t(a.w) + size_t(i);
            const Rgb& p = a.At(i, j);
            const float l = top_at(i, j), rx = unit(), ry = unit();
            if (l <= ground[at] + 14) continue;
            float sum = 0, sx = 0, sy = 0;
            bool most = true;
            for (int y = -1; y <= 1; ++y)
                for (int x = -1; x <= 1; ++x) {
                    const float q = top_at(i + x, j + y), more = std::max(0.0f, q - ground[at]);
                    most &= q < l || (q == l && (y > 0 || (y == 0 && x >= 0)));     // (of two alike the first)
                    sum += more, sx += more * float(x), sy += more * float(y);
                }
            if (!most) continue;
            // in the middle of what it lights up, and off the grid
            const float x = std::clamp(0.5f + 0.5f * (sx / sum + (rx - 0.5f) * 0.7f), 0.0f, 1.0f), y = std::clamp(0.5f + 0.5f * (sy / sum + (ry - 0.5f) * 0.7f), 0.0f, 1.0f);
            const float bright = std::clamp(sum / 255 / 3, 1.0f / 255, 1.0f);
            img[1].px[at] = uint32_t(x * 255 + 0.5f) | uint32_t(y * 255 + 0.5f) << 8 | uint32_t(bright * 255 + 0.5f) << 16 | 0xff000000u;
            for (int c = 0; c < 3; ++c) img[2].px[at] |= uint32_t(p.c[c] / l * 255 + 0.5f) << (8 * c);
        }
    for (int j = 0; j < a.h; ++j)
        for (int i = 0; i < a.w; ++i)
            for (int k = 0; k < 9; ++k) {
                const int x = i + k % 3 - 1, y = j + k / 3 - 1;
                if (k == 4 || (!a.rs && (x < 0 || x >= a.w)) || (!a.rt && (y < 0 || y >= a.h))) continue;
                if (img[1].px[size_t(Pic::Fold(y, a.h, a.rt)) * size_t(a.w) + size_t(Pic::Fold(x, a.w, a.rs))])
                    img[2].px[size_t(j) * size_t(a.w) + size_t(i)] |= 1u << (24 + (k < 4 ? k : k - 1));
            }
}
void Make(Kind kind, const Pic& a, Image* img) {
    if (kind == STARS) { Stars(a, img); return; }
    if (kind == DOME) { img[0] = Ten(Enlarge(Clean(a, 3, 8), 8, true)); return; }
    if (kind == PLAIN) { img[0] = Ten(Enlarge(Clean(a, 5, 60), 4, true)); return; }
    if (kind == PICTURE) {
        img[0] = Ten(Centred(Double(Double(Clean(a, 2, 2))), 1.5f));
        return;
    }
    const Pic c = Clean(Fit(a), 3, 8);
    img[0] = Ten(Enlarge(c, 4, false));
    img[1] = Ten(Blur(c, 26.0f * float(a.w) / 256, 9.0f * float(a.h) / 128));
}

std::mutex g_noise_lock;
std::vector<uint32_t> g_noise_px;       // made, and not yet an image
bool g_noise_made;
Vulkan::ImageHandle g_noise, g_none;
eg::ahead::Handle g_noise_job;          // the noise made and on the card ahead (Ahead)

Vulkan::ImageHandle Upload(const Image& i, bool mips) {
    auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(i.w, i.h, i.format, mips);
    const Vulkan::ImageInitialData data = {i.px.data(), 0, 0};
    return eg::upload::Image(*g_dev, ci, &data);
}
void UploadNoise() {        // (with g_noise_lock)
    if (!g_noise) g_noise = Upload({kNoise, kNoise, VK_FORMAT_R8G8B8A8_UNORM, std::move(g_noise_px)}, true);
}
void NoiseAhead() {
    if (g_noise_job) return;
    g_noise_job = eg::ahead::Run(~0ull, [] {
        std::lock_guard<std::mutex> lock(g_noise_lock);
        if (!g_noise_made) g_noise_px = MakeNoise(), g_noise_made = true;
        UploadNoise();
    });
}

}  // namespace

struct Sky {
    Line line;
    int x = 0, y = 0, w = 1, h = 1;     // its part of the texture
    bool rs = false, rt = false;
    struct Made {
        Image img[3];
        std::atomic<bool> ready{false};
        eg::ahead::Handle job;          // made ahead (Ahead): then also on the card,
        Vulkan::ImageHandle up[3];      // as these
    };
    std::shared_ptr<Made> made;
    mutable Vulkan::ImageHandle img[3];
    uint32_t used = 0;
};

namespace {
std::unordered_map<uint64_t, std::shared_ptr<Sky>> g_skies;
uint32_t g_now;
}  // namespace

bool Enhanced() {
    static unsigned ver = ~0u;
    static bool on;
    if (ver != xsgcfg::Version()) ver = xsgcfg::Version(), on = xsgcfg::Get("renderer.sky") != "original";
    return on;
}

namespace {
uint32_t Bits(uint64_t v, int at, int n) { return uint32_t(v >> at) & ((1u << n) - 1); }
}  // namespace

void InitPictures(Vulkan::Device* dev) {
    g_dev = dev;
    if (!g_none) g_none = Upload({1, 1, VK_FORMAT_R8G8B8A8_UNORM, {0xff808080u}}, false);
    if (Enhanced()) NoiseAhead();       // (while the logos are shown: no sky waits for it)
}

namespace {
std::shared_ptr<Sky> Find(uint32_t mark, uint64_t tex0, uint64_t clamp, uint64_t content) {
    if (!mark || mark > std::size(kLines)) return {};
    uint64_t key = mark;
    for (uint64_t v : {tex0, clamp, content}) key = (key ^ v) * 0x9e3779b97f4a7c15ull, key ^= key >> 29;
    std::shared_ptr<Sky>& s = g_skies[key];
    if (!s) {
        s = std::make_shared<Sky>();
        s->line = kLines[mark - 1];
        const int tw = 1 << std::min(10u, Bits(tex0, 26, 4)), th = 1 << std::min(10u, Bits(tex0, 30, 4));
        const auto part = [&](int mode, int lo, int hi, int size, int* at, int* n, bool* rep) {      // (the GS's wrap modes, CLAMP_1)
            *rep = mode == 0 || mode == 3;
            *at = mode == 2 ? lo : mode == 3 ? hi : 0;
            *n = std::max(1, mode == 2 ? hi - lo + 1 : mode == 3 ? lo + 1 : size);
        };
        part(int(Bits(clamp, 0, 2)), int(Bits(clamp, 4, 10)), int(Bits(clamp, 14, 10)), tw, &s->x, &s->w, &s->rs);
        part(int(Bits(clamp, 2, 2)), int(Bits(clamp, 24, 10)), int(Bits(clamp, 34, 10)), th, &s->y, &s->h, &s->rt);
    }
    s->used = g_now;
    return s;
}
/* Its part of the texture, or false: the texture is smaller than CLAMP says */
bool Cut(const Sky& s, const std::vector<uint32_t>& px, uint32_t w, uint32_t h, Pic* p) {
    if (s.x + s.w > int(w) || s.y + s.h > int(h)) return false;
    *p = Pic(s.w, s.h, s.rs || s.line.kind == DOME, s.rt);     // (that one is drawn all around, whatever the model does)
    for (int j = 0; j < s.h; ++j)
        for (int i = 0; i < s.w; ++i)
            for (int c = 0; c < 3; ++c) p->Here(i, j).c[c] = float(px[size_t(s.y + j) * w + size_t(s.x + i)] >> (8 * c) & 255);
    return true;
}
double Now() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void Work(Kind kind, const Pic& p, Sky::Made& made, double t0) {
    Make(kind, p, made.img);
    size_t bytes = 0;
    for (const Image& i : made.img) bytes += 4 * i.px.size();
    std::fprintf(stderr, "[sky] a sky of %d x %d texels: %.1f MB made in %.0f ms\n", p.w, p.h, double(bytes) / 1e6, Now() - t0);
}
}  // namespace

bool Drawn(uint32_t mark) { return Enhanced() || (mark && mark <= std::size(kLines) && kLines[mark - 1].kind == NIGHT); }

std::shared_ptr<Sky> Take(uint32_t mark, uint64_t tex0, uint64_t clamp, uint64_t content, const std::function<std::vector<uint32_t>(uint32_t*, uint32_t*)>& decode) {
    std::shared_ptr<Sky> s = Find(mark, tex0, clamp, content);
    if (s && !s->made && s->line.kind == NIGHT)         // (nothing of the texture: all of it is made in the picture)
        s->made = std::make_shared<Sky::Made>(), s->made->ready = true;
    if (s && !s->made && s->line.kind != KEPT && Enhanced()) {
        uint32_t w, h;
        const std::vector<uint32_t> px = decode(&w, &h);
        s->made = std::make_shared<Sky::Made>();
        if (Pic p; Cut(*s, px, w, h, &p))
            std::thread([p = std::move(p), made = s->made, kind = s->line.kind] {
                const double t0 = Now();
                {
                    std::lock_guard<std::mutex> lock(g_noise_lock);
                    if (!g_noise_made) g_noise_px = MakeNoise(), g_noise_made = true;
                }
                Work(kind, p, *made, t0);
                made->ready = true;
            }).detach();
    }
    return s;
}

void Ahead(uint32_t mark, uint64_t tex0, uint64_t clamp, uint64_t content, std::function<std::vector<uint32_t>(uint32_t*, uint32_t*)> decode) {
    std::shared_ptr<Sky> s = Find(mark, tex0, clamp, content);
    if (!s || s->made || s->line.kind == KEPT || s->line.kind == NIGHT || !Enhanced()) return;
    NoiseAhead();
    s->made = std::make_shared<Sky::Made>();
    s->made->job = eg::ahead::Run(content, [decode = std::move(decode), sky = *s, made = s->made.get()] {
        const double t0 = Now();
        uint32_t w, h;
        const std::vector<uint32_t> px = decode(&w, &h);
        Pic p;
        if (!Cut(sky, px, w, h, &p)) return;
        Work(sky.line.kind, p, *made, t0);
        for (int i = 0; i < 3; ++i)
            if (Image& m = made->img[i]; m.w) made->up[i] = Upload(m, false), m = {};
        made->ready = true;
    });
}

void Give(Vulkan::CommandBuffer& cmd, const Sky& s, const float (*vp)[4], const float (*inv)[4], double frame, float scale) {
    if (s.made && s.made->job) eg::ahead::Finish(s.made->job), eg::ahead::Finish(g_noise_job);     // (never the original for a picture first)
    const bool on = (Enhanced() || s.line.kind == NIGHT) && s.made && s.made->ready;
    if (on && s.line.kind != NIGHT && !s.img[0]) {
        for (int i = 0; i < 3; ++i)
            if (s.made->up[i]) s.img[i] = s.made->up[i];
            else if (Image& m = s.made->img[i]; m.w) s.img[i] = Upload(m, false), m = {};
        std::lock_guard<std::mutex> lock(g_noise_lock);
        UploadNoise();
    }
    for (unsigned i = 0; i < 3; ++i)
        cmd.set_texture(1, i, (on && s.img[i] ? s.img[i] : g_none)->get_view(), Vulkan::StockSampler::LinearWrap);
    cmd.set_texture(1, 4, (on && g_noise ? g_noise : g_none)->get_view(), Vulkan::StockSampler::TrilinearWrap);
    Const& c = *cmd.allocate_typed_constant_data<Const>(1, 3, 1);
    c = {};
    c.region[0] = float(s.x), c.region[1] = float(s.y), c.region[2] = float(s.w), c.region[3] = float(s.h);
    c.look[0] = on ? float(s.line.kind) : 0;
    c.look[1] = float(int(s.rs) | int(s.rt) << 1);
    c.amount[0] = s.line.detail, c.amount[1] = s.line.wide, c.amount[2] = s.line.tall, c.amount[3] = scale;
    // the wind: two texels of the noise in three seconds where it is seen best, about 0.2 degrees
    c.drift[0] = float(std::fmod(frame * (0.6 / 60), double(kNoise)));
    c.drift[1] = float(std::fmod(frame * (0.25 / 60), double(kNoise)));
    c.drift[2] = s.line.pole;
    if (!vp || !inv || std::fabs(inv[2][3]) < 1e-12f) return;
    std::memcpy(c.inv, inv, sizeof c.inv);
    // the camera is where every x and y is: clip = (0, 0, z, 0)
    for (int k = 0; k < 3; ++k) c.eye[k] = inv[2][k] / inv[2][3];
    c.eye[3] = 1;
    if (!on || !s.line.round) return;
    // round the camera, behind everything
    const float dx = c.eye[0] - s.line.x, dz = c.eye[2] - s.line.z;
    for (int k = 0; k < 4; ++k) c.move[k] = dx * vp[0][k] + dz * vp[2][k];
    c.look[2] = 1.0f / float(1 << 20);
}

void Vsync() {
    if (++g_now % 120) return;
    for (auto it = g_skies.begin(); it != g_skies.end();) it = g_now - it->second->used > 1800 ? g_skies.erase(it) : std::next(it);
}

}  // namespace xsgsky
