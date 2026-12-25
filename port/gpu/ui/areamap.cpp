/* The area map: the rooms of the place the player is in, one sheet per level, joined at their doors.  See hud.h.
 *
 * The game sends the rooms' outlines, laid out, and what the player knows of them (port/runtime/map_shared.h MapArea,
 * areamap.c).  A room's colour says what is left in it, and a mark beside says it again: a count of the finds still there, a
 * tick when all is found and every door tried, a glass while there is more to look at, a question for a room only seen through
 * a door.  Rooms never entered have no name, and rooms behind no seen door are not drawn at all. */
#include "hud.h"

#include "../menu/cfg.h"
#include "../pcui/app.h"
#include "../pcui/pcui.h"
#include "map_shared.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace xsgui {
using namespace pcui;

namespace {

const MapArea* g_src;
MapArea g_area;                    // the last whole copy
uint32_t g_seq = 1;
bool g_have;

/* where the view looks, per place and level; reset when either changes */
struct Cam {
    int place = -1, sheet = -1;
    ImVec2 at{0, 0}, want{0, 0};   // the sheet's point (eighths) in the middle of the view: eased to want
    float zoom = 1, zoom_want = 1; // times the fit
    int sel = -1;                  // the room chosen (index of g_area.room)
    bool drag = false, moved = false;  // held on the view; it went further than a click does
    ImVec2 last{0, 0}, press{0, 0};
} g_cam;

enum Kind { kRoomLeft, kRoomDone, kRoomMore, kRoomDoor, kRoomHidden };

const AreaRoom& Room(int i) { return g_area.room[std::clamp(i, 0, AREA_ROOMS - 1)]; }

/* What the player is to make of a room, from what they know */
Kind KindOf(int i) {
    const AreaRoom& r = Room(i);
    if (!(r.state & AREA_SEEN)) return r.state & AREA_KNOWN ? kRoomDoor : kRoomHidden;
    if (r.left > 0) return kRoomLeft;
    for (int d = 0; d < std::min(g_area.doors, int32_t(AREA_DOORS)); ++d) {
        const AreaDoor& o = g_area.door[d];
        if (o.room == i && !(o.state & (AREA_DOOR_USED | AREA_DOOR_LOCKED)) && !(Room(o.to).state & AREA_SEEN)) return kRoomMore;
    }
    return kRoomDone;
}

ImU32 A(ImU32 col, float a = 1) { return Fade(col, float((col >> 24) & 0xff) / 255 * a * ui.a); }

/* The colours of a kind: ground and outline */
void Colours(Kind k, ImU32* fill, ImU32* line) {
    switch (k) {
    case kRoomLeft: *fill = IM_COL32(120, 92, 34, 210), *line = c::kGnosis; break;
    case kRoomDone: *fill = IM_COL32(34, 96, 78, 200), *line = c::kHp; break;
    case kRoomMore: *fill = IM_COL32(44, 62, 98, 210), *line = IM_COL32(170, 190, 226, 255); break;
    default: *fill = IM_COL32(0, 0, 0, 0), *line = IM_COL32(112, 127, 155, 150); break;
    }
}

/* the sheet's point p (eighths) on the screen (pixels), for a view of the rectangle `r` */
struct View {
    ImVec2 mid;
    float k;                       // pixels per eighth
    ImVec2 Of(ImVec2 p) const { return {mid.x + (p.x - g_cam.at.x) * k, mid.y + (p.y - g_cam.at.y) * k}; }
    ImVec2 Back(ImVec2 s) const { return {g_cam.at.x + (s.x - mid.x) / k, g_cam.at.y + (s.y - mid.y) / k}; }
};

bool Drawn(int i) { return KindOf(i) != kRoomHidden && Room(i).sheet == g_cam.sheet && Room(i).loops > 0; }

bool InLoop(const AreaLoop& l, ImVec2 p) {
    bool in = false;
    for (int i = 0, j = l.n - 1; i < l.n; j = i++) {
        const AreaPt& a = g_area.pt[std::clamp(l.pt + i, 0, AREA_PTS - 1)];
        const AreaPt& b = g_area.pt[std::clamp(l.pt + j, 0, AREA_PTS - 1)];
        if ((a.z > p.y) != (b.z > p.y) && p.x < float(b.x - a.x) * (p.y - a.z) / float(b.z - a.z) + a.x) in = !in;
    }
    return in;
}

int RoomAt(ImVec2 p) {
    for (int i = 0; i < std::min(g_area.n, int32_t(AREA_ROOMS)); ++i) {
        if (!Drawn(i)) continue;
        const AreaRoom& r = Room(i);
        bool in = false;
        for (int l = r.loop; l < r.loop + r.loops && l < AREA_LOOPS; ++l)
            if (InLoop(g_area.loop[l], p)) in = !in;     // a hole takes it out again
        if (in) return i;
    }
    return -1;
}

ImVec2 Middle(int i) {
    const AreaRoom& r = Room(i);
    return {float(r.x0 + r.x1) * 0.5f, float(r.z0 + r.z1) * 0.5f};
}

/* The rooms drawn on the level: their bounds, eighths */
bool Bounds(ImVec2* lo, ImVec2* hi) {
    *lo = {1e9f, 1e9f}, *hi = {-1e9f, -1e9f};
    for (int i = 0; i < std::min(g_area.n, int32_t(AREA_ROOMS)); ++i) {
        if (!Drawn(i)) continue;
        const AreaRoom& r = Room(i);
        lo->x = std::min(lo->x, float(r.x0)), lo->y = std::min(lo->y, float(r.z0));
        hi->x = std::max(hi->x, float(r.x1)), hi->y = std::max(hi->y, float(r.z1));
    }
    return lo->x <= hi->x;
}

/* The next room drawn that way from the chosen one */
int Neighbour(ImVec2 dir) {
    const ImVec2 from = Middle(g_cam.sel);
    int best = -1;
    float score = 1e30f;
    for (int i = 0; i < std::min(g_area.n, int32_t(AREA_ROOMS)); ++i) {
        if (i == g_cam.sel || !Drawn(i)) continue;
        const ImVec2 m = Middle(i), d{m.x - from.x, m.y - from.y};
        const float along = d.x * dir.x + d.y * dir.y, side = std::fabs(d.x * dir.y - d.y * dir.x);
        if (along <= 1) continue;
        if (along + 2 * side < score) score = along + 2 * side, best = i;
    }
    return best;
}

void Chosen(int i) {
    if (i < 0 || i == g_cam.sel) return;
    g_cam.sel = i;
    Sfx(PM_SFX_MOVE);
}

/* The player's place on the sheet: the room's own point, turned and moved as the layout has it */
bool Player(ImVec2* at, ImVec2* dir) {
    float x, z, facing;
    if (g_area.here < 0 || !MapWhere(&x, &z, &facing)) return false;
    float dx = std::sin(facing), dz = std::cos(facing);
    for (int t = 0; t < g_area.here_turn; ++t) {
        const float k = x;
        x = -z, z = k;
        const float e = dx;
        dx = -dz, dz = e;
    }
    *at = {x * 8 + float(g_area.here_x), z * 8 + float(g_area.here_z)};
    *dir = {dx, dz};
    return true;
}

/* ------------------------------------------------------------- drawing */
void Shape(const View& v, const AreaLoop& l, ImU32 fill, ImU32 line, float th) {
    static ImVec2 p[AREA_PTS];
    const int n = std::clamp(int(l.n), 0, AREA_PTS);
    for (int i = 0; i < n; ++i) {
        const AreaPt& q = g_area.pt[std::clamp(l.pt + i, 0, AREA_PTS - 1)];
        p[i] = v.Of({float(q.x), float(q.z)});
    }
    if (n < 3) return;
    if (fill >> 24) ui.dl->AddConcavePolyFilled(p, n, fill);
    if (line >> 24) ui.dl->AddPolyline(p, n, line, ImDrawFlags_Closed, th);
}

void Ladder(ImVec2 c, float s, ImU32 col) {
    const float w = s * 0.32f, th = std::max(1.0f, s * 0.12f);
    ui.dl->AddLine({c.x - w, c.y - s * 0.5f}, {c.x - w, c.y + s * 0.5f}, col, th);
    ui.dl->AddLine({c.x + w, c.y - s * 0.5f}, {c.x + w, c.y + s * 0.5f}, col, th);
    for (int i = -1; i <= 1; ++i) ui.dl->AddLine({c.x - w, c.y + float(i) * s * 0.28f}, {c.x + w, c.y + float(i) * s * 0.28f}, col, th);
}
void Lift(ImVec2 c, float s, ImU32 col) {
    const float h = s * 0.5f;
    ui.dl->AddRect({c.x - h, c.y - h}, {c.x + h, c.y + h}, col, 0, 0, std::max(1.0f, s * 0.1f));
    ui.dl->AddTriangleFilled({c.x, c.y - h * 0.75f}, {c.x - h * 0.45f, c.y - h * 0.1f}, {c.x + h * 0.45f, c.y - h * 0.1f}, col);
    ui.dl->AddTriangleFilled({c.x, c.y + h * 0.75f}, {c.x + h * 0.45f, c.y + h * 0.1f}, {c.x - h * 0.45f, c.y + h * 0.1f}, col);
}
void Pointer(ImVec2 c, ImVec2 dir, float s) {
    const ImVec2 tip{c.x + dir.x * s, c.y + dir.y * s}, side{-dir.y * s * 0.72f, dir.x * s * 0.72f};
    const ImVec2 back{c.x - dir.x * s * 0.75f, c.y - dir.y * s * 0.75f}, notch{c.x - dir.x * s * 0.35f, c.y - dir.y * s * 0.35f};
    const ImVec2 pts[4] = {tip, {back.x + side.x, back.y + side.y}, notch, {back.x - side.x, back.y - side.y}};
    ui.dl->AddPolyline(pts, 4, A(c::kInk, 0.9f), ImDrawFlags_Closed, std::max(1.0f, s * 0.28f));
    ui.dl->AddTriangleFilled(pts[0], pts[1], pts[2], A(c::kText));
    ui.dl->AddTriangleFilled(pts[0], pts[2], pts[3], A(c::kText));
}

/* A room's mark beside its middle: what its colour says once more */
void Mark(const View& v, int i, float s) {
    const AreaRoom& r = Room(i);
    const Kind k = KindOf(i);
    const ImVec2 at = v.Of({float(r.label.x), float(r.label.z)});
    const float cx = at.x / ui.s, cy = at.y / ui.s, u = s / ui.s;
    ImU32 fill, line;
    Colours(k, &fill, &line);
    if (k == kRoomLeft) {
        char t[8];
        std::snprintf(t, sizeof t, "%d", int(r.left));
        const float w = std::max(u * 1.3f, TextW(kNum, t) * u / 30 + u * 0.6f);
        Round({cx - w * 0.5f, cy - u * 0.62f, w, u * 1.24f}, A(c::kGnosis), u * 0.3f);
        TextAt(kNum, u / 34, cx, cy, A(c::kInk), t, kC);
    } else if (k == kRoomDone) {
        IconAt(ic::kCheckCircle, cx, cy, u * 1.2f, A(c::kHp));
    } else if (k == kRoomMore) {
        IconAt(ic::kMagnifyingGlass, cx, cy, u * 1.1f, A(line));
    } else {
        TextAt(kNum, u / 30, cx, cy, A(c::kText3), "?", kC);
    }
    if (r.lost > 0 && (r.state & AREA_SEEN)) IconAt(ic::kX, cx + u * 1.1f, cy - u * 0.6f, u * 0.8f, A(c::kDown));
    if (r.state & AREA_GOAL) IconAt(ic::kFlag, cx - u * 1.2f, cy - u * 0.7f, u * 1.0f, A(c::kGold));
}

void Sheet(const View& v, const R& box) {
    const float pulse = ui.motion ? 0.5f + 0.5f * float(std::sin(ui.t * 3.2)) : 0.5f;
    const float th = std::max(1.5f, 2.6f * ui.s), unit = v.k * 8;    // pixels per world unit
    const int n = std::min(g_area.n, int32_t(AREA_ROOMS));
    // rooms only seen through a door: a dim outline under the others
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < n; ++i) {
            if (!Drawn(i) || (KindOf(i) == kRoomDoor) != (pass == 0)) continue;
            const AreaRoom& r = Room(i);
            ImU32 fill, line;
            Colours(KindOf(i), &fill, &line);
            if (r.state & AREA_HERE) fill = (Mix(fill, IM_COL32(255, 255, 255, 255), 0.08f + 0.12f * pulse) & 0x00ffffffu) | (fill & 0xff000000u);
            for (int l = r.loop; l < r.loop + r.loops && l < AREA_LOOPS; ++l)
                if (!g_area.loop[l].hole) Shape(v, g_area.loop[l], A(fill), 0, th);
            for (int l = r.loop; l < r.loop + r.loops && l < AREA_LOOPS; ++l)
                if (g_area.loop[l].hole) Shape(v, g_area.loop[l], A(IM_COL32(8, 13, 23, 255)), 0, th);
            const ImU32 edge = r.state & AREA_HERE ? Mix(c::kGold, line, 0.5f - 0.5f * pulse) : line;
            for (int l = r.loop; l < r.loop + r.loops && l < AREA_LOOPS; ++l) Shape(v, g_area.loop[l], 0, A(edge), pass ? th : th * 0.7f);
        }
    if (g_cam.sel >= 0 && Drawn(g_cam.sel)) {
        const AreaRoom& r = Room(g_cam.sel);
        for (int l = r.loop; l < r.loop + r.loops && l < AREA_LOOPS; ++l) Shape(v, g_area.loop[l], 0, A(c::kGold), th * 1.8f);
    }
    // doors of the rooms entered: across the way through, solid once used, hollow while not tried, red where shut
    const float dw = std::clamp(unit * 0.7f, 6 * ui.s, 22 * ui.s), dh = std::max(3.0f * ui.s, dw * 0.32f);
    for (int d = 0; d < std::min(g_area.doors, int32_t(AREA_DOORS)); ++d) {
        const AreaDoor& o = g_area.door[d];
        if (Room(o.room).sheet != g_cam.sheet || !(Room(o.room).state & AREA_SEEN)) continue;
        const ImVec2 c = v.Of({float(o.at.x), float(o.at.z)}), dir{float(o.dx) / 1024, float(o.dz) / 1024};
        const ImU32 col = o.state & AREA_DOOR_LOCKED ? c::kDown : c::kText;
        if (o.kind == AREA_KIND_LADDER) Ladder(c, dw, A(col));
        else if (o.kind == AREA_KIND_LIFT) Lift(c, dw, A(col));
        else {
            const ImVec2 a{-dir.y * dw * 0.5f, dir.x * dw * 0.5f}, b{dir.x * dh * 0.5f, dir.y * dh * 0.5f};
            const ImVec2 q[4] = {{c.x + a.x + b.x, c.y + a.y + b.y}, {c.x - a.x + b.x, c.y - a.y + b.y},
                                 {c.x - a.x - b.x, c.y - a.y - b.y}, {c.x + a.x - b.x, c.y + a.y - b.y}};
            ui.dl->AddConvexPolyFilled(q, 4, A(o.state & AREA_DOOR_USED || o.state & AREA_DOOR_LOCKED ? col : IM_COL32(8, 13, 23, 255)));
            ui.dl->AddPolyline(q, 4, A(col), ImDrawFlags_Closed, std::max(1.0f, 1.5f * ui.s));
        }
        if (o.state & AREA_DOOR_LOCKED) IconAt(ic::kLock, (c.x + dir.x * dw) / ui.s, (c.y + dir.y * dw) / ui.s, dw / ui.s, A(c::kDown));
        if (d == g_area.goal_door) ui.dl->AddCircle(c, dw * (0.8f + 0.25f * pulse), A(c::kGold), 0, th);
    }
    // what the game marks, in the rooms entered
    const float ms = std::clamp(unit * 1.1f, 20 * ui.s, 34 * ui.s);
    for (int m = 0; m < std::min(g_area.marks, int32_t(AREA_MARKS)); ++m) {
        const AreaMark& k = g_area.mark[m];
        if (!Drawn(k.room) || !(Room(k.room).state & AREA_SEEN)) continue;
        const ImVec2 c = v.Of({float(k.at.x), float(k.at.z)});
        const ImU32 col = k.kind == AREA_MARK_SAVE ? c::kPoints : c::kText;
        ui.dl->AddCircleFilled(c, ms * 0.55f, A(c::kInk, 0.9f), 0);
        IconAt(k.kind == AREA_MARK_SAVE ? ic::kFloppyDisk : ic::kStorefront, c.x / ui.s, c.y / ui.s, ms * 0.62f / ui.s, A(col));
    }
    for (int i = 0; i < n; ++i)
        if (Drawn(i)) Mark(v, i, ms * 0.9f);
    // the player, and in their room the containers when asked for
    ImVec2 me, dir;
    if (g_area.here >= 0 && Room(g_area.here).sheet == g_cam.sheet && Player(&me, &dir)) {
        if (xsgcfg::GetBool("display.minimap_chests"))
            for (int i = 0; i < std::min(MapMarks(), int32_t(MAP_MARKS)); ++i) {
                ImVec2 p;
                if (!MapChest(i, &p)) continue;
                float x = p.x, z = p.y;
                for (int t = 0; t < g_area.here_turn; ++t) { const float e = x; x = -z, z = e; }
                const ImVec2 c = v.Of({x * 8 + float(g_area.here_x), z * 8 + float(g_area.here_z)});
                IconAt(ic::kPackage, c.x / ui.s, c.y / ui.s, ms * 0.6f / ui.s, A(c::kGnosis));
            }
        const ImVec2 c = v.Of(me);
        if (box.has({c.x / ui.s, c.y / ui.s})) Pointer(c, dir, std::clamp(unit * 0.7f, 10 * ui.s, 18 * ui.s));
    }
}

