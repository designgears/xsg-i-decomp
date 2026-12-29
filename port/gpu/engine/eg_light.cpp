/*
 * Shadows of what moves (port/docs/spec/RENDER2_LIGHT.md L5).
 *
 * Each figure the script gave a shadow has a map of its own, seen along light 0 of its light set, as the game's own drop shadow falls
 * (act_3.c DrawDropShadow).  Three depths: the figure's upper surface, its lower one, and what of the room lies first under the upper one.
 * What is below that stays lit, so nothing falls through floors, benches or walls, and no ceiling can shadow a room.  Out of them come the
 * silhouette's layers by height (eg_layers.frag), whose mipmaps are the soft edges.
 */
#include "eg_light.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <vector>

#include "../menu/cfg.h"
#include "../stream_domain.h"
#include "../between.h"
#include "../gpu_prof.h"
#include "../ui/pointer.h"
#include "eg_paint.h"
#include "eg_post.h"
#include "eg_program.h"
#include "eg_room.h"
#include "eg_side.h"
#include "eg_taa.h"
#include "eg_warm.h"

namespace eg {
namespace {

const uint32_t kVert[] = {
#include "eg_light.vert.inc"
};
const uint32_t kLayersFrag[] = {
#include "eg_layers.frag.inc"
};
const uint32_t kShadowFrag[] = {
#include "eg_shadow.frag.inc"
};

constexpr uint32_t kImage = 2048, kMost = ShadowSet::kMost;
constexpr float kReach = 6.0f;          /* metres under a figure its shadow is still seen on */
constexpr uint32_t kLevels = 6;
/* Round it, by its height: the widest soft edge (eg_shadow.frag Taken) */
float Rim(float tall) { return 0.06f + 0.1f * tall; }

Vulkan::Device* g_dev;
Vulkan::Program *g_layers, *g_shadow;
int g_strength;                         /* renderer.shadows */
bool g_beams;                           /* renderer.light_beams: they read the room's paint too */
Vulkan::ImageHandle g_upper, g_lower, g_ground, g_layer, g_under;

struct V3 { float x, y, z; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 Normal(V3 a) { return a * (1.0f / std::sqrt(std::max(Dot(a, a), 1e-30f))); }
/* m by columns (Built::quads), or a joint by its rows as the VU has them: the same */
V3 Turn(const float* m, V3 p) { return V3{m[0], m[1], m[2]} * p.x + V3{m[4], m[5], m[6]} * p.y + V3{m[8], m[9], m[10]} * p.z; }
V3 Apply(const float* m, V3 p) { return Turn(m, p) + V3{m[12], m[13], m[14]}; }
float Grows(const float* m) { return std::sqrt(std::max({Dot({m[0], m[1], m[2]}, {m[0], m[1], m[2]}), Dot({m[4], m[5], m[6]}, {m[4], m[5], m[6]}), Dot({m[8], m[9], m[10]}, {m[8], m[9], m[10]})})); }

/* Where a mesh is, in its own space: a box and the ball round it for each bone, or one */
struct Ball { V3 at, half; float r; int bone; std::vector<V3> rim; };        /* rim: its outermost corners, 14 ways: where a sole ends */
const std::vector<Ball>& BallsOf(uint32_t id, const Mesh& m, int group) {
    static std::map<uint64_t, std::vector<Ball>> known;
    if (known.size() > 8192) known.clear();
    const auto [it, fresh] = known.try_emplace(uint64_t(id) << 3 | uint32_t(group));
    if (!fresh) return it->second;
    struct Box { V3 lo = {1e30f, 1e30f, 1e30f}, hi = {-1e30f, -1e30f, -1e30f}; };
    std::map<int, Box> boxes;
    auto add = [&](int bone, const Vertex& v) {
        Box& b = boxes[bone];
        b.lo = {std::min(b.lo.x, v.p[0]), std::min(b.lo.y, v.p[1]), std::min(b.lo.z, v.p[2])};
        b.hi = {std::max(b.hi.x, v.p[0]), std::max(b.hi.y, v.p[1]), std::max(b.hi.z, v.p[2])};
    };
    for (const Vertex& v : m.v) {
        if (group >= 4) { add(-1, v); continue; }
        for (int k = 0; k < (group == 0 ? 4 : group == 1 ? 1 : 2); ++k) {
            const uint32_t at = v.b[k] & 0x3ff;
            if (k && !(v.b[k] & 0xffff)) break;
            if (at >= 732 && at < 732 + 4 * 57) add(int(at - 732) / 4, v);
        }
    }
    for (const auto& [bone, b] : boxes) {
        const V3 half = (b.hi + b.lo * -1.0f) * 0.5f;
        it->second.push_back({(b.hi + b.lo) * 0.5f, half, std::sqrt(Dot(half, half)), bone, {}});
    }
    static const V3 ways[14] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {1, 1, 1}, {1, 1, -1}, {1, -1, 1}, {1, -1, -1}, {-1, 1, 1}, {-1, 1, -1}, {-1, -1, 1}, {-1, -1, -1}};
    for (Ball& ball : it->second) {
        float most[14];
        V3 rim[14];
        std::fill(most, most + 14, -1e30f);
        for (const Vertex& v : m.v) {
            if (group < 4 && int((v.b[0] & 0x3ff) - 732) / 4 != ball.bone) continue;
            const V3 p = {v.p[0], v.p[1], v.p[2]};
            for (int k = 0; k < 14; ++k) if (const float d = Dot(p, ways[k]); d > most[k]) most[k] = d, rim[k] = p;
        }
        for (int k = 0; k < 14; ++k) if (most[k] > -1e29f) ball.rim.push_back(rim[k]);
    }
    return it->second;
}

struct Caster {
    uint32_t key, slot;
    float dark;
    bool vehicle;
    float told;                         /* how bright the light is that its author slanted, 0: none */
    V3 to, right, up;                   /* toward the light, and the map's axes */
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};      /* along right, up, to */
    float span, mid[2];                 /* the map's size in metres and its middle */
    float low, range;                   /* its depth */
    float down;                         /* its poses are set down by this (Part::down) */
    float sole;                         /* how high its lowest corner is, not that of a box round it */
    float hangs;                        /* so far over a vehicle's floor the game stands it: 25 cm in the shuttle of the Durandal's dock */
    float root;                         /* where the game stands it: its model's own zero */
    V3 zero;                            /* that place in the world (root: its height) */
    V3 feet;                            /* the middle of what is near its soles, at their height (in the world, y up) */
    uint32_t x, y;                      /* its corner in the images */
    float view[16];
    void Add(V3 p) {
        const float at[3] = {Dot(right, p), Dot(up, p), Dot(to, p)};
        for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], at[k]), hi[k] = std::max(hi[k], at[k]);
    }
};
std::vector<Caster> g_casters;
std::vector<uint32_t> g_casts;          /* by Frame::parts: 1 + its caster, 0: none, ~0: a figure without a shadow; with kVehicle: takes the others', its own caster or 0 in it */
constexpr float kLarge = 3.5f;          /* metres from corner to corner: more than anything a figure holds */
constexpr float kCasts = 6.0f, kThick = 2.0f, kVast = 40.0f;     /* one that casts a shadow itself: longer than a door, not flat, no backdrop */
constexpr uint32_t kVehicle = 0x10000;
bool Vehicle(uint32_t whose) { return whose != ~0u && whose & kVehicle; }
constexpr uint32_t kStiff = 12;         /* joints at most: a creature has more */
uint32_t g_size;                        /* texels of a map */

