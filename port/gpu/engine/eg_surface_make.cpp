/*
 * How a better picture is made of a texture (eg_surface.h), on the thread that does it.
 *
 *   clean    the palette's rounding away: a texel moves towards its likes around it, no further than the palette may have moved it
 *   network  the one the menus' portraits are enlarged with (pcui/sr.h)
 *   mend     its colours put right in the large, and the roughness of rough surfaces given back
 *   limit    nowhere darker than the darkest of the original's texels around: the network draws lines that were not there
 *   keep     the original inside the rectangles of eg_surface_keep.inc, where there is writing the network would change
 */
#include "eg_surface.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace eg::surface {
namespace {

using Px = std::array<float, 4>;
struct Pic {                    /* colour times alpha, 0..1; alpha 1 = 0x80 */
    int w = 0, h = 0;
    std::vector<Px> px;
    Pic() = default;
    Pic(int w_, int h_) : w(w_), h(h_), px(size_t(w_) * size_t(h_)) {}
    Px& Here(int x, int y) { return px[size_t(y) * size_t(w) + size_t(x)]; }
    const Px& At(int x, int y) const { return px[size_t(std::clamp(y, 0, h - 1)) * size_t(w) + size_t(std::clamp(x, 0, w - 1))]; }
};
float Light(const Px& p) { return p[0] * 0.3f + p[1] * 0.59f + p[2] * 0.11f; }

Pic Clean(const Pic& a, const std::vector<float>& slack) {
    Pic x = a, n = a;
    for (int step = 0; step < 6; ++step) {
        for (int j = 0; j < a.h; ++j)
            for (int i = 0; i < a.w; ++i) {
                const float s = slack[size_t(j) * size_t(a.w) + size_t(i)];
                if (s <= 0) continue;
                const Px &me = x.At(i, j), &was = a.At(i, j);
                Px sum = me;
                float weight = 1;
                for (int v = -1; v <= 1; ++v)
                    for (int u = -1; u <= 1; ++u) {
                        if (!u && !v) continue;
                        const Px& q = x.At(i + u, j + v);
                        float d = 0;
                        for (int c = 0; c < 4; ++c) d += (q[c] - me[c]) * (q[c] - me[c]);
                        const float k = std::exp(-d / (4.5f * s * s)) * (u && v ? 0.7f : 1.0f);
                        for (int c = 0; c < 4; ++c) sum[c] += q[c] * k;
                        weight += k;
                    }
                Px& o = n.Here(i, j);
                for (int c = 0; c < 4; ++c) o[c] = std::clamp(sum[c] / weight, was[c] - s, was[c] + s);
            }
        x = n;
    }
    return x;
}

/* Four times the size, every new texel a mean of the old ones around it, drawn out along the edges of `guide` (kernel regression with
   steering kernels: Takeda, Farsiu, Milanfar 2007) */
Pic Steer(const Pic& a, const Pic& guide) {
    constexpr int S = 4;
    constexpr float kThin = 0.42f;
    std::vector<std::array<float, 3>> t(a.px.size()), m(a.px.size());
    auto g = [&](int x, int y) { const Px& p = guide.At(x, y); return Light(p) + p[3] * 0.25f; };
    auto at = [&](int x, int y) { return size_t(std::clamp(y, 0, a.h - 1)) * size_t(a.w) + size_t(std::clamp(x, 0, a.w - 1)); };
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x) {
            const float gx = (g(x + 1, y - 1) - g(x - 1, y - 1)) * 0.1875f + (g(x + 1, y) - g(x - 1, y)) * 0.625f + (g(x + 1, y + 1) - g(x - 1, y + 1)) * 0.1875f;
            const float gy = (g(x - 1, y + 1) - g(x - 1, y - 1)) * 0.1875f + (g(x, y + 1) - g(x, y - 1)) * 0.625f + (g(x + 1, y + 1) - g(x + 1, y - 1)) * 0.1875f;
            t[at(x, y)] = {gx * gx, gx * gy, gy * gy};
        }
    constexpr float k[5] = {0.0625f, 0.25f, 0.375f, 0.25f, 0.0625f};
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w; ++x) {
                std::array<float, 3> v = {};
                for (int i = -2; i <= 2; ++i)
                    for (int c = 0; c < 3; ++c) v[c] += t[pass ? at(x, y + i) : at(x + i, y)][c] * k[i + 2];
                m[at(x, y)] = v;
            }
        t.swap(m);
    }
    Pic o(a.w * S, a.h * S);
    for (int j = 0; j < o.h; ++j)
        for (int i = 0; i < o.w; ++i) {
            const float px = (float(i) + 0.5f) / S - 0.5f, py = (float(j) + 0.5f) / S - 0.5f;
            const int ix = int(std::floor(px)), iy = int(std::floor(py));
            const float fx = px - float(ix), fy = py - float(iy);
            float q[3];
            for (int c = 0; c < 3; ++c)
                q[c] = (t[at(ix, iy)][c] * (1 - fx) + t[at(ix + 1, iy)][c] * fx) * (1 - fy) + (t[at(ix, iy + 1)][c] * (1 - fx) + t[at(ix + 1, iy + 1)][c] * fx) * fy;
            const float tr = q[0] + q[2], df = q[0] - q[2], root = std::sqrt(df * df + 4 * q[1] * q[1]);
            const float one = tr > 1e-7f ? std::clamp(root / tr, 0.0f, 1.0f) * (tr / (tr + 2e-4f)) : 0;     // one direction, and more than noise
            const float angle = 0.5f * std::atan2(2 * q[1], df), cx = std::cos(angle), cy = std::sin(angle);    // across the edge
            const float across = 0.62f - (0.62f - kThin) * one, along = 0.62f + 0.85f * one * one;
            const float ka = 0.5f / (across * across), kl = 0.5f / (along * along);
            Px sum = {};
            float weight = 0;
            for (int v = -2; v <= 3; ++v)
                for (int u = -2; u <= 3; ++u) {
                    const float dx = float(u) - fx, dy = float(v) - fy, da = dx * cx + dy * cy, dl = dy * cx - dx * cy;
                    const float e = da * da * ka + dl * dl * kl;
                    if (e > 9.2f) continue;
                    const float w = std::exp(-e);
                    const Px& r = a.At(ix + u, iy + v);
                    for (int c = 0; c < 4; ++c) sum[c] += r[c] * w;
                    weight += w;
                }
            for (float& c : sum) c /= weight;
            o.Here(i, j) = sum;
        }
    return o;
}

