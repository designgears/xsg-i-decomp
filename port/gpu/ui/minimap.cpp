/* The field's map: the minimap in a corner while the player explores, and the large map on a button (the area map,
 * areamap.cpp).  See hud.h.
 *
 * The game sends the room's ground, the triangles of its collision (port/runtime/map_shared.h); here they become a floor
 * plan once a room: walls are the edges only one triangle has, exits are the script triggers the room's scripts lead out by
 * (the area map's doors; where it has not read the room, the triggers at the ends of the ground).
 * Storeys: what is near the player's height is drawn whole, what is above or below faintly.  People and enemies are the radar's
 * (hud.radar): where it shows none, the map has none either. */
#include "hud.h"

#include "../menu/cfg.h"
#include "../pcui/app.h"
#include "../pcui/clear.h"
#include "../pcui/color_safe.h"
#include "../pcui/pcui.h"
#include "map_shared.h"
#include "pointer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace xsgui {
using namespace pcui;

namespace {

const MapShared* g_shm;

/* ------------------------------------------------------------- the plan */
struct Tri { ImVec2 p[3]; float y; int trig; };      // trig: its script trigger (attr 0x1f00), 0 none
struct Wall { ImVec2 a, b; float y; int trig; };
struct Exit { ImVec2 at, dir; float y; int trig; bool guess; };   // a trigger's strip: where it meets the ground, the way out
struct Plan {
    int32_t room = -1;
    std::vector<Tri> tri;
    std::vector<Wall> wall;
    std::vector<Exit> exit;
    float reach = 17;               // the minimap's world units from its middle to its side: a small room fills it
} g_plan;
uint32_t g_plan_seq = 1;           // the seq of the plan read (odd: none yet)

/* Each trigger's strip: where it meets the rest of the ground and the way into it.  guess: a dead end (what is left without it
   still hangs together; a strip across a corridor, an event, cuts it in two), for a room the area map has not read. */
void Exits(const std::vector<MapTri>& t, const std::vector<std::vector<int>>& next) {
    const int n = int(t.size());
    for (int trig = 1; trig < 32; ++trig) {
        std::vector<char> in(size_t(n), 0);
        int count = 0;
        bool off = false;
        for (int i = 0; i < n; ++i)
            if (((t[size_t(i)].attr >> 8) & 0x1f) == trig) in[size_t(i)] = 1, ++count, off |= (t[size_t(i)].attr & 0xe000) != 0;
        if (!count) continue;
        std::vector<int> rim;              // its neighbours
        ImVec2 door{0, 0};                 // where they meet it
        int doors = 0;
        for (int i = 0; i < n; ++i) {
            if (!in[size_t(i)]) continue;
            for (int k = 0; k < 3; ++k) {
                const int j = next[size_t(i)][size_t(k)];
                if (j < 0 || in[size_t(j)]) continue;
                rim.push_back(j);
                const MapTri& a = t[size_t(i)];
                const int k1 = (k + 1) % 3;
                door.x += (a.x[k] + a.x[k1]) * 0.5f, door.y += (a.z[k] + a.z[k1]) * 0.5f, ++doors;
            }
        }
        if (rim.empty()) continue;
        std::vector<char> seen(size_t(n), 0);
        std::vector<int> todo{rim[0]};
        seen[size_t(rim[0])] = 1;
        while (!todo.empty()) {
            const int i = todo.back();
            todo.pop_back();
            for (int j : next[size_t(i)])
                if (j >= 0 && !in[size_t(j)] && !seen[size_t(j)]) seen[size_t(j)] = 1, todo.push_back(j);
        }
        const bool dead_end = std::all_of(rim.begin(), rim.end(), [&](int j) { return seen[size_t(j)] != 0; });
        door.x /= float(doors), door.y /= float(doors);
        ImVec2 mid{0, 0};
        float y = 0;
        for (int i = 0; i < n; ++i)
            if (in[size_t(i)]) {
                const MapTri& a = t[size_t(i)];
                mid.x += (a.x[0] + a.x[1] + a.x[2]) / 3, mid.y += (a.z[0] + a.z[1] + a.z[2]) / 3, y += (a.y[0] + a.y[1] + a.y[2]) / 3;
            }
        mid.x /= float(count), mid.y /= float(count), y /= float(count);
        ImVec2 dir{mid.x - door.x, mid.y - door.y};
        const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        dir = len > 1e-4f ? ImVec2{dir.x / len, dir.y / len} : ImVec2{0, 1};
        g_plan.exit.push_back({door, dir, y, trig, dead_end && !off && count * 5 <= n * 2});
    }
}

void Build(const std::vector<MapTri>& t, int32_t room) {
    g_plan = Plan{};
    g_plan.room = room;
    const int n = int(t.size());
    for (const MapTri& a : t)
        g_plan.tri.push_back({{{a.x[0], a.z[0]}, {a.x[1], a.z[1]}, {a.x[2], a.z[2]}}, (a.y[0] + a.y[1] + a.y[2]) / 3, int((a.attr >> 8) & 0x1f)});
    // corners are the same where their positions are, to a sixty-fourth
    auto key = [](float x, float y, float z) {
        auto q = [](float v) { return uint64_t(int64_t(std::lround(v * 64)) & 0x1fffff); };
        return q(x) | q(y) << 21 | q(z) << 42;
    };
    struct Use { int tri, side, count; };
    std::unordered_map<uint64_t, Use> edges;    // by the two corners' keys, mixed in either order
    std::vector<std::vector<int>> next(size_t(n), std::vector<int>(3, -1));
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < 3; ++k) {
            const MapTri& a = t[size_t(i)];
            const int k1 = (k + 1) % 3;
            const uint64_t p = key(a.x[k], a.y[k], a.z[k]), q = key(a.x[k1], a.y[k1], a.z[k1]);
            const uint64_t e = std::min(p, q) * 0x9E3779B97F4A7C15ull ^ std::max(p, q);
            auto [it, fresh] = edges.try_emplace(e, Use{i, k, 0});
            if (++it->second.count == 2) next[size_t(i)][size_t(k)] = it->second.tri, next[size_t(it->second.tri)][size_t(it->second.side)] = i;
        }
    Exits(t, next);
    for (const auto& [e, u] : edges) {
        if (u.count != 1) continue;
        const MapTri& a = t[size_t(u.tri)];
        const int k = u.side, k1 = (k + 1) % 3;
        g_plan.wall.push_back({{a.x[k], a.z[k]}, {a.x[k1], a.z[k1]}, (a.y[k] + a.y[k1]) * 0.5f, g_plan.tri[size_t(u.tri)].trig});
    }
    ImVec2 lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
    for (const Tri& a : g_plan.tri)
        for (const ImVec2& q : a.p) lo = {std::min(lo.x, q.x), std::min(lo.y, q.y)}, hi = {std::max(hi.x, q.x), std::max(hi.y, q.y)};
    g_plan.reach = std::clamp(0.6f * std::max(hi.x - lo.x, hi.y - lo.y), 8.0f, 17.0f);   // 17: a little more than the radar reaches
}