bool Covers(const Draw& d) { return d.screen && d.strip == 0 && uint8_t(d.cls) <= uint8_t(Class::kCover); }
/* model -> world; null: not known */
const float* World(const Built& b, uint32_t i) { return b.gpu[i].side[1] >= 0 ? &b.quads[size_t(b.gpu[i].side[1]) * 4] : nullptr; }

/* Where a figure's light comes from, as its shadow falls.  First what the room round it is painted with, where that is clear
   (eg_paint.cpp): its shadow then falls as the room's own do.  Else its light set, when the author slanted it (cutscenes, some rooms): the
   light that is clearly the strongest, or light 0, which the game's own drop shadow goes by.  In most rooms the sets hold the same overhead
   light 0 with two fills from front and back, which say nothing; there the paint tells again, as far as it can. */
constexpr float kClear = 0.45f;                 /* so far across, the paint's word goes before the author's */
constexpr float kFlat = 1.6f;                   /* metres across for each of height at most: a lamp near the ground would throw a shadow of nine metres */
V3 Lean(V3 l) {
    const float across = std::sqrt(l.x * l.x + l.z * l.z), most = std::max(l.y, 0.0f) * kFlat;
    if (across > most) { const float up = across / kFlat; return Normal({l.x, up, l.z}); }
    return Normal(l);
}
V3 LightOf(const EgPart& p, const float* world, bool cutscene, float* told) {
    const float (*const q)[4] = p.q - EG_CONST_QW0;
    V3 to[3];
    float bright[3];
    for (int k = 0; k < 3; ++k) {
        const V3 l = {q[973][k], q[974][k], q[975][k]};
        bright[k] = std::sqrt(Dot(l, l)) * (0.299f * q[977 + k][0] + 0.587f * q[977 + k][1] + 0.114f * q[977 + k][2]);
        to[k] = Normal(Turn(world, l));
        if (!std::isfinite(to[k].x + to[k].y + to[k].z + bright[k])) to[k] = {0, 1, 0}, bright[k] = 0;
    }
    int key = 0;
    const bool fills = Dot(to[1], to[2]) < -0.9f && std::fabs(bright[1] - bright[2]) < 0.1f * (bright[1] + bright[2]);
    if (cutscene && !fills)
        for (int k = 1; k < 3; ++k) if (bright[k] > 1.4f * bright[key] && to[k].y > 0.05f) key = k;
    *told = std::hypot(to[key].x, to[key].z) > 0.2f && to[key].y > -0.2f && bright[key] > 0.01f ? bright[key] : 0.0f;
    return *told > 0 ? Lean(to[key]) : V3{0, 1, 0};
}
/* The author's for one among others: each actor of a scene has a set of its own, but the shadows of people who stand together fall one way.
   Of the directions told round it, the one that most of them come near to; false: most round it were told none, so the paint has the word */
bool Together(const std::vector<Caster>& all, const Caster& c, V3* to) {
    float most = 0;
    int near = 0, told = 0;
    for (const Caster& a : all) {
        const V3 off = a.feet + c.feet * -1.0f;
        if (a.vehicle || Dot(off, off) > 100.0f) continue;
        ++near;
        if (!(a.told > 0)) continue;
        ++told;
        float sum = 0;
        for (const Caster& b : all) {
            const V3 far = b.feet + c.feet * -1.0f;
            if (b.told > 0 && Dot(far, far) <= 100.0f) sum += b.told * std::max(Dot(a.to, b.to) - 0.5f, 0.0f);
        }
        if (sum > most * 1.001f) most = sum, *to = a.to;
    }
    return told > 0 && told * 2 >= near;
}
struct Hull { std::vector<uint32_t> parts; V3 lo, hi; std::vector<V3> tris; };     /* tris: three corners each, once somebody is inside */
/* The direction for one with its feet there.  It turns slowly, as the figure walks from one lamp's light into another's.  For one who stays
   where they are it stays: the finder knows what of the room the camera has shown, and as the player turns that it learns more; the shadow
   under somebody who stands still would turn with the camera */
const Hull* Over(const SceneState& s, V3 feet);
bool Free(const Hull& h, V3 o, V3 d);
V3 Falls(uint32_t key, V3 feet, bool told, V3 author, const Hull* hull) {
    struct Had { V3 to, want, at; double when; uint32_t room; bool known, kept; };      // kept: want holds as long as the feet are near `at`
    static std::map<uint32_t, Had> had;
    static const auto start = std::chrono::steady_clock::now();
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (had.size() > 512) had.clear();
    const paint::Told t = paint::Toward(feet.x, feet.y + 1.0f, feet.z);
    const float sure = std::hypot(t.x, t.z);
    /* the mean of lights that agree goes far across; of lights that do not, it is short.  A shadow that is to be seen as one has to leave the
       feet: from a third across on it is as long as the figure is tall, below that shorter; where every side gives the same it still leans a
       little, one way everywhere, or nothing of it would be seen but a dark spot under the soles */
    const float lean = std::min(sure / 0.3f, 1.0f), little = std::max(0.4f - lean, 0.0f), u = sure > 1e-4f ? lean / sure : 0.0f;
    V3 want = told && sure < kClear ? author : Normal({1.05f * (t.x * u + little * 0.8f), 1.0f, 1.05f * (t.z * u - little * 0.6f)});
    /* under a roof (or a step from it, in the door) that the light does not come through: from the other side, where the door then is, or
       else from the cabin's ceiling */
    const V3 chest = feet + V3{0, 1.2f, 0}, in = chest + Normal({want.x, 0, want.z}) * 0.7f;
    if (hull && !Free(*hull, chest, want) && (!Free(*hull, chest, {0, 1, 0}) || !Free(*hull, in, {0, 1, 0}))) {
        const V3 back = {-want.x, want.y, -want.z};
        want = Free(*hull, chest, back) ? back : Normal({0.33f, 1.0f, -0.25f});
    }
    const bool known = told || t.y > 0;
    const auto [it, made] = had.try_emplace(key);
    Had& h = it->second;
    const bool fresh = made || h.room != paint::Rooms();
    if (fresh) h = {want, want, feet, now, paint::Rooms(), known, false};
    const double gone = now - h.when;
    const V3 off = feet + h.at * -1.0f;
    if (h.kept && !told && !hull && Dot(off, off) < 0.3f * 0.3f) want = h.want;
    else h.kept = !told && !hull && t.whole, h.want = want, h.at = feet;
    h.to = fresh || gone > 0.5 || (known && !h.known) ? want : Normal(h.to + (want + h.to * -1.0f) * float(1 - std::exp(-gone * 4)));
    h.when = now, h.known = known;
    return h.to;
}