/* By a cubic (Catmull-Rom), or linear: as the card shows the original */
Pic Stretch(const Pic& a, bool cubic) {
    constexpr int S = 4;
    float w[S][4];
    int from[S];
    for (int i = 0; i < S; ++i) {
        const float p = (float(i) + 0.5f) / S - 0.5f, f = p - std::floor(p);
        from[i] = int(std::floor(p));
        if (cubic) w[i][0] = f * (-0.5f + f * (1 - 0.5f * f)), w[i][1] = 1 + f * f * (-2.5f + 1.5f * f), w[i][2] = f * (0.5f + f * (2 - 1.5f * f)), w[i][3] = f * f * (-0.5f + 0.5f * f);
        else w[i][0] = w[i][3] = 0, w[i][1] = 1 - f, w[i][2] = f;
    }
    Pic m(a.w * S, a.h), o(a.w * S, a.h * S);
    for (int y = 0; y < m.h; ++y)
        for (int x = 0; x < m.w; ++x)
            for (int n = 0; n < 4; ++n)
                for (int c = 0; c < 4; ++c) m.Here(x, y)[c] += a.At(x / S + from[x % S] + n - 1, y)[c] * w[x % S][n];
    for (int y = 0; y < o.h; ++y)
        for (int x = 0; x < o.w; ++x)
            for (int n = 0; n < 4; ++n)
                for (int c = 0; c < 4; ++c) o.Here(x, y)[c] += m.At(x, y / S + from[y % S] + n - 1)[c] * w[y % S][n];
    return o;
}