void TakePlan() {
    if (!g_shm) return;
    const MapPlan& src = g_shm->plan;
    const uint32_t s = __atomic_load_n(&src.h.seq, __ATOMIC_ACQUIRE);
    if ((s & 1) || s == g_plan_seq) return;
    const int32_t n = std::clamp(int32_t(src.n), 0, int32_t(MAP_TRIS)), room = src.room;
    static std::vector<MapTri> buf;
    buf.resize(size_t(n));
    if (n) std::memcpy(static_cast<void*>(buf.data()), const_cast<const MapTri*>(src.tri), size_t(n) * sizeof(MapTri));   // (empty: data() may be NULL)
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&src.h.seq, __ATOMIC_RELAXED) != s) return;     // being written: the next frame
    g_plan_seq = s;
    Build(buf, room);
}

/* ------------------------------------------------------------- where the player is */
MapNow g_now;
/* Where she is in the picture shown: between the last two places the game sent, as the picture goes (HudMoment) */
struct Here { uint32_t frame; float x, z, facing; } g_was, g_here;
bool g_fresh;                      // the game sent it lately: the player has the controls in the field
float g_vis;                       // the minimap's opacity, eased
float g_yaw;                       // the map's turn, eased
int32_t g_turned_room = -1;
R g_rect;                          // the minimap, while drawn
bool g_up;                         // the large map
double g_up_t;