/* How dark: the scripts give 16 of 128 to nearly everybody and 80 to a few, for a flat mark on the floor; fading ones go below that */
float DarkOf(uint32_t alpha) {
    const float a = float(alpha);
    return (0.68f + 0.1f * std::clamp((a - 16.0f) / 64.0f, 0.0f, 1.0f)) * std::min(a / 16.0f, 1.0f) * float(std::min(g_strength, 100)) * 0.01f;
}

/* The corners of a part's boxes, in the world, as its joints stand */
template <class F> void Corners(const Frame& f, uint32_t part, const Mesh& m, int group, const float* world, F&& point, float* sole = nullptr) {
    const EgPart& p = f.parts[part].p;
    const float* const joints = f.joints.data() + size_t(f.parts[part].joint_at) * 16;
    for (const Ball& ball : BallsOf(p.mesh, m, group)) {
        const float* const j = ball.bone >= 0 ? joints + ball.bone * 16 : nullptr;
        if (j && uint32_t(ball.bone) >= p.joints) continue;
        for (int k = 0; k < 8; ++k) {
            V3 at = ball.at + V3{k & 1 ? ball.half.x : -ball.half.x, k & 2 ? ball.half.y : -ball.half.y, k & 4 ? ball.half.z : -ball.half.z};
            at = Apply(world, j ? Apply(j, at) : at);
            if (std::isfinite(at.x + at.y + at.z) && Dot(at, at) < 1e10f) point(at);     // (bones the game hides lie far out)
        }
        if (sole)
            for (const V3& p : ball.rim)
                if (const V3 at = Apply(world, j ? Apply(j, p) : p); std::isfinite(at.x + at.y + at.z) && Dot(at, at) < 1e10f) *sole = std::min(*sole, at.y);
    }
}

/* Shuttles, lifts, large doors are models with a few joints, made as the figures are, but people stand on them and beside them: they take
   shadows and count as ground, as the room does.  What a figure holds is small, a creature has many joints. */
std::vector<Hull> g_hulls;
struct Thing { uint64_t slot; uint32_t joints; std::vector<uint32_t> parts; std::vector<V3> at; V3 lo, hi; };
struct Lift { uint64_t slot; V3 lo, hi; };          /* what moves and may be stood on: a box */
float Off(V3 at);
const float* WorldOf(const Built& b, uint32_t part) {
    for (uint32_t i = 0; i < b.draws.size(); ++i) if (b.draws[i].part == part) if (const float* const world = World(b, i)) return world;
    return nullptr;
}
/* Whether a measure is past its limit; one that has been once stays so down to 0.85 of it, or a thing that turns would flicker */
bool Past(uint64_t slot, int which, float is, float limit) {
    static std::map<std::pair<uint64_t, int>, bool> was;
    if (was.size() > 1024) was.clear();
    bool& w = was[{slot, which}];
    return w = is > (w ? 0.85f * limit : limit);
}
Caster& Cast(const Thing& t, std::vector<std::vector<V3>>& points, bool vehicle) {
    Caster c = {};
    for (int k = 0; k < 3; ++k) c.lo[k] = 1e30f, c.hi[k] = -1e30f;
    c.key = uint32_t(t.slot ^ t.slot >> 32), c.dark = DarkOf(16), c.to = {0, 1, 0}, c.vehicle = vehicle;
    g_casters.push_back(c);
    if (points.size() < g_casters.size()) points.resize(g_casters.size());
    points[g_casters.size() - 1] = t.at;
    for (const uint32_t part : t.parts) g_casts[part] = uint32_t(g_casters.size()) | (vehicle ? kVehicle : 0);
    return g_casters.back();
}
/* Its soles are where the game stands it, or it runs: its model's own zero is the ground */
bool Stands(float sole, float root) { return sole - root > -0.15f && sole - root < 0.35f; }
void Things(const SceneState& s, std::vector<Thing>& things, std::vector<std::vector<V3>>& points) {
    const Frame& f = *s.frame;
    g_hulls.clear();
    for (Thing& t : things) {
        t.lo = {1e30f, 1e30f, 1e30f}, t.hi = {-1e30f, -1e30f, -1e30f};
        for (const V3& at : t.at) t.lo = {std::min(t.lo.x, at.x), std::min(t.lo.y, at.y), std::min(t.lo.z, at.z)}, t.hi = {std::max(t.hi.x, at.x), std::max(t.hi.y, at.y), std::max(t.hi.z, at.z)};
    }
    /* people the script has given no shadow (they stand behind a counter, or were forgotten): as all the others */
    if (!f.cutscene)
        for (const Thing& t : things) {
            if (t.at.empty() || t.joints <= kStiff || g_casters.size() >= kMost) continue;
            const float tall = t.hi.y - t.lo.y;
            if (tall < 0.6f || tall > 6) continue;
            const float* const world = WorldOf(*s.built, t.parts[0]);
            if (!world) continue;
            const Part& p = f.parts[t.parts[0]];
            Caster& c = Cast(t, points, false);
            c.slot = p.p.slot, c.down = p.down, c.root = world[13], c.zero = {world[12], world[13], world[14]}, c.sole = 1e30f, c.to = LightOf(p.p, world, false, &c.told);
            for (const uint32_t part : t.parts)
                if (const Mesh* const m = MeshOf(f.parts[part].p.mesh)) Corners(f, part, *m, 0, world, [](V3) {}, &c.sole);
        }
    for (const Thing& t : things) {
        if (t.at.empty() || t.joints > kStiff) continue;
        const V3 size = t.hi + t.lo * -1.0f;
        /* corner to corner, however it is turned */
        V3 mid = {0, 0, 0};
        for (const V3& at : t.at) mid = mid + at * (1 / float(t.at.size()));
        float far = 0;
        for (const V3& at : t.at) { const V3 off = at + mid * -1.0f; far = std::max(far, Dot(off, off)); }
        const float across = 2 * std::sqrt(far);
        if (!Past(t.slot, 0, across, kLarge)) {
            /* a crate, a barrel, a robot of stiff pieces: what stands on the floor by itself.  Not what somebody holds, nor a door's leaf */
            if (f.cutscene || g_casters.size() >= 16 || across < 0.6f || std::min(size.x, size.z) < 0.3f) continue;
            const float down = f.parts[t.parts[0]].down;            // (so far it is set down now)
            const V3 foot = {(t.lo.x + t.hi.x) * 0.5f, t.lo.y + down, (t.lo.z + t.hi.z) * 0.5f};
            const float* const world = WorldOf(*s.built, t.parts[0]);
            float under, over;
            if (!world || !paint::Ground(foot.x, foot.y, foot.z, &under, &over)) continue;
            const float root = world[13];
            if (!Past(t.slot, 1, 0.12f - std::min(foot.y - under, over - foot.y), 0.02f) && !(Stands(foot.y, root) && Off({foot.x, root, foot.z}) != 0)) continue;
            bool held = false;
            for (size_t k = 0; k < g_casters.size() && !held; ++k) {
                if (g_casters[k].vehicle) continue;
                for (const V3& at : points[k]) if (at.x > t.lo.x - 0.05f && at.x < t.hi.x + 0.05f && at.y > t.lo.y && at.y < t.hi.y && at.z > t.lo.z - 0.05f && at.z < t.hi.z + 0.05f) { held = true; break; }
            }
            if (held) continue;
            Caster& c = Cast(t, points, true);
            c.slot = uint32_t(t.slot), c.down = down, c.root = root, c.zero = {world[12], world[13], world[14]}, c.sole = t.lo.y;
            continue;
        }
        if (Past(t.slot, 2, across, kCasts) && across < kVast && Past(t.slot, 3, std::min({size.x, size.y, size.z}), kThick) && g_casters.size() < kMost) Cast(t, points, true);
        else for (const uint32_t part : t.parts) g_casts[part] = kVehicle;
        g_hulls.push_back({t.parts, t.lo, t.hi, {}});
    }
}

