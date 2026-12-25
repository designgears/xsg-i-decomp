/*
 * The edges of the skies.  Some places are under a dome that is not whole: it has gaps to the sides where the game's own
 * camera never looks, ends at the horizon, and is open on top.  What is missing is made when the room is entered, out of the
 * dome's own rim: a panel over each gap, a foot below the horizon, a cap.  Each goes on with the texels of the rim it
 * starts from, so that nothing shows where it begins.  Drawn with the room (map_1.c MapDraw), whatever camera has the picture.
 */
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>

#include "freecam.h"
#include "freecam_build.h"

using namespace freecam;

extern "C" unsigned char GameLoopState[];

namespace {

struct Dome {
    int map;
    const char* texture;    // of the blocks it consists of
    float foot;             // how far down it goes on; 0: not at all
    float cap;              // the middle of its cap, over its rim; < 0: it needs none
};
const Dome kDomes[] = {
    {38, "sky1", 14, 5},                // cf0230, the street in the simulation: two half rings
    {1230, "mckas31_sky02", 14, -1},    // cf2560, the square: it ends nine metres up, over the roofs
};

/* The dome as one mesh: corners that lie in the same place are one */
struct Mesh {
    std::vector<Vtx> at;
    struct Side { int a, b, uses; };
    std::vector<Side> sides;
    int Corner(const Vtx& v) {
        for (size_t i = 0; i < at.size(); ++i)
            if (const V3 d = at[i].p - v.p; Dot(d, d) < 0.01f) return int(i);
        at.push_back(v);
        return int(at.size()) - 1;
    }
    void Edge(int a, int b) {
        if (a == b) return;
        for (Side& s : sides)
            if ((s.a == a && s.b == b) || (s.a == b && s.b == a)) { s.uses++; return; }
        sides.push_back({a, b, 1});
    }
};

constexpr size_t kSize = 48 * 1024;
alignas(16) uint8_t g_store[2][kSize];      // (in turn, as in freecam_patch.cpp)
int g_turn;
struct {
    const char* model = nullptr;
    int map = -1;
    const char* hull = nullptr;
    std::vector<int> blocks;                // the room's that make the dome
} g_now;

float Flat(V3 d) { return std::sqrt(d.x * d.x + d.z * d.z); }

struct Quads {
    Strips out;
    Bounds in;
    void Tri(const Vtx& a, const Vtx& b, const Vtx& c) { out.Add(a, b, c), in.Add(a.p), in.Add(b.p), in.Add(c.p); }
    void Quad(const Vtx& a, const Vtx& b, const Vtx& c, const Vtx& d) { Tri(a, b, c), Tri(b, c, d); }     // a - b over c - d
};

const char* Make(const Dome& d, const char* model, const Mat* mats, const float (*place)[4]) {
    Mesh m;
    for (int i : g_now.blocks) {
        const char* const b = Block(model, i);
        Batches(b, [&](const Batch& t) {
            if (t.skin || !t.t || !t.rgba) return;
            int last[2] = {};
            for (uint32_t j = 0; j < t.n; ++j) {
                Vtx v = {Corner(b, mats, place, t, j), t.at[j][3], t.t[j], {}, {}};
                for (int c = 0; c < 4; ++c) v.c[c] = t.rgba[4 * j + size_t(c)];
                const int now = m.Corner(v);
                if (j >= 2) m.Edge(last[0], last[1]), m.Edge(last[1], now), m.Edge(last[0], now);
                last[0] = last[1], last[1] = now;
            }
        });
    }
    Bounds all;
    for (const Vtx& v : m.at) all.Add(v.p);
    const float half = (all.lo.y + all.hi.y) / 2;

    // The rim: what only one triangle has.  Level pieces of it are the foot or the top, the others the sides of the gaps
    std::vector<std::vector<int>> sides;    // each from the top down
    struct Rim { Vtx a, b; };
    std::vector<Rim> foot, top;
    for (const Mesh::Side& s : m.sides) {
        if (s.uses != 1) continue;
        const Vtx &a = m.at[size_t(s.a)], &b = m.at[size_t(s.b)];
        if (std::fabs(a.p.y - b.p.y) < Flat(a.p - b.p)) {
            (a.p.y + b.p.y < 2 * half ? foot : top).push_back({a, b});
            continue;
        }
        std::vector<int> chain{s.a, s.b};
        for (size_t i = 0; i < sides.size();) {     // with those it touches
            if (std::find_first_of(sides[i].begin(), sides[i].end(), chain.begin(), chain.end()) == sides[i].end()) { ++i; continue; }
            for (int k : sides[i])
                if (std::find(chain.begin(), chain.end(), k) == chain.end()) chain.push_back(k);
            sides.erase(sides.begin() + long(i));
        }
        sides.push_back(chain);
    }
    for (auto& c : sides) std::sort(c.begin(), c.end(), [&](int a, int b) { return m.at[size_t(a)].p.y > m.at[size_t(b)].p.y; });

    // The picture repeats across a gap, so it needs the part of the texture it is in as one to repeat (CLAMP)
    const char* const like = Block(model, g_now.blocks[0]);
    uint64_t clamp = Get<uint64_t>(like, kClamp);
    const uint32_t from = uint32_t(clamp >> 4) & 1023, to = uint32_t(clamp >> 14) & 1023, wide = to - from + 1;
    const float texel = 1.0f / float(1u << (Get<uint64_t>(like, kTex0) >> 26 & 15));
    const bool repeats = (clamp & 3) == 2 && !(wide & (wide - 1)) && !(from & (wide - 1));
    if (repeats) clamp = (clamp & ~0xffffffull) | (clamp & 12) | 3 | uint64_t(wide - 1) << 4 | uint64_t(from) << 14;

    Build build(g_store[g_turn ^= 1], kSize, model, 1);
    uint8_t* const head = build.Begin(like);
    if (!head) return nullptr;
    std::memcpy(head + kClamp, &clamp, 8);
    Quads q = {{build.w, false, 1, {}}, {}};
    auto edge = [&](Vtx v) {        // where the dome had the last texel's middle there is the next one here
        if (repeats) v.s = std::clamp(v.s, (float(from) + 0.5f) * texel, (float(to) + 0.5f) * texel);
        return v;
    };
    for (Rim& r : foot) r = {edge(r.a), edge(r.b)};
    for (Rim& r : top) r = {edge(r.a), edge(r.b)};

    // Over a gap: from the last column of texels to the first one, of which the picture is a neighbour as well
    int gaps = 0;
    std::vector<bool> used(sides.size());
    for (size_t i = 0; i < sides.size(); ++i) {
        size_t best = i;
        float near_ = 1e9f;
        for (size_t k = i + 1; k < sides.size() && !used[i]; ++k) {
            const float away = Flat(m.at[size_t(sides[i].back())].p - m.at[size_t(sides[k].back())].p);
            if (!used[k] && sides[k].size() == sides[i].size() && away < near_) near_ = away, best = k;
        }
        if (best == i) continue;
        used[i] = used[best] = true;
        std::vector<Vtx> a, b;
        for (int v : sides[i]) a.push_back(edge(m.at[size_t(v)]));
        for (int v : sides[best]) b.push_back(edge(m.at[size_t(v)]));
        if (a[0].s < b[0].s) std::swap(a, b);
        if (repeats)
            for (Vtx& v : b) v.s += float(wide) * texel;
        for (size_t k = 1; k < a.size(); ++k) q.Quad(a[k - 1], b[k - 1], a[k], b[k]);
        top.push_back({a[0], b[0]}), foot.push_back({a.back(), b.back()});
        ++gaps;
    }

    if (d.foot > 0)
        for (const Rim& r : foot) {
            Vtx a = r.a, b = r.b;
            a.p.y -= d.foot, b.p.y -= d.foot;
            q.Quad(r.a, r.b, a, b);
        }
    if (d.cap >= 0 && !top.empty()) {
        Bounds rim;
        for (const Rim& r : top) rim.Add(r.a.p), rim.Add(r.b.p);
        const V3 mid = {(rim.lo.x + rim.hi.x) / 2, rim.hi.y + d.cap, (rim.lo.z + rim.hi.z) / 2};
        for (const Rim& r : top) {      // the rim's own texels all the way in, or neighbours would not agree on their edge
            Vtx a = r.a, b = r.b, m1 = Between(a, b, 0.5f);
            for (const float in : {0.75f, 0.5f, 0.3f, 0.15f, 0.05f}) {      // in rings: over a long wedge the texels would not run straight
                Vtx a1 = r.a, b1 = r.b;
                a1.p = mid + (r.a.p - mid) * in, b1.p = mid + (r.b.p - mid) * in;
                q.Quad(a, b, a1, b1);
                a = a1, b = b1;
            }
            m1.p = mid;
            q.Tri(a, b, m1);
        }
    }
    q.out.Flush();
    build.End(q.out.tris != 0, q.in);
    std::fprintf(stderr, "[sky] room %d: a dome of %d corners, %d gaps, %d triangles more\n", d.map, int(m.at.size()), gaps, q.out.tris);
    return build.Finish();
}

}  // namespace