/* The map's turn: with the camera, or the world's z down the screen as the PS2's radar has it */
float Want() { return xsgcfg::Get("display.minimap_turn") == "north" ? 0.0f : g_now.yaw; }
float Wrap(float a) { return a - 6.2831853f * std::floor((a + 3.1415927f) / 6.2831853f); }

/* How much of something at height y is drawn: the player's storey whole, the others faint */
float Storey(float y) {
    const float d = std::fabs(y - g_now.y);
    return d < 1.2f ? 1.0f : d > 2.8f ? 0.22f : 1.0f - 0.78f * (d - 1.2f) / 1.6f;
}

/* ------------------------------------------------------------- drawing in a convex outline */
struct Half { float nx, ny, d; };  // inside: nx x + ny y <= d (pixels)
struct View {
    ImVec2 mid;                    // the map's centre on the screen, pixels
    ImVec2 at;                     // the world's point there (x, z)
    float k;                       // pixels per world unit
    float co, si;                  // the turn
    std::vector<Half> edge;        // none: no clipping
    ImVec2 Of(ImVec2 w) const {
        const float dx = w.x - at.x, dz = w.y - at.y;
        return {mid.x + (dx * co - dz * si) * k, mid.y + (dx * si + dz * co) * k};
    }
    ImVec2 Turn(ImVec2 d) const { return {d.x * co - d.y * si, d.x * si + d.y * co}; }
    bool Inside(ImVec2 p) const {
        for (const Half& h : edge) if (h.nx * p.x + h.ny * p.y > h.d) return false;
        return true;
    }
};

void Polygon(const View& v, const ImVec2* p, int n, ImU32 col) {
    ImVec2 a[16], b[16];
    int na = n;
    std::copy(p, p + n, a);
    for (const Half& h : v.edge) {
        int nb = 0;
        for (int i = 0; i < na && nb < 15; ++i) {
            const ImVec2 &c = a[i], &d = a[(i + 1) % na];
            const float sc = h.nx * c.x + h.ny * c.y - h.d, sd = h.nx * d.x + h.ny * d.y - h.d;
            if (sc <= 0) b[nb++] = c;
            if ((sc <= 0) != (sd <= 0)) {
                const float t = sc / (sc - sd);
                b[nb++] = {c.x + (d.x - c.x) * t, c.y + (d.y - c.y) * t};
            }
        }
        if (nb < 3) return;
        std::copy(b, b + nb, a), na = nb;
    }
    ImDrawList* dl = ui.dl;
    dl->PrimReserve((na - 2) * 3, na);
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const ImDrawIdx base = ImDrawIdx(dl->_VtxCurrentIdx);
    for (int i = 0; i < na; ++i) dl->PrimWriteVtx(a[i], uv, col);
    for (int i = 1; i < na - 1; ++i) dl->PrimWriteIdx(base), dl->PrimWriteIdx(ImDrawIdx(base + i)), dl->PrimWriteIdx(ImDrawIdx(base + i + 1));
}

void Segment(const View& v, ImVec2 a, ImVec2 b, ImU32 col, float th) {
    float t0 = 0, t1 = 1;
    for (const Half& h : v.edge) {
        const float sa = h.nx * a.x + h.ny * a.y - h.d, sb = h.nx * b.x + h.ny * b.y - h.d;
        if (sa > 0 && sb > 0) return;
        if (sa > 0) t0 = std::max(t0, sa / (sa - sb));
        else if (sb > 0) t1 = std::min(t1, sa / (sa - sb));
    }
    if (t0 >= t1) return;
    ui.dl->AddLine({a.x + (b.x - a.x) * t0, a.y + (b.y - a.y) * t0}, {a.x + (b.x - a.x) * t1, a.y + (b.y - a.y) * t1}, col, th);
}

ImU32 Alpha(ImU32 col, float a) { return Fade(col, float((col >> 24) & 0xff) / 255 * a * ui.a); }