/* The hull over somebody who stands in a vehicle, null: none, as on a platform.  The room's light is found without it (eg_paint.cpp) */
const Hull* Over(const SceneState& s, V3 feet) {
    for (Hull& h : g_hulls) {
        if (feet.x < h.lo.x || feet.x > h.hi.x || feet.z < h.lo.z || feet.z > h.hi.z || feet.y < h.lo.y - 0.2f || feet.y + 1.8f > h.hi.y) continue;
        if (h.tris.empty())
            for (const uint32_t part : h.parts) {
                const EgPart& p = s.frame->parts[part].p;
                const Mesh* const m = MeshOf(p.mesh);
                const float* const joints = s.frame->joints.data() + size_t(s.frame->parts[part].joint_at) * 16;
                Program pr;
                if (!m || !eg::Find(p.family, p.entry, &pr)) continue;
                const float* world = nullptr;
                for (uint32_t i = 0; i < s.built->draws.size() && !world; ++i) if (s.built->draws[i].part == part) world = World(*s.built, i);
                if (!world) continue;
                std::vector<V3> at(m->v.size());
                for (size_t v = 0; v < at.size(); ++v) {
                    const V3 own = {m->v[v].p[0], m->v[v].p[1], m->v[v].p[2]};
                    const uint32_t bone = ((m->v[v].b[0] & 0x3ff) - 732) / 4;           // (its first: such models hang each corner on one)
                    at[v] = Apply(world, pr.layout == kSkin && bone < p.joints ? Apply(joints + bone * 16, own) : own);
                }
                for (size_t t = 0; t + 2 < m->index.size(); t += 3) for (size_t c = 0; c < 3; ++c) h.tris.push_back(at[m->index[t + c]]);
            }
        return &h;
    }
    return nullptr;
}
bool Free(const Hull& h, V3 o, V3 d) {
    for (size_t t = 0; t < h.tris.size(); t += 3) {
        const V3 e = h.tris[t + 1] + h.tris[t] * -1.0f, f = h.tris[t + 2] + h.tris[t] * -1.0f, p = Cross(d, f);
        const float det = Dot(e, p);
        if (!(std::fabs(det) > 1e-9f)) continue;
        const V3 s = o + h.tris[t] * -1.0f;
        const float u = Dot(s, p) / det;
        if (!(u >= 0 && u <= 1)) continue;
        const V3 q = Cross(s, e);
        const float v = Dot(d, q) / det;
        if (v >= 0 && u + v <= 1 && Dot(f, q) / det > 0.01f) return false;
    }
    return true;
}

/* How far under a place the hull's floor is, 0: on it, or none within half a metre */
float Hangs(const Hull& h, V3 at) {
    float floor = -1e30f;
    for (size_t t = 0; t < h.tris.size(); t += 3) {
        const V3 &a = h.tris[t], &b = h.tris[t + 1], &c = h.tris[t + 2];
        const float den = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
        if (!(std::fabs(den) > 1e-9f)) continue;
        const float u = ((b.z - c.z) * (at.x - c.x) + (c.x - b.x) * (at.z - c.z)) / den, v = ((c.z - a.z) * (at.x - c.x) + (a.x - c.x) * (at.z - c.z)) / den;
        if (u < 0 || v < 0 || u + v > 1) continue;
        const float y = u * a.y + v * b.y + (1 - u - v) * c.y;
        if (y < at.y + 0.03f) floor = std::max(floor, y);
    }
    const float gap = at.y - floor;
    return gap > 0.02f && gap < 0.5f ? gap : 0.0f;
}

/* So far over the room's drawn floor the game stands somebody (below 0: under it), 0: on it, or it is not level round them.  The ground people walk
   on is a mesh of its own that nobody sees; in some rooms it lies 4 to 20 cm over the floor that is drawn */
float Off(V3 at) {
    constexpr float kRing = 0.3f, kSame = 0.02f, kLift = 0.13f, kSink = 0.26f, kSure = 0.16f;
    float under, over;
    if (!paint::Ground(at.x, at.y, at.z, &under, &over)) return 0;
    const float up = over - at.y, gap = at.y - under;
    const bool lift = up <= kLift;
    if (!lift && !(gap > 0.02f && gap <= kSink)) return 0;
    int same = 0, other = 0;
    for (int k = 0; k < 6; ++k) {
        const float a = float(k) * 1.0471976f;
        float u, o;
        if (!paint::Ground(at.x + kRing * std::cos(a), at.y, at.z + kRing * std::sin(a), &u, &o) || (at.y - u > 0.5f && o - at.y > 0.5f)) continue;     // (behind a wall)
        ++(std::fabs(lift ? o - over : u - under) < kSame && (lift || o - at.y > kLift) ? same : other);
    }
    if (same < 3 || other > (!lift && gap > kSure ? 0 : 1)) return 0;
    return lift ? -up : gap;
}

/* People the game stands over the floor that is drawn, the room's or a vehicle's, are set down on it, by their slot: so far they are now.  Outside
   cutscenes only: there somebody may sit.  Only where the floor is level round them, not on a ramp's steps */