/* The rest of the sky over the room there is, or null.  Read again when it is another one */
const char* xsg_sky_hull_of(int map, const char* model, const Mat* mats, const float (*place)[4]) {
    if (model == g_now.model && map == g_now.map) return g_now.hull;
    g_now = {};
    g_now.model = model, g_now.map = map;
    for (const Dome& d : kDomes) {
        if (d.map != map) continue;
        for (int i = 0; i < Get<int>(model, kBlocks); ++i)
            if (const char* b = Block(model, i); Get<uint16_t>(b, kIds) && !std::strncmp(b + kTexture, d.texture, 32)) g_now.blocks.push_back(i);
        if (!g_now.blocks.empty()) g_now.hull = Make(d, model, mats, place);
    }
    return g_now.hull;
}

/* nml_packet_add.c: which line of sky_kinds.h a block is, 0 none */
extern "C" int xsg_sky_mark(const void* block) {
    static const struct { const char *texture, *name; } kSkies[] = {
#define XSG_SKY(texture, block, ...) {texture, block},
#include "sky_kinds.h"
#undef XSG_SKY
    };
    static bool may[256];       // (thousands of blocks a frame are none: by the first letters of their texture)
    static bool ready;
    const auto first = [](const char* s) { return uint8_t(s[0] * 31 + s[1] * 7 + (s[1] ? s[2] : 0)); };
    if (!ready)
        for (const auto& k : kSkies) may[first(k.texture)] = true;
    ready = true;
    const char* const name = static_cast<const char*>(block);
    if (!may[first(name + kTexture)]) return 0;
    for (size_t i = 0; i < std::size(kSkies); ++i)
        if (!std::strncmp(name + kTexture, kSkies[i].texture, 32) && !std::strncmp(name, kSkies[i].name, 32)) return int(i) + 1;
    return 0;
}

/* map_1.c: to be drawn with the room, or null */
extern "C" const void* xsg_sky_hull(const void** place) {
    const char* const res = Get<const char*>(GameLoopState, 0x54);
    const char* const model = res ? Get<const char*>(res, 4) : nullptr;
    if (!model) return nullptr;
    const char* const hull = xsg_sky_hull_of(Get<short>(GameLoopState, 0x50), model, reinterpret_cast<const Mat*>(model + Get<int>(model, kMatrices)), Get<const float (*)[4]>(res, 0));
    if (!hull) return nullptr;
    for (int i : g_now.blocks)          // a script has hidden the sky
        if (Get<uint32_t>(Block(model, i), kFlags) & kHidden) return nullptr;
    *place = hull + Get<int>(hull, kMatrices);
    return hull;
}
