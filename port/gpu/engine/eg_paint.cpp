/*
 * The light a room is painted with, found again (port/docs/spec/RENDER2_LIGHT.md L12).
 *
 * The rooms have no lamps the engine could ask: their light is painted into the vertices, shadows and all.  So it is asked the other way
 * round.  Round a place some 150 lights are tried, near lamps and far suns; for each, what the room's surfaces would get of it, with what
 * stands in its way, is held against how light they are painted.  The better a light explains the paint, the more it counts, and the mean
 * of all is the answer: where one explains it, that one; where the paint fits many (a hall lit from everywhere), next to nothing.
 *
 * One room has its shadows drawn into the floor's texture, where this does not see them: its light is told by hand (ByHand).
 *
 * It is done once for each place on a grid of 2.5 m, when a figure first comes near it, on a thread of its own (some 50 ms each).
 */
#include "eg_paint.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "eg_program.h"
#include "eg_side.h"
#include "thread_name.hpp"

namespace eg::paint {
namespace {

struct V3 { float x, y, z; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(V3 a) { return std::sqrt(Dot(a, a)); }
V3 Apply(const float* m, const float* p) {
    return V3{m[0], m[1], m[2]} * p[0] + V3{m[4], m[5], m[6]} * p[1] + V3{m[8], m[9], m[10]} * p[2] + V3{m[12], m[13], m[14]};
}
float Axis(const V3& v, int k) { return k == 0 ? v.x : k == 1 ? v.y : v.z; }

constexpr float kGrid = 2.5f, kFloor = 3.0f;        /* metres between the places asked for, across and up */
constexpr float kFar = 14.0f;                       /* the paint that counts round one */
constexpr uint32_t kCells = 420;                    /* ... as many bits of it at most */

struct Tri { V3 a, b, c; float light[3]; bool painted; };       /* light: of the corners, 1 = 0x80; painted: else a lamp, which gives and does not show */

/* The room as the thread has it: its triangles in a tree of boxes, the bits of paint */
struct Node { float lo[3], hi[3]; uint32_t first, n; };        /* n: its triangles, 0: two nodes from first on */
struct Cell { V3 at, n; float light, area; };
struct Room {
    std::vector<Tri> tris;
    std::vector<Node> nodes;
    std::vector<Cell> cells;
    std::once_flag once;