/* A pointed shape that faces `dir` (screen), s pixels from tip to middle */
void Arrow(ImVec2 c, ImVec2 dir, float s, ImU32 col, ImU32 rim) {
    const ImVec2 tip{c.x + dir.x * s, c.y + dir.y * s}, side{-dir.y * s * 0.72f, dir.x * s * 0.72f};
    const ImVec2 back{c.x - dir.x * s * 0.75f, c.y - dir.y * s * 0.75f}, notch{c.x - dir.x * s * 0.35f, c.y - dir.y * s * 0.35f};
    const ImVec2 l{back.x + side.x, back.y + side.y}, r{back.x - side.x, back.y - side.y};
    if (rim >> 24) {
        ImVec2 pts[4] = {tip, l, notch, r};
        ui.dl->AddPolyline(pts, 4, rim, ImDrawFlags_Closed, std::max(1.0f, s * 0.28f));
    }
    ui.dl->AddTriangleFilled(tip, l, notch, col);
    ui.dl->AddTriangleFilled(tip, notch, r, col);
}
/* An open angle that points the way out */
void Chevron(ImVec2 c, ImVec2 dir, float s, ImU32 col) {
    const ImVec2 side{-dir.y * s, dir.x * s}, tip{c.x + dir.x * s * 0.5f, c.y + dir.y * s * 0.5f};
    const ImVec2 pts[3] = {{tip.x - dir.x * s + side.x, tip.y - dir.y * s + side.y}, tip, {tip.x - dir.x * s - side.x, tip.y - dir.y * s - side.y}};
    ui.dl->AddPolyline(pts, 3, col, 0, std::max(1.5f, s * 0.3f));
}