struct Set { float by = 0; double when = -1; V3 at = {}; float want = 0; uint32_t room = 0; };       /* want: what was found at `at`, 0: nothing */
Set g_set[256];
double Seconds() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}
void SetDown(const Hull* hull, const Caster& c, const std::vector<Lift>& lifts, bool cutscene) {
    if (!c.slot || c.slot > 255) return;
    const double now = Seconds();
    const V3 feet = c.feet;
    const float sole = c.sole + c.down;             // without what it is set down by already
    Set& s = g_set[c.slot];
    float want = 0;
    if (hull && !cutscene) {
        want = Hangs(*hull, {feet.x, sole, feet.z});
        int level = 0;
        for (const V3& to : {V3{0.25f, 0, 0}, V3{-0.25f, 0, 0}, V3{0, 0, 0.25f}, V3{0, 0, -0.25f}}) level += std::fabs(Hangs(*hull, {feet.x + to.x, sole, feet.z + to.z}) - want) < 0.1f;
        if (level < 3) want = 0;
    } else if (!cutscene && Stands(sole, c.root)) {
        want = Off({feet.x, c.root, feet.z});
        for (const auto& [slot, lo, hi] : lifts)    // (on a lift, a box: that is not the room's floor)
            if (slot != c.slot && feet.x > lo.x && feet.x < hi.x && feet.z > lo.z && feet.z < hi.z && lo.y < c.root + 0.02f && hi.y > c.root - 0.06f) want = 0;
    }
    /* found once, it holds until the game moves them: one who sits and taps a foot over the edge of a step went up and down with it */
    if (const V3 off = c.zero + s.at * -1.0f; s.want != 0 && !hull && !cutscene && s.room == paint::Rooms() && Dot(off, off) < 0.02f * 0.02f) want = s.want;
    else s.want = hull || cutscene ? 0.0f : want, s.at = c.zero, s.room = paint::Rooms();
    s.by = s.when < 0 || now - s.when > 0.5 ? want : s.by + (want - s.by) * float(1 - std::exp(-(now - s.when) * 12));
    if (want == 0 && std::fabs(s.by) < 0.001f) s.by = 0;
    s.when = now;
}

/* Where it stands: the middle of what is near its soles */
void Feet(Caster& c, const std::vector<V3>& at) {
    c.feet = {0.0f, 1e30f, 0.0f};     // (none: far over everything)
    if (at.empty()) return;
    float low = 1e30f, high = -1e30f;
    for (const V3& p : at) low = std::min(low, p.y), high = std::max(high, p.y);
    const float near = low + std::min(0.35f, 0.25f * (high - low));
    float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
    for (const V3& p : at)
        if (p.y <= near) lo[0] = std::min(lo[0], p.x), hi[0] = std::max(hi[0], p.x), lo[1] = std::min(lo[1], p.z), hi[1] = std::max(hi[1], p.z);
    c.feet = {(lo[0] + hi[0]) * 0.5f, low, (lo[1] + hi[1]) * 0.5f};
}

void FindCasters(const SceneState& s) {
    const Built& b = *s.built;
    const Frame& f = *s.frame;
    static std::vector<std::vector<V3>> points;         // of each caster, in the world
    g_casters.clear();
    g_casts.assign(f.parts.size(), 0);
    std::vector<Thing> things;
    std::vector<Lift> lifts;                            // what of the room moves
    std::map<uint64_t, uint32_t> by;
    uint32_t last = ~0u;
    for (uint32_t i = 0; i < b.draws.size(); ++i) {
        const Draw& d = b.draws[i];
        if (!Covers(d) || d.part == last) continue;
        last = d.part;
        const EgPart& p = f.parts[d.part].p;
        const uint32_t kind = p.kind >> 16 & 0xff, alpha = p.kind >> 24;
        const float* const world = World(b, i);
        const Mesh* const m = MeshOf(p.mesh);
        Program pr;
        if (!world || !m || !eg::Find(p.family, p.entry, &pr)) continue;
        uint32_t mirror;
        std::memcpy(&mirror, &p.q[1017 - EG_CONST_QW0][2], 4);
        if (!kind || !alpha) {
            if (pr.layout == kSkin) g_casts[d.part] = ~0u;
            if (pr.group >= 4 && paint::Moves(p.mesh)) {
                V3 lo = {1e30f, 1e30f, 1e30f}, hi = {-1e30f, -1e30f, -1e30f};
                Corners(f, d.part, *m, pr.group, world, [&](V3 at) { lo = {std::min(lo.x, at.x), std::min(lo.y, at.y), std::min(lo.z, at.z)}, hi = {std::max(hi.x, at.x), std::max(hi.y, at.y), std::max(hi.z, at.z)}; });
                lifts.push_back({0, lo, hi});
            }
            if (pr.group >= 4 || !p.slot || (mirror & 0xffff)) continue;
            auto t = std::find_if(things.begin(), things.end(), [&](const Thing& o) { return o.slot == p.slot; });
            if (t == things.end()) t = things.insert(t, {p.slot, 0, {}, {}, {}, {}});
            t->joints = std::max(t->joints, uint32_t(p.joints)), t->parts.push_back(d.part);
            Corners(f, d.part, *m, pr.group, world, [&](V3 at) { t->at.push_back(at); });
            continue;
        }
        if (pr.group < 4 && (mirror & 0xffff)) { g_casts[d.part] = ~0u; continue; }         // its picture in a polished floor
        uint64_t key = p.slot;
        if (!key) for (int k = 0; k < 16; ++k) { uint32_t v; std::memcpy(&v, &p.place[k / 4][k % 4], 4); key = (key ^ v) * 0x9e3779b97f4a7c15ull | 1ull << 63; }
        const auto [it, fresh] = by.try_emplace(key, uint32_t(g_casters.size()));
        if (fresh) {
            Caster c = {};
            for (int k = 0; k < 3; ++k) c.lo[k] = 1e30f, c.hi[k] = -1e30f;
            c.key = uint32_t(key ^ key >> 32), c.slot = p.slot, c.down = f.parts[d.part].down, c.sole = 1e30f, c.root = world[13], c.zero = {world[12], world[13], world[14]}, c.dark = DarkOf(alpha), c.to = LightOf(p, world, f.cutscene != 0, &c.told);
            g_casters.push_back(c);
            if (points.size() < g_casters.size()) points.resize(g_casters.size());
            points[g_casters.size() - 1].clear();
        }
        g_casts[d.part] = 1 + it->second;
        Corners(f, d.part, *m, pr.group, world, [&](V3 at) { points[it->second].push_back(at); }, &g_casters[it->second].sole);
    }
    /* the largest on the screen would go first; there have never been more than this many */
    for (uint32_t& v : g_casts) if (v != ~0u && v > kMost) v = ~0u;
    if (g_casters.size() > kMost) g_casters.resize(kMost);
    Things(s, things, points);
    for (const Thing& t : things) if (!t.at.empty() && t.joints <= kStiff) lifts.push_back({t.slot, t.lo, t.hi});
    for (size_t i = 0; i < g_casters.size(); ++i) {
        Feet(g_casters[i], points[i]);
        if (points[i].empty()) g_casters[i].told = 0;
    }
    std::vector<V3> falls(g_casters.size());
    for (size_t i = 0; i < g_casters.size(); ++i) {
        V3 author = g_casters[i].to;
        const bool told = Together(g_casters, g_casters[i], &author);
        const Hull* const hull = g_casters[i].vehicle ? nullptr : Over(s, g_casters[i].feet);
        if (g_casters[i].slot) SetDown(hull, g_casters[i], lifts, f.cutscene != 0);
        g_casters[i].hangs = hull ? Hangs(*hull, {g_casters[i].feet.x, g_casters[i].sole, g_casters[i].feet.z}) : 0.0f;
        falls[i] = points[i].empty() ? V3{0, 1, 0} : Falls(g_casters[i].key, g_casters[i].feet, told, author, hull);
    }
    for (size_t i = 0; i < g_casters.size(); ++i) {
        Caster& c = g_casters[i];
        c.to = falls[i];
        c.right = Normal(Cross(c.to, {0, 0, 1})), c.up = Cross(c.right, c.to);
        for (const V3& at : points[i]) c.Add(at);
    }
    // whom it saw and casts nothing for keeps the game's mark (eg_marks.cpp): the see-through, those past the most
    uint32_t marks[8] = {};
    for (const Draw& d : b.draws)
        if (const uint32_t slot = d.screen && d.part < f.parts.size() ? f.parts[d.part].p.slot : 0; slot && slot < 256) marks[slot >> 5] |= 1u << (slot & 31);
    for (const auto& [key, at] : by)
        if (key < 256 && at < kMost) marks[key >> 5] &= ~(1u << (key & 31));
    xsgui::PointerSetMarks(marks);
}