Pic Soften(const Pic& a, int r, float sigma) {
    std::vector<float> k;
    float n = 0;
    for (int i = -r; i <= r; ++i) k.push_back(std::exp(-float(i * i) / (2 * sigma * sigma))), n += k.back();
    Pic x = a, o(a.w, a.h);
    for (int pass = 0; pass < 2; ++pass) {
        for (int j = 0; j < a.h; ++j)
            for (int i = 0; i < a.w; ++i) {
                Px v = {};
                for (int d = -r; d <= r; ++d)
                    for (int c = 0; c < 4; ++c) v[c] += (pass ? x.At(i, j + d) : x.At(i + d, j))[c] * k[size_t(d + r)] / n;
                o.Here(i, j) = v;
            }
        std::swap(x, o);
    }
    return x;
}

/* What the network makes of it; its outline as well, if it has one */
bool Network(const Pic& a, bool alpha, Pic* out) {
    const size_t n = a.px.size();
    std::vector<uint32_t> colour(n), shape(n);
    std::vector<uint8_t> have(n);
    std::vector<std::array<float, 3>> rgb(n);
    for (size_t i = 0; i < n; ++i) {
        const float k = std::max(a.px[i][3], 1e-3f);
        rgb[i] = {a.px[i][0] / k, a.px[i][1] / k, a.px[i][2] / k};
        have[i] = a.px[i][3] > 0.25f;
        shape[i] = uint32_t(std::clamp(a.px[i][3], 0.0f, 1.0f) * 255 + 0.5f) * 0x010101u | 0xff000000u;
    }
    /* the colour of what cannot be seen: its neighbours', step by step, or outlines get a rim */
    if (std::find(have.begin(), have.end(), 1) != have.end())
        for (bool more = true; more;) {
            more = false;
            const auto was = have;
            for (int y = 0; y < a.h; ++y)
                for (int x = 0; x < a.w; ++x) {
                    const size_t i = size_t(y) * size_t(a.w) + size_t(x);
                    if (was[i]) continue;
                    std::array<float, 3> s = {};
                    int m = 0;
                    for (int v = std::max(0, y - 1); v <= std::min(a.h - 1, y + 1); ++v)
                        for (int u = std::max(0, x - 1); u <= std::min(a.w - 1, x + 1); ++u) {
                            const size_t j = size_t(v) * size_t(a.w) + size_t(u);
                            if (!was[j]) continue;
                            for (int c = 0; c < 3; ++c) s[c] += rgb[j][c];
                            ++m;
                        }
                    if (!m) { more = true; continue; }
                    for (int c = 0; c < 3; ++c) rgb[i][c] = s[c] / float(m);
                    have[i] = 1;
                }
        }
    for (size_t i = 0; i < n; ++i) {
        colour[i] = 0xff000000u;
        for (int c = 0; c < 3; ++c) colour[i] |= uint32_t(std::clamp(rgb[i][c], 0.0f, 1.0f) * 255 + 0.5f) << (8 * c);
    }
    const auto big = Upscale(colour, a.w, a.h);
    if (big.empty()) return false;
    const bool cut = alpha && std::any_of(a.px.begin(), a.px.end(), [](const Px& p) { return p[3] < 0.98f; });
    const auto edge = cut ? Upscale(shape, a.w, a.h) : std::vector<uint32_t>();
    if (cut && edge.empty()) return false;
    *out = Pic(a.w * 4, a.h * 4);
    for (size_t i = 0; i < out->px.size(); ++i) {
        const float t = cut ? std::clamp((float(edge[i] >> 8 & 255) / 255 - 0.04f) / 0.92f, 0.0f, 1.0f) : 1.0f;
        for (int c = 0; c < 3; ++c) out->px[i][c] = float(big[i] >> (8 * c) & 255) / 255 * t;
        out->px[i][3] = t;
    }
    return true;
}

/* What it got wrong in the large is put right.  What it lost of the small comes back only where the surface is rough all over: there it is
   the material; elsewhere it is the palette's noise, or the stairs of an edge. */