/* The plan, the player and what the game marks and the radar shows, in a view; mark: the marks' size in units */
void Scene(const View& v, float mark) {
    ImDrawList* dl = ui.dl;
    // the exits: the area map's ways out of the room (by their triggers), or the dead ends while it has not read the room
    static AreaWay way[AREA_DOORS];
    const int ways = AreaHereWays(way, AREA_DOORS);
    uint32_t exits = 0, shut = 0;
    int why[32] = {};
    if (ways < 0)
        for (const Exit& e : g_plan.exit) exits |= e.guess ? 1u << e.trig : 0;
    for (int i = 0; i < ways; ++i)
        if (way[i].trigger >= 0 && way[i].trigger < 31) {
            const int t = way[i].trigger + 1;
            exits |= 1u << t;
            if (way[i].state & AREA_DOOR_LOCKED) shut |= 1u << t, why[t] = std::max(why[t], way[i].why);
        }
    const bool doors = xsgcfg::GetBool("display.map_doors"), ladders = xsgcfg::GetBool("display.map_ladders");
    const ImDrawListFlags flags = dl->Flags;
    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;          // neighbours meet without a seam
    const ImU32 floor = IM_COL32(118, 140, 182, 92), exit_floor = IM_COL32(118, 140, 182, 46);
    for (int pass = 0; pass < 2; ++pass)                    // the other storeys first, hers over them
        for (const Tri& t : g_plan.tri) {
            const float a = Storey(t.y);
            if ((a >= 1) != (pass == 1)) continue;
            const ImVec2 p[3] = {v.Of(t.p[0]), v.Of(t.p[1]), v.Of(t.p[2])};
            Polygon(v, p, 3, Alpha(exits >> t.trig & 1 ? exit_floor : floor, a));
        }
    dl->Flags = flags;
    const float th = std::max(1.0f, 2.0f * ui.s);
    for (int pass = 0; pass < 2; ++pass)
        for (const Wall& e : g_plan.wall) {
            const float a = Storey(e.y);
            if ((a >= 1) != (pass == 1) || (exits >> e.trig & 1)) continue;   // an exit's ground runs on: no wall round it
            Segment(v, v.Of(e.a), v.Of(e.b), Alpha(IM_COL32(214, 224, 242, 230), a), th);
        }
    const float m = mark * ui.s;
    auto inside = [&](ImVec2 p, float pad) {
        for (const Half& h : v.edge) if (h.nx * p.x + h.ny * p.y > h.d - pad) return false;
        return true;
    };
    // a shopkeeper's blip: their shop mark (minimap.c keepers) stands for them while shops are shown
    auto keeper = [&](ImVec2 w) {
        if (!xsgcfg::GetBool("display.map_shops")) return false;
        for (int i = 0; i < std::min(g_now.n, int32_t(MAP_MARKS)); ++i)
            if (g_now.mark[i].state == MAP_MARK_PERSON && std::fabs(g_now.mark[i].x - w.x) < 0.3f && std::fabs(g_now.mark[i].z - w.y) < 0.3f)
                return true;
        return false;
    };
    // [display] color_safe: what only its red tells (a door held shut, a ladder or lift locked) gets a small lock beside
    auto lock = [&](ImVec2 at, float a) {
        dl->AddCircleFilled(at, m * 0.24f, Alpha(c::kInk, a * 0.9f), 0);
        IconAt(ic::kLock, at.x / ui.s, at.y / ui.s, mark * 0.3f, Alpha(c::kDown, a));
    };
    // the doors' leaves: across the way, faint while open; a door only a script opens, shut, in red
    for (int i = 0; i < std::min(g_now.n, int32_t(MAP_MARKS)) && doors; ++i) {
        const auto& k = g_now.mark[i];
        if (k.kind != MAP_MARK_DOOR) continue;
        const ImVec2 half{std::cos(k.turn) * k.size, std::sin(k.turn) * k.size}, p = v.Of({k.x, k.z});
        if (!inside(p, m * 0.3f)) continue;
        const bool open = k.state & MAP_DOOR_OPEN, held = !open && (k.state & MAP_DOOR_TYPE) == 2;
        const ImU32 col = held ? c::kDown : open ? c::kText3 : c::kText2;
        Segment(v, v.Of({k.x - half.x, k.z - half.y}), v.Of({k.x + half.x, k.z + half.y}), Alpha(col, Storey(k.y) * (open ? 0.6f : 1)),
                open ? th : th * 2.2f);
        if (held && safe::On()) lock(p, Storey(k.y));
    }
    for (const Exit& e : g_plan.exit) {
        if (!(exits >> e.trig & 1) || !doors) continue;
        const ImVec2 dir = v.Turn(e.dir), p = v.Of({e.at.x + e.dir.x * 0.6f, e.at.y + e.dir.y * 0.6f});
        if (!inside(p, m * 0.6f)) continue;
        if (shut >> e.trig & 1) {
            dl->AddCircleFilled(p, m * 0.38f, Alpha(c::kInk, Storey(e.y) * 0.85f), 0);
            IconAt(AreaWhyIcon(why[e.trig]), p.x / ui.s, p.y / ui.s, mark * 0.5f, Alpha(c::kDown, Storey(e.y)));
        } else {
            Chevron(p, dir, m * 0.3f, Alpha(c::kText2, Storey(e.y)));
        }
    }
    for (int i = 0; i < ways && ladders; ++i) {    // ladders and lifts at their landings
        if (way[i].kind == AREA_KIND_DOOR) continue;
        const ImVec2 p = v.Of({way[i].x, way[i].z});
        if (!inside(p, m * 0.5f)) continue;
        const ImU32 col = way[i].state & AREA_DOOR_LOCKED ? c::kDown : c::kText;
        dl->AddCircleFilled(p, m * 0.5f, Alpha(c::kInk, 0.85f), 0);
        if (way[i].kind == AREA_KIND_LADDER) MapLadder(p, m * 0.6f, Alpha(col, 1));
        else MapLift(p, m * 0.6f, Alpha(col, 1));
        if (way[i].state & AREA_DOOR_LOCKED && safe::On()) lock({p.x + m * 0.42f, p.y + m * 0.42f}, 1);
    }
    for (int i = 0; i < std::min(g_now.n, int32_t(MAP_MARKS)); ++i) {
        const auto& k = g_now.mark[i];
        static const char* const kOn[] = {"", "display.map_saves", "display.map_shops", "display.minimap_chests", "",
                                          "display.map_machines", "display.map_machines"};
        if (k.kind == MAP_MARK_DOOR || k.kind < 1 || k.kind > MAP_MARK_RETURN || !xsgcfg::GetBool(kOn[k.kind])) continue;
        const ImVec2 p = v.Of({k.x, k.z});
        if (!inside(p, m * 0.5f)) continue;
        const float a = Storey(k.y);
        const char* icon = k.kind == MAP_MARK_SAVE ? ic::kFloppyDisk : k.kind == MAP_MARK_SHOP ? ic::kStorefront : k.kind == MAP_MARK_EVS ? ic::kMonitor
                         : k.kind == MAP_MARK_RETURN ? ic::kSignOut : ic::kPackage;
        const ImU32 col = k.kind == MAP_MARK_SAVE ? c::kPoints : k.kind == MAP_MARK_SHOP ? c::kText : k.kind == MAP_MARK_CHEST ? mapc::kFind : c::kText2;
        dl->AddCircleFilled(p, m * 0.55f, Alpha(c::kInk, a * 0.85f), 0);
        dl->AddCircle(p, m * 0.55f, Alpha(col, a * 0.7f), 0, std::max(1.0f, 1.5f * ui.s));
        IconAt(icon, p.x / ui.s, p.y / ui.s, mark * 0.62f, Fade(col, a));
    }
    if (const HudRadar* r = hud.radar; r && r->alpha > 0)
        for (int i = 0; i < std::min(r->n, int32_t(HUD_BLIPS)); ++i) {
            const auto& b = r->blip[i];
            const ImVec2 w{g_now.x + float(b.x) * 0.014f, g_now.z + float(b.y) * 0.014f}, p = v.Of(w);
            if (!inside(p, m * 0.3f) || (b.kind == HUD_BLIP_PERSON && keeper(w))) continue;
            const ImU32 col = b.kind == HUD_BLIP_PERSON ? safe::Friend() : safe::Foe();
            const float pulse = b.kind == HUD_BLIP_BOSS ? 1.25f + 0.25f * float(std::sin(ui.t * 9)) : 1;
            const float ang = float(b.angle) / 1000;
            Arrow(p, v.Turn({std::sin(ang), std::cos(ang)}), m * 0.36f * pulse, Alpha(col, 1), Alpha(c::kInk, 0.8f));
            if (b.kind != HUD_BLIP_PERSON && safe::On()) dl->AddCircle(p, m * 0.5f * pulse, Alpha(col, 1), 0, std::max(1.0f, 1.5f * ui.s));   // a shape beside the colour
        }
    // the way to the story's goal: a ring on its door, or a pointer at the rim toward it
    float gx, gz;
    if (AreaGoal(&gx, &gz)) {
        const ImVec2 p = v.Of({gx, gz}), me = v.Of({g_here.x, g_here.z});
        const float pulse = ui.motion ? 0.85f + 0.15f * float(std::sin(ui.t * 4)) : 1;
        if (inside(p, m * 0.4f)) {
            dl->AddCircle(p, m * 0.42f * pulse, Alpha(mapc::kGoal, 1), 0, std::max(1.5f, 2.5f * ui.s));
        } else {
            ImVec2 d{p.x - me.x, p.y - me.y};
            const float len = std::sqrt(d.x * d.x + d.y * d.y);
            d = len > 1 ? ImVec2{d.x / len, d.y / len} : ImVec2{0, -1};
            float t = len;     // along it up to the rim, less the pointer's size
            for (const Half& h : v.edge) {
                const float along = h.nx * d.x + h.ny * d.y;
                if (along > 1e-4f) t = std::min(t, (h.d - (h.nx * me.x + h.ny * me.y)) / along);
            }
            t -= m * 0.45f;
            Arrow({me.x + d.x * t, me.y + d.y * t}, d, m * 0.32f * pulse, Alpha(mapc::kGoal, 1), Alpha(c::kInk, 0.9f));
        }
    }
    const ImVec2 me = v.Of({g_here.x, g_here.z});
    Arrow(me, v.Turn({std::sin(g_here.facing), std::cos(g_here.facing)}), m * 0.5f, Alpha(mapc::kYou, 1), Alpha(c::kInk, 0.9f));
}

