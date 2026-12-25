/*
 * What the third-person camera (freecam.c) must not go through: the room as it is drawn, and its doors, lifts and boxes.
 *
 * The game knows walls only as the end of the ground.  The room itself is one model (map_1.c MapDraw), its triangles are
 * the strips its blocks send to VU1 (port/docs/VU1_PROGRAMS.md, sets 0 and 2).  They are read once a room into a tree of
 * boxes; blocks whose matrix has moved since then, and the map's units (map_2.c MAP_drawUnitAt), are read every frame
 * while they are near the leader, but not what turns on the spot: the signs of save points and shops would push the
 * camera away with every turn of theirs.  The camera is a ball that is pushed from her to where it should be and stops at the
 * first triangle.
 *
 * It asks hundreds of times a frame, among some twenty thousand triangles.  Sweep::Hit and Meets say exactly how far it
 * comes; before them SSE throws out, four triangles at a time, those that cannot have a say in it (Quick).  That leaves
 * room for rounding: what is close goes to the exact ones, in the same order, so the answer is theirs to the last bit.
 */
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>

#include <smmintrin.h>

#include "freecam.h"
#include "freecam_model.h"

using namespace freecam;

extern "C" unsigned char GameLoopState[];
extern "C" int xsg_freecam_on(void);
extern "C" volatile unsigned xsg_frame;
const char* xsg_patch_build(int map, const char* model, const freecam::Mat* mats, const float (*place)[4], bool* open, bool beside);
extern "C" float xsg_widescreen_cull(void);
extern "C" int xsg_eg_on(void);
const char* xsg_sky_hull_of(int map, const char* model, const freecam::Mat* mats, const float (*place)[4]);