/* Their maps: a size that changes by steps, on whole texels, or the edges would swim */
void Fit() {
    static std::map<uint32_t, float> spans;
    if (spans.size() > 1024) spans.clear();
    const uint32_t a_row = g_casters.size() <= 16 ? 4 : 8;
    g_size = kImage / a_row;
    for (size_t i = 0; i < g_casters.size(); ++i) {
        Caster& c = g_casters[i];
        const float need = std::max({c.hi[0] - c.lo[0], c.hi[1] - c.lo[1], 0.1f}) + 2 * Rim(c.hi[2] - c.lo[2]);
        float& span = spans[c.key];
        if (!(span >= need && span <= need * 1.7f)) span = std::exp2(std::ceil(std::log2(need * 1.1f) * 3) / 3);
        c.span = span;
        const float texel = span / float(g_size);
        for (int k = 0; k < 2; ++k) c.mid[k] = std::round((c.lo[k] + c.hi[k]) * 0.5f / texel) * texel;
        c.low = c.lo[2] - kReach, c.range = c.hi[2] + 0.05f - c.low;
        c.x = uint32_t(i) % a_row * g_size, c.y = uint32_t(i) / a_row * g_size;
        const V3 axis[3] = {c.right * (2 / span), c.up * (2 / span), c.to * (1 / c.range)};
        const float off[3] = {-c.mid[0] * 2 / span, -c.mid[1] * 2 / span, -c.low / c.range};
        const float view[16] = {axis[0].x, axis[1].x, axis[2].x, 0, axis[0].y, axis[1].y, axis[2].y, 0, axis[0].z, axis[1].z, axis[2].z, 0, off[0], off[1], off[2], 1};
        std::memcpy(c.view, view, sizeof view);
    }
}

/* What of the room can lie under a figure */
bool Under(const Caster& c, const SceneState& s, uint32_t i) {
    const EgPart& p = s.frame->parts[s.built->draws[i].part].p;
    const Mesh* const m = MeshOf(p.mesh);
    const float* const world = World(*s.built, i);
    Program pr;
    if (!m || !world || !eg::Find(p.family, p.entry, &pr) || (pr.group < 4 && !g_casts[s.built->draws[i].part])) return false;
    const float* const joints = s.frame->joints.data() + size_t(s.frame->parts[s.built->draws[i].part].joint_at) * 16;
    for (const Ball& ball : BallsOf(p.mesh, *m, pr.group)) {
        if (ball.bone >= 0 && uint32_t(ball.bone) >= p.joints) continue;
        const V3 at = Apply(world, ball.bone >= 0 ? Apply(joints + ball.bone * 16, ball.at) : ball.at);
        const float r = ball.r * Grows(world), h = Dot(c.to, at);
        if (std::fabs(Dot(c.right, at) - c.mid[0]) < c.span / 2 + r && std::fabs(Dot(c.up, at) - c.mid[1]) < c.span / 2 + r && h + r > c.low && h - r < c.low + c.range) return true;
    }
    return false;
}

void Maps(Vulkan::CommandBuffer& cmd, const SceneState& s, const Vulkan::ImageHandle& into, float empty, VkCompareOp nearer, bool room) {
    Vulkan::RenderPassInfo rp;
    rp.depth_stencil = &into->get_view();
    rp.op_flags = Vulkan::RENDER_PASS_OP_CLEAR_DEPTH_STENCIL_BIT | Vulkan::RENDER_PASS_OP_STORE_DEPTH_STENCIL_BIT;
    rp.clear_depth_stencil = {empty, 0};
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    cmd.begin_render_pass(rp);
    cmd.set_opaque_state();
    cmd.set_depth_test(true, true);
    cmd.set_depth_compare(nearer);
    for (uint32_t k = 0; k < g_casters.size(); ++k) {
        const Caster& c = g_casters[k];
        cmd.set_viewport({float(c.x), float(c.y), float(g_size), float(g_size), 0.0f, 1.0f});
        cmd.set_scissor({{int32_t(c.x), int32_t(c.y)}, {g_size, g_size}});
        DrawParts(cmd, s, c.view, [&](uint32_t i) {
            const uint32_t whose = g_casts[s.built->draws[i].part];
            const bool own = whose != ~0u && (whose & ~kVehicle) == k + 1;
            return room ? !own && (whose == 0 || Vehicle(whose)) && Under(c, s, i) : own;
        }, room ? &g_upper->get_view() : nullptr, room ? Against::kLess : Against::kNothing);
    }
    cmd.end_render_pass();
}

/* [debug] gpu_prof: what the passes take on the card, the mean of 100 pictures */
struct Timed { Vulkan::QueryPoolHandle at[4]; };
Timed g_timed;
std::deque<Timed> g_waiting;
void Stamp(Vulkan::CommandBuffer& cmd, int k) {
    if (!xsgprof::g_on || !g_dev->get_gpu_properties().limits.timestampComputeAndGraphics) return;     // (a card without timestamps gives none)
    g_timed.at[k] = cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
    if (k < 3) return;
    static double maps, over;
    static uint32_t n;
    g_waiting.push_back(std::move(g_timed));
    const double tick = double(g_dev->get_gpu_properties().limits.timestampPeriod) * 1e-6;
    while (!g_waiting.empty() && g_waiting.front().at[3]->is_signalled()) {
        const Timed& t = g_waiting.front();
        auto ms = [&](int from) { return double(t.at[from + 1]->get_timestamp_ticks() - t.at[from]->get_timestamp_ticks()) * tick; };
        maps += ms(0), over += ms(2);
        g_waiting.pop_front();
        if (++n % 100) continue;
        std::fprintf(stderr, "[engine] light: %zu figures, maps %.3f ms, laid over %.3f ms\n", g_casters.size(), maps / 100, over / 100);
        maps = over = 0;
    }
}

