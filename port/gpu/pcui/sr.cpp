/* The art upscaler.  See sr.h. */
#include "sr.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <immintrin.h>
#include <mutex>
#include <thread>

namespace pcui {
namespace {

struct Conv {
    int in = 0, out = 0;
    bool act = false;
    std::vector<float> w, b, a;   // w: [9 * in][out rounded up to 8]
    int stride = 0;
};
std::vector<Conv> g_net;
std::string g_path;

float Half(uint16_t h) {
    const uint32_t s = uint32_t(h & 0x8000) << 16, e = (h >> 10) & 31, m = h & 1023;
    if (!e) return (s ? -1.0f : 1.0f) * float(m) * (1.0f / 16777216.0f);   // subnormal or zero
    uint32_t u = s | (e + 112) << 23 | m << 13;
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

bool Load() {
    if (!g_net.empty()) return true;
    FILE* f = std::fopen(g_path.c_str(), "rb");
    if (!f) return false;
    char magic[4];
    int32_t n = 0;
    std::vector<Conv> net;
    bool ok = std::fread(magic, 1, 4, f) == 4 && !std::memcmp(magic, "XSR1", 4) && std::fread(&n, 4, 1, f) == 1 && n > 0 && n < 64;
    for (int i = 0; ok && i < n; ++i) {
        int32_t h[3];
        ok = std::fread(h, 4, 3, f) == 3 && h[0] > 0 && h[0] <= 64 && h[1] > 0 && h[1] <= 64;
        if (!ok) break;
        Conv c;
        c.in = h[0];
        c.out = h[1];
        c.act = h[2] != 0;
        c.stride = (c.out + 7) & ~7;
        net.push_back(c);
    }
    auto read = [&](std::vector<float>& v, int rows, int cols, int stride) {
        std::vector<uint16_t> t(size_t(rows) * cols);
        if (std::fread(t.data(), 2, t.size(), f) != t.size()) return false;
        v.assign(size_t(rows) * stride, 0.0f);
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c) v[size_t(r) * stride + c] = Half(t[size_t(r) * cols + c]);
        return true;
    };
    for (Conv& c : net) ok = ok && read(c.w, 9 * c.in, c.out, c.stride) && read(c.b, 1, c.out, c.stride) && (!c.act || read(c.a, 1, c.out, c.stride));
    std::fclose(f);
    if (!ok) { std::fprintf(stderr, "[pcui] %s: not the upscaler's weights\n", g_path.c_str()); return false; }
    g_net = std::move(net);
    return true;
}

/* One row of a 3x3 convolution: in = 3 rows of pixels (c.in channels each), padded by one pixel left and
   right.  Every output is a sum over the 9 * in inputs, all outputs at once. */
#ifdef __x86_64__
__attribute__((target("avx2,fma"))) void RowAvx(const Conv& c, const float* const rows[3], int w, float* out) {
    const int regs = c.stride / 8;
    for (int x = 0; x < w; ++x, out += c.stride) {
        __m256 acc[8];
        for (int r = 0; r < regs; ++r) acc[r] = _mm256_loadu_ps(&c.b[size_t(r) * 8]);
        const float* wt = c.w.data();
        for (int k = 0; k < 3; ++k) {
            const float* p = rows[k] + size_t(x) * c.in;
            for (int i = 0; i < 3 * c.in; ++i, wt += c.stride) {
                const __m256 v = _mm256_broadcast_ss(p + i);
                for (int r = 0; r < regs; ++r) acc[r] = _mm256_fmadd_ps(v, _mm256_loadu_ps(wt + r * 8), acc[r]);
            }
        }
        for (int r = 0; r < regs; ++r) {
            __m256 v = acc[r];
            if (c.act) v = _mm256_blendv_ps(v, _mm256_mul_ps(v, _mm256_loadu_ps(&c.a[size_t(r) * 8])), v);   // the sign bit picks
            _mm256_storeu_ps(out + r * 8, v);
        }
    }
}
#endif
void RowSse(const Conv& c, const float* const rows[3], int w, float* out) {
    const int regs = c.stride / 4;
    for (int x = 0; x < w; ++x, out += c.stride) {
        __m128 acc[16];
        for (int r = 0; r < regs; ++r) acc[r] = _mm_loadu_ps(&c.b[size_t(r) * 4]);
        const float* wt = c.w.data();
        for (int k = 0; k < 3; ++k) {
            const float* p = rows[k] + size_t(x) * c.in;
            for (int i = 0; i < 3 * c.in; ++i, wt += c.stride) {
                const __m128 v = _mm_set1_ps(p[i]);
                for (int r = 0; r < regs; ++r) acc[r] = _mm_add_ps(acc[r], _mm_mul_ps(v, _mm_loadu_ps(wt + r * 4)));
            }
        }
        for (int r = 0; r < regs; ++r) {
            __m128 v = acc[r];
            if (c.act) {
                const __m128 neg = _mm_cmplt_ps(v, _mm_setzero_ps());
                v = _mm_or_ps(_mm_andnot_ps(neg, v), _mm_and_ps(neg, _mm_mul_ps(v, _mm_loadu_ps(&c.a[size_t(r) * 4]))));
            }
            _mm_storeu_ps(out + r * 4, v);
        }
    }
}

/* rgb: w x h x 3, 0..1 -> 4w x 4h x 3 */
std::vector<float> Run(const std::vector<float>& rgb, int w, int h) {
#ifdef __x86_64__
    static const bool avx = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
#else
    const auto RowAvx = RowSse;   // (64-bit ARM: in NEON, arm64/xsg_sse_neon.h)
    const bool avx = false;
#endif
    int ch = 3;   // values per pixel in `x`
    std::vector<float> x = rgb;
    for (const Conv& c : g_net) {
        // compact the padded outputs of the layer before, with the zero border the convolution reads
        const int pw = w + 2;
        std::vector<float> in(size_t(pw) * (h + 2) * c.in, 0.0f);
        for (int y = 0; y < h; ++y)
            for (int px = 0; px < w; ++px)
                std::memcpy(&in[(size_t(y + 1) * pw + px + 1) * c.in], &x[(size_t(y) * w + px) * ch], size_t(c.in) * 4);
        x.assign(size_t(w) * h * c.stride, 0.0f);
        ch = c.stride;
        auto part = [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                const float* rows[3];
                for (int k = 0; k < 3; ++k) rows[k] = &in[size_t(y + k) * pw * c.in];
                (avx ? RowAvx : RowSse)(c, rows, w, &x[size_t(y) * w * ch]);
            }
        };
        // a whole screen's picture (the title's, 8 s on one core) on up to four: the rows of a layer do not depend on each other
        const int jobs = size_t(w) * h < 65536 ? 1 : int(std::clamp(std::thread::hardware_concurrency(), 1u, 4u));
        std::vector<std::thread> more;
        for (int j = 1; j < jobs; ++j) more.emplace_back(part, h * j / jobs, h * (j + 1) / jobs);
        part(0, h / jobs);
        for (std::thread& t : more) t.join();
    }
    // 48 values a pixel: 3 colours x 4 x 4 (pixel shuffle), added to the source pixel
    std::vector<float> o(size_t(w) * h * 16 * 3);
    for (int y = 0; y < h; ++y)
        for (int px = 0; px < w; ++px) {
            const float* v = &x[(size_t(y) * w + px) * ch];
            for (int k = 0; k < 3; ++k)
                for (int j = 0; j < 16; ++j)
                    o[(size_t(y * 4 + j / 4) * w * 4 + size_t(px * 4 + j % 4)) * 3 + k] =
                        std::clamp(v[k * 16 + j] + rgb[(size_t(y) * w + px) * 3 + k], 0.0f, 1.0f);
        }
    return o;
}

}  // namespace