namespace {

struct Tri { V3 a, b, c; int block; };      // block: its index, -1 a unit's, -3 a unit's that is clear
struct Node { V3 lo; int first; V3 hi; int count; };    // count 0: children at first, first + 1
struct Four {                           // triangles: the plane (n p = w), a ball round them, the corners' x, y and z
    float nx[4], ny[4], nz[4], w[4], cx[4], cy[4], cz[4], r[4], off[4];
    float at[3][3][4];
};
struct Fours {                          // a list of them
    struct Box { float lo[4], hi[4]; };
    std::vector<Four> all;
    std::vector<Box> boxes;             // round each kRun
    void clear() { all.clear(), boxes.clear(); }
};
constexpr size_t kRun = 8;

void Put(Four& f, int i, const Tri& t) {
    V3 n = Cross(t.b - t.a, t.c - t.a);
    n = n * (1 / std::sqrt(Dot(n, n)));
    const V3 c = (t.a + t.b + t.c) * (1.0f / 3), at[3] = {t.a, t.b, t.c};
    float r = 0, off = 0;
    for (const V3& p : {t.a, t.b, t.c}) r = std::max(r, Dot(p - c, p - c)), off = std::max(off, std::fabs(Dot(p - t.a, n)));
    f.nx[i] = n.x, f.ny[i] = n.y, f.nz[i] = n.z, f.w[i] = float(double(n.x) * t.a.x + double(n.y) * t.a.y + double(n.z) * t.a.z);
    f.cx[i] = c.x, f.cy[i] = c.y, f.cz[i] = c.z;
    for (int k = 0; k < 3; ++k) f.at[k][0][i] = at[k].x, f.at[k][1][i] = at[k].y, f.at[k][2][i] = at[k].z;
    // (off: the normal of a splinter is rounded so much that its corners are not in its plane; Hit goes by the plane)
    f.off[i] = 2 * off + 1e-6f * (std::fabs(c.x) + std::fabs(c.y) + std::fabs(c.z));
    f.r[i] = std::sqrt(r) * 1.0001f + 2e-6f * r + f.off[i];
}
/* Triangles first .. first + count, the last four filled up with some that are never near */
void Add(const std::vector<Tri>& t, int first, int count, std::vector<Four>& out) {
    for (int i = 0; i < count; i += 4) {
        Four f;
        for (int k = 0; k < 4; ++k) {
            if (i + k < count) { Put(f, k, t[size_t(first + i + k)]); continue; }
            for (float* v : {f.nx, f.ny, f.nz, f.cx, f.cy, f.cz, f.r, f.off, &f.at[0][0][0], &f.at[0][1][0], &f.at[0][2][0], &f.at[1][0][0],
                             &f.at[1][1][0], &f.at[1][2][0], &f.at[2][0][0], &f.at[2][1][0], &f.at[2][2][0]}) v[k] = 0;
            f.w[k] = 1e30f;
        }
        out.push_back(f);
    }
}
void Add(const std::vector<Tri>& t, Fours& out) {
    out.clear();
    Add(t, 0, int(t.size()), out.all);
    for (size_t i = 0; i < t.size(); ++i) {
        if (i % (4 * kRun) == 0) out.boxes.push_back({{1e9f, 1e9f, 1e9f, 0}, {-1e9f, -1e9f, -1e9f, 0}});
        const Four& f = out.all[i / 4];
        const float r = f.r[i % 4], c[3] = {f.cx[i % 4], f.cy[i % 4], f.cz[i % 4]};
        Fours::Box& b = out.boxes.back();
        for (int k = 0; k < 3; ++k) b.lo[k] = std::min(b.lo[k], c[k] - r), b.hi[k] = std::max(b.hi[k], c[k] + r);
    }
}

/* ---- the room ----------------------------------------------------------------------------------------- */

struct Room {
    const char* model = nullptr;
    const char* patch = nullptr;        // the walls it does not have (freecam_patch.cpp); its blocks count on after the room's
    bool open = false;                  // under the open sky
    int map = -1, blocks = 0;
    std::vector<Tri> tris;
    std::vector<Node> nodes;
    std::vector<int> up;                // of each node: the one it is a child of
    std::vector<int> leaf;              // of each triangle: its node
    std::vector<Four> fours;            // the triangles, each leaf's from fours_at on
    std::vector<int> fours_at;
    std::vector<float> mats;            // as they were when it was read
    std::vector<uint8_t> state;         // of each block: kGone out of the tree now (hidden, or its matrix has moved)
    std::vector<float> top;             // ... and its highest point as it was read
    int step = 0;                       // how far it has been read
    unsigned at = 0;                    // the vblank of the last step
    bool used = false;                  // the camera has had it
} g_room;
enum { kTriangles = 1, kLeaves, kReady };
enum : uint8_t { kGone = 1, kClear = 2 };
constexpr unsigned kPause = 8;          // vblanks
std::vector<int> g_shown, g_left_out;   // blocks MapDraw has made visible, or not, for the moment
std::vector<Tri> g_moving, g_units;     // near her: the room's blocks that move, the units as drawn in the last frame
Fours g_moving4, g_units4;
std::vector<Tri> g_moving_was, g_units_was;     // the frame before
struct Placed { const void* model; float at[4][4]; };
std::vector<Placed> g_placed, g_placed_was;     // the units as drawn in the last frame, and in the one before
bool g_same;                            // nothing is different from then
unsigned g_ran;                         // the vblank the camera last moved at
V3 g_near;                              // around here
float g_reach;                          // this far

void Build(std::vector<Tri>& t, std::vector<Node>& nodes) {
    nodes.clear();
    if (t.empty()) return;
    // what it splits by, and each triangle's box, worked out once; the sums are those of the corners, as ever
    struct Key { float at[3]; int i; };
    std::vector<Key> keys(t.size());
    std::vector<V3> lo_(t.size()), hi_(t.size());
    for (size_t i = 0; i < t.size(); ++i) {
        const Tri& r = t[i];
        keys[i] = {{r.a.x + r.b.x + r.c.x, r.a.y + r.b.y + r.c.y, r.a.z + r.b.z + r.c.z}, int(i)};
        lo_[i] = {std::min({r.a.x, r.b.x, r.c.x}), std::min({r.a.y, r.b.y, r.c.y}), std::min({r.a.z, r.b.z, r.c.z})};
        hi_[i] = {std::max({r.a.x, r.b.x, r.c.x}), std::max({r.a.y, r.b.y, r.c.y}), std::max({r.a.z, r.b.z, r.c.z})};
    }
    struct Job { int node, first, count; };
    std::vector<Job> jobs{{0, 0, int(t.size())}};
    nodes.push_back({});
    while (!jobs.empty()) {
        const Job j = jobs.back();
        jobs.pop_back();
        V3 lo = {1e9f, 1e9f, 1e9f}, hi = {-1e9f, -1e9f, -1e9f};
        for (int i = j.first; i < j.first + j.count; ++i) {
            const V3 &a = lo_[size_t(keys[size_t(i)].i)], &b = hi_[size_t(keys[size_t(i)].i)];
            lo = {std::min(lo.x, a.x), std::min(lo.y, a.y), std::min(lo.z, a.z)};
            hi = {std::max(hi.x, b.x), std::max(hi.y, b.y), std::max(hi.z, b.z)};
        }
        Node& n = nodes[size_t(j.node)];
        n.lo = lo, n.hi = hi, n.first = j.first, n.count = j.count;
        if (j.count <= 6) continue;
        const V3 d = hi - lo;
        const int axis = d.x > d.y && d.x > d.z ? 0 : d.y > d.z ? 1 : 2, half = j.count / 2;
        std::nth_element(keys.begin() + j.first, keys.begin() + j.first + half, keys.begin() + j.first + j.count,
                         [axis](const Key& a, const Key& b) { return a.at[axis] < b.at[axis]; });
        n.first = int(nodes.size()), n.count = 0;
        jobs.push_back({n.first, j.first, half});
        jobs.push_back({n.first + 1, j.first + half, j.count - half});
        nodes.push_back({});
        nodes.push_back({});
    }
    std::vector<Tri> in_order(t.size());
    for (size_t i = 0; i < t.size(); ++i) in_order[i] = t[size_t(keys[i].i)];
    t.swap(in_order);
}
void Prepare(Room& m) {
    m.up.assign(m.nodes.size(), -1), m.fours_at.assign(m.nodes.size(), 0), m.leaf.assign(m.tris.size(), 0);
    for (size_t i = 0; i < m.nodes.size(); ++i) {
        const Node& n = m.nodes[i];
        if (!n.count) { m.up[size_t(n.first)] = m.up[size_t(n.first + 1)] = int(i); continue; }
        m.fours_at[i] = int(m.fours.size());
        Add(m.tris, n.first, n.count, m.fours);
        std::fill_n(m.leaf.begin() + n.first, n.count, int(i));
    }
    m.fours.shrink_to_fit();
}

/* ---- a ball on its way -------------------------------------------------------------------------------- */

struct Sweep {
    V3 from, dir;
    bool clear;         // clear things stop it as well
    float r, best;      // the ball's; how far it has come
    int block;          // what stopped it
    float low = -1e30f; // the room's blocks lower than this do not