void Mend(Pic& u, const Pic& a) {
    Pic slow(a.w, a.h);
    for (int j = 0; j < a.h; ++j)
        for (int i = 0; i < a.w; ++i) {
            Px v = {};
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    for (int c = 0; c < 4; ++c) v[c] += u.At(4 * i + x, 4 * j + y)[c] / 16;
            for (int c = 0; c < 4; ++c) slow.Here(i, j)[c] = a.At(i, j)[c] - v[c];
        }
    Pic fast = slow;
    slow = Soften(slow, 4, 1.6f);
    for (size_t i = 0; i < fast.px.size(); ++i)
        for (int c = 0; c < 4; ++c) fast.px[i][c] -= slow.px[i][c];
    Pic rough(a.w, a.h);
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x) {
            float v[49];
            int n = 0;
            for (int j = -3; j <= 3; ++j)
                for (int i = -3; i <= 3; ++i) v[n++] = std::fabs(Light(fast.At(x + i, y + j)));
            std::nth_element(v, v + 20, v + 49);        // an edge has fewer than half of them
            const float t = std::clamp((v[20] - 0.0025f) / 0.004f, 0.0f, 1.0f);
            rough.Here(x, y).fill(t * t * (3 - 2 * t));
        }
    const Pic up = Stretch(slow, true), how = Stretch(Soften(rough, 3, 1.2f), false), fine = Steer(fast, a);
    for (size_t i = 0; i < u.px.size(); ++i)
        for (int c = 0; c < 3; ++c) u.px[i][c] = std::clamp(u.px[i][c] + (up.px[i][c] + fine.px[i][c] * how.px[i][0] * 1.25f) * u.px[i][3], 0.0f, 1.0f);
}

void Limit(Pic& u, const Pic& a) {
    Pic low(a.w, a.h);
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x) {
            float m = 2;
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i)
                    if (const Px& q = a.At(x + i, y + j); q[3] > 0.25f) m = std::min(m, Light(q) / q[3]);      // (what cannot be seen has no colour)
            low.Here(x, y).fill(m > 1.5f ? 0 : m);
        }
    low = Stretch(low, false);
    for (size_t i = 0; i < u.px.size(); ++i) {
        const float k = std::max(u.px[i][3], 1e-3f), more = low.px[i][0] - Light(u.px[i]) / k;
        if (more > 0)       // all three by one amount: the hue stays
            for (int c = 0; c < 3; ++c) u.px[i][c] = std::min(u.px[i][c] + more * k, k);
    }
}

/* ---- Levels ------------------------------------------------------------------------------------------ */

struct Gamma {
    float linear[256];
    uint8_t code[4097];             /* by the root of the linear value: the dark ones lie as close as the bright ones */
    Gamma() {
        for (int i = 0; i < 256; ++i) linear[i] = std::pow(float(i) / 255, 2.2f);
        for (int i = 0; i <= 4096; ++i) code[i] = uint8_t(std::pow(float(i) / 4096, 2 / 2.2f) * 255 + 0.5f);
    }
    uint32_t Code(float v) const { return code[int(std::sqrt(std::clamp(v, 0.0f, 1.0f)) * 4096 + 0.5f)]; }
};
const Gamma& Curve() { static const Gamma g; return g; }

/* The share of texels at or above `cut` when alpha is multiplied by k */
float Share(const std::vector<Px>& p, float cut, float k) {
    size_t n = 0;
    for (const Px& v : p) n += v[3] * k >= cut;
    return float(n) / float(p.size());
}

}  // namespace

