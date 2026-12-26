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
#include <vector>

namespace xsgui {
using namespace pcui;

namespace {

const MapArea* g_src;
MapArea g_area;                    // the last whole copy
uint32_t g_seq = 1;
bool g_have;

const AreaPt& Pt(int i) { return g_area.pt[std::clamp(i, 0, AREA_PTS - 1)]; }

/* A room's ground as slices across: between two depths z (eighths) the stretch from a left to a right side, both straight.
   Made once a copy by the non-zero rule over the room's loops: outlines and holes run opposite ways, so holes stay out and
   storeys over each other stay filled (a concave filler draws a hull where an outline touches itself). */
struct Slice { float z0, z1, l0, r0, l1, r1; };
std::vector<Slice> g_slices[AREA_ROOMS];
ImVec2 g_mark[AREA_ROOMS];   // where a room's mark goes: its label, or the nearest middle of a slice when that lies outside (an L)

void Slices() {
    struct Side { float x0, z0, x1, z1; int w; };
    struct Cut { float mid, a, b; int w; };
    std::vector<Side> side;
    std::vector<Cut> cut;
    std::vector<float> zs;
    for (int i = 0; i < AREA_ROOMS; ++i) {
        g_slices[i].clear();
        if (i >= g_area.n) continue;
        const AreaRoom& r = g_area.room[i];
        side.clear(), zs.clear();
        for (int l = r.loop; l < r.loop + r.loops && l < AREA_LOOPS; ++l) {
            const AreaLoop& o = g_area.loop[l];
            for (int k = 0; k < o.n; ++k) {
                const AreaPt &a = Pt(o.pt + k), &b = Pt(o.pt + (k + 1) % o.n);
                zs.push_back(float(a.z));
                if (a.z < b.z) side.push_back({float(a.x), float(a.z), float(b.x), float(b.z), 1});
                else if (a.z > b.z) side.push_back({float(b.x), float(b.z), float(a.x), float(a.z), -1});
            }
        }
        std::sort(zs.begin(), zs.end());
        zs.erase(std::unique(zs.begin(), zs.end()), zs.end());
        for (size_t j = 0; j + 1 < zs.size(); ++j) {
            const float z0 = zs[j], z1 = zs[j + 1];
            cut.clear();
            for (const Side& e : side)
                if (e.z0 <= z0 && e.z1 >= z1) {
                    const float k = 1 / (e.z1 - e.z0), a = e.x0 + (e.x1 - e.x0) * (z0 - e.z0) * k, b = e.x0 + (e.x1 - e.x0) * (z1 - e.z0) * k;
                    cut.push_back({a + b, a, b, e.w});
                }
            std::sort(cut.begin(), cut.end(), [](const Cut& p, const Cut& q) { return p.mid < q.mid; });
            int wind = 0;
            size_t from = 0;
            for (size_t k = 0; k < cut.size(); ++k) {
                const int was = wind;
                wind += cut[k].w;
                if (!was && wind) from = k;
                else if (was && !wind) g_slices[i].push_back({z0, z1, cut[from].a, cut[k].a, cut[from].b, cut[k].b});
            }
        }
        const ImVec2 at{float(r.label.x), float(r.label.z)};
        g_mark[i] = at;
        float best = 1e30f;
        bool inside = false;
        for (const Slice& q : g_slices[i]) {
            const float t = (at.y - q.z0) / std::max(1e-3f, q.z1 - q.z0);
            if (t >= 0 && t <= 1 && at.x >= q.l0 + (q.l1 - q.l0) * t && at.x <= q.r0 + (q.r1 - q.r0) * t) inside = true;
            const ImVec2 m{(q.l0 + q.r0 + q.l1 + q.r1) * 0.25f, (q.z0 + q.z1) * 0.5f};
            const float d = (m.x - at.x) * (m.x - at.x) + (m.y - at.y) * (m.y - at.y);
            if (d < best) best = d, g_mark[i] = m;
        }
        if (inside) g_mark[i] = at;
    }
}

/* where the view looks, per place and level; reset when either changes */
struct Cam {
    int place = -1, sheet = -1;
    ImVec2 at{0, 0}, want{0, 0};   // the sheet's point (eighths) in the middle of the view: eased to want
    float zoom = 1, zoom_want = 1; // times the fit
    int sel = -1;                  // the room chosen (index of g_area.room)
    bool drag = false, moved = false;  // held on the view; it went further than a click does
    ImVec2 last{0, 0}, press{0, 0};
    double stepped = -10;          // when the d-pad or the keys last went to another room: its name shows for a while
} g_cam;

int g_lit = -1;    // the door of the way under the pointer on the room's card: lit on the map the next picture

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
    case kRoomLeft: *fill = IM_COL32(112, 40, 78, 215), *line = mapc::kFind; break;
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

int RoomAt(ImVec2 p) {
    for (int i = 0; i < std::min(g_area.n, int32_t(AREA_ROOMS)); ++i) {
        if (!Drawn(i)) continue;
        for (const Slice& q : g_slices[i]) {
            if (p.y < q.z0 || p.y > q.z1) continue;
            const float t = (p.y - q.z0) / std::max(1e-3f, q.z1 - q.z0);
            if (p.x >= q.l0 + (q.l1 - q.l0) * t && p.x <= q.r0 + (q.r1 - q.r0) * t) return i;
        }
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
void Outline(const View& v, const AreaLoop& l, ImU32 line, float th) {
    static ImVec2 p[AREA_PTS];
    const int n = std::clamp(int(l.n), 0, AREA_PTS);
    for (int i = 0; i < n; ++i) p[i] = v.Of({float(Pt(l.pt + i).x), float(Pt(l.pt + i).z)});
    if (n >= 3) ui.dl->AddPolyline(p, n, line, ImDrawFlags_Closed, th);
}

/* The room's ground, slice by slice; neighbours meet without a seam */
void Ground(const View& v, int i, ImU32 col) {
    ImDrawList* dl = ui.dl;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    for (const Slice& q : g_slices[i]) {
        dl->PrimReserve(6, 4);
        const ImDrawIdx b = ImDrawIdx(dl->_VtxCurrentIdx);
        dl->PrimWriteVtx(v.Of({q.l0, q.z0}), uv, col), dl->PrimWriteVtx(v.Of({q.r0, q.z0}), uv, col);
        dl->PrimWriteVtx(v.Of({q.r1, q.z1}), uv, col), dl->PrimWriteVtx(v.Of({q.l1, q.z1}), uv, col);
        dl->PrimWriteIdx(b), dl->PrimWriteIdx(ImDrawIdx(b + 1)), dl->PrimWriteIdx(ImDrawIdx(b + 2));
        dl->PrimWriteIdx(b), dl->PrimWriteIdx(ImDrawIdx(b + 2)), dl->PrimWriteIdx(ImDrawIdx(b + 3));
    }
}

}  // namespace

void MapLadder(ImVec2 c, float s, ImU32 col) {
    const float w = s * 0.32f, th = std::max(1.0f, s * 0.12f);
    ui.dl->AddLine({c.x - w, c.y - s * 0.5f}, {c.x - w, c.y + s * 0.5f}, col, th);
    ui.dl->AddLine({c.x + w, c.y - s * 0.5f}, {c.x + w, c.y + s * 0.5f}, col, th);
    for (int i = -1; i <= 1; ++i) ui.dl->AddLine({c.x - w, c.y + float(i) * s * 0.28f}, {c.x + w, c.y + float(i) * s * 0.28f}, col, th);
}
void MapLift(ImVec2 c, float s, ImU32 col) {
    const float h = s * 0.5f;
    ui.dl->AddRect({c.x - h, c.y - h}, {c.x + h, c.y + h}, col, 0, 0, std::max(1.0f, s * 0.1f));
    ui.dl->AddTriangleFilled({c.x, c.y - h * 0.75f}, {c.x - h * 0.45f, c.y - h * 0.1f}, {c.x + h * 0.45f, c.y - h * 0.1f}, col);
    ui.dl->AddTriangleFilled({c.x, c.y + h * 0.75f}, {c.x + h * 0.45f, c.y + h * 0.1f}, {c.x - h * 0.45f, c.y + h * 0.1f}, col);
}

const char* AreaWhyIcon(int why) {
    return why == AREA_WHY_STORY ? ic::kClock : why == AREA_WHY_SEGMENT ? ic::kHexagon : why == AREA_WHY_KEY ? ic::kKey
         : why == AREA_WHY_OTHER_SIDE ? ic::kSwap : ic::kLock;
}

namespace {

/* The kinds the player keeps on the maps ([display] map_*) */
bool Shown(const AreaDoor& o) { return xsgcfg::GetBool(o.kind == AREA_KIND_DOOR ? "display.map_doors" : "display.map_ladders"); }
bool Shown(const AreaMark& k) {
    return xsgcfg::GetBool(k.kind == AREA_MARK_SAVE ? "display.map_saves" : k.kind == AREA_MARK_SHOP ? "display.map_shops" : "display.map_machines");
}
const char* MarkIcon(int kind) { return kind == AREA_MARK_SAVE ? ic::kFloppyDisk : kind == AREA_MARK_SHOP ? ic::kStorefront : ic::kMonitor; }
void Pointer(ImVec2 c, ImVec2 dir, float s) {
    const ImVec2 tip{c.x + dir.x * s, c.y + dir.y * s}, side{-dir.y * s * 0.72f, dir.x * s * 0.72f};
    const ImVec2 back{c.x - dir.x * s * 0.75f, c.y - dir.y * s * 0.75f}, notch{c.x - dir.x * s * 0.35f, c.y - dir.y * s * 0.35f};
    const ImVec2 pts[4] = {tip, {back.x + side.x, back.y + side.y}, notch, {back.x - side.x, back.y - side.y}};
    ui.dl->AddPolyline(pts, 4, A(c::kInk, 0.9f), ImDrawFlags_Closed, std::max(1.0f, s * 0.28f));
    ui.dl->AddTriangleFilled(pts[0], pts[1], pts[2], A(c::kText));
    ui.dl->AddTriangleFilled(pts[0], pts[2], pts[3], A(c::kText));
}

float ArrowSize(const View& v) { return std::clamp(v.k * 8 * 0.7f, 10 * ui.s, 18 * ui.s); }

/* A room's ways out as its card lists them: one per doorway */
struct Way { int door, to, kind, state, why; float x, z, dx, dz; };

/* A door its script opens with a key item: the key's name once the party has it (not before: it would tell what comes) */
const char* KeyNeeded(int door) {
    static char t[96];
    for (int k = 0; k < std::min(g_area.keys, int32_t(AREA_KEYS)); ++k)
        if (g_area.key[k].room == door && g_area.key[k].name[0]) {
            // TR: %s is a key item's name as the game has it ("Master Key")
            TF(t, sizeof t, "Needs the %s", g_area.key[k].name);
            return t;
        }
    return _("Needs a key");
}
int Ways(int room, Way* way) {
    int ways = 0;
    for (int i = 0; i < std::min(g_area.doors, int32_t(AREA_DOORS)); ++i) {
        const AreaDoor& o = g_area.door[i];
        if (o.room != room || !Shown(o)) continue;
        const Way w{i, o.to, o.kind, o.state & (AREA_DOOR_USED | AREA_DOOR_LOCKED), o.why, float(o.at.x), float(o.at.z), float(o.dx), float(o.dz)};
        bool twin = false;      // two strips of one doorway
        for (int k = 0; k < ways; ++k)
            twin |= way[k].to == w.to && way[k].kind == w.kind && way[k].state == w.state && way[k].why == w.why;
        if (twin) continue;
        way[ways++] = w;
    }
    // shut ones first: the card lists as many as fit, and why a way is shut is what a player stuck in the room looks for
    std::stable_partition(way, way + ways, [](const Way& w) { return (w.state & AREA_DOOR_LOCKED) != 0; });
    return ways;
}

/* Where a way leads: which side of the room it is on, as the map shows it (the way through it says left or right against
   top or bottom: the middle of an L-shaped room says nothing), and where to as far as the player knows */
std::string WayLine(int room, const Way& w) {
    const AreaRoom& to = Room(w.to);
    const ImVec2 mid = Middle(room);
    const float ox = w.x - mid.x, oz = w.z - mid.y;
    const bool across = w.kind == AREA_KIND_DOOR ? std::fabs(w.dx) > std::fabs(w.dz) : std::fabs(ox) > std::fabs(oz);
    // TR: a way out of the room, on the map's card: its side as the map shows it, its kind, and %s where it leads (a room's
    // name, "a new room" or "a room you know")
    static const char* const kLine[3][4] = {{N_("Left door to %s"), N_("Right door to %s"), N_("Top door to %s"), N_("Bottom door to %s")},
                                            {N_("Left ladder to %s"), N_("Right ladder to %s"), N_("Top ladder to %s"), N_("Bottom ladder to %s")},
                                            {N_("Left lift to %s"), N_("Right lift to %s"), N_("Top lift to %s"), N_("Bottom lift to %s")}};
    const int side = across ? (ox < 0 ? 0 : 1) : (oz < 0 ? 2 : 3);
    const int what = w.kind == AREA_KIND_LADDER ? 1 : w.kind == AREA_KIND_LIFT ? 2 : 0;
    return TS(kLine[what][side], !(to.state & AREA_SEEN) ? _("a new room") : to.name[0] ? to.name : _("a room you know"));
}

/* Ways whose lines read alike get numbers, the same on the card and beside their signs on the map; 0: the line says enough */
void Numbers(int room, const Way* way, int ways, int* num) {
    std::string line[AREA_DOORS];
    for (int k = 0; k < ways; ++k) line[k] = WayLine(room, way[k]);
    int n = 0;
    for (int k = 0; k < ways; ++k) {
        num[k] = 0;
        for (int j = 0; j < ways && !num[k]; ++j)
            if (j != k && line[j] == line[k]) num[k] = ++n;
    }
}

/* A way's number on a gold disc, centred on (x, y) */
void WayNumber(float x, float y, int n) {
    char t[8];
    std::snprintf(t, sizeof t, "%d", n);
    const float k = std::max(0.8f, Least(kLabel));   // the disc as large as its figure needs
    ui.dl->AddCircleFilled({x * ui.s, y * ui.s}, 16.25f * k * ui.s, A(c::kGold), 0);
    TextAt(kLabel, k, x, y, A(c::kInk), t, kC);
}

/* A decoder not yet taken, where it is hidden: once its Segment Address is found, else only as a spoiler (what the containers hold) */
bool DecoderShown(const AreaRoom& r) {
    return r.decoder > 0 && !(r.decoder_state & AREA_SEG_DECODER) &&
           (r.decoder_state & AREA_SEG_ADDRESS || xsgcfg::GetBool("display.minimap_chests") || xsgcfg::GetBool("game.progress_show_all"));
}

/* A room's mark beside its middle: what its colour says once more; around it its Segment Address, its decoder, losses, the goal */
void Mark(const View& v, int i, float s) {
    const AreaRoom& r = Room(i);
    const Kind k = KindOf(i);
    const ImVec2 at = v.Of(g_mark[std::clamp(i, 0, AREA_ROOMS - 1)]);
    const float cx = at.x / ui.s, cy = at.y / ui.s, u = s / ui.s;
    ImU32 fill, line;
    Colours(k, &fill, &line);
    if (k == kRoomLeft) {
        char t[8];
        std::snprintf(t, sizeof t, "%d", int(r.left));
        const float n = std::max(u, 34 * Least(kNum)), w = std::max(n * 1.3f, TextAt(kNum, n / 30, 0, 0, 0, t) + n * 0.6f);
        Round({cx - w * 0.5f, cy - n * 0.62f, w, n * 1.24f}, A(mapc::kFind), n * 0.3f);
        TextAt(kNum, n / 34, cx, cy, A(c::kInk), t, kC);
    } else if (k == kRoomDone) {
        IconAt(ic::kCheckCircle, cx, cy, u * 1.2f, A(c::kHp));
    } else if (k == kRoomMore) {
        IconAt(ic::kMagnifyingGlass, cx, cy, u * 1.1f, A(line));
    } else {
        TextAt(kNum, std::max(u / 30, Least(kNum)), cx, cy, A(c::kText3), "?", kC);
    }
    if (r.lost > 0 && (r.state & AREA_SEEN)) IconAt(ic::kX, cx + u * 1.1f, cy - u * 0.6f, u * 0.8f, A(c::kDown));
    if (r.state & AREA_GOAL) IconAt(ic::kFlag, cx - u * 1.2f, cy - u * 0.7f, u * 1.0f, A(mapc::kGoal));
    if (r.segment > 0) {     // the prize behind a Segment Address: its number on a hexagon, shut until opened
        char t[8];
        std::snprintf(t, sizeof t, "%d", int(r.segment));
        const float sx = cx + u * 1.5f, sy = cy + u * 0.9f, n = std::max(u, 34 * Least(kMicro));
        const bool open = r.segment_state & AREA_SEG_OPENED;
        IconAt(ic::kHexagon, sx, sy, n * 1.5f, A(open ? c::kHp : c::kText2));
        TextAt(kMicro, n / 34, sx, sy, A(c::kInk), t, kC);
        if (!open) IconAt(ic::kLock, sx + n * 0.7f, sy + n * 0.5f, n * 0.7f, A(c::kDown));
    }
    if (DecoderShown(r)) {   // a decoder hidden here: a key with its address's number
        char t[8];
        std::snprintf(t, sizeof t, "%d", int(r.decoder));
        const float sx = cx - u * 1.5f, sy = cy + u * 0.9f;
        IconAt(ic::kKey, sx, sy, u * 1.3f, A(mapc::kFind));
        TextAt(kMicro, u / 34, sx + u * 0.85f, sy + u * 0.35f, A(mapc::kFind), t, kC);
    }
    if (r.state & AREA_HERE) {    // where the player is: a white tag over their arrow, over the room's mark without one
        float tx = cx, tb = cy - u * 1.15f;
        ImVec2 me, dir;
        if (Player(&me, &dir)) {
            const ImVec2 p = v.Of(me);
            tx = p.x / ui.s, tb = p.y / ui.s - ArrowSize(v) / ui.s - u * 0.45f;
        }
        const float n = std::max(u, 24 * Least(kMicro)), w = TextAt(kMicro, n / 22, 0, 0, 0, _("You")) + n * 0.8f;   // as large as its word
        const R tag{tx - w * 0.5f, tb - n * 0.95f, w, n * 0.95f};
        Round(tag, A(mapc::kYou), n * 0.2f);
        TextAt(kMicro, n / 24, tag.cx(), tag.cy(), A(c::kInk), _("You"), kC);
        Tri({tag.cx() - n * 0.22f, tag.b()}, {tag.cx() + n * 0.22f, tag.b()}, {tag.cx(), tag.b() + n * 0.3f}, A(mapc::kYou));
    }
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
            Ground(v, i, A(fill));
            // the player's room: its outline in their white, breathing; the others in their kind's colour
            const ImU32 edge = r.state & AREA_HERE ? Mix(mapc::kYou, line, 0.45f * pulse) : line;
            const float w = r.state & AREA_HERE ? th * 1.6f : pass ? th : th * 0.7f;
            for (int l = r.loop; l < r.loop + r.loops && l < AREA_LOOPS; ++l) Outline(v, g_area.loop[l], A(edge), w);
        }
    if (g_cam.sel >= 0 && Drawn(g_cam.sel) && g_cam.sel != g_area.here) {    // gold is the chosen room only; the player's has its white
        const AreaRoom& r = Room(g_cam.sel);
        for (int l = r.loop; l < r.loop + r.loops && l < AREA_LOOPS; ++l) Outline(v, g_area.loop[l], A(c::kGold), th * 1.2f);
    }
    // doors of the rooms entered: across the way through, solid once used, hollow while not tried, red where shut
    const float dw = std::clamp(unit * 0.7f, 6 * ui.s, 22 * ui.s), dh = std::max(3.0f * ui.s, dw * 0.32f);
    for (int d = 0; d < std::min(g_area.doors, int32_t(AREA_DOORS)); ++d) {
        const AreaDoor& o = g_area.door[d];
        if (Room(o.room).sheet != g_cam.sheet || !(Room(o.room).state & AREA_SEEN) || !Shown(o)) continue;
        const ImVec2 c = v.Of({float(o.at.x), float(o.at.z)}), dir{float(o.dx) / 1024, float(o.dz) / 1024};
        const ImU32 col = o.state & AREA_DOOR_LOCKED ? c::kDown : c::kText2;
        if (o.kind == AREA_KIND_LADDER) MapLadder(c, dw, A(col));
        else if (o.kind == AREA_KIND_LIFT) MapLift(c, dw, A(col));
        else {
            const ImVec2 a{-dir.y * dw * 0.5f, dir.x * dw * 0.5f}, b{dir.x * dh * 0.5f, dir.y * dh * 0.5f};
            const ImVec2 q[4] = {{c.x + a.x + b.x, c.y + a.y + b.y}, {c.x - a.x + b.x, c.y - a.y + b.y},
                                 {c.x - a.x - b.x, c.y - a.y - b.y}, {c.x + a.x - b.x, c.y + a.y - b.y}};
            ui.dl->AddConvexPolyFilled(q, 4, A(o.state & AREA_DOOR_USED || o.state & AREA_DOOR_LOCKED ? col : IM_COL32(8, 13, 23, 255)));
            ui.dl->AddPolyline(q, 4, A(col), ImDrawFlags_Closed, std::max(1.0f, 1.5f * ui.s));
        }
        if (o.state & AREA_DOOR_LOCKED) IconAt(AreaWhyIcon(o.why), (c.x + dir.x * dw) / ui.s, (c.y + dir.y * dw) / ui.s, dw / ui.s, A(c::kDown));
        if (d == g_area.goal_door) ui.dl->AddCircle(c, dw * (0.8f + 0.25f * pulse), A(mapc::kGoal), 0, th);
        if (d == g_lit) ui.dl->AddCircle(c, dw * (1.1f + 0.3f * pulse), A(c::kGold), 0, th * 1.3f);
    }
    // the chosen room's ways that read alike on its card: their numbers beside them, on the room's side
    if (g_cam.sel >= 0 && Drawn(g_cam.sel) && (Room(g_cam.sel).state & AREA_SEEN)) {
        Way way[AREA_DOORS];
        int num[AREA_DOORS];
        const int ways = Ways(g_cam.sel, way);
        Numbers(g_cam.sel, way, ways, num);
        const ImVec2 mid = v.Of(Middle(g_cam.sel));
        for (int k = 0; k < ways; ++k) {
            if (!num[k]) continue;
            const ImVec2 c = v.Of({way[k].x, way[k].z});
            const float dx = mid.x - c.x, dy = mid.y - c.y, l = std::max(1.0f, std::sqrt(dx * dx + dy * dy)), off = dw * 0.6f + 20 * ui.s;
            WayNumber((c.x + dx / l * off) / ui.s, (c.y + dy / l * off) / ui.s, num[k]);
        }
    }
    // what the game marks, in the rooms entered
    const float ms = std::clamp(unit * 1.1f, 20 * ui.s, 34 * ui.s);
    for (int m = 0; m < std::min(g_area.marks, int32_t(AREA_MARKS)); ++m) {
        const AreaMark& k = g_area.mark[m];
        if (!Drawn(k.room) || !(Room(k.room).state & AREA_SEEN) || !Shown(k)) continue;
        const ImVec2 c = v.Of({float(k.at.x), float(k.at.z)});
        const ImU32 col = k.kind == AREA_MARK_SAVE ? c::kPoints : c::kText2;
        ui.dl->AddCircleFilled(c, ms * 0.55f, A(c::kInk, 0.9f), 0);
        IconAt(MarkIcon(k.kind), c.x / ui.s, c.y / ui.s, ms * 0.62f / ui.s, A(col));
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
                IconAt(ic::kPackage, c.x / ui.s, c.y / ui.s, ms * 0.6f / ui.s, A(mapc::kFind));
            }
        const ImVec2 c = v.Of(me);
        if (box.has({c.x / ui.s, c.y / ui.s})) Pointer(c, dir, ArrowSize(v));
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
                g_cam.stepped = ui.t;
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

/* A room's name and what is left in it, beside the point `at` */
void Tip(const R& box, int i, ImVec2 at) {
    const AreaRoom& r = Room(i);
    const bool seen = r.state & AREA_SEEN;
    const char* name = !seen ? "" : r.name[0] ? r.name : "";
    const Kind k = KindOf(i);
    const std::string say = k == kRoomLeft ? TNS(r.left, "%d thing to find", "%d things to find", r.left)
                            : k == kRoomMore ? _("Doors not used yet") : k == kRoomDone ? _("Fully explored") : _("Not entered yet");
    const float w = std::max(TextW(kRowB, name), TextW(kLabel, say.c_str())) + 32, h = *name ? 78 : 48;
    R t{at.x + 22, at.y + 18, w, h};
    if (t.r() > box.r() - 8) t.x = at.x - 22 - w;
    if (t.b() > box.b() - 8) t.y = at.y - 18 - h;
    Round(t, A(IM_COL32(8, 13, 23, 240)), 8);
    Stroke(t, A(c::kLine), 1.5f);
    if (*name) Text(kRowB, t.x + 16, t.y + 26, c::kText, name);
    Text(kLabel, t.x + 16, *name ? t.y + 58 : t.cy(), k == kRoomLeft ? mapc::kFind : c::kText2, say.c_str());
}

/* The room under the pointer; with the d-pad or the keys, for a few seconds, the room gone to: told beside it */
void Pointed(const R& box, const View& v) {
    if (g_cam.drag || ui.block) return;
    if (ui.device == kMouse) {
        if (!box.has(ui.nav.mouse)) return;
        const int i = RoomAt(v.Back({ui.nav.mouse.x * ui.s, ui.nav.mouse.y * ui.s}));
        if (i >= 0) Tip(box, i, ui.nav.mouse);
    } else if (g_cam.sel >= 0 && Drawn(g_cam.sel) && ui.t - g_cam.stepped < 4) {
        const ImVec2 m = v.Of(Middle(g_cam.sel));
        if (box.has({m.x / ui.s, m.y / ui.s})) Tip(box, g_cam.sel, {m.x / ui.s, m.y / ui.s});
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
    Slices();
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

void AreaToHere() {
    if (!AreaReady()) return;
    g_cam.sheet = g_area.here >= 0 ? Room(g_area.here).sheet : 0, g_cam.sel = -1;
    Reset();
}

void AreaView(const R& box, bool input, bool fresh) {
    if (!AreaReady()) { Empty(box, ic::kMapPin, _("There is no map of this place.")); return; }
    if (fresh || g_cam.place != g_area.place) AreaToHere();
    Fill(box, IM_COL32(8, 13, 23, 200), 14);
    Edge(box, 14);
    float fit;
    Fit(box, &fit);
    const float ease = Follow(10);
    g_cam.zoom += (g_cam.zoom_want - g_cam.zoom) * ease;
    if (!g_cam.drag) g_cam.at = {g_cam.at.x + (g_cam.want.x - g_cam.at.x) * ease, g_cam.at.y + (g_cam.want.y - g_cam.at.y) * ease};
    View v;
    v.mid = {box.cx() * ui.s, box.cy() * ui.s};
    v.k = fit * g_cam.zoom * ui.s;
    if (input) Input(box, v, fit);
    PushClip(box.in(2));
    Sheet(v, box);
    if (input) Pointed(box, v);
    PopClip();
    g_lit = -1;    // the card lights it again while the pointer stays on the way
    ImVec2 lo, hi;
    if (!Bounds(&lo, &hi)) Text(kBody, box.cx(), box.cy(), c::kText3, _("Nothing seen on this level yet."), kC);
}

int AreaChosen() { return g_have ? g_cam.sel : -1; }

const char* AreaName() { return g_have ? g_area.area : ""; }
const char* AreaHereName() { return g_have && g_area.here >= 0 && g_area.here < g_area.n ? g_area.room[g_area.here].name : ""; }

int AreaSheets() { return g_have ? std::max(1, int(g_area.sheets)) : 0; }
int* AreaSheet() { return &g_cam.sheet; }
void AreaSheetChanged() { Reset(); }

/* The ways out of the player's room, back from the sheet into the room's own units */
int AreaHereWays(AreaWay* out, int max) {
    if (!g_have || g_area.here < 0 || g_area.here >= g_area.ready) return -1;
    int n = 0;
    for (int d = 0; d < std::min(g_area.doors, int32_t(AREA_DOORS)) && n < max; ++d) {
        const AreaDoor& o = g_area.door[d];
        if (o.room != g_area.here) continue;
        float px = float(o.at.x - g_area.here_x) / 8, pz = float(o.at.z - g_area.here_z) / 8, dx = float(o.dx) / 1024, dz = float(o.dz) / 1024;
        for (int t = 0; t < g_area.here_turn; ++t) {
            const float e = px, f = dx;
            px = pz, pz = -e, dx = dz, dz = -f;
        }
        out[n++] = {px, pz, dx, dz, o.kind, o.state, o.why, o.trigger};
    }
    return n;
}

/* The chosen room: its name, what is left in it, what stands there and where each of its ways leads, as many as fit */
void AreaRoomCard(const R& box) {
    Panel(box);
    if (!g_have || g_cam.sel < 0) return;
    const AreaRoom& r = Room(g_cam.sel);
    const bool seen = r.state & AREA_SEEN;
    Way way[AREA_DOORS];
    int num[AREA_DOORS];
    int ways = 0;
    bool has[4] = {};
    if (seen) {
        ways = Ways(g_cam.sel, way);
        Numbers(g_cam.sel, way, ways, num);
        for (int m = 0; m < std::min(g_area.marks, int32_t(AREA_MARKS)); ++m)
            if (g_area.mark[m].room == g_cam.sel && Shown(g_area.mark[m])) has[std::clamp(int(g_area.mark[m].kind), 0, 3)] = true;
    }
    const bool chips = (r.state & (AREA_HERE | AREA_GOAL)) != 0, stands = has[1] || has[2] || has[3];
    const int total = r.found + r.left + r.lost;
    const R d = box.in(28, 22);
    PushClip(box.in(2));
    const char* name = !seen ? _("Not entered yet") : r.name[0] ? r.name : g_area.area[0] ? g_area.area : _("A room");
    Text(kHead, d.x, d.y + 20, seen ? c::kText : c::kText3, name, kL, d.w);
    float y = d.y + 62, x = d.x;
    if (r.state & AREA_HERE) x += Chip(x, y, _("You are here"), c::kText, c::kInk) + 10;
    if (r.state & AREA_GOAL) x += Chip(x, y, _("Your goal"), mapc::kGoal, c::kInk) + 10;
    if (chips) y += 58;
    if (!seen) {
        Para(kBody, d.x, y - 14, d.w, c::kText2, _("A door you have seen leads here."));
        PopClip();
        return;
    }
    // the lines a list of names may take: three, fewer where the first way out would be pushed off the card, none when not
    // even one fits; `rows`: the rows of 40 still to come before what stands in it and the ways
    auto name_lines = [&](int rows) {
        const float below = rows * 40 + (stands ? 44 : 0) + (ways ? 40 + 64 - 18 : 0) + 6;
        return std::clamp(int((d.b() - below - y) / LineH(kLabel)), 0, 3);   // y moves by the lines and 6 (in `below`)
    };
    auto row = [&](const char* label, int n, ImU32 col) {
        Num(kNum, d.r(), y, col, n);
        Text(kRow, d.x, y, c::kText2, label, kL, d.w - TextW(kNum, std::to_string(n).c_str()) - 14);
        y += 40;
    };
    if (!total) {
        Text(kRow, d.x, y, c::kText2, _("Nothing to find here."), kL, d.w);
        y += 40;
    } else {
        row(_("Found"), r.found, c::kText);
        row(_("Still to find"), r.left, r.left ? mapc::kFind : c::kText3);
        // their names give away what the containers hold: only with the containers shown, or the Progress page's Show everything
        if (r.left && (xsgcfg::GetBool("display.minimap_chests") || xsgcfg::GetBool("game.progress_show_all"))) {
            std::string t;
            int named = 0;
            for (int i = 0; i < std::min(g_area.finds, int32_t(AREA_FINDS)); ++i)
                if (g_area.find[i].room == g_cam.sel && named++ < 6) t += (t.empty() ? "" : xsg_lang_sep()) + std::string(g_area.find[i].name);
            if (named > 6) t += TNS(named - 6, ", and %d more", ", and %d more", named - 6);
            if (!t.empty()) y += Para(kLabel, d.x, y - 14, d.w, mapc::kFind, t.c_str(),
                               std::max(1, name_lines((r.lost > 0) + (r.segment > 0) + DecoderShown(r)))) + 6;   // always a line: what is left matters more than a way
        }
        if (r.lost) row(_("Lost for good"), r.lost, c::kDown);
    }
    if (r.segment > 0) {
        char t[64];
        TF(t, sizeof t, "Segment Address %d", int(r.segment));
        Text(kRow, d.x, y, c::kText2, t);
        const int st = r.segment_state;
        Text(kRow, d.r(), y, st & AREA_SEG_OPENED ? c::kHp : c::kText3,
             st & AREA_SEG_OPENED ? _("Opened") : st & AREA_SEG_DECODER ? _("Decoder found") : _("Shut"), kRt);
        y += 40;
    }
    if (DecoderShown(r)) {
        char t[64];
        TF(t, sizeof t, "Decoder %d", int(r.decoder));
        Text(kRow, d.x, y, c::kText2, t);
        Text(kRow, d.r(), y, mapc::kFind, _("Hidden here"), kRt);
        y += 40;
    }
    for (int i = 0; i < std::min(g_area.shops, int32_t(AREA_SHOPS)); ++i) {     // its shop's stock now, as "Buy" lists it
        const AreaShop& s = g_area.shop[i];
        if (s.room != g_cam.sel) continue;
        char t[96];
        TFN(t, sizeof t, s.things, "%d thing", "%d things", int(s.things));
        Text(kRow, d.x, y, c::kText2, _("Shop sells"));
        Text(kRow, d.r(), y, c::kText, s.things < 0 ? _("Nothing for now") : t, kRt);
        y += 40;
        // as many names as the lines hold, the rest counted; none where they would push the ways out off (the count is above)
        const int lines = name_lines(0);
        std::vector<std::string> names;
        for (const char *p = s.names, *e; (e = std::strchr(p, '\n')) != nullptr; p = e + 1) names.emplace_back(p, e);
        std::string line;
        for (size_t k = lines ? names.size() : 0; k > 0 && line.empty(); --k) {
            std::string u;
            for (size_t j = 0; j < k; ++j) u += (j ? xsg_lang_sep() : "") + names[j];
            if (int(k) < s.things) u += TNS(s.things - int(k), ", and %d more", ", and %d more", s.things - int(k));
            if (k == 1 || Para(kLabel, d.x, 0, d.w, 0, u.c_str(), 99, false) <= LineH(kLabel) * (lines + 0.5f)) line = u;
        }
        if (!line.empty()) y += Para(kLabel, d.x, y - 14, d.w, c::kText, line.c_str(), lines) + 6;
    }
    if (stands) {      // what stands in it
        float cx = d.x;
        static const char* const kStand[4] = {"", N_("Save point"), N_("Shop"), N_("EVS point")};
        for (int k = 1; k < 4; ++k) {
            if (!has[k]) continue;
            IconAt(MarkIcon(k), cx + 12, y, 24, A(k == AREA_MARK_SAVE ? c::kPoints : c::kText2));
            cx += 32 + Text(kLabel, cx + 30, y, c::kText, _(kStand[k])) + 24;
        }
        y += 44;
    }
    // the count of the ways that do not fit sits on the heading's line, so it takes no row from them; no heading over none
    const int fit = std::max(0, int((d.b() - y - 40 + 18) / 64)), shown = std::min(ways, fit), more = ways - shown;
    if (shown) {
        Text(kLabel, d.x, y, c::kText3, _("Ways out"));
        if (more) {
            char t[96];
            TFN(t, sizeof t, more, "and %d more", "and %d more", more);
            Text(kLabel, d.r(), y, c::kText3, t, kRt);
        }
        y += 40;
    }
    for (int k = 0; k < shown; ++k) {
        const Way& w = way[k];
        const AreaRoom& to = Room(w.to);
        const ImU32 col = w.state & AREA_DOOR_LOCKED ? c::kDown : w.state & AREA_DOOR_USED ? c::kText3 : c::kText;
        if (w.kind == AREA_KIND_LADDER) MapLadder({(d.x + 12) * ui.s, y * ui.s}, 22 * ui.s, A(col));
        else if (w.kind == AREA_KIND_LIFT) MapLift({(d.x + 12) * ui.s, y * ui.s}, 22 * ui.s, A(col));
        else if (w.state & AREA_DOOR_LOCKED) IconAt(AreaWhyIcon(w.why), d.x + 12, y, 24, A(col));
        else if (w.state & AREA_DOOR_USED) Fill({d.x + 2, y - 4, 20, 8}, A(col));
        else Stroke({d.x + 2, y - 4, 20, 8}, A(col), 2);     // as the legend has it: hollow until used
        if (ui.device == kMouse && R{d.x, y - 22, d.w, 60}.has(ui.nav.mouse)) g_lit = w.door;
        const float nw = num[k] ? 40 : 0;
        if (num[k]) WayNumber(d.r() - 14, y, num[k]);
        const std::string place = WayLine(g_cam.sel, w);
        const char* state = !(w.state & AREA_DOOR_LOCKED) ? (w.state & AREA_DOOR_USED ? _("Used") : _("Not used yet"))
                            : w.why == AREA_WHY_STORY ? _("Opens later in the story")
                            : w.why == AREA_WHY_SEGMENT ? (to.segment_state & AREA_SEG_DECODER ? _("Open it with the decoder") : _("Needs its decoder"))
                            : w.why == AREA_WHY_KEY ? KeyNeeded(w.door)
                            : w.why == AREA_WHY_OTHER_SIDE ? _("Locked from the other side")
                                                        : _("Locked when you saw it");
        Text(kRow, d.x + 36, y, w.state & AREA_DOOR_USED ? c::kText2 : c::kText, place.c_str(), kL, d.w - 36 - nw);
        const float under = Step(kRow, kLabel, 27);   // the two lines apart as their sizes are
        Text(kLabel, d.x + 36, y + under, col, state, kL, d.w - 36);
        y += 37 + under;
    }
    PopClip();
}

/* What the colours and marks are: only those on the level shown, side by side, as many as fit in a line */
namespace {
/* What the level shown has of each thing the legend can name */
struct OnSheet {
    bool you, kind[4], used, fresh, why[5], ladder, lift, mark[4], goal, goal_door, segment, decoder, lost;
};
OnSheet Present() {
    OnSheet p{};
    p.you = g_area.here >= 0 && Room(g_area.here).sheet == g_cam.sheet;
    for (int i = 0; i < std::min(g_area.n, int32_t(AREA_ROOMS)); ++i) {
        if (!Drawn(i)) continue;
        const AreaRoom& r = Room(i);
        p.kind[KindOf(i)] = true;
        p.goal |= (r.state & AREA_GOAL) != 0;
        p.segment |= r.segment > 0;
        p.decoder |= DecoderShown(r);
        p.lost |= r.lost > 0 && (r.state & AREA_SEEN);
    }
    for (int d = 0; d < std::min(g_area.doors, int32_t(AREA_DOORS)); ++d) {
        const AreaDoor& o = g_area.door[d];
        if (Room(o.room).sheet != g_cam.sheet || !(Room(o.room).state & AREA_SEEN) || !Shown(o)) continue;
        if (o.kind == AREA_KIND_LADDER) p.ladder = true;
        else if (o.kind == AREA_KIND_LIFT) p.lift = true;
        if (o.state & AREA_DOOR_LOCKED) p.why[std::clamp(int(o.why), 0, 4)] = true;
        else if (o.kind == AREA_KIND_DOOR) (o.state & AREA_DOOR_USED ? p.used : p.fresh) = true;
        p.goal_door |= d == g_area.goal_door;
    }
    for (int m = 0; m < std::min(g_area.marks, int32_t(AREA_MARKS)); ++m) {
        const AreaMark& k = g_area.mark[m];
        if (Drawn(k.room) && (Room(k.room).state & AREA_SEEN) && Shown(k)) p.mark[std::clamp(int(k.kind), 0, 3)] = true;
    }
    return p;
}

constexpr float kStep = 44;     // the legend's lines

/* lines kStep apart; drawn or only measured: its last line's middle */
float Legend(const R& box, bool drawn) {
    const OnSheet on = Present();
    float x = box.x, y = box.y + 18;
    auto item = [&](bool shown, const char* label, auto&& draw) {
        if (!shown) return;
        const float w = 60 + TextW(kRow, label) + 36;
        if (x > box.x && x + w > box.r()) x = box.x, y += kStep;
        if (drawn) draw(x + 22, y), Text(kRow, x + 52, y, c::kText2, label);
        x += w;
    };
    auto kind = [&](Kind k, const char* label) {
        item(on.kind[k], label, [&](float cx, float cy) {
            ImU32 fill, line;
            Colours(k, &fill, &line);
            const R sw{cx - 20, cy - 13, 40, 26};
            if (fill >> 24) Fill(sw, A(fill));
            Stroke(sw, A(line), 2);
        });
    };
    const float s = 26 * ui.s;
    item(on.you, _("You are here"), [&](float cx, float cy) { Round({cx - 20, cy - 12, 40, 24}, A(mapc::kYou), 5); });
    kind(kRoomLeft, _("Room with things to find (how many)"));
    kind(kRoomMore, _("Room with doors not used yet"));
    kind(kRoomDone, _("Room fully explored"));
    kind(kRoomDoor, _("Room not entered yet"));
    item(on.used, _("Door you have used"), [&](float cx, float cy) { Fill({cx - 12, cy - 5, 24, 10}, A(c::kText2)); });
    item(on.fresh, _("Door not used yet"), [&](float cx, float cy) { Stroke({cx - 12, cy - 5, 24, 10}, A(c::kText2), 2); });
    item(on.why[0], _("Locked when you saw it"), [&](float cx, float cy) { IconAt(ic::kLock, cx, cy, 28, A(c::kDown)); });
    item(on.why[AREA_WHY_STORY], _("Opens later in the story"), [&](float cx, float cy) { IconAt(ic::kClock, cx, cy, 28, A(c::kDown)); });
    item(on.why[AREA_WHY_SEGMENT], _("Opens with its Segment Address"), [&](float cx, float cy) { IconAt(ic::kHexagon, cx, cy, 28, A(c::kDown)); });
    item(on.why[AREA_WHY_KEY], _("Opens with a key item"), [&](float cx, float cy) { IconAt(ic::kKey, cx, cy, 28, A(c::kDown)); });
    item(on.why[AREA_WHY_OTHER_SIDE], _("Unlocked from the other side"), [&](float cx, float cy) { IconAt(ic::kSwap, cx, cy, 28, A(c::kDown)); });
    item(on.ladder, _("Ladder"), [&](float cx, float cy) { MapLadder({cx * ui.s, cy * ui.s}, s, A(c::kText)); });
    item(on.lift, _("Lift"), [&](float cx, float cy) { MapLift({cx * ui.s, cy * ui.s}, s, A(c::kText)); });
    item(on.mark[AREA_MARK_SAVE], _("Save point"), [&](float cx, float cy) { IconAt(ic::kFloppyDisk, cx, cy, 28, A(c::kPoints)); });
    item(on.mark[AREA_MARK_SHOP], _("Shop"), [&](float cx, float cy) { IconAt(ic::kStorefront, cx, cy, 28, A(c::kText)); });
    // TR: EVS is the game's own name for this point (keep it); the words in brackets say what it is
    item(on.mark[AREA_MARK_EVS], _("EVS point (the simulator)"), [&](float cx, float cy) { IconAt(ic::kMonitor, cx, cy, 28, A(c::kText2)); });
    item(on.goal, _("Where to go next"), [&](float cx, float cy) { IconAt(ic::kFlag, cx, cy, 28, A(mapc::kGoal)); });
    item(on.goal_door, _("The way to go next"), [&](float cx, float cy) {
        ui.dl->AddCircle({cx * ui.s, cy * ui.s}, 11 * ui.s, A(mapc::kGoal), 0, std::max(1.5f, 2.6f * ui.s));
    });
    item(on.segment, _("Segment Address: a locked room with a prize"), [&](float cx, float cy) { IconAt(ic::kHexagon, cx, cy, 30, A(c::kText2)); });
    item(on.decoder, _("A decoder hidden here"), [&](float cx, float cy) { IconAt(ic::kKey, cx, cy, 28, A(mapc::kFind)); });
    item(on.lost, _("Something here is lost for good"), [&](float cx, float cy) { IconAt(ic::kX, cx, cy, 26, A(c::kDown)); });
    return x > box.x ? y : y - kStep;
}

}  // namespace

float AreaLegendHeight(const R& box) {
    const float last = Legend(box, false);
    return last < box.y ? 0 : last - box.y + 18 + 4;
}

void AreaLegend(const R& box) { Legend(box, true); }

}  // namespace xsgui