    /* What it touches at the start (she stands closer than that) makes it smaller, or it would not come away from a wall
       it goes along: there it would be stopped at once, and a hair further round not at all */
    float Fits(float away2) const { return std::min(r * r, away2 * 0.9f); }

    void Ball(V3 c) {                   // a corner
        const V3 m = from - c;
        const float b = Dot(m, dir), k = Dot(m, m) - Fits(Dot(m, m));
        if (b >= 0) return;
        const float d = b * b - k;
        if (d >= 0) best = std::min(best, -b - std::sqrt(d));
    }
    void Edge(V3 a, V3 b) {             // the side of a tube
        const V3 e = b - a, m = from - a;
        const float ee = Dot(e, e), me = Dot(m, e), de = Dot(dir, e);
        const float line = Dot(m, m) - me * me / ee;       // (squared: how far from the edge's line it starts)
        const float qa = ee - de * de, qb = ee * Dot(m, dir) - me * de, qc = ee * (line - Fits(line));
        if (qa < 1e-9f || qc <= 0 || qb >= 0) return;
        const float d = qb * qb - qa * qc;
        if (d < 0) return;
        const float t = (-qb - std::sqrt(d)) / qa, on = me + t * de;
        if (t >= 0 && on >= 0 && on <= ee) best = std::min(best, t);
    }
    void Hit(const Tri& t) {
        const float was = best;
        V3 n = Cross(t.b - t.a, t.c - t.a);
        n = n * (1 / std::sqrt(Dot(n, n)));
        float away = Dot(from - t.a, n);
        if (away < 0) n = n * -1.0f, away = -away;
        const float to = Dot(dir, n);
        if (to < -1e-6f) {              // towards it
            const float fits = std::sqrt(Fits(away * away)), at = (away - fits) / -to;
            if (at >= best) return;
            const V3 p = from + dir * at - n * fits;
            const V3 c0 = Cross(t.b - t.a, p - t.a), c1 = Cross(t.c - t.b, p - t.b), c2 = Cross(t.a - t.c, p - t.c);
            const float s0 = Dot(c0, n), s1 = Dot(c1, n), s2 = Dot(c2, n);
            if ((s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0)) { best = at, block = t.block; return; }
        } else if (away > r) {
            return;
        }
        if (r > 0) {
            Edge(t.a, t.b), Edge(t.b, t.c), Edge(t.c, t.a);
            Ball(t.a), Ball(t.b), Ball(t.c);
            if (best < was) block = t.block;
        }
    }
    bool Meets(const Node& n) const {
        float t0 = 0, t1 = best;
        for (int i = 0; i < 3; ++i) {
            const float lo = At(n.lo, i) - r, hi = At(n.hi, i) + r, o = At(from, i), d = At(dir, i);
            if (std::fabs(d) < 1e-7f) { if (o < lo || o > hi) return false; continue; }
            float a = (lo - o) / d, b = (hi - o) / d;
            if (a > b) std::swap(a, b);
            t0 = std::max(t0, a), t1 = std::min(t1, b);
            if (t0 > t1) return false;
        }
        return true;
    }
};

/* The same questions, answered quickly where the answer is clear */
struct Quick {
    __m128 o, inv, big, along;          // along: the axes it does not go along (the fourth is none)
    __m128 fx, fy, fz, dx, dy, dz;
    __m128 r, r_, room, ux, uy, uz, vx, vy, vz, far2;       // u, v: across it
    Sweep& s;

