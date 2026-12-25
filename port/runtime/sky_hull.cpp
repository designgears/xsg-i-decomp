/*
 * The edges of the skies.  Some places are under a dome that is not whole: it has gaps to the sides where the game's own
 * camera never looks, ends at the horizon, and is open on top.  What is missing is made when the room is entered, out of the
 * dome's own rim: a panel over each gap, a foot below the horizon, a cap.  Each goes on with the texels of the rim it
 * starts from, so that nothing shows where it begins.  Drawn with the room (map_1.c MapDraw), whatever camera has the picture.
 *
 * Two places in cutscenes are whole in the 4:3 picture and end beside it (Dome::wide); what they get is drawn only while
 * the picture is wider than that.  One of them has no gap: its dome consists of a few huge triangles, and the VU program
 * leaves out each that has a corner behind the camera (port/docs/VU1_PROGRAMS.md).  So all of that dome is there once more
 * in small pieces, a hair further out, where the first one covers it (Dome::again).
 */
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>

#include "freecam.h"
#include "freecam_build.h"
extern "C" {
#include "xsg_rt.h"
}

using namespace freecam;

extern "C" unsigned char GameLoopState[];
extern "C" float xsg_widescreen_cull(void);     // settings.c: how much wider than 4:3 the picture is
extern "C" { volatile int xsg_wide_fill = 1; }  // the tests: 0 leaves out what is there for the wide picture (also aside.c)