/* ------------------------------------------------------------- the view's motion and input */
void Fit(const R& r, float* k) {
    ImVec2 lo, hi;
    if (!Bounds(&lo, &hi)) lo = hi = {0, 0};
    *k = std::min({(r.w - 80) / std::max(64.0f, hi.x - lo.x), (r.h - 80) / std::max(64.0f, hi.y - lo.y), 3.2f});
}

void Reset() {
    g_cam.place = g_area.place;
    g_cam.zoom = g_cam.zoom_want = 1;
    g_cam.drag = false;
    ImVec2 lo, hi;
    if (Bounds(&lo, &hi)) g_cam.want = {(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f};
    g_cam.at = g_cam.want;
    if (g_cam.sel < 0 || !Drawn(g_cam.sel)) {
        g_cam.sel = g_area.here >= 0 && Drawn(g_area.here) ? g_area.here : -1;
        for (int i = 0; i < std::min(g_area.n, int32_t(AREA_ROOMS)) && g_cam.sel < 0; ++i)
            if (Drawn(i)) g_cam.sel = i;
    }
}

void Input(const R& r, const View& v, float fit) {
    if (ui.block) return;
    const ImVec2 mouse = ui.nav.mouse;
    const bool over = r.has(mouse);
    // the d-pad and the stick go from room to room; the view follows the room chosen
    static const struct { Btn b; ImVec2 d; } kDir[] = {{kUp, {0, -1}}, {kDown, {0, 1}}, {kLeft, {-1, 0}}, {kRight, {1, 0}}};
    for (const auto& d : kDir)
        if (Hit(d.b) && g_cam.sel >= 0) {
            const int n = Neighbour(d.d);
            Chosen(n);
            if (n >= 0) {
                const ImVec2 m = Middle(n), s = v.Of(m);
                if (!r.in(r.w * 0.2f, r.h * 0.2f).has({s.x / ui.s, s.y / ui.s})) g_cam.want = m;
            }
        }
    if (Hit(kPrevSub)) g_cam.zoom_want = std::max(0.6f, g_cam.zoom_want / 1.35f);
    if (Hit(kNextSub)) g_cam.zoom_want = std::min(5.0f, g_cam.zoom_want * 1.35f);
    if (over && ui.nav.wheel != 0) {
        // the point under the pointer stays there
        const ImVec2 under = v.Back({mouse.x * ui.s, mouse.y * ui.s});
        const float was = g_cam.zoom;
        g_cam.zoom = g_cam.zoom_want = std::clamp(g_cam.zoom_want * std::pow(1.2f, ui.nav.wheel), 0.6f, 5.0f);
        const float f = was / g_cam.zoom;
        g_cam.at = g_cam.want = {under.x + (g_cam.at.x - under.x) * f, under.y + (g_cam.at.y - under.y) * f};
    }
    if (over && ui.nav.click) g_cam.drag = true, g_cam.moved = false, g_cam.last = g_cam.press = mouse;
    if (g_cam.drag && ui.nav.held) {
        const float k = fit * g_cam.zoom;
        g_cam.at.x -= (mouse.x - g_cam.last.x) / k, g_cam.at.y -= (mouse.y - g_cam.last.y) / k;
        g_cam.want = g_cam.at;
        g_cam.last = mouse;
        g_cam.moved |= std::fabs(mouse.x - g_cam.press.x) + std::fabs(mouse.y - g_cam.press.y) > 8;
    } else {
        if (g_cam.drag && !g_cam.moved) Chosen(RoomAt(v.Back({mouse.x * ui.s, mouse.y * ui.s})));   // a click, not a pan
        g_cam.drag = false;
    }
    if (Hit(kOk)) {    // back to where the player is
        ImVec2 me, dir;
        if (g_area.here >= 0 && Room(g_area.here).sheet == g_cam.sheet && Player(&me, &dir)) g_cam.want = me, Chosen(g_area.here);
    }
}

}  // namespace