std::vector<uint32_t> Enlarge(const Source& s, const std::vector<Rect>& keep) {
    constexpr int P = 8;            /* texels around it, as its CLAMP goes on there */
    auto fold = [](int i, int n, bool wrap) { i -= P; return wrap ? ((i % n) + n) % n : std::clamp(i, 0, n - 1); };
    /* how far the palette may have moved a colour: half way to the nearest ones it could have been */
    std::unordered_map<uint32_t, float> slack;
    for (const uint32_t c : s.px) slack.emplace(c, 0.0f);
    if (s.palette && slack.size() >= 24 && slack.size() <= 256)
        for (auto& [c, v] : slack) {
            std::vector<float> d;
            for (const auto& [q, unused] : slack) {
                if (q == c) continue;
                float e = 0;
                for (int k = 0; k < 24; k += 8) { const float f = float(int(q >> k & 255) - int(c >> k & 255)); e += f * f; }
                d.push_back(std::sqrt(e));
            }
            std::partial_sort(d.begin(), d.begin() + 3, d.end());
            v = std::min((d[0] + d[1] + d[2]) / 6, 7.0f) / 255;
        }
    Pic p(s.w + 2 * P, s.h + 2 * P);
    std::vector<float> loose(p.px.size());
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            const uint32_t c = s.px[size_t(fold(y, s.h, s.wrap_t)) * size_t(s.w) + size_t(fold(x, s.w, s.wrap_s))];
            const float k = s.alpha ? float(c >> 24) / 128 : 1.0f;
            p.Here(x, y) = {float(c & 255) / 255 * k, float(c >> 8 & 255) / 255 * k, float(c >> 16 & 255) / 255 * k, k};
            loose[size_t(y) * size_t(p.w) + size_t(x)] = slack[c];
        }
    const Pic c = Clean(p, loose);
    Pic u;
    if (!Network(c, s.alpha, &u)) return {};
    Mend(u, c);
    Limit(u, p);
    const Pic was = Stretch(p, false);
    std::vector<uint32_t> out(size_t(s.w) * size_t(s.h) * 16);
    for (int y = 0; y < 4 * s.h; ++y)
        for (int x = 0; x < 4 * s.w; ++x) {
            constexpr float kFade = 2;      /* texels over which the original goes over into the enlargement */
            const float fx = (float(x) + 0.5f) / 4, fy = (float(y) + 0.5f) / 4;
            float m = 0;
            for (const Rect& r : keep) {
                const float far = std::max({float(r.x) - fx, fx - float(r.x + r.w), float(r.y) - fy, fy - float(r.y + r.h)});
                const float t = std::clamp(1 - far / kFade, 0.0f, 1.0f);
                m = std::max(m, t * t * (3 - 2 * t));
            }
            const Px &a = u.At(x + 4 * P, y + 4 * P), &b = was.At(x + 4 * P, y + 4 * P);
            const float al = a[3] * (1 - m) + b[3] * m, k = std::max(al, 1e-3f);
            uint32_t o = uint32_t(std::clamp(al * 128 + 0.5f, 0.0f, 255.0f)) << 24;
            for (int i = 0; i < 3; ++i) o |= uint32_t(std::clamp((a[i] * (1 - m) + b[i] * m) / k * 255 + 0.5f, 0.0f, 255.0f)) << (8 * i);
            out[size_t(y) * size_t(4 * s.w) + size_t(x)] = o;
        }
    return out;
}