namespace {

struct Dome {
    int map;
    const char* texture;    // of the blocks it consists of
    float foot;             // how far down it goes on; 0: not at all
    float cap;              // the middle of its cap, over its rim; < 0: it needs none
    int turns;              // how often its picture repeats over a gap
    bool wide;              // for the wide picture
    float again;            // how much larger the second dome is, 0: there is none
    int cuts;               // ... and into how many pieces the side of a triangle is cut for it
};
const Dome kDomes[] = {
    {38, "sky1", 14, 5, 1, false, 0, 0},                // cf0230, the street in the simulation: two half rings
    {1230, "mckas31_sky02", 14, -1, 1, false, 0, 0},    // cf2560, the square: it ends nine metres up, over the roofs
    {739, "sky", 80, -1, 3, true, 0, 0},                // ev2561, the beach: nothing on the whole east side, and it ends not far below
    {1107, "star02", 0, -1, 0, true, 1.01f, 4},         // ev2010, ev2021, ev2101, the council's hall: the stars behind the windows
    {1107, "wakusei02", 0, -1, 0, true, 1.005f, 4},     // ... and the planet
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

constexpr size_t kStore = 384 * 1024;
alignas(16) uint8_t g_store[2][kStore];     // (in turn, as in freecam_patch.cpp)
int g_turn;
struct {
    const char* model = nullptr;
    int map = -1;
    const char* hull = nullptr;
    bool wide = false;                      // for the wide picture only
    std::vector<int> blocks;                // the room's that make the dome
} g_now;

float Flat(V3 d) { return std::sqrt(d.x * d.x + d.z * d.z); }

struct Quads {
    Strips out;
    Bounds in;
    void Tri(const Vtx& a, const Vtx& b, const Vtx& c) { out.Add(a, b, c), in.Add(a.p), in.Add(b.p), in.Add(c.p); }
    void Quad(const Vtx& a, const Vtx& b, const Vtx& c, const Vtx& d) { Tri(a, b, c), Tri(b, c, d); }     // a - b over c - d
    /* In k x k pieces.  Neighbours get the very same points along the side they share: the corners always in one order */
    void Small(const Vtx& a, const Vtx& b, const Vtx& c, int k) {
        const Vtx* v[3] = {&a, &b, &c};
        std::sort(v, v + 3, [](const Vtx* l, const Vtx* r) {
            return l->p.x != r->p.x ? l->p.x < r->p.x : l->p.y != r->p.y ? l->p.y < r->p.y : l->p.z < r->p.z;
        });
        const auto at = [&](int i, int j) {
            const float w[3] = {float(k - i - j) / float(k), float(i) / float(k), float(j) / float(k)};
            Vtx o = {};
            for (int n = 0; n < 3; ++n) {
                o.p = o.p + v[n]->p * w[n], o.s += v[n]->s * w[n], o.t += v[n]->t * w[n];
                for (int q = 0; q < 4; ++q) o.c[q] += v[n]->c[q] * w[n];
            }
            return o;
        };
        for (int i = 0; i < k; ++i)
            for (int j = 0; j < k - i; ++j) {
                Tri(at(i, j), at(i + 1, j), at(i, j + 1));
                if (j + 1 < k - i) Tri(at(i + 1, j), at(i, j + 1), at(i + 1, j + 1));
            }
    }
};

/* Calls out(vertex, how many of its strip came before) for each of a block */
template <class F> void Vertices(const char* b, const Mat* mats, const float (*place)[4], F&& out) {
    Batches(b, [&](const Batch& t) {
        if (t.skin || !t.t || !t.rgba) return;
        for (uint32_t j = 0; j < t.n; ++j) {
            Vtx v = {Corner(b, mats, place, t, j), t.at[j][3], t.t[j], {}, {}};
            for (int c = 0; c < 4; ++c) v.c[c] = t.rgba[4 * j + size_t(c)];
            out(v, j);
        }
    });
}

void Make(Build& build, const Dome& d, const std::vector<int>& blocks, const char* model, const Mat* mats, const float (*place)[4]) {
    Mesh m;
    for (int i : blocks) {
        int last[2] = {};
        Vertices(Block(model, i), mats, place, [&](const Vtx& v, uint32_t j) {
            const int now = m.Corner(v);
            if (j >= 2) m.Edge(last[0], last[1]), m.Edge(last[1], now), m.Edge(last[0], now);
            last[0] = last[1], last[1] = now;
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
    if (d.wide) {
        // Where only the lower part ends there is no gap; and of two sides one may go further down: the other goes on with its colours
        sides.erase(std::remove_if(sides.begin(), sides.end(), [&](const auto& c) { return m.at[size_t(c[0])].p.y < half; }), sides.end());
        std::vector<int> deep;
        for (const auto& c : sides)
            if (c.size() > deep.size()) deep = c;
        for (auto& c : sides) {
            for (size_t k = 1; k < deep.size(); ++k) {
                Vtx v = m.at[size_t(k < c.size() ? c[k] : c.back())];
                const Vtx low = m.at[size_t(deep[k])];
                if (k >= c.size()) v.p.y = low.p.y, v.t = low.t, std::copy_n(low.c, 4, v.c);
                v.s = m.at[size_t(c[0])].s;
                m.at.push_back(v);
                if (k < c.size()) c[k] = int(m.at.size()) - 1;
                else c.push_back(int(m.at.size()) - 1);
            }
        }
    }

    // The picture repeats across a gap, so it needs the part of the texture it is in as one to repeat (CLAMP)
    const char* const like = Block(model, blocks[0]);
    uint64_t clamp = Get<uint64_t>(like, kClamp);
    const bool already = (clamp & 3) == 3;          // (then the first figure is a mask)
    const uint32_t from = uint32_t(clamp >> 4) & 1023, to = uint32_t(clamp >> 14) & 1023, wide = already ? from + 1 : to - from + 1;
    const float texel = 1.0f / float(1u << (Get<uint64_t>(like, kTex0) >> 26 & 15));
    const bool repeats = (clamp & 3) == 2 && !(wide & (wide - 1)) && !(from & (wide - 1));
    if (repeats) clamp = (clamp & ~0xffffffull) | (clamp & 12) | 3 | uint64_t(wide - 1) << 4 | uint64_t(from) << 14;

    uint8_t* const head = build.Begin(like);
    if (!head) return;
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
        if (repeats || already)
            for (Vtx& v : b) v.s += float(d.turns * int(wide)) * texel;
        ++gaps;
        if (!d.wide) {
            for (size_t k = 1; k < a.size(); ++k) q.Quad(a[k - 1], b[k - 1], a[k], b[k]);
            top.push_back({a[0], b[0]}), foot.push_back({a.back(), b.back()});
            continue;
        }
        /* A wide one goes round the middle, or the horizon would come nearer there; and it begins behind the dome, a little
           before the gap.  In columns, but from the horizon to the top in one: scenes multiply the painted light until it
           is at its limit in some corners, and one between them would be so as well, where the dome has the mean */
        constexpr int kColumns = 16;
        const auto column = [&](const Vtx& l, const Vtx& r, int n) {
            const float k = n < 0 ? -0.012f : n > kColumns ? 1.012f : float(n) / kColumns;
            const float from_ = std::atan2(l.p.x, l.p.z), turn = std::remainder(std::atan2(r.p.x, r.p.z) - from_, 6.2831853f);
            const float far_ = (Flat(l.p) + (Flat(r.p) - Flat(l.p)) * k) * (n < 0 || n > kColumns ? 1.02f : 1);
            Vtx v = Between(l, r, k);
            v.p.x = std::sin(from_ + turn * k) * far_, v.p.z = std::cos(from_ + turn * k) * far_;
            return v;
        };
        for (int n = -1; n <= kColumns; ++n) {
            for (size_t k = 1; k < a.size(); ++k) {
                Vtx a0 = a[k - 1], b0 = b[k - 1];       // (below the horizon the picture is one row of texels, with another t than above)
                if (std::fabs(a0.t - a[k].t) < 2 * texel) a0.t = b0.t = a[k].t;
                q.Quad(column(a0, b0, n), column(a0, b0, n + 1), column(a[k], b[k], n), column(a[k], b[k], n + 1));
            }
            foot.push_back({column(a.back(), b.back(), n), column(a.back(), b.back(), n + 1)});
        }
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
    if (d.again > 0)        // (the cameras are near the origin)
        for (int i : blocks) {
            Vtx v[3] = {};
            Vertices(Block(model, i), mats, place, [&](const Vtx& now, uint32_t j) {
                v[0] = v[1], v[1] = v[2], v[2] = now;
                v[2].p = now.p * d.again;
                if (j < 2) return;
                if (const V3 n = Cross(v[1].p - v[0].p, v[2].p - v[0].p); Dot(n, n) > 1e-6f) q.Small(v[0], v[1], v[2], d.cuts);
            });
        }
    q.out.Flush();
    build.End(q.out.tris != 0, q.in);
    xsg_logf("[sky] room %d: a dome of %d corners, %d gaps, %d triangles more, %u KB%s\n", d.map, int(m.at.size()), gaps, q.out.tris,
             unsigned((build.w.at - build.w.base) / 1024), build.w.full ? ", FULL" : "");
}

}  // namespace

/* The rest of the sky over the room there is, or null.  Read again when it is another one */
const char* xsg_sky_hull_of(int map, const char* model, const Mat* mats, const float (*place)[4]) {
    if (model == g_now.model && map == g_now.map) return g_now.hull;
    g_now = {};
    g_now.model = model, g_now.map = map;
    if (std::none_of(std::begin(kDomes), std::end(kDomes), [&](const Dome& d) { return d.map == map; })) return nullptr;
    Build build(g_store[g_turn ^= 1], kStore, model, int(std::size(kDomes)));
    for (const Dome& d : kDomes) {
        if (d.map != map) continue;
        std::vector<int> blocks;
        for (int i = 0; i < Get<int>(model, kBlocks); ++i)
            if (const char* b = Block(model, i); Get<uint16_t>(b, kIds) && !std::strncmp(b + kTexture, d.texture, 32) && (!d.wide || Solid(b)))
                blocks.push_back(i);
        if (blocks.empty()) continue;
        Make(build, d, blocks, model, mats, place);
        g_now.wide = d.wide;
        g_now.blocks.insert(g_now.blocks.end(), blocks.begin(), blocks.end());
    }
    return g_now.hull = build.Finish();
}

/* eg_game.cpp: which line of sky_kinds.h a block is, 0 none */
extern "C" int xsg_sky_mark(const void* block) {
    static const struct { const char *texture, *name; } kSkies[] = {
#define XSG_SKY(texture, block, ...) {texture, block},
#include "sky_kinds.h"
#undef XSG_SKY
    };
    static bool may[256];       // (thousands of blocks a frame are none: by the first letters of their texture)
    static int night;           // the line of any texture (sky_night.cpp): known by its name alone
    static bool ready;
    const auto first = [](const char* s) { return uint8_t(s[0] * 31 + s[1] * 7 + (s[1] ? s[2] : 0)); };
    if (!ready)
        for (size_t i = 0; i < std::size(kSkies); ++i)
            if (*kSkies[i].texture) may[first(kSkies[i].texture)] = true;
            else night = int(i) + 1;
    ready = true;
    const char* const name = static_cast<const char*>(block);
    if (!std::strncmp(name, "xsg_night", 32)) return night;
    if (!may[first(name + kTexture)]) return 0;
    for (size_t i = 0; i < std::size(kSkies); ++i)
        if (*kSkies[i].texture && !std::strncmp(name + kTexture, kSkies[i].texture, 32) && !std::strncmp(name, kSkies[i].name, 32)) return int(i) + 1;
    return 0;
}

/* map_1.c: to be drawn with the room, or null */
extern "C" const void* xsg_sky_hull(const void** place) {
    const char* const res = Get<const char*>(GameLoopState, 0x54);
    const char* const model = res ? Get<const char*>(res, 4) : nullptr;
    if (!model) return nullptr;
    const char* const hull = xsg_sky_hull_of(Get<short>(GameLoopState, 0x50), model, reinterpret_cast<const Mat*>(model + Get<int>(model, kMatrices)), Get<const float (*)[4]>(res, 0));
    if (!hull) return nullptr;
    if (g_now.wide && (xsg_widescreen_cull() <= 1 || !xsg_wide_fill)) return nullptr;
    for (int i : g_now.blocks)          // a script has hidden the sky
        if (Get<uint32_t>(Block(model, i), kFlags) & kHidden) return nullptr;
    *place = hull + Get<int>(hull, kMatrices);
    return hull;
}