/* ------------------------------------------------------------- what is shared */
void AreaInit(void* shm_base) {
    g_src = shm_base ? &reinterpret_cast<const MapShared*>(static_cast<const uint8_t*>(shm_base) + XSG_GPU_MAP_OFF)->area : nullptr;
}

void AreaPoll() {
    if (!g_src) return;
    const uint32_t s = __atomic_load_n(&g_src->h.seq, __ATOMIC_ACQUIRE);
    if ((s & 1) || s == g_seq) return;
    static MapArea copy;
    std::memcpy(static_cast<void*>(&copy), const_cast<const MapArea*>(g_src), sizeof copy);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&g_src->h.seq, __ATOMIC_RELAXED) != s) return;
    g_seq = s;
    copy.n = std::clamp(copy.n, int32_t(0), int32_t(AREA_ROOMS));
    copy.area[AREA_NAME - 1] = 0;
    for (AreaRoom& r : copy.room) r.name[AREA_NAME - 1] = 0;
    g_area = copy;
    g_have = g_area.n > 0;
}

bool AreaReady() { return g_have && g_area.ready > 0; }

bool AreaGoal(float* x, float* z) {
    if (!g_have || g_area.goal_door < 0 || g_area.goal_door >= AREA_DOORS) return false;
    // back from the sheet into the room the player is in
    const AreaDoor& o = g_area.door[g_area.goal_door];
    float px = float(o.at.x - g_area.here_x) / 8, pz = float(o.at.z - g_area.here_z) / 8;
    for (int t = 0; t < g_area.here_turn; ++t) { const float e = px; px = pz, pz = -e; }
    *x = px, *z = pz;
    return true;
}