static std::mutex g_one;    // the portraits' thread and the one that reads the saves' pictures

void SrInit(const std::string& weights) {
    std::lock_guard<std::mutex> l(g_one);
    g_path = weights;
}
void SrFree() {             // whoever still needs them loads them again
    std::lock_guard<std::mutex> l(g_one);
    std::vector<Conv>().swap(g_net);
}

std::vector<uint32_t> SrUpscale4(const std::vector<uint32_t>& src, int w, int h) {
    std::lock_guard<std::mutex> l(g_one);
    if (!Load() || src.size() < size_t(w) * h) return {};
    constexpr int m = 6;   // a border of repeated pixels: the network darkens the edge of the picture otherwise
    const int W = w + 2 * m, H = h + 2 * m;
    auto at = [&](int x, int y) { return src[size_t(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)]; };
    // colours under the transparent texels: the nearest opaque ones', or the outline picks up black
    std::vector<float> rgb(size_t(W) * H * 3), alpha(size_t(W) * H * 3);
    std::vector<uint8_t> have(size_t(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const uint32_t c = at(x - m, y - m);
            const size_t i = size_t(y) * W + x;
            have[i] = (c >> 24) != 0;
            for (int k = 0; k < 3; ++k) {
                rgb[i * 3 + k] = float((c >> (8 * k)) & 255) / 255.0f;
                alpha[i * 3 + k] = float(c >> 24) / 255.0f;
            }
        }
    for (int pass = 0; pass < 8; ++pass) {
        const std::vector<uint8_t> was = have;
        const std::vector<float> from = rgb;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const size_t i = size_t(y) * W + x;
                if (was[i]) continue;
                float s[3] = {0, 0, 0};
                int n = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int xx = x + dx, yy = y + dy;
                        if (xx < 0 || yy < 0 || xx >= W || yy >= H || !was[size_t(yy) * W + xx]) continue;
                        for (int k = 0; k < 3; ++k) s[k] += from[(size_t(yy) * W + xx) * 3 + k];
                        ++n;
                    }
                if (!n) continue;
                for (int k = 0; k < 3; ++k) rgb[i * 3 + k] = s[k] / float(n);
                have[i] = 1;
            }
    }
    const bool cutout = std::any_of(src.begin(), src.end(), [](uint32_t c) { return (c >> 24) < 250; });
    const std::vector<float> hi = Run(rgb, W, H), ha = cutout ? Run(alpha, W, H) : std::vector<float>();
    std::vector<uint32_t> out(size_t(w) * h * 16);
    for (int y = 0; y < h * 4; ++y)
        for (int x = 0; x < w * 4; ++x) {
            const size_t i = (size_t(y + m * 4) * W * 4 + size_t(x + m * 4)) * 3;
            uint32_t c = 0xff000000u;
            if (cutout) c = uint32_t(std::clamp(((ha[i] + ha[i + 1] + ha[i + 2]) / 3 - 0.08f) / 0.84f, 0.0f, 1.0f) * 255 + 0.5f) << 24;
            for (int k = 0; k < 3; ++k) c |= uint32_t(hi[i + k] * 255 + 0.5f) << (8 * k);
            out[size_t(y) * w * 4 + x] = c;
        }
    return out;
}

}  // namespace pcui