/* The minimap's place: its corner, its size */
R Corner() {
    const std::string size = xsgcfg::Get("display.minimap_size"), at = xsgcfg::Get("display.minimap_corner");
    const float s = size == "small" ? 230.0f : size == "large" ? 350.0f : 286.0f;
    const bool left = at == "top_left" || at == "bottom_left", top = at == "top_left" || at == "top_right";
    return {left ? ui.side : ui.W - ui.side - s, top ? kEdge : 1080 - kEdge - s, s, s};
}

}  // namespace

void MinimapInit(void* shm_base) {
    g_shm = shm_base ? reinterpret_cast<const MapShared*>(static_cast<const uint8_t*>(shm_base) + XSG_GPU_MAP_OFF) : nullptr;
    AreaInit(shm_base);
}

bool MinimapPoll(uint32_t vsync) {
    g_fresh = false;
    if (!g_shm) return false;
    TakePlan();
    AreaPoll();
    const MapNow& src = g_shm->now;
    for (int tries = 0; tries < 8; ++tries) {
        const uint32_t s = __atomic_load_n(&src.h.seq, __ATOMIC_ACQUIRE);
        if (s & 1) continue;
        MapNow copy;
        std::memcpy(static_cast<void*>(&copy), const_cast<const MapNow*>(&src), sizeof copy);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&src.h.seq, __ATOMIC_RELAXED) != s) continue;
        const int32_t age = int32_t(vsync - copy.h.frame);
        g_fresh = copy.h.frame && age <= 6 && age >= -2000 && copy.room == g_plan.room;
        if (g_fresh && copy.h.frame != g_now.h.frame) g_was = {g_now.h.frame, g_now.x, g_now.z, g_now.facing};
        if (g_fresh) g_now = copy;
        break;
    }
    if (!g_fresh) return g_vis > 0;          // where it was last: it does not go on past what the game sent
    g_here = {g_now.h.frame, g_now.x, g_now.z, g_now.facing};
    float u;
    if (g_was.frame && std::fabs(g_now.x - g_was.x) + std::fabs(g_now.z - g_was.z) < 2 && HudMoment(g_was.frame, g_now.h.frame, &u)) {
        u = std::min(u, 2.0f);
        g_here.x = g_was.x + (g_now.x - g_was.x) * u;      // (not across a door or a warp)
        g_here.z = g_was.z + (g_now.z - g_was.z) * u;
        g_here.facing = g_was.facing + Wrap(g_now.facing - g_was.facing) * u;
    }
    return g_fresh || g_vis > 0;
}