Vulkan::ImageHandle Target(VkFormat format, uint32_t levels) {
    auto ci = Vulkan::ImageCreateInfo::render_target(kImage, kImage, format);
    ci.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    ci.levels = levels;
    if (levels > 1) {
        ci.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    } else {
        ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
        ci.layout = Vulkan::ImageLayout::General;
    }
    return g_dev->create_image(ci);
}

void Layers(Vulkan::CommandBuffer& cmd) {
    constexpr auto Output = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    for (const auto& i : {g_layer, g_under})
        cmd.image_barrier(*i, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, Output | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, Output, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = 2;
    rp.color_attachments[0] = &g_layer->get_view(), rp.color_attachments[1] = &g_under->get_view();
    rp.clear_attachments = rp.store_attachments = 3;
    cmd.begin_render_pass(rp);
    cmd.set_opaque_state();
    cmd.set_depth_test(false, false);
    cmd.set_cull_mode(VK_CULL_MODE_NONE);
    cmd.set_primitive_topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    cmd.set_program(g_layers);
    cmd.set_texture(0, 0, g_upper->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 1, g_lower->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 2, g_ground->get_view(), Vulkan::StockSampler::NearestClamp);
    for (const Caster& c : g_casters) {
        const float height[4] = {c.range, kReach, std::max(c.hi[2] - c.lo[2], 0.05f), 0};
        cmd.push_constants(height, 0, sizeof height);
        cmd.set_viewport({float(c.x), float(c.y), float(g_size), float(g_size), 0.0f, 1.0f});
        cmd.set_scissor({{int32_t(c.x), int32_t(c.y)}, {g_size, g_size}});
        cmd.draw(3);
    }
    cmd.end_render_pass();
    for (const auto& i : {g_layer, g_under}) {
        cmd.barrier_prepare_generate_mipmap(*i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, Output, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        cmd.generate_mipmap(*i);
        cmd.image_barrier(*i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
}

}  // namespace
/* (below 0: up) */
float SetDownBy(uint32_t slot) { return slot && slot < 256 && g_set[slot].by != 0 && Seconds() - g_set[slot].when < 0.5 ? g_set[slot].by : 0.0f; }
namespace {

void DrawMaps(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    g_casters.clear();
    if (s.cam && (g_strength || g_beams)) paint::See(s);        // (once a picture, here: later the places are the card's)
    if (!g_strength || !s.cam) {
        const uint32_t none[8] = {};
        xsgui::PointerSetMarks(none);
        return;
    }
    FindCasters(s);
    if (g_casters.empty()) return;
    Fit();
    if (!g_upper) {
        for (Vulkan::ImageHandle* i : {&g_upper, &g_lower, &g_ground}) *i = Target(VK_FORMAT_D16_UNORM, 1);
        g_layer = Target(VK_FORMAT_R8G8B8A8_UNORM, kLevels), g_under = Target(VK_FORMAT_R16G16_SFLOAT, kLevels);
    }
    if (!g_upper || !g_lower || !g_ground || !g_layer || !g_under) {         // (no room on the card: no shadows in this picture)
        for (Vulkan::ImageHandle* i : {&g_upper, &g_lower, &g_ground, &g_layer, &g_under}) i->reset();
        g_casters.clear();
        room::Failed();
        return;
    }
    Stamp(cmd, 0);
    Maps(cmd, s, g_upper, 0.0f, VK_COMPARE_OP_GREATER, false);
    Maps(cmd, s, g_lower, 1.0f, VK_COMPARE_OP_LESS, false);
    Maps(cmd, s, g_ground, 0.0f, VK_COMPARE_OP_GREATER, true);
    Layers(cmd);
    Stamp(cmd, 1);
}

/* A pixel and its depth -> the place in the world, seen from the camera (world coordinates are too large for what a float has left) */
bool FromPixels(const SceneState& s, float out[16]);

}  // namespace

bool PixelsToWorld(const SceneState& s, double out[16], double eye[3]) {
    const Draw* any = nullptr;
    for (const Draw& d : s.built->draws)
        if (Covers(d) && &s.frame->cams[s.frame->parts[d.part].p.camera & 63] == s.cam) { any = &d; break; }
    if (!any || !s.cam) return false;
    float target[4];
    Stage st = {};
    st.sx = s.sx, st.sy = s.sy, st.wide = s.wide;
    Place(st, any->s, s.w, s.h, target);
    const EgCamera& c = *s.cam;
    xsgmid::Mat clip = {}, back;
    if (!xsgmid::Invert(xsgmid::From(c.vp), &back)) return false;
    clip.m[0][0] = 1.0 / s.sx / c.scale[0], clip.m[1][1] = 1.0 / s.sy / c.scale[1], clip.m[2][2] = 16777216.0 / c.scale[2];
    clip.m[3][0] = (double(target[0]) - c.offset[0]) / c.scale[0], clip.m[3][1] = (double(target[1]) - c.offset[1]) / c.scale[1], clip.m[3][2] = -double(c.offset[2]) / c.scale[2], clip.m[3][3] = 1;
    const xsgmid::Mat m = xsgmid::Mul(clip, back);
    for (int k = 0; k < 16; ++k) out[k] = m.m[k / 4][k % 4];
    for (int k = 0; k < 3; ++k) eye[k] = c.pos[k];
    return true;
}

namespace {

bool FromPixels(const SceneState& s, float out[16]) {
    const Draw* any = nullptr;
    for (const Draw& d : s.built->draws)
        if (Covers(d) && &s.frame->cams[s.frame->parts[d.part].p.camera & 63] == s.cam) { any = &d; break; }
    if (!any) return false;
    float target[4];
    Stage st = {};
    st.sx = s.sx, st.sy = s.sy, st.wide = s.wide;
    Place(st, any->s, s.w, s.h, target);
    const EgCamera& c = *s.cam;
    xsgmid::Mat clip = {}, back;
    if (!xsgmid::Invert(xsgmid::From(c.vp), &back)) return false;
    clip.m[0][0] = 1.0 / s.sx / c.scale[0], clip.m[1][1] = 1.0 / s.sy / c.scale[1], clip.m[2][2] = 16777216.0 / c.scale[2];
    clip.m[3][0] = (double(target[0]) - c.offset[0]) / c.scale[0], clip.m[3][1] = (double(target[1]) - c.offset[1]) / c.scale[1], clip.m[3][2] = -double(c.offset[2]) / c.scale[2], clip.m[3][3] = 1;
    xsgmid::Mat m = xsgmid::Mul(clip, back);
    for (auto& row : m.m) for (int k = 0; k < 3; ++k) row[k] -= row[3] * c.pos[k];
    for (int k = 0; k < 16; ++k) out[k] = float(m.m[k / 4][k % 4]);
    return true;
}

}  // namespace

bool ShadowsOf(const SceneState& s, ShadowSet* o) {
    auto& u = o->gpu = {};
    if (g_casters.empty() || !s.cam || !s.sides || !FromPixels(s, u.world)) return false;
    const V3 eye = {s.cam->pos[0], s.cam->pos[1], s.cam->pos[2]};
    u.n[0] = int32_t(g_casters.size()), u.n[1] = int32_t(s.sides->margin);
    for (size_t i = 0; i < g_casters.size(); ++i) {
        const Caster& c = g_casters[i];
        const V3 r = c.right * (1 / c.span), v = c.up * (1 / c.span);
        u.caster[i] = {{r.x, r.y, r.z, Dot(r, eye) - c.mid[0] / c.span + 0.5f}, {v.x, v.y, v.z, Dot(v, eye) - c.mid[1] / c.span + 0.5f}, {c.to.x, c.to.y, c.to.z, Dot(c.to, eye) - c.low},
                       {float(c.x), float(c.y), float(g_size), c.span}, {c.range, c.dark, std::max(c.hi[2] - c.lo[2], 0.05f), kReach}, {c.sole - eye.y, c.hangs, 0, 0}};
    }
    o->whose = &g_casts, o->upper = &g_upper, o->ground = &g_ground;
    return true;
}

namespace {

void LayOver(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    ShadowSet set;
    if (!s.sides || !s.color || !ShadowsOf(s, &set)) return;
    const auto& u = set.gpu;
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = xsgmem::StreamDomain(*g_dev);
    bi.size = std::max<size_t>(g_casts.size() * 4, 16);
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    const auto casts = g_dev->create_buffer(bi);
    void* const p = casts ? g_dev->map_host_buffer(*casts, Vulkan::MEMORY_ACCESS_WRITE_BIT) : nullptr;
    if (!p) return;
    std::memcpy(p, g_casts.data(), g_casts.size() * 4);
    g_dev->unmap_host_buffer(*casts, Vulkan::MEMORY_ACCESS_WRITE_BIT);

    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = 1;
    rp.color_attachments[0] = &s.color->get_view();
    rp.load_attachments = rp.store_attachments = 1;
    Stamp(cmd, 2);
    cmd.begin_render_pass(rp);
    cmd.set_opaque_state();
    cmd.set_depth_test(false, false);
    cmd.set_cull_mode(VK_CULL_MODE_NONE);
    cmd.set_primitive_topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    cmd.set_blend_enable(true);
    cmd.set_blend_factors(VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    cmd.set_blend_op(VK_BLEND_OP_ADD);
    cmd.set_color_write_mask(7);
    cmd.set_program(g_shadow);
    std::memcpy(cmd.allocate_constant_data(0, 0, sizeof u), &u, sizeof u);
    cmd.set_storage_buffer(0, 1, *casts);
    const Vulkan::ImageHandle* const read[] = {&s.sides->depth, &s.sides->normal, &s.sides->object, &s.sides->share, &g_layer, &g_under};
    cmd.set_texture(0, 8, s.sides->base->get_view(), Vulkan::StockSampler::NearestClamp);
    for (unsigned i = 0; i < 6; ++i) cmd.set_texture(0, 2 + i, (*read[i])->get_view(), i < 4 ? Vulkan::StockSampler::NearestClamp : Vulkan::StockSampler::TrilinearClamp);
    cmd.draw(3);
    cmd.end_render_pass();
    Stamp(cmd, 3);
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

}  // namespace

void InitLight(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout vl, ll, fl;
    ll.output_mask = 3;
    ll.push_constant_size = vl.push_constant_size = 16;
    ll.sets[0].sampled_image_mask = 7;
    fl.output_mask = 1;
    fl.sets[0].uniform_buffer_mask = 1;
    fl.sets[0].storage_buffer_mask = 2;
    fl.sets[0].sampled_image_mask = 0x1fc;
    for (int i = 0; i < 9; ++i) fl.sets[0].meta[i].array_size = ll.sets[0].meta[i].array_size = 1;
    auto* const all = dev.request_shader(kVert, sizeof kVert, &vl);
    g_layers = dev.request_program(all, dev.request_shader(kLayersFrag, sizeof kLayersFrag, &ll));
    g_shadow = dev.request_program(all, dev.request_shader(kShadowFrag, sizeof kShadowFrag, &fl));
    warm::Name(g_layers, "eg.layers"), warm::Name(g_shadow, "eg.shadow");
    g_before = DrawMaps;
    g_after_opaque = [](Vulkan::CommandBuffer& cmd, const SceneState& s) { post::Saw(s), taa::Saw(s), Detail(cmd, s), LightFigures(cmd, s), LightOfEffects(cmd, s), Reflect(cmd, s), Occlusion(cmd, s), LayOver(cmd, s), Haze(cmd, s), LightBeams(cmd, s); };
    InitOcclusion(dev), InitFigure(dev), InitEffects(dev), InitBeams(dev);
}

bool FigurePart(const SceneState& s, uint32_t i, uint32_t slot, bool see_through) {
    const Draw& d = s.built->draws[i];
    if (!(see_through ? d.screen && d.strip == 0 && d.cls == Class::kBlended : Covers(d)) || d.source >= 0 || !World(*s.built, i)) return false;
    const EgPart& p = s.frame->parts[d.part].p;
    Program pr;
    uint32_t mirror;
    std::memcpy(&mirror, &p.q[1017 - EG_CONST_QW0][2], 4);
    return p.slot == slot && MeshOf(p.mesh) && eg::Find(p.family, p.entry, &pr) && !(pr.group < 4 && (mirror & 0xffff));
}
void PartPoints(const SceneState& s, uint32_t i, const std::function<void(float, float, float)>& point) {
    const uint32_t part = s.built->draws[i].part;
    const EgPart& p = s.frame->parts[part].p;
    Program pr;
    const Mesh* const m = MeshOf(p.mesh);
    const float* const world = World(*s.built, i);
    if (!m || !world || !eg::Find(p.family, p.entry, &pr)) return;
    Corners(*s.frame, part, *m, pr.group, world, [&](V3 at) { point(at.x, at.y, at.z); });
}
bool FigureBox(const SceneState& s, uint32_t slot, float lo[3], float hi[3]) {
    bool any = false;
    for (int k = 0; k < 3; ++k) lo[k] = 1e30f, hi[k] = -1e30f;
    for (uint32_t i = 0; i < s.built->draws.size(); ++i) {
        if (!FigurePart(s, i, slot) && !FigurePart(s, i, slot, true)) continue;
        PartPoints(s, i, [&](float x, float y, float z) {
            const float v[3] = {x, y, z};
            for (int a = 0; a < 3; ++a) lo[a] = std::min(lo[a], v[a]), hi[a] = std::max(hi[a], v[a]);
            any = true;
        });
    }
    return any;
}

void LightSettings() {
    static uint32_t version = ~0u;
    if (version == xsgcfg::Version()) return;
    version = xsgcfg::Version();
    g_strength = xsgcfg::GetInt("renderer.shadows");
    FigureSettings();
    const bool occlusion = OcclusionSettings(), effects = EffectSettings(), beams = BeamSettings();
    g_beams = beams;
    WantSides(1, occlusion || effects || beams || g_strength > 0);
}

}  // namespace eg