std::vector<std::vector<uint32_t>> Levels(std::vector<uint32_t> px, int w, int h, bool alpha, int cut, bool data) {
    const Gamma& g = Curve();
    auto in = [&](uint32_t c) { return data ? float(c) / 255 : g.linear[c]; };
    std::vector<Px> a(px.size());       /* linear, times alpha where that is seen */
    for (size_t i = 0; i < px.size(); ++i) {
        const float k = alpha ? float(px[i] >> 24) / 255 : 1.0f;
        a[i] = {in(px[i] & 255) * k, in(px[i] >> 8 & 255) * k, in(px[i] >> 16 & 255) * k, float(px[i] >> 24) / 255};
    }
    const float at = (float(cut) - 0.5f) / 255, want = cut > 0 ? Share(a, at, 1) : 0;
    std::vector<std::vector<uint32_t>> out;
    out.push_back(std::move(px));
    while (w > 1 || h > 1) {
        const int nw = std::max(1, w / 2), nh = std::max(1, h / 2);
        std::vector<Px> b(size_t(nw) * size_t(nh));
        /* each new texel is the mean of what lies under it: of an odd size two and a bit */
        auto under = [](int i, int n, int from, int* first, float k[3]) {
            const float lo = float(i) * float(from) / float(n), hi = float(i + 1) * float(from) / float(n);
            *first = int(lo);
            for (int j = 0; j < 3; ++j) k[j] = std::max(0.0f, std::min(hi, float(*first + j + 1)) - std::max(lo, float(*first + j))) / (hi - lo);
        };
        for (int y = 0; y < nh; ++y) {
            int fy, fx;
            float ky[3], kx[3];
            under(y, nh, h, &fy, ky);
            for (int x = 0; x < nw; ++x) {
                under(x, nw, w, &fx, kx);
                Px v = {};
                for (int j = 0; j < 3; ++j)
                    for (int i = 0; i < 3; ++i) {
                        const float k = ky[j] * kx[i];
                        if (k < 1e-4f) continue;
                        const Px& q = a[size_t(std::min(fy + j, h - 1)) * size_t(w) + size_t(std::min(fx + i, w - 1))];
                        for (int c = 0; c < 4; ++c) v[c] += q[c] * k;
                    }
                b[size_t(y) * size_t(nw) + size_t(x)] = v;
            }
        }
        float scale = 1;                /* (Castano 2010) */
        if (cut > 0 && want > 0.01f && want < 0.99f) {
            float lo = 0.25f, hi = 4;
            for (int i = 0; i < 12; ++i) {
                scale = (lo + hi) / 2;
                (Share(b, at, scale) < want ? lo : hi) = scale;
            }
            scale = hi;
        }
        std::vector<uint32_t> o(b.size());
        for (size_t i = 0; i < b.size(); ++i) {
            const Px& v = b[i];
            const float k = alpha ? std::max(v[3], 1e-4f) : 1.0f;
            auto code = [&](float c) { return data ? uint32_t(std::clamp(c, 0.0f, 1.0f) * 255 + 0.5f) : g.Code(c); };
            o[i] = code(v[0] / k) | code(v[1] / k) << 8 | code(v[2] / k) << 16 | uint32_t(std::min(v[3] * scale * 255 + 0.5f, 255.0f)) << 24;
        }
        out.push_back(std::move(o));
        a = std::move(b), w = nw, h = nh;
    }
    return out;
}

/* ---- BC7, mode 6 alone: one line through each block's colours, sixteen places on it ---------------------- */