bool MinimapShown(R* r) {
    if (g_vis <= 0) return false;
    *r = g_rect;
    return true;
}

bool MinimapHolds() { return xsgcfg::GetBool("display.minimap") && !g_plan.tri.empty() && g_plan.room == g_now.room; }

void MinimapDraw() {
    const bool want = g_fresh && xsgcfg::GetBool("display.minimap") && !HudMinigame();
    g_vis = !ui.motion || HudMinigame() ? float(want) : std::clamp(g_vis + (want ? ui.dt / 0.2f : -ui.dt / 0.15f), 0.0f, 1.0f);
    if (g_now.room != g_turned_room) g_yaw = Want(), g_turned_room = g_now.room;      // a new room: no turning in from the last one
    g_yaw += Wrap(Want() - g_yaw) * Follow(5);
    if (g_vis <= 0 || g_plan.tri.empty()) return;
    const R r = g_rect = Corner();
    const pcui::Place clear = pcui::Clear(Key("clear minimap"), &r);     // a box of talk at its corner (4:3): it steps aside
    if (clear.show <= 0) return;
    pcui::Stands(r);
    const float keep = ui.a;
    ui.a *= Smooth(g_vis) * float(std::clamp(g_now.shown, 0, 128)) / 128 * float(std::clamp(xsgcfg::GetInt("display.minimap_opacity"), 20, 100)) / 100 * clear.show;
    constexpr float kCut = 16;
    Fill(r, IM_COL32(8, 13, 23, 186), kCut);
    View v;
    v.mid = {r.cx() * ui.s, r.cy() * ui.s};
    v.at = {g_here.x, g_here.z};
    v.k = r.w * ui.s / (2 * g_plan.reach);
    v.co = std::cos(g_yaw), v.si = std::sin(g_yaw);
    const float x0 = (r.x + 2) * ui.s, y0 = (r.y + 2) * ui.s, x1 = (r.r() - 2) * ui.s, y1 = (r.b() - 2) * ui.s, cut = kCut * ui.s;
    v.edge = {{-1, 0, -x0}, {1, 0, x1}, {0, -1, -y0}, {0, 1, y1}, {1, 1, x1 + y1 - cut}};
    Scene(v, 30);
    {   // north, on the rim: the map turns with the camera, and with nothing else on it a room's shape alone does not say which way is which
        const ImVec2 dir = v.Turn({0, -1});
        const float reach = r.w * 0.5f - 17, t = reach / std::max(std::max(std::fabs(dir.x), std::fabs(dir.y)), 0.001f);
        const float nx = r.cx() + dir.x * t, ny = r.cy() + dir.y * t;
        Disc(nx, ny, 12, IM_COL32(8, 13, 23, 230));      // (Disc and Text fade by ui.a themselves)
        Text(kMicro, nx, ny, c::kGold, "N", kC);
    }
    Edge(r, kCut);
    // a click on it opens the large map; the scene under it is not walked to
    PointerMap({r.x * ui.s, r.y * ui.s}, {r.r() * ui.s, r.b() * ui.s});
    if (PointerMapClicked()) MapOpen(true);
    ui.a = keep;
}