    explicit Quick(Sweep& sweep) : s(sweep) {
        const V3 f = s.from, d = s.dir;
        const auto one = [](float v) { return std::fabs(v) < 1e-7f ? 0 : 1 / v; };
        const float size = std::fabs(f.x) + std::fabs(f.y) + std::fabs(f.z);
        o = _mm_setr_ps(f.x, f.y, f.z, 0), inv = _mm_setr_ps(one(d.x), one(d.y), one(d.z), 0);
        along = _mm_cmpeq_ps(inv, _mm_setzero_ps()), big = _mm_set1_ps(1e30f);
        fx = _mm_set1_ps(f.x), fy = _mm_set1_ps(f.y), fz = _mm_set1_ps(f.z);
        dx = _mm_set1_ps(d.x), dy = _mm_set1_ps(d.y), dz = _mm_set1_ps(d.z);
        r = _mm_setr_ps(s.r, s.r, s.r, 0);
        room = _mm_set1_ps(1e-3f + 1e-6f * (size + s.best));            // what rounding may make of it, and more
        r_ = _mm_add_ps(_mm_set1_ps(s.r), _mm_add_ps(room, room));
        V3 u = std::fabs(d.y) < 0.8f ? V3{-d.z, 0, d.x} : V3{0, d.z, -d.y};
        u = u * (1 / std::sqrt(Dot(u, u)));
        const V3 v = Cross(d, u);
        ux = _mm_set1_ps(u.x), uy = _mm_set1_ps(u.y), uz = _mm_set1_ps(u.z);
        vx = _mm_set1_ps(v.x), vy = _mm_set1_ps(v.y), vz = _mm_set1_ps(v.z);
        far2 = _mm_set1_ps(s.r > 0 ? 4e-6f : 0);        // (Edge squares how far away its corners are)
    }
    /* From where to where it is in a box; false: it passes one it goes along */
    bool Through(__m128 lo, __m128 hi, float& t0, float& t1) const {
        if (_mm_movemask_ps(_mm_and_ps(along, _mm_or_ps(_mm_cmplt_ps(o, lo), _mm_cmpgt_ps(o, hi)))) & 7) return false;
        const __m128 a = _mm_mul_ps(_mm_sub_ps(lo, o), inv), b = _mm_mul_ps(_mm_sub_ps(hi, o), inv);
        const __m128 in = _mm_andnot_ps(along, _mm_min_ps(a, b)), out = _mm_blendv_ps(_mm_max_ps(a, b), big, along);
        const __m128 i2 = _mm_max_ps(in, _mm_movehl_ps(in, in)), o2 = _mm_min_ps(out, _mm_movehl_ps(out, out));
        t0 = std::max(0.0f, _mm_cvtss_f32(_mm_max_ss(i2, _mm_shuffle_ps(i2, i2, 1))));
        t1 = std::min(s.best, _mm_cvtss_f32(_mm_min_ss(o2, _mm_shuffle_ps(o2, o2, 1))));
        return true;
    }
    bool Meets(const Node& n) const {
        const __m128 three = _mm_castsi128_ps(_mm_setr_epi32(-1, -1, -1, 0));
        float t0, t1;
        if (!Through(_mm_sub_ps(_mm_and_ps(_mm_loadu_ps(&n.lo.x), three), r), _mm_add_ps(_mm_and_ps(_mm_loadu_ps(&n.hi.x), three), r), t0, t1)) return false;
        const float close = 1e-6f * (t0 + std::fabs(t1));
        return t0 > t1 + close ? false : t0 < t1 - close ? true : s.Meets(n);
    }
    bool Near(const Fours::Box& b) const {
        float t0, t1;
        return Through(_mm_sub_ps(_mm_loadu_ps(b.lo), r_), _mm_add_ps(_mm_loadu_ps(b.hi), r_), t0, t1) && t0 <= t1 + 1e-3f + 1e-5f * t0;
    }
    /* Which of the four could stop it before s.best: it comes to their plane by then, past the ball round them, and, seen
       along its way, past the triangle itself */
    int Which(const Four& f) const {
        const __m128 none = _mm_set1_ps(-0.0f), best = _mm_set1_ps(s.best);
        const __m128 nx = _mm_loadu_ps(f.nx), ny = _mm_loadu_ps(f.ny), nz = _mm_loadu_ps(f.nz), w = _mm_loadu_ps(f.w);
        const __m128 off = _mm_sub_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(fx, nx), _mm_mul_ps(fy, ny)), _mm_mul_ps(fz, nz)), w);
        const __m128 to = _mm_add_ps(_mm_add_ps(_mm_mul_ps(dx, nx), _mm_mul_ps(dy, ny)), _mm_mul_ps(dz, nz));
        const __m128 nearer = _mm_max_ps(_mm_setzero_ps(), _mm_xor_ps(to, _mm_andnot_ps(_mm_and_ps(off, none), none)));
        const __m128 away = _mm_andnot_ps(none, off), slack = _mm_add_ps(r_, _mm_mul_ps(_mm_andnot_ps(none, w), _mm_set1_ps(1e-6f)));
        const __m128 plane = _mm_cmple_ps(away, _mm_add_ps(slack, _mm_mul_ps(best, nearer)));
        if (!_mm_movemask_ps(plane)) return 0;
        const __m128 mx = _mm_sub_ps(_mm_loadu_ps(f.cx), fx), my = _mm_sub_ps(_mm_loadu_ps(f.cy), fy), mz = _mm_sub_ps(_mm_loadu_ps(f.cz), fz);
        const __m128 at = _mm_max_ps(_mm_setzero_ps(), _mm_min_ps(best, _mm_add_ps(_mm_add_ps(_mm_mul_ps(mx, dx), _mm_mul_ps(my, dy)), _mm_mul_ps(mz, dz))));
        const __m128 qx = _mm_sub_ps(mx, _mm_mul_ps(at, dx)), qy = _mm_sub_ps(my, _mm_mul_ps(at, dy)), qz = _mm_sub_ps(mz, _mm_mul_ps(at, dz));
        const __m128 far_ = _mm_add_ps(_mm_add_ps(_mm_mul_ps(qx, qx), _mm_mul_ps(qy, qy)), _mm_mul_ps(qz, qz)), reach = _mm_add_ps(_mm_loadu_ps(f.r), r_);
        const __m128 ball = _mm_and_ps(plane, _mm_cmple_ps(far_, _mm_mul_ps(reach, reach)));
        if (!_mm_movemask_ps(ball)) return 0;
        const __m128 zero = _mm_setzero_ps(), one = _mm_set1_ps(1), wide = _mm_add_ps(r_, _mm_loadu_ps(f.off)), size = _mm_loadu_ps(f.r);
        const __m128 away2 = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(mx, mx), _mm_mul_ps(my, my)), _mm_mul_ps(mz, mz)), _mm_mul_ps(size, size));
        const __m128 lim = _mm_add_ps(_mm_mul_ps(wide, wide), _mm_mul_ps(far2, away2));
        __m128 u[3], v[3], plus = ball, minus = ball, near_ = zero;
        for (int k = 0; k < 3; ++k) {
            const __m128 x = _mm_sub_ps(_mm_loadu_ps(f.at[k][0]), fx), y = _mm_sub_ps(_mm_loadu_ps(f.at[k][1]), fy), z = _mm_sub_ps(_mm_loadu_ps(f.at[k][2]), fz);
            u[k] = _mm_add_ps(_mm_add_ps(_mm_mul_ps(x, ux), _mm_mul_ps(y, uy)), _mm_mul_ps(z, uz));
            v[k] = _mm_add_ps(_mm_add_ps(_mm_mul_ps(x, vx), _mm_mul_ps(y, vy)), _mm_mul_ps(z, vz));
        }
        for (int k = 0; k < 3; ++k) {
            const int j = (k + 1) % 3;
            const __m128 eu = _mm_sub_ps(u[j], u[k]), ev = _mm_sub_ps(v[j], v[k]), side = _mm_sub_ps(_mm_mul_ps(u[k], v[j]), _mm_mul_ps(v[k], u[j]));
            plus = _mm_and_ps(plus, _mm_cmpge_ps(side, zero)), minus = _mm_and_ps(minus, _mm_cmple_ps(side, zero));
            const __m128 ee = _mm_max_ps(_mm_add_ps(_mm_mul_ps(eu, eu), _mm_mul_ps(ev, ev)), _mm_set1_ps(1e-12f));
            const __m128 on = _mm_div_ps(_mm_sub_ps(zero, _mm_add_ps(_mm_mul_ps(u[k], eu), _mm_mul_ps(v[k], ev))), ee), k_ = _mm_max_ps(zero, _mm_min_ps(one, on));
            const __m128 pu = _mm_add_ps(u[k], _mm_mul_ps(k_, eu)), pv = _mm_add_ps(v[k], _mm_mul_ps(k_, ev));
            near_ = _mm_or_ps(near_, _mm_cmple_ps(_mm_add_ps(_mm_mul_ps(pu, pu), _mm_mul_ps(pv, pv)), lim));
        }
        return _mm_movemask_ps(_mm_or_ps(_mm_or_ps(plus, minus), _mm_and_ps(near_, ball)));
    }
    bool Stops(const Room& m, const Tri& t) const {
        const uint8_t b = m.state[size_t(t.block)];
        return !(b & kGone) && (s.clear || !(b & kClear)) && m.top[size_t(t.block)] >= s.low;
    }
    void Tree(const Room& m) {
        if (m.nodes.empty()) return;
        int stack[64], n = 0;
        stack[n++] = 0;
        while (n) {
            const int at = stack[--n];
            const Node& k = m.nodes[size_t(at)];
            if (!Meets(k)) continue;
            if (!k.count) { if (n < 62) stack[n++] = k.first, stack[n++] = k.first + 1; continue; }
            for (int i = 0; i < k.count; i += 4)
                for (int which = Which(m.fours[size_t(m.fours_at[size_t(at)] + i / 4)]); which; which &= which - 1)
                    if (const Tri& t = m.tris[size_t(k.first + i + __builtin_ctz(unsigned(which)))]; Stops(m, t)) s.Hit(t);
        }
    }
    template <class F> void List(const std::vector<Tri>& t, const Fours& fours, F&& counts) {
        for (size_t b = 0; b < fours.boxes.size(); ++b)
            if (Near(fours.boxes[b]))
                for (size_t i = b * kRun; i < std::min(fours.all.size(), (b + 1) * kRun); ++i)
                    for (int which = Which(fours.all[i]); which; which &= which - 1)
                        if (const Tri& q = t[4 * i + size_t(__builtin_ctz(unsigned(which)))]; counts(q)) s.Hit(q);
    }
    /* A ray, and any triangle will do.  hint: the one that was there the last time -> the one there is, -1 none */
    int Any(const Room& m, int hint) {
        if (m.nodes.empty()) return -1;
        const float len = s.best;
        const auto hit = [&](int i) {
            const Tri& t = m.tris[size_t(i)];
            if (Stops(m, t)) s.Hit(t);
            if (s.block == -2) return false;
            s.best = len;
            return true;
        };
        if (hint >= 0 && size_t(hint) < m.tris.size() && hit(hint)) {
            int n = m.leaf[size_t(hint)];
            while (n >= 0 && Meets(m.nodes[size_t(n)])) n = m.up[size_t(n)];
            if (n < 0) return hint;
            s.block = -2;
        }
        int stack[64], n = 0;
        stack[n++] = 0;
        while (n) {
            const int at = stack[--n];
            const Node& k = m.nodes[size_t(at)];
            if (!Meets(k)) continue;
            if (!k.count) {             // the nearer one first
                const Node &a = m.nodes[size_t(k.first)], &b = m.nodes[size_t(k.first + 1)];
                const int second = Dot(a.lo + a.hi - b.lo - b.hi, s.dir) > 0;
                if (n < 62) stack[n++] = k.first + 1 - second, stack[n++] = k.first + second;
                continue;
            }
            for (int i = 0; i < k.count; i += 4)
                for (int which = Which(m.fours[size_t(m.fours_at[size_t(at)] + i / 4)]); which; which &= which - 1)
                    if (const int q = k.first + i + __builtin_ctz(unsigned(which)); hit(q)) return q;
        }
        return -1;
    }
};
/* The lists' fours, when the first one asks */
void Lists() {
    if (g_moving4.all.size() * 4 < g_moving.size()) Add(g_moving, g_moving4);
    if (g_units4.all.size() * 4 < g_units.size()) Add(g_units, g_units4);
}