void AreaView(const R& box, bool input, bool fresh) {
    if (!AreaReady()) { Empty(box, ic::kMapPin, "There is no map of this place."); return; }
    const int here_sheet = g_area.here >= 0 ? Room(g_area.here).sheet : 0;
    if (fresh || g_cam.place != g_area.place) g_cam.sheet = here_sheet, g_cam.sel = -1, Reset();
    Fill(box, IM_COL32(8, 13, 23, 200), 14);
    Edge(box, 14);
    float fit;
    Fit(box, &fit);
    const float ease = 1 - std::exp(-ui.dt * 10);
    g_cam.zoom += (g_cam.zoom_want - g_cam.zoom) * ease;
    if (!g_cam.drag) g_cam.at = {g_cam.at.x + (g_cam.want.x - g_cam.at.x) * ease, g_cam.at.y + (g_cam.want.y - g_cam.at.y) * ease};
    View v;
    v.mid = {box.cx() * ui.s, box.cy() * ui.s};
    v.k = fit * g_cam.zoom * ui.s;
    if (input) Input(box, v, fit);
    PushClip(box.in(2));
    Sheet(v, box);
    PopClip();
    ImVec2 lo, hi;
    if (!Bounds(&lo, &hi)) Text(kBody, box.cx(), box.cy(), c::kText3, "Nothing seen on this level yet.", kC);
}