    void Split(uint32_t node, uint32_t first, uint32_t n) {
        Node b = {{1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}, first, n};
        for (uint32_t i = first; i < first + n; ++i)
            for (const V3& p : {tris[i].a, tris[i].b, tris[i].c})
                for (int k = 0; k < 3; ++k) b.lo[k] = std::min(b.lo[k], Axis(p, k)), b.hi[k] = std::max(b.hi[k], Axis(p, k));
        if (n > 4) {
            int axis = 0;
            for (int k = 1; k < 3; ++k) if (b.hi[k] - b.lo[k] > b.hi[axis] - b.lo[axis]) axis = k;
            const uint32_t half = n / 2;
            std::nth_element(tris.begin() + first, tris.begin() + first + half, tris.begin() + first + n, [axis](const Tri& p, const Tri& q) {
                return Axis(p.a, axis) + Axis(p.b, axis) + Axis(p.c, axis) < Axis(q.a, axis) + Axis(q.b, axis) + Axis(q.c, axis);
            });
            const uint32_t at = uint32_t(nodes.size());
            nodes.resize(at + 2);
            Split(at, first, half), Split(at + 1, first + half, n - half);
            b.first = at, b.n = 0;
        }
        nodes[node] = b;
    }
    /* Bits of paint of about half a metre: large triangles in pieces, small ones of one direction together */
    void Paint() {
        struct Sum { V3 at = {0, 0, 0}, n = {0, 0, 0}; float light = 0, area = 0, most = 0; V3 on = {0, 0, 0}; };
        std::unordered_map<uint64_t, Sum> by;
        auto add = [&](V3 a, V3 b, V3 c, float la, float lb, float lc, auto&& self) -> void {
            const float ab = Dot(b - a, b - a), bc = Dot(c - b, c - b), ca = Dot(a - c, a - c), most = std::max({ab, bc, ca});
            if (most > 0.7f * 0.7f && most < 1e6f) {
                if (most == ab) { const V3 m = (a + b) * 0.5f; const float l = (la + lb) * 0.5f; self(a, m, c, la, l, lc, self), self(m, b, c, l, lb, lc, self); }
                else if (most == bc) { const V3 m = (b + c) * 0.5f; const float l = (lb + lc) * 0.5f; self(a, b, m, la, lb, l, self), self(a, m, c, la, l, lc, self); }
                else { const V3 m = (c + a) * 0.5f; const float l = (lc + la) * 0.5f; self(a, b, m, la, lb, l, self), self(m, b, c, l, lb, lc, self); }
                return;
            }
            V3 n = Cross(b - a, c - a);
            const float twice = Length(n);
            if (!(twice > 1e-6f)) return;
            n = n * (1 / twice);
            if (n.y < 0 || (n.y == 0 && (n.x < 0 || (n.x == 0 && n.z < 0)))) n = n * -1.0f;       // (strips turn either way: At finds the side that is seen)
            const V3 mid = (a + b + c) * (1 / 3.0f);
            uint64_t key = 0;
            for (int k = 0; k < 3; ++k) key = key << 14 | (uint64_t(int64_t(std::floor(Axis(mid, k) / 0.6f))) & 0x3fff);
            for (int k = 0; k < 3; ++k) key = key << 3 | uint64_t(int(std::floor(Axis(n, k) * 2 + 2.5f)));
            Sum& s = by[key];
            const float area = twice * 0.5f;
            s.at = s.at + mid * area, s.n = s.n + n * area, s.light += (la + lb + lc) / 3 * area, s.area += area;
            if (area > s.most) s.most = area, s.on = mid;
        };
        for (const Tri& t : tris) if (t.painted) add(t.a, t.b, t.c, t.light[0], t.light[1], t.light[2], add);
        for (const auto& [key, s] : by)
            if (const float l = Length(s.n); s.area > 0.02f && l > 0.5f * s.area) cells.push_back({s.on, s.n * (1 / l), s.light / s.area, s.area});
    }
    void Prepare() {
        std::call_once(once, [&] {
            if (tris.empty()) return;
            nodes.reserve(tris.size());
            nodes.resize(1);
            Split(0, 0, uint32_t(tris.size()));
            Paint();
        });
    }
    /* How far one sees from a place, at most `far` (d is of length 1) */
    float Sees(V3 o, V3 d, float far, bool any) const {
        if (nodes.empty()) return far;
        const float inv[3] = {1 / (std::fabs(d.x) > 1e-9f ? d.x : 1e-9f), 1 / (std::fabs(d.y) > 1e-9f ? d.y : 1e-9f), 1 / (std::fabs(d.z) > 1e-9f ? d.z : 1e-9f)};
        const float from[3] = {o.x, o.y, o.z};
        uint32_t stack[64], top = 0;
        stack[top++] = 0;
        while (top) {
            const Node& b = nodes[stack[--top]];
            float near = 0, end = far;
            for (int k = 0; k < 3; ++k) {
                const float p = (b.lo[k] - from[k]) * inv[k], q = (b.hi[k] - from[k]) * inv[k];
                near = std::max(near, std::min(p, q)), end = std::min(end, std::max(p, q));
            }
            if (near > end) continue;
            if (!b.n) {
                if (top + 2 <= 64) stack[top++] = b.first, stack[top++] = b.first + 1;
                continue;
            }
            for (uint32_t i = b.first; i < b.first + b.n; ++i) {
                const Tri& t = tris[i];
                if (!t.painted) continue;
                const V3 e = t.b - t.a, f = t.c - t.a, p = Cross(d, f);
                const float det = Dot(e, p);
                if (std::fabs(det) < 1e-9f) continue;
                const V3 s = o - t.a;
                const float u = Dot(s, p) / det;
                if (u < 0 || u > 1) continue;
                const V3 q = Cross(s, e);
                const float v = Dot(d, q) / det;
                if (v < 0 || u + v > 1) continue;
                const float at = Dot(f, q) / det;
                if (at > 0.01f && at < far) { far = at; if (any) return far; }
            }
        }
        return far;
    }
};

bool Talks() { static const bool on = std::getenv("XSG_PAINT_LOG") != nullptr; return on; }

/* The answer at a place */
Told At(const Room& room, V3 x) {
    struct Bit { V3 at, n; float light, weight; };
    std::vector<Bit> bits;
    for (const Cell& c : room.cells) {
        V3 to = x - c.at;
        const float d = Length(to);
        if (!(d <= kFar && d >= 0.05f && std::isfinite(c.light * c.area))) continue;
        to = to * (1 / d);
        const float side = Dot(to, c.n);
        if (std::fabs(side) < 0.03f) continue;
        const V3 n = side < 0 ? c.n * -1.0f : c.n;
        bits.push_back({c.at + n * 0.04f, n, c.light, std::min(c.area, 1.0f) / (1 + d * d / 36)});
    }
    /* the ones that count most, and of those the ones that are seen: their front is then the side we look at */
    if (bits.size() > kCells * 2) {
        std::nth_element(bits.begin(), bits.begin() + kCells * 2, bits.end(), [](const Bit& a, const Bit& b) { return a.weight > b.weight; });
        bits.resize(kCells * 2);
    }
    bits.erase(std::remove_if(bits.begin(), bits.end(), [&](const Bit& b) {
        const V3 d = x - b.at;
        const float l = Length(d);
        return room.Sees(b.at, d * (1 / l), l, true) < l;
    }), bits.end());
    if (bits.size() > kCells) {
        std::nth_element(bits.begin(), bits.begin() + kCells, bits.end(), [](const Bit& a, const Bit& b) { return a.weight > b.weight; });
        bits.resize(kCells);
    }
    const size_t n = bits.size();
    if (n < 40) return {0, 0, 0};

    /* The lights tried: over the horizon by 25 degrees and more, as suns and as lamps 3 and 8 m away (nearer if the room ends there) */
    struct Light { V3 to; float away; std::vector<float> gives; };
    std::vector<Light> lights;
    for (const float up : {27.0f, 40.0f, 54.0f, 68.0f, 90.0f})
        for (int k = 0; k < (up < 90 ? 12 : 1); ++k) {
            const float a = (float(k) + (up == 40.0f || up == 68.0f ? 0.5f : 0.0f)) * 0.5235988f, e = up * 0.0174533f;
            const V3 to = {std::cos(e) * std::cos(a), std::sin(e), std::cos(e) * std::sin(a)};
            const float free = room.Sees(x, to, 60.0f, false);
            float last = 0;
            for (const float away : {3.0f, 8.0f, 0.0f}) {
                const float at = away > 0 ? std::min(away, free - 0.2f) : 0.0f;
                if (away > 0 && (at < 1.0f || at == last)) continue;
                last = at;
                lights.push_back({to, at, {}});
            }
        }
    std::vector<float> open(n, 0.0f);
    for (Light& l : lights) {
        l.gives.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const Bit& b = bits[i];
            V3 to = l.to;
            float far = 60.0f, less = 1.0f;
            if (l.away > 0) {
                to = x + l.to * l.away - b.at;
                far = Length(to), to = to * (1 / std::max(far, 1e-3f));
                less = 1 / (1 + far * far / 16);
            }
            const float faces = Dot(to, b.n);
            const float got = faces > 0.02f && room.Sees(b.at, to, far, true) >= far ? faces * less : 0.0f;
            l.gives[i] = got;
            open[i] += l.away == 0 ? 0.0f : got;
        }
    }
    /* What needs no lamp to explain it: floors, walls and ceilings apart by themselves, corners darker.  Taken out of the paint and of what
       each light gives; how much of what is left the light explains is what it is worth */
    std::vector<std::vector<float>> plain(4, std::vector<float>(n));
    std::vector<float> paint(n);
    for (size_t i = 0; i < n; ++i) plain[0][i] = 1, plain[1][i] = bits[i].n.y, plain[2][i] = bits[i].n.y * bits[i].n.y, plain[3][i] = open[i], paint[i] = std::sqrt(std::max(bits[i].light, 0.0f));
    auto dot = [&](const std::vector<float>& a, const std::vector<float>& b) { double s = 0; for (size_t i = 0; i < n; ++i) s += double(a[i]) * b[i] * bits[i].weight; return s; };
    std::vector<std::vector<float>> base;
    auto rest = [&](std::vector<float>& v) {
        for (const auto& b : base) { const float d = float(dot(v, b)); for (size_t i = 0; i < n; ++i) v[i] -= d * b[i]; }
    };
    for (auto& p : plain) {
        const double had = dot(p, p);
        rest(p);
        const double l = dot(p, p);
        if (l < 1e-4 * had || !(l > 0)) continue;
        for (float& v : p) v *= float(1 / std::sqrt(l));
        base.push_back(p);
    }
    const double whole = dot(paint, paint);
    rest(paint);
    const double left = dot(paint, paint);
    if (!(left > 1e-5 * whole)) return {0, 0, 0};
    double sum = 0, best = 0;
    V3 mean = {0, 0, 0};
    const Light* first = nullptr;
    double total = 0, squares = 0;
    for (const Bit& b : bits) total += b.weight, squares += double(b.weight) * b.weight;
    const double count = std::min(total * total / squares / 5, 45.0);          // neighbours tell the same: a fifth of them counts
    for (Light& l : lights) {
        const double had = dot(l.gives, l.gives);
        rest(l.gives);
        const double own = dot(l.gives, l.gives), with = dot(l.gives, paint);
        double r = own > 0.02 * had && own > 0 && with > 0 ? with * with / (own * left) : 0;
        r = std::min(r, 0.95);
        const double w = std::pow(1 - r, -0.5 * count) * double(l.to.y);
        sum += w, mean = mean + l.to * float(w);
        if (r > best) best = r, first = &l;
    }
    mean = mean * float(1 / sum);
    if (Talks())
        std::fprintf(stderr, "[paint] at %.1f %.1f %.1f: %zu bits of %zu, best %.2f from %.2f %.2f %.2f at %.1f m; mean %.2f %.2f %.2f, across %.2f\n", x.x, x.y, x.z, n, room.cells.size(), best,
                     first ? first->to.x : 0, first ? first->to.y : 0, first ? first->to.z : 0, first ? first->away : 0, mean.x, mean.y, mean.z, std::hypot(mean.x, mean.z));
    return {mean.x, mean.y, mean.z};
}

/* What is asked and what is known; all under the lock */
struct Place {
    int state = 0;                      /* 0: nobody asked, 1: asked, 2: known */
    uint32_t made = 0;                  /* with the room as it was then */
    V3 by = {0, 0, 0};                  /* who asked first: the place is taken on their side of a wall, at their height */
    Told told = {0, 0, 0};
};
std::mutex& g_lock = *new std::mutex;           /* (the thread may still wait on them when the program ends) */
std::condition_variable& g_more = *new std::condition_variable;
std::deque<uint64_t>& g_asked = *new std::deque<uint64_t>;
std::unordered_map<uint64_t, Place>& g_places = *new std::unordered_map<uint64_t, Place>;
std::shared_ptr<Room>& g_room = *new std::shared_ptr<Room>;
uint32_t g_age;                                 /* counts the room's changes */
bool g_started;

uint64_t Key(int x, int y, int z) { return uint64_t(uint32_t(x) & 0xfffff) << 40 | uint64_t(uint32_t(y) & 0xfffff) << 20 | (uint32_t(z) & 0xfffff); }
/* (the middle one of the three, the height, only tells floors apart) */
float Metres(uint64_t key, int shift, float each) { return float(int32_t(uint32_t(key >> shift & 0xfffff) << 12) >> 12) * each; }

void Work() {
    Util::set_current_thread_name("paint");
    for (;;) {
        std::shared_ptr<Room> room;
        uint64_t key;
        uint32_t age;
        V3 by;
        {
            std::unique_lock<std::mutex> l(g_lock);
            g_more.wait(l, [] { return !g_asked.empty() && g_room; });
            key = g_asked.front(), g_asked.pop_front(), room = g_room, age = g_age, by = g_places[key].by;
        }
        const auto from = std::chrono::steady_clock::now();
        room->Prepare();
        const auto ready = std::chrono::steady_clock::now();
        const V3 to = V3{Metres(key, 40, kGrid), by.y, Metres(key, 0, kGrid)} - by;
        const float away = Length(to);
        const V3 at = away > 0.01f ? by + to * (std::clamp(room->Sees(by, to * (1 / away), away + 0.4f, false) - 0.4f, 0.0f, away) / away) : by;
        Told told = At(*room, at);
        if (!std::isfinite(told.x + told.y + told.z)) {
            if (Talks()) std::fprintf(stderr, "[paint] no number at %.2f %.2f %.2f\n", double(at.x), double(at.y), double(at.z));
            told = {0, 0, 0};
        }
        if (Talks()) {
            auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
            std::fprintf(stderr, "[paint] %zu triangles, ready in %.1f ms, asked in %.1f ms\n", room->tris.size(), ms(ready - from), ms(std::chrono::steady_clock::now() - ready));
        }
        std::lock_guard<std::mutex> l(g_lock);
        if (const auto it = g_places.find(key); it != g_places.end()) it->second.state = 2, it->second.made = age, it->second.told = told;
    }
}

/* What of the room has been seen; the picture's thread only */
struct Block { uint32_t address, bytes; uint64_t like; float world[16]; uint32_t first, n, flat, flats; int moves; };       /* like: a sum of its vertices */
std::map<uint32_t, Block> g_blocks;             /* by the mesh's number */
std::map<uint32_t, uint32_t> g_where;           /* the number of what lies at an address of the game's */
uint32_t g_map;                                 /* the game's number of the room + 1 */
/* What lies level, see-through floors too: what people stand on (Ground).  By squares of kSquare metres */
enum : uint8_t { kGone, kThrough, kWater, kSolid };
struct Flat { V3 a, b, c; uint8_t kind; };
std::vector<Flat> g_flats;
std::unordered_map<uint64_t, std::vector<uint32_t>> g_squares;
constexpr float kSquare = 2.0f;
uint64_t Square(int x, int z) { return uint64_t(uint32_t(x)) << 32 | uint32_t(z); }
std::vector<Tri> g_tris;
int g_still = -1;                       /* pictures since something new came; -1: the thread has all */
std::chrono::steady_clock::time_point g_last;   /* ... when it got that */

void Forget() {
    g_blocks.clear(), g_where.clear(), g_tris.clear(), g_flats.clear(), g_squares.clear(), g_still = -1;
    std::lock_guard<std::mutex> l(g_lock);
    g_room.reset(), g_places.clear(), g_asked.clear();
}

void Leave(const Block& k) {
    for (uint32_t t = k.first; t < k.first + k.n; ++t) g_tris[t].a = g_tris[t].b = g_tris[t].c = {0, -1e5f, 0};
    for (uint32_t t = k.flat; t < k.flat + k.flats; ++t) g_flats[t].kind = kGone;
}
uint64_t Like(const Mesh& m) {
    uint64_t h = m.index.size();
    for (const Vertex& v : m.v)
        for (int k = 0; k < 3; ++k) {
            uint32_t p, c;
            std::memcpy(&p, &v.p[k], 4), std::memcpy(&c, &v.c[k], 4);
            h = (h ^ (uint64_t(p) << 32 | c)) * 0x9e3779b97f4a7c15ull, h ^= h >> 29;
        }
    return h;
}
/* The block that was known at a new one's place in the game's memory.  The same size: it is that one, sent again as it was not drawn for a
   while, or changed (*id is its number).  Another size: what was there has been written over, and this is another room */
enum class Lay { kNew, kAgain, kOver };
Lay There(uint32_t address, uint32_t bytes, uint32_t* id) {
    auto at = g_where.lower_bound(address);
    if (at != g_where.end() && at->first == address && g_blocks[at->second].bytes == bytes) return *id = at->second, Lay::kAgain;
    if (at != g_where.end() && at->first < address + bytes) return Lay::kOver;
    if (at == g_where.begin()) return Lay::kNew;
    --at;
    return at->first + g_blocks[at->second].bytes > address ? Lay::kOver : Lay::kNew;
}

bool Named(const Mesh& m, std::initializer_list<const char*> names) {
    char low[0x51] = {};
    for (int k = 0; k < 2; ++k) {
        for (int c = 0; c < 0x50; ++c) low[c] = char(std::tolower(uint8_t((k ? m.Texture() : m.Name())[c])));
        for (const char* n : names) if (std::strstr(low, n)) return true;
    }
    return false;
}
void Lies(const Tri& t, uint8_t kind) {
    const V3 n = Cross(t.b - t.a, t.c - t.a);
    if (!(std::fabs(n.y) > 0.97f * Length(n))) return;
    const auto [x0, x1] = std::minmax({t.a.x, t.b.x, t.c.x});
    const auto [z0, z1] = std::minmax({t.a.z, t.b.z, t.c.z});
    const int fx = int(std::floor(x0 / kSquare)), lx = int(std::floor(x1 / kSquare)), fz = int(std::floor(z0 / kSquare)), lz = int(std::floor(z1 / kSquare));
    if (int64_t(lx - fx + 1) * (lz - fz + 1) > 20000) return;           // (a sea, a sky)
    for (int x = fx; x <= lx; ++x) for (int z = fz; z <= lz; ++z) g_squares[Square(x, z)].push_back(uint32_t(g_flats.size()));
    g_flats.push_back({t.a, t.b, t.c, kind});
}

}  // namespace

void See(const SceneState& s) {
    const Built& b = *s.built;
    const Frame& f = *s.frame;
    if (!f.parts.empty() && f.parts[0].p.spare != g_map) Forget(), g_map = f.parts[0].p.spare;
    bool over = false;
    uint32_t last = ~0u;
    bool fresh = false;
    for (uint32_t i = 0; i < b.draws.size(); ++i) {
        const Draw& d = b.draws[i];
        if (d.part == last || !d.screen || d.strip || uint8_t(d.cls) > uint8_t(Class::kSubtractive) || d.own || b.gpu[i].side[1] < 0) continue;
        last = d.part;
        const EgPart& p = f.parts[d.part].p;
        const float* const world = &b.quads[size_t(b.gpu[i].side[1]) * 4];
        const auto it = g_blocks.find(p.mesh);
        if (it != g_blocks.end()) {
            Block& k = it->second;
            if (k.moves > 2 || !std::memcmp(k.world, world, sizeof k.world)) continue;
            std::memcpy(k.world, world, sizeof k.world);
            if (++k.moves > 2) Leave(k), fresh = true;        // (a door, a lift)
            continue;
        }
        Program pr;
        const Mesh* const m = MeshOf(p.mesh);
        if (!m || !eg::Find(p.family, p.entry, &pr) || pr.group < 4 || m->layout != kStrip) continue;
        Block k = {m->head.address, m->head.bytes, Like(*m), {}, uint32_t(g_tris.size()), 0, uint32_t(g_flats.size()), 0, 0};
        std::memcpy(k.world, world, sizeof k.world);
        uint32_t was = 0;
        const Lay there = k.address ? There(k.address, k.bytes, &was) : Lay::kNew;
        if (there == Lay::kOver) {
            if (over) continue;                 // (once a picture)
            Forget(), over = fresh = true, last = ~0u, i = ~0u;
            continue;
        }
        if (there == Lay::kAgain) {
            const Block old = g_blocks[was];
            g_blocks.erase(was), g_where[k.address] = p.mesh;
            if (old.like == k.like && !std::memcmp(old.world, k.world, sizeof k.world)) { g_blocks.emplace(p.mesh, old); continue; }
            Leave(old), k.moves = old.moves + 1, fresh = true;
            if (k.moves > 2) { g_blocks.emplace(p.mesh, k); continue; }
        } else if (k.address) g_where[k.address] = p.mesh;
        std::vector<V3> at(m->v.size());
        for (size_t v = 0; v < at.size(); ++v) at[v] = Apply(world, m->v[v].p);
        const bool through = uint8_t(d.cls) > uint8_t(Class::kCutout);
        const uint8_t lies = through ? kThrough : Named(*m, {"mizu", "umi", "water", "sea", "hamon", "nami", "wave", "kawa"}) ? kWater : kSolid;
        for (size_t t = 0; t + 2 < m->index.size(); t += 3) {
            Tri tri = {at[m->index[t]], at[m->index[t + 1]], at[m->index[t + 2]], {}, !m->glows};
            const float size = std::fabs(tri.a.x) + std::fabs(tri.a.y) + std::fabs(tri.a.z) + std::fabs(tri.b.x) + std::fabs(tri.b.y) + std::fabs(tri.b.z) + std::fabs(tri.c.x) + std::fabs(tri.c.y) + std::fabs(tri.c.z);
            if (!(size < 3000.0f)) continue;
            for (int c = 0; c < 3; ++c) {
                const float* const l = m->v[m->index[t + size_t(c)]].c;
                tri.light[c] = (0.299f * l[0] + 0.587f * l[1] + 0.114f * l[2]) / 128.0f;
            }
            Lies(tri, lies);
            if (!through) g_tris.push_back(tri);
        }
        k.n = uint32_t(g_tris.size()) - k.first, k.flats = uint32_t(g_flats.size()) - k.flat;
        g_blocks.emplace(p.mesh, k);
        if (k.n) fresh = true;
    }
    if (fresh) g_still = 0;
    else if (g_still >= 0) ++g_still;
    const auto now = std::chrono::steady_clock::now();
    if (g_still < 3 || g_tris.size() < 50 || (g_age && now - g_last < std::chrono::seconds(1) && g_room)) return;      // (a tour of a large room brings more all the time)
    g_still = -1, g_last = now;
    auto room = std::make_shared<Room>();
    room->tris.reserve(g_tris.size());
    for (const Tri& t : g_tris) if (t.a.y > -5e4f) room->tris.push_back(t);
    std::lock_guard<std::mutex> l(g_lock);
    g_room = std::move(room), ++g_age;
    if (Talks()) std::fprintf(stderr, "[paint] the room: %zu blocks, %zu triangles\n", g_blocks.size(), g_room->tris.size());
}

namespace {

Told Found(float x, float y, float z) {
    std::lock_guard<std::mutex> l(g_lock);
    if (!g_room) return {0, 0, 0};
    if (!g_started) g_started = true, std::thread(Work).detach();
    const float u = x / kGrid, w = z / kGrid;
    const int cx = int(std::floor(u)), cz = int(std::floor(w)), cy = int(std::floor(y / kFloor + 0.5f));
    Told sum = {0, 0, 0};
    float had = 0;
    for (int k = 0; k < 4; ++k) {
        const int px = cx + (k & 1), pz = cz + (k >> 1);
        const float share = (k & 1 ? u - float(cx) : 1 - (u - float(cx))) * (k >> 1 ? w - float(cz) : 1 - (w - float(cz)));
        const uint64_t key = Key(px, cy, pz);
        Place& p = g_places[key];
        if (p.state != 1 && (p.state == 0 || p.made != g_age)) {
            if (p.state == 0) p.state = 1, p.by = {x, y, z};                     // (known with less of the room: that holds until it is known better)
            if (std::find(g_asked.begin(), g_asked.end(), key) == g_asked.end()) g_asked.push_back(key), g_more.notify_one();
        }
        if (p.state != 2) continue;
        sum = {sum.x + p.told.x * share, sum.y + p.told.y * share, sum.z + p.told.z * share}, had += share;
    }
    if (had < 0.05f) return {0, 0, 0};
    return {sum.x / had, sum.y / had, sum.z / had};
}

/*
 * Strips of light that are told by hand: rooms whose floor's one texture has the shadows drawn into it, slanted, where the finder (it reads the
 * vertices) does not see them.  All floors with a texture of their own were looked at: it is the bar of the Elsa alone, whose stools throw their
 * shadows away from the strip that shines from under the counter.
 */
struct Strip { uint32_t map; float x[4], z[4]; };       /* the room lies to the left of it as it goes */
constexpr Strip kStrips[] = {{102, {-2.15f, -2.15f, -2.35f, -4.4f}, {-3.0f, 0.9f, 1.25f, 3.5f}}};
Told ByHand(float x, float z, float* share) {
    *share = 0;
    for (const Strip& s : kStrips) {
        if (s.map + 1 != g_map) continue;
        float least = 1e30f, tx = 0, tz = 0, side = 0;
        for (int k = 0; k < 3; ++k) {
            const float ax = s.x[k], az = s.z[k], bx = s.x[k + 1] - ax, bz = s.z[k + 1] - az, long2 = bx * bx + bz * bz;
            const float t = std::clamp(((x - ax) * bx + (z - az) * bz) / long2, 0.0f, 1.0f), dx = ax + t * bx - x, dz = az + t * bz - z, d = std::hypot(dx, dz);
            const float to = (bz * (x - ax) - bx * (z - az)) / std::sqrt(long2);
            if (d < least) least = d, side = to, tx = bz, tz = -bx;           // (square to the strip, not to its nearest end)
        }
        if (side <= 0) return {0, 0, 0};
        const float l = std::hypot(tx, tz);
        *share = std::clamp((4.0f - least) / 1.6f, 0.0f, 1.0f);
        return {-tx / l * 0.6f, 0.8f, -tz / l * 0.6f};
    }
    return {0, 0, 0};
}

}  // namespace

bool Ground(float x, float y, float z, float* under, float* over) {
    *under = -1e30f, *over = 1e30f;
    const auto it = g_squares.find(Square(int(std::floor(x / kSquare)), int(std::floor(z / kSquare))));
    if (it == g_squares.end()) return false;
    for (const uint32_t i : it->second) {
        const Flat& t = g_flats[i];
        if (t.kind == kGone) continue;
        const float den = (t.b.z - t.c.z) * (t.a.x - t.c.x) + (t.c.x - t.b.x) * (t.a.z - t.c.z);
        if (!(std::fabs(den) > 1e-9f)) continue;
        const float u = ((t.b.z - t.c.z) * (x - t.c.x) + (t.c.x - t.b.x) * (z - t.c.z)) / den, v = ((t.c.z - t.a.z) * (x - t.c.x) + (t.a.x - t.c.x) * (z - t.c.z)) / den;
        if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f) continue;
        const float at = u * t.a.y + v * t.b.y + (1 - u - v) * t.c.y;
        if (at <= y + 0.015f) *under = std::max(*under, at);
        else if (t.kind == kSolid) *over = std::min(*over, at);
    }
    return true;
}

bool Moves(uint32_t mesh) { const auto it = g_blocks.find(mesh); return it != g_blocks.end() && it->second.moves > 2; }

Told Toward(float x, float y, float z) {
    float share;
    const Told told = ByHand(x, z, &share);
    if (share >= 1) return told;
    const Told found = Found(x, y, z);
    return {found.x + (told.x - found.x) * share, found.y + (told.y - found.y) * share, found.z + (told.z - found.z) * share};
}

}  // namespace eg::paint