namespace {

struct Line { int e[2][4]; int p[2]; };         /* seven bits each, and the last bit all four of an end share */
constexpr int kPlace[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

/* The nearest place for every texel, and how far they are off */
int Fit(const int (*px)[4], const Line& l, uint8_t index[16]) {
    int at[16][4], sum = 0;
    for (int k = 0; k < 16; ++k)
        for (int c = 0; c < 4; ++c) at[k][c] = ((l.e[0][c] * 2 + l.p[0]) * (64 - kPlace[k]) + (l.e[1][c] * 2 + l.p[1]) * kPlace[k] + 32) >> 6;
    for (int i = 0; i < 16; ++i) {
        int best = INT32_MAX;
        for (int k = 0; k < 16; ++k) {
            int d = 0;
            for (int c = 0; c < 4; ++c) d += (px[i][c] - at[k][c]) * (px[i][c] - at[k][c]);
            if (d < best) best = d, index[i] = uint8_t(k);
        }
        sum += best;
    }
    return sum;
}
Line Round(const float (*end)[4], int alpha) {      /* alpha: the one all texels have, or -1 */
    Line l;
    for (int e = 0; e < 2; ++e) {
        float best = 1e30f;
        for (int p = 0; p < 2; ++p) {
            if (alpha >= 0 && p != (alpha & 1)) continue;       // (0x80 has to stay 0x80)
            int q[4];
            float d = 0;
            for (int c = 0; c < 4; ++c) {
                q[c] = std::clamp(int(std::floor((end[e][c] - float(p)) / 2 + 0.5f)), 0, 127);
                const float f = float(q[c] * 2 + p) - end[e][c];
                d += f * f;
            }
            if (d >= best) continue;
            best = d, l.p[e] = p;
            std::copy_n(q, 4, l.e[e]);
        }
        if (alpha >= 0) l.e[e][3] = alpha >> 1;
    }
    return l;
}

int Block(const int (*px)[4], uint8_t out[16]) {
    float mean[4] = {}, cov[4][4] = {}, axis[4] = {1, 1, 1, 1}, end[2][4];
    int alpha = px[0][3];
    for (int i = 0; i < 16; ++i) {
        for (int c = 0; c < 4; ++c) mean[c] += float(px[i][c]) / 16;
        if (px[i][3] != alpha) alpha = -1;
    }
    for (int i = 0; i < 16; ++i)
        for (int a = 0; a < 4; ++a)
            for (int b = 0; b < 4; ++b) cov[a][b] += (float(px[i][a]) - mean[a]) * (float(px[i][b]) - mean[b]);
    for (int n = 0; n < 6; ++n) {
        float v[4] = {}, most = 1e-6f;
        for (int a = 0; a < 4; ++a) {
            for (int b = 0; b < 4; ++b) v[a] += cov[a][b] * axis[b];
            most = std::max(most, std::fabs(v[a]));
        }
        for (int a = 0; a < 4; ++a) axis[a] = v[a] / most;
    }
    float length = 1e-6f, lo = 1e30f, hi = -1e30f;
    for (const float a : axis) length += a * a;
    for (int i = 0; i < 16; ++i) {
        float t = 0;
        for (int c = 0; c < 4; ++c) t += (float(px[i][c]) - mean[c]) * axis[c];
        lo = std::min(lo, t / length), hi = std::max(hi, t / length);
    }
    for (int c = 0; c < 4; ++c) end[0][c] = std::clamp(mean[c] + axis[c] * lo, 0.0f, 255.0f), end[1][c] = std::clamp(mean[c] + axis[c] * hi, 0.0f, 255.0f);
    uint8_t index[16], next[16];
    Line l = Round(end, alpha);
    int error = Fit(px, l, index);
    for (int n = 0; n < 2 && error; ++n) {      // the ends that suit these places best
        float aa = 0, ab = 0, bb = 0, x[4] = {}, y[4] = {};
        for (int i = 0; i < 16; ++i) {
            const float b = float(kPlace[index[i]]) / 64, a = 1 - b;
            aa += a * a, ab += a * b, bb += b * b;
            for (int c = 0; c < 4; ++c) x[c] += a * float(px[i][c]), y[c] += b * float(px[i][c]);
        }
        const float det = aa * bb - ab * ab;
        if (det < 1e-4f) break;
        for (int c = 0; c < 4; ++c) end[0][c] = std::clamp((x[c] * bb - y[c] * ab) / det, 0.0f, 255.0f), end[1][c] = std::clamp((y[c] * aa - x[c] * ab) / det, 0.0f, 255.0f);
        const Line m = Round(end, alpha);
        const int e = Fit(px, m, next);
        if (e >= error) break;
        error = e, l = m;
        std::copy_n(next, 16, index);
    }
    if (index[0] & 8) {                         // the first place has only three bits
        std::swap(l.e[0], l.e[1]), std::swap(l.p[0], l.p[1]);
        for (uint8_t& i : index) i = uint8_t(15 - i);
    }
    uint64_t bits[2] = {};
    int at = 0;
    auto put = [&](uint32_t v, int n) {
        for (int i = 0; i < n; ++i, ++at) bits[at >> 6] |= uint64_t(v >> i & 1) << (at & 63);
    };
    put(64, 7);
    for (int c = 0; c < 4; ++c) put(uint32_t(l.e[0][c]), 7), put(uint32_t(l.e[1][c]), 7);
    put(uint32_t(l.p[0]), 1), put(uint32_t(l.p[1]), 1);
    for (int i = 0; i < 16; ++i) put(index[i], i ? 4 : 3);
    std::memcpy(out, bits, 16);
    return error;
}

}  // namespace

std::vector<uint8_t> Pack(const std::vector<uint32_t>& px, int w, int h, double* error) {
    const int bw = (w + 3) / 4, bh = (h + 3) / 4;
    std::vector<uint8_t> out(size_t(bw) * size_t(bh) * 16);
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) {
            int b[16][4];
            for (int i = 0; i < 16; ++i) {
                const uint32_t c = px[size_t(std::min(4 * y + i / 4, h - 1)) * size_t(w) + size_t(std::min(4 * x + i % 4, w - 1))];
                for (int k = 0; k < 4; ++k) b[i][k] = int(c >> (8 * k) & 255);
            }
            *error += Block(b, &out[(size_t(y) * size_t(bw) + size_t(x)) * 16]);
        }
    return out;
}

}  // namespace eg::surface