const char* AreaName() { return g_have ? g_area.area : ""; }

int AreaSheets() { return g_have ? std::max(1, int(g_area.sheets)) : 0; }
int* AreaSheet() { return &g_cam.sheet; }
void AreaSheetChanged() { Reset(); }

/* The chosen room, and what is left in it */
void AreaRoomCard(const R& box) {
    R d = box;
    Panel(box);
    d = d.in(28, 22);
    if (!g_have || g_cam.sel < 0) return;
    const AreaRoom& r = Room(g_cam.sel);
    const bool seen = r.state & AREA_SEEN;
    const char* name = !seen ? "Not entered yet" : r.name[0] ? r.name : g_area.area[0] ? g_area.area : "A room";
    Text(kHead, d.x, d.y + 20, seen ? c::kText : c::kText3, name, kL, d.w);
    float y = d.y + 62;
    float x = d.x;
    if (r.state & AREA_HERE) x += Chip(x, y, "You are here", c::kText, c::kInk) + 10;
    if (r.state & AREA_GOAL) x += Chip(x, y, "Your goal", c::kGold, c::kInk) + 10;
    if (x > d.x) y += 58;
    if (!seen) {
        Para(kBody, d.x, y - 14, d.w, c::kText2, "A door you have seen leads here.");
        return;
    }
    auto row = [&](const char* label, int n, ImU32 col) {
        Text(kRow, d.x, y, c::kText2, label);
        Num(kNum, d.r(), y, col, n);
        y += 40;
    };
    const int total = r.found + r.left + r.lost;
    if (!total) {
        Text(kRow, d.x, y, c::kText2, "Nothing to find here.");
        y += 40;
    } else {
        row("Found", r.found, c::kText);
        row("Still to find", r.left, r.left ? c::kGnosis : c::kText3);
        if (r.lost) row("Lost for good", r.lost, c::kDown);
    }
    int doors = 0, used = 0, shut = 0;
    for (int i = 0; i < std::min(g_area.doors, int32_t(AREA_DOORS)); ++i)
        if (g_area.door[i].room == g_cam.sel) {
            ++doors;
            used += (g_area.door[i].state & AREA_DOOR_USED) != 0;
            shut += (g_area.door[i].state & AREA_DOOR_LOCKED) != 0;
        }
    char t[64];
    std::snprintf(t, sizeof t, shut ? "%d of %d ways used, %d shut" : "%d of %d ways used", used, doors, shut);
    if (doors) Text(kRow, d.x, y, c::kText2, t);
}