bool MapWhere(float* x, float* z, float* facing) {
    if (!g_now.h.frame) return false;
    *x = g_here.x, *z = g_here.z, *facing = g_here.facing;
    return true;
}
int32_t MapMarks() { return g_now.n; }
bool MapChest(int i, ImVec2* at) {
    if (i < 0 || i >= std::min(g_now.n, int32_t(MAP_MARKS)) || g_now.mark[i].kind != MAP_MARK_CHEST) return false;
    *at = {g_now.mark[i].x, g_now.mark[i].z};
    return true;
}

/* ------------------------------------------------------------- the large map */
bool MapReady() { return g_fresh && AreaReady(); }
bool MapUp() { return g_up; }
void MapOpen(bool open) {
    if (open == g_up || (open && !MapReady())) return;
    g_up = open;
    if (!open) return;
    g_up_t = -1;
    ViewOpen();
}

/* Tabs for the levels of the place, when it has more than one */
bool MapLevels(const R& r) {
    static char names[8][16];
    static const char* ptr[8];
    const int n = std::min(AreaSheets(), 8);
    if (n < 2) return false;
    for (int i = 0; i < n; ++i) TF(names[i], sizeof names[i], "Level %d", i + 1), ptr[i] = names[i];
    int* cur = AreaSheet();
    *cur = std::clamp(*cur, 0, n - 1);
    if (Views(r, ptr, n, cur)) AreaSheetChanged();
    return true;
}

/* The containers' places: the map's button and the minimap's setting are one */
void MapChests() {
    const bool on = xsgcfg::GetBool("display.minimap_chests");
    Hint(kAlt, on ? _("Hide containers") : _("Show containers"));
    if (Hit(kAlt)) xsgcfg::Set("display.minimap_chests", on ? "0" : "1"), Sfx(PM_SFX_OK);
}

void MapDraw(const HudFrame& f) {
    ViewBegin(f.dl, f.w, f.h, f.fb, f.now);
    const bool fresh = g_up_t < 0;
    if (fresh) g_up_t = ui.t, AreaToHere();
    ui.a = Smooth(float(ui.t - g_up_t) / 0.14f);
    Fill({0, 0, ui.W, ui.H}, IM_COL32(6, 10, 18, 214));
    const float w = std::min(1800.0f, ui.W - 160), x = (ui.W - w) * 0.5f;
    Text(kHead, x, 66, c::kText, AreaName()[0] ? AreaName() : _("Map"), kL, w * 0.5f);
    MapLevels({x + w * 0.5f, 42, w * 0.5f, 48});
    Line(x, 98, x + w, 98, c::kLine, 1.5f);
    R body{x, 124, w, 846};
    R side = body.right(std::clamp(w * 0.3f, 380.0f, 520.0f), 24);
    AreaView(body, true, fresh);
    AreaRoomCard(side.top(440, 18));
    AreaLegend(side.in(8, 0));
    // TR: Back to you moves the view back to the player's place on the map
    Hint(kOk, _("Back to you"));
    Hint(kPrevSub, _("Zoom out"));
    Hint(kNextSub, _("Zoom in"));
    MapChests();
    Hint(kBack, _("Close"));
    HintsDraw({x, 990, w, 44});
    if (Hit(kBack)) MapOpen(false);
    End();
}

}  // namespace xsgui