/* It has turned since the last frame, and is where it was (it may float up and down a little) */
bool Turns(const Placed& p) {
    for (const Placed& w : g_placed_was)
        if (w.model == p.model && w.at[3][0] == p.at[3][0] && w.at[3][2] == p.at[3][2] && std::fabs(w.at[3][1] - p.at[3][1]) < 0.1f)
            return std::memcmp(w.at, p.at, 12 * sizeof(float)) != 0;
    return false;
}
bool Same(const std::vector<Tri>& a, const std::vector<Tri>& b) {
    return a.size() == b.size() && (a.empty() || !std::memcmp(a.data(), b.data(), a.size() * sizeof a[0]));
}
bool Near(const char* block, const Mat* mats, const float (*place)[4]) {
    const uint16_t id = Get<uint16_t>(block, kIds);
    if (!id) return false;
    const V3 c = {Get<float>(block, kSphere), Get<float>(block, kSphere + 4), Get<float>(block, kSphere + 8)};
    V3 w = Apply(mats[id - 1], c);
    if (place) w = Apply(place, w);
    const V3 d = w - g_near;
    const float far_ = Get<float>(block, kSphere + 12) * 1.5f + g_reach;
    return Dot(d, d) < far_ * far_;
}

}  // namespace

extern "C" {

/* Before the camera moves.  around, reach: where it may go this time */
void xsg_walls_frame(const float* around, float reach) {
    const char* res = Get<const char*>(GameLoopState, 0x54);
    const char* const model = res ? Get<const char*>(res, 4) : nullptr;
    const int map = Get<short>(GameLoopState, 0x50);
    g_near = {around[0], around[1], around[2]};
    g_reach = reach;
    if (xsg_frame - g_ran > kPause) g_units.clear(), g_placed.clear();
    g_ran = xsg_frame;
    g_moving.swap(g_moving_was);
    g_moving.clear(), g_moving4.clear(), g_units4.clear();
    g_same = Same(g_units, g_units_was);
    if (!model) { g_room = {}; return; }
    const float (*const place)[4] = Get<const float (*)[4]>(res, 0);
    const Mat* const mats = reinterpret_cast<const Mat*>(model + Get<int>(model, kMatrices));
    const int blocks = Get<int>(model, kBlocks), nmat = Get<int>(model, kParts) + Get<int>(model, kSamples);
    if (g_room.step != kReady || model != g_room.model) return;
    g_same &= g_room.used;
    g_room.used = true;
    for (int i = 0; i < blocks; ++i) {
        const char* b = Block(model, i);
        const uint16_t id = Get<uint16_t>(b, kIds);
        const bool gone = (Get<uint32_t>(b, kFlags) & kHidden && !Kept(map, b)) || Double(map, b);
        bool moved = false;
        if (id && id <= nmat) {     // (the last column is not part of it: weights, transparency)
            const float* now = &mats[id - 1][0][0], *then = &g_room.mats[16 * size_t(id - 1)];
            for (int k = 0; k < 16 && !moved; ++k) moved = k % 4 != 3 && now[k] != then[k];
        }
        const uint8_t state = uint8_t((gone || moved ? kGone : 0) | (Solid(b) ? 0 : kClear));
        g_same &= state == g_room.state[size_t(i)];
        g_room.state[size_t(i)] = state;
        if (moved && !gone && Near(b, mats, place))
            Triangles(b, mats, place, [&](V3 p, V3 q, V3 r) { g_moving.push_back({p, q, r, i}); });
    }
    g_same &= Same(g_moving, g_moving_was);
}
/* Every frame while the camera is wanted, also while a script has it, the walls of the room are read a part at a time, a
   step a vblank: at once it would take longer than one, at a door.  The game cross-fades from the last room there and
   has the picture meanwhile.  1: they are there */
int xsg_walls_ready(void) {
    const char* res = Get<const char*>(GameLoopState, 0x54);
    const char* const model = res ? Get<const char*>(res, 4) : nullptr;
    const int map = Get<short>(GameLoopState, 0x50);
    if (!model) { g_room = {}; return 0; }
    const float (*const place)[4] = Get<const float (*)[4]>(res, 0);
    const Mat* const mats = reinterpret_cast<const Mat*>(model + Get<int>(model, kMatrices));
    const int blocks = Get<int>(model, kBlocks), nmat = Get<int>(model, kParts) + Get<int>(model, kSamples);
    const bool again = model != g_room.model || map != g_room.map || blocks != g_room.blocks;
    if (!again && (g_room.step == kReady || g_room.at == xsg_frame)) return g_room.step == kReady;
    g_room.at = xsg_frame;
    if (again) {
        g_room = {};
        g_room.at = xsg_frame;
        g_room.model = model, g_room.map = map, g_room.blocks = blocks;
        g_room.state.assign(size_t(std::max(blocks, 0)), 0);
        g_room.top.assign(size_t(std::max(blocks, 0)), -1e30f);
        g_room.patch = xsg_patch_build(map, model, mats, place, &g_room.open, false);
        g_room.step = kTriangles;
    } else if (g_room.step == kTriangles) {
        for (int i = 0; i < blocks; ++i)
            Triangles(Block(model, i), mats, place, [&](V3 a, V3 b, V3 c) {
                g_room.tris.push_back({a, b, c, i});
                g_room.top[size_t(i)] = std::max({g_room.top[size_t(i)], a.y, b.y, c.y});
            });
        for (const char* m : {g_room.patch, xsg_sky_hull_of(map, model, mats, place)})      // (the rest of its sky: sky_hull.cpp)
            for (int i = 0; m && i < Get<int>(m, kBlocks); ++i) {
                const char* const b = Block(m, i);
                const int as = int(g_room.state.size());
                g_room.top.push_back(-1e30f);
                Triangles(b, reinterpret_cast<const Mat*>(m + Get<int>(m, kMatrices)), nullptr, [&](V3 p, V3 q, V3 r) {
                    g_room.tris.push_back({p, q, r, as});
                    g_room.top.back() = std::max({g_room.top.back(), p.y, q.y, r.y});
                });
                g_room.state.push_back(Solid(b) ? 0 : kClear);
            }
        g_room.tris.shrink_to_fit();
        g_room.mats.assign(&mats[0][0][0], &mats[0][0][0] + 16 * size_t(std::max(nmat, 0)));
        Build(g_room.tris, g_room.nodes);
        g_room.step = kLeaves;
    } else if (g_room.step == kLeaves) {
        Prepare(g_room);
        g_units.clear();
        g_room.step = kReady;
    }
    return g_room.step == kReady;
}
/* ... and when it has */
void xsg_walls_done(void) {
    g_units.swap(g_units_was), g_units.clear(), g_units4.clear();
    g_placed.swap(g_placed_was), g_placed.clear();
}
/* The same walls near her as the last time xsg_walls_frame was called */
int xsg_walls_same(void) { return g_same; }

/* map_2.c, a unit was drawn: its model's matrices are its own at this moment */
void xsg_walls_unit(const void* model_, const float (*place)[4]) {
    // in a fight or a cutscene the units are drawn as well, but nobody moves the camera and empties the list
    if (!xsg_freecam_on() || xsg_frame - g_ran > kPause) return;
    g_placed.push_back({model_, {}});
    std::memcpy(g_placed.back().at, place, sizeof g_placed.back().at);
    if (Turns(g_placed.back())) return;
    const char* const model = static_cast<const char*>(model_);
    const Mat* const mats = reinterpret_cast<const Mat*>(model + Get<int>(model, kMatrices));
    for (int i = 0; i < Get<int>(model, kBlocks); ++i)
        if (const char* b = Block(model, i); !(Get<uint32_t>(b, kFlags) & kHidden) && Near(b, mats, place)) {
            const int as = Solid(b) ? -1 : -3;
            Triangles(b, mats, place, [&](V3 p, V3 q, V3 r) { g_units.push_back({p, q, r, as}); });
        }
}

/* A ball of the radius r from `from` along dir (a unit long): how far it comes, at most len.  clear: glass and light
   stop it as well.  *what: the block that stops it, -1 a unit, -2 nothing */
float xsg_walls_sweep(const float* from, const float* dir, float len, float r, int clear, int* what) {
    Sweep s{{from[0], from[1], from[2]}, {dir[0], dir[1], dir[2]}, clear != 0, r, len, -2};
    Quick q(s);
    Lists();
    q.Tree(g_room);
    q.List(g_moving, g_moving4, [&](const Tri& t) { return clear || !(g_room.state[size_t(t.block)] & kClear); });
    q.List(g_units, g_units4, [&](const Tri& t) { return clear || t.block != -3; });
    if (what) *what = s.block;
    return std::max(0.0f, s.best);
}
/* Straight up from `from`, a ball of the radius r: how far it comes, at most len, stopped only by what reaches higher than `above`
   (the room's blocks as they were read; what moves and the units stop it all the same).  freecam.c's point it turns round, at her
   head unless something is over it: a crate at her chest beside her, or one the ground lets her a little into (cf0239), pushed it
   down 0.5 m at once as she came to it */
float xsg_walls_up(const float* from, float len, float r, float above) {
    Sweep s{{from[0], from[1], from[2]}, {0, 1, 0}, false, r, len, -2};
    s.low = above;
    Quick q(s);
    Lists();
    q.Tree(g_room);
    q.List(g_moving, g_moving4, [&](const Tri& t) { return !(g_room.state[size_t(t.block)] & kClear); });
    q.List(g_units, g_units4, [&](const Tri& t) { return t.block != -3; });
    return std::max(0.0f, s.best);
}
/* Is there anything that way?  As a sweep with the radius 0, but it need not be the nearest.  *hint: the triangle that was
   there the last time, any number at first; or null */
int xsg_walls_any(const float* from, const float* dir, float len, int clear, int* hint) {
    Sweep s{{from[0], from[1], from[2]}, {dir[0], dir[1], dir[2]}, clear != 0, 0, len, -2};
    Quick q(s);
    if (const int t = q.Any(g_room, hint ? *hint : -1); t >= 0) {
        if (hint) *hint = t;
        return 1;
    }
    Lists();
    q.List(g_moving, g_moving4, [&](const Tri& t) { return clear || !(g_room.state[size_t(t.block)] & kClear); });
    q.List(g_units, g_units4, [&](const Tri& t) { return clear || t.block != -3; });
    return s.block != -2;
}

/* With the game's camera the pieces of flag 32 (freecam_patch.cpp), while the picture is wider than 4:3 and the new engine draws: it
   leaves them out of the 4:3 part.  Made once a room */
static const char* Beside() {
    static const char *model_at, *made;
    static int map_at = -1, blocks_at;
    if (xsg_widescreen_cull() <= 1.0f || !xsg_eg_on()) return nullptr;
    const char* res = Get<const char*>(GameLoopState, 0x54);
    const char* const model = res ? Get<const char*>(res, 4) : nullptr;
    if (!model) return nullptr;
    const int map = Get<short>(GameLoopState, 0x50), blocks = Get<int>(model, kBlocks);
    if (model != model_at || map != map_at || blocks != blocks_at) {
        bool open;
        model_at = model, map_at = map, blocks_at = blocks;
        made = xsg_patch_build(map, model, reinterpret_cast<const Mat*>(model + Get<int>(model, kMatrices)), Get<const float (*)[4]>(res, 0), &open, true);
    }
    return made;
}

/* map_1.c: to be drawn with the room, or null */
const void* xsg_walls_patch(const void** place) {
    if (!xsg_freecam_on()) {
        const char* const beside = Beside();
        if (beside) *place = beside + Get<int>(beside, kMatrices);
        return beside;
    }
    if (!g_room.patch) return nullptr;
    *place = g_room.patch + Get<int>(g_room.patch, kMatrices);
    return g_room.patch;
}
/* map_1.c, before the room is entered to be drawn and after: with this camera also the walls and ceilings its script hides */
void xsg_walls_kept(int show) {
    const char* const res = Get<const char*>(GameLoopState, 0x54);
    char* const model = res ? Get<char*>(res, 4) : nullptr;
    const auto flags = [&](int i) { return reinterpret_cast<uint32_t*>(const_cast<char*>(Block(model, i)) + kFlags); };
    if (!show) {
        for (int i : g_shown) *flags(i) |= 8;
        for (int i : g_left_out) *flags(i) &= ~8u;
        g_shown.clear(), g_left_out.clear();
    } else if (model && xsg_freecam_on()) {
        const int map = Get<short>(GameLoopState, 0x50);
        for (int i = 0; i < Get<int>(model, kBlocks); ++i)
            if (*flags(i) & 8 ? Kept(map, Block(model, i)) : false) *flags(i) &= ~8u, g_shown.push_back(i);
            else if (!(*flags(i) & 8) && Double(map, Block(model, i))) *flags(i) |= 8, g_left_out.push_back(i);
    }
}
/* The tests: read the room again */
void xsg_walls_again(void) { g_room.model = nullptr; }
/* ... and what it consists of, for .work/tools/patchtool.py: its blocks (name, texture, flags, material, triangles), a
   triangle's corners and colour */
void xsg_walls_dump(void* file) {
    FILE* const f = static_cast<FILE*>(file);
    const char* res = Get<const char*>(GameLoopState, 0x54);
    const char* const model = g_room.model;
    if (!res || !model) return;
    const float (*const place)[4] = Get<const float (*)[4]>(res, 0);
    const Mat* const mats = reinterpret_cast<const Mat*>(model + Get<int>(model, kMatrices));
    std::fwrite(&g_room.blocks, 4, 1, f);
    for (int i = 0; i < g_room.blocks; ++i) {
        const char* const b = Block(model, i);
        std::vector<float> t;
        if (Get<uint16_t>(b, kIds))
            Batches(b, [&](const Batch& s) {
                for (uint32_t j = 2; j < s.n; ++j) {
                    float c[3] = {128, 128, 128};
                    if (s.rgba)
                        for (int k = 0; k < 3; ++k) c[k] = float(s.rgba[4 * j + size_t(k)] + s.rgba[4 * j - 4 + size_t(k)] + s.rgba[4 * j - 8 + size_t(k)]) / 3;
                    for (uint32_t k = 0; k < 3; ++k) {
                        const V3 p = Corner(b, mats, place, s, j - 2 + k);
                        t.insert(t.end(), {p.x, p.y, p.z});
                    }
                    t.insert(t.end(), {c[0], c[1], c[2]});
                }
            });
        const int head[3] = {Get<int>(b, kFlags), Get<int>(b, kMaterial), int(t.size() / 12)};
        std::fwrite(b, 32, 1, f), std::fwrite(b + kTexture, 32, 1, f), std::fwrite(head, 4, 3, f);
        std::fwrite(t.data(), 4, t.size(), f);
    }
}

int xsg_walls_open(void) { return g_room.open; }
int xsg_walls_count(void) { return int(g_room.tris.size()); }

}  // extern "C"