/* What the colours and marks are: side by side, as many as fit in a line */
void AreaLegend(const R& box) {
    float x = box.x, y = box.y + 16;
    auto item = [&](const char* label, auto&& draw) {
        const float w = 56 + TextW(kLabel, label) + 28;
        if (x > box.x && x + w > box.r()) x = box.x, y += 36;
        draw(x + 20, y);
        Text(kLabel, x + 48, y, c::kText2, label);
        x += w;
    };
    auto kind = [&](Kind k, const char* label) {
        item(label, [&](float cx, float cy) {
            ImU32 fill, line;
            Colours(k, &fill, &line);
            const R sw{cx - 18, cy - 12, 36, 24};
            if (fill >> 24) Fill(sw, A(fill));
            Stroke(sw, A(line), 2);
        });
    };
    const float s = 22 * ui.s;
    kind(kRoomLeft, "Finds left (a count)");
    kind(kRoomDone, "All found, every way tried");
    kind(kRoomMore, "More to look at");
    kind(kRoomDoor, "Not entered yet");
    item("Door used (hollow: not yet)", [&](float cx, float cy) { Fill({cx - 11, cy - 4, 22, 8}, A(c::kText)); });
    item("Shut, as far as seen", [&](float cx, float cy) { IconAt(ic::kLock, cx, cy, 24, A(c::kDown)); });
    item("Ladder", [&](float cx, float cy) { Ladder({cx * ui.s, cy * ui.s}, s, A(c::kText)); });
    item("Lift", [&](float cx, float cy) { Lift({cx * ui.s, cy * ui.s}, s, A(c::kText)); });
    item("Save point", [&](float cx, float cy) { IconAt(ic::kFloppyDisk, cx, cy, 24, A(c::kPoints)); });
    item("Shop", [&](float cx, float cy) { IconAt(ic::kStorefront, cx, cy, 24, A(c::kText)); });
    item("Your goal", [&](float cx, float cy) { IconAt(ic::kFlag, cx, cy, 24, A(c::kGold)); });
    item("Lost for good", [&](float cx, float cy) { IconAt(ic::kX, cx, cy, 22, A(c::kDown)); });
}

}  // namespace xsgui
