/* The inspector: see inspect.h.
 *
 * A panel at the left in the menus' look, its tabs one list each: two lines a row, what it is over where it comes from.  The
 * chosen person (or the one a chosen script runs for) is marked in the picture, by a ring and, with the new engine, its outline.
 * Copy (R, the pad's X, Ctrl + C, or OK on the chosen row) puts the row on the clipboard as one line of text.
 *
 * The Lines tab's switches draw the room over the picture as lines, through the game's own camera (inspect_shared.h InsNow.cam):
 * the floor the leader walks on and where it ends (the minimap's plan, map_shared.h), the map's doors, the scripts' trigger areas
 * and the enemies' sight.  They stay while the panel is closed, and are drawn through what stands in front of them. */
#include "inspect.h"

#include "../menu/cfg.h"
#include "../pcui/app.h"
#include "../pcui/icons.h"
#include "../pcui/pcui.h"
#include "../pcui/ui.h"
#include "inspect_shared.h"
#include "map_shared.h"
#include "pm.h"
#include "pointer.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace xsgui {
using namespace pcui;

namespace {

InspectShared* g_sh;
const MapShared* g_map;
InsNow g_now;                  // the last whole copy
bool g_up;
double g_up_t = -1;
int g_tab;
uint32_t g_lines;              // INS_LINE_*: what the world is drawn with
double g_copied_t = -10;
double g_seen_t = -10;         // when the game's copy last changed
std::string g_copied;
R g_panel_r;

enum Tab { kRoom, kPeople, kScripts, kSound, kFiles, kLines, kTabs };
const char* const kTabNames[kTabs] = {N_("Room"), N_("People"), N_("Scripts"), N_("Sound"), N_("Files"), N_("Lines")};
List g_list[kTabs];

/* The game's, when it changed (the seqlock of hud_shared.h); true: it changed within the last second */
bool Read() {
    if (!g_sh) return false;
    for (int tries = 0; tries < 8; ++tries) {
        const uint32_t s = __atomic_load_n(&g_sh->now.h.seq, __ATOMIC_ACQUIRE);
        if (s & 1) continue;
        if (s == g_now.h.seq) break;
        static InsNow copy;
        std::memcpy(static_cast<void*>(&copy), const_cast<const InsNow*>(&g_sh->now), sizeof copy);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&g_sh->now.h.seq, __ATOMIC_RELAXED) != s) continue;
        g_now = copy, g_seen_t = ui.t;
        break;
    }
    return g_now.h.frame != 0 && ui.t - g_seen_t < 1;
}

/* One row: what it is, where it comes from, a tag at its right; the person to mark while it is chosen; its text to copy */
struct Item {
    std::string main, sub, tag;
    ImU32 tag_col = c::kText2;
    int mark = -1;
    bool head = false;
    uint32_t line = 0;         // a switch of the Lines tab (INS_LINE_*): OK turns it on or off
};

std::string Fmt(const char* f, ...) {
    char b[256];
    va_list a;
    va_start(a, f);
    std::vsnprintf(b, sizeof b, f, a);
    va_end(a);
    return b;
}
std::string Ago(uint32_t frame) {
    const double s = double(int32_t(g_now.h.frame - frame)) / 60.0;
    return s < 1 ? _("just now") : s < 60 ? TS("%.0f s ago", s) : TS("%.0f min ago", s / 60);
}
/* The room's facing as a compass: the game's 0 looks along +z, the angle grows to the right */
int Degrees(float rad) { return (int(std::lround(rad * 57.29578f)) % 360 + 360) % 360; }
const char* NameOf(int slot) {
    for (int i = 0; i < g_now.actors && i < INS_ACTORS; ++i)
        if (g_now.actor[i].slot == slot) return g_now.actor[i].name;
    return "";
}

void Room(std::vector<Item>& v) {
    const char* here = AreaHereName();
    v.push_back({g_now.scene[0] ? g_now.scene : "-", _("Room (its scene's name)"), AreaName()});
    if (here[0]) v.push_back({here, _("Room's name on the map")});
    if (g_now.map[0]) v.push_back({g_now.map, _("Map")});
    if (g_now.field)
        v.push_back({TS("%.2f, %.2f, %.2f   facing %d\xc2\xb0", g_now.x, g_now.y, g_now.z, Degrees(g_now.facing)), _("Leader's place (x, y, z in meters)")});
    Item h{_("Story flags that changed"), "", "", c::kText2, -1, true};
    v.push_back(h);
    if (!g_now.flags) v.push_back({_("None yet"), _("Since the inspector was turned on, or its lists cleared")});
    for (int i = 0; i < g_now.flags && i < INS_FLAGS; ++i) {
        const InsFlag& f = g_now.flag[i];
        Item it{f.count > 1 ? TS("Flag %d (%d bits): %d \xe2\x86\x92 %d", f.bit, f.count, f.was, f.now) : TS("Flag %d: %d \xe2\x86\x92 %d", f.bit, f.was, f.now),
                f.by[0] ? TS("Set by %s, %s", f.by, Ago(f.frame).c_str()) : TS("Set by the game, %s", Ago(f.frame).c_str())};
        v.push_back(it);
    }
}

void People(std::vector<Item>& v) {
    for (int i = 0; i < g_now.actors && i < INS_ACTORS; ++i) {
        const InsActor& a = g_now.actor[i];
        Item it;
        it.main = Fmt("%d  %s", a.slot, a.name[0] ? a.name : _("(no script)"));
        if (a.flags & INS_ACT_HELD) it.main += TS("   held by %d", a.parent);
        it.sub = TS("%s   %.2f, %.2f, %.2f   %d\xc2\xb0   motion %d", a.model[0] ? a.model : _("model not known"), a.x, a.y, a.z, Degrees(a.facing), a.motion);
        // TR: the tags of a person: mod (added by a mod), leader (the one the player walks), hidden (not on the screen)
        if (a.flags & INS_ACT_MOD) it.tag = _("mod"), it.tag_col = c::kGold;
        else if (a.flags & INS_ACT_LEADER) it.tag = _("leader"), it.tag_col = c::kHp;
        else if (a.flags & INS_ACT_HIDDEN) it.tag = _("hidden"), it.tag_col = c::kText3;
        it.mark = a.slot;
        v.push_back(it);
    }
    if (v.empty()) v.push_back({_("Nobody"), _("Nobody is in the room, or it is not a field.")});
}

void Scripts(std::vector<Item>& v) {
    for (int i = 0; i < g_now.threads && i < INS_THREADS; ++i) {
        const InsThread& t = g_now.thread[i];
        Item it;
        it.main = t.method[0] ? Fmt("%s.%s", t.cls[0] ? t.cls : "?", t.method) : std::string(t.cls[0] ? t.cls : "?");
        if (t.pc >= 0) it.main += TS("   at 0x%x", unsigned(t.pc));
        it.sub = t.actor >= 0 ? TS("For %d %s", t.actor, NameOf(t.actor)) : std::string(_("For the room"));
        it.sub += TS(", %d deep", t.depth);
        if (t.file[0]) it.sub += TS(", in %s", t.file);
        if (!t.depth) it.tag = _("idle"), it.tag_col = c::kText3;
        else if (t.waiting) it.tag = _("waits"), it.tag_col = c::kText3;
        it.mark = t.actor;
        v.push_back(it);
    }
    if (v.empty()) v.push_back({_("No script runs"), ""});
}

void Sound(std::vector<Item>& v) {
    for (int i = 0; i < g_now.sounds && i < INS_SOUNDS; ++i) {
        const InsSound& s = g_now.sound[i];
        Item it{s.file[0] ? s.file : _("(file not known)"),
                s.kind == INS_SND_MUSIC ? TS("Music, channel %d", s.channel) : s.kind == INS_SND_EFFECTS ? TS("Sound effects, bank %d", s.channel)
                                                                                                    : std::string(_("Streamed (a voice, music or a film)"))};
        if (s.mod) it.tag = _("mod"), it.tag_col = c::kGold;
        v.push_back(it);
    }
    if (v.empty()) v.push_back({_("Nothing is playing"), ""});
}

void Files(std::vector<Item>& v) {
    for (int i = 0; i < g_now.files && i < INS_FILES; ++i) {
        const InsFile& f = g_now.file[i];
        Item it{f.path};
        const bool stream = (f.kind & 0xff) == INS_FILE_STREAM;
        it.sub = stream ? TS("Streamed %s", Ago(f.frame).c_str()) : TS("Read %s", Ago(f.frame).c_str());
        if (f.size) it.sub += TS(", %s bytes", Group(f.size).c_str());
        if (f.kind & INS_FILE_MOD) it.sub += TS(", from %s", f.from), it.tag = _("mod"), it.tag_col = c::kGold;
        else if (f.kind & INS_FILE_TEXT) it.tag = _("mod text"), it.tag_col = c::kGold;
        v.push_back(it);
    }
    if (v.empty()) v.push_back({_("Nothing read yet"), _("Go through a door or talk to somebody.")});
}

void Lines(std::vector<Item>& v) {
    static const struct { uint32_t bit; const char* name; const char* sub; } kAll[] = {
        {INS_LINE_WALLS, N_("Walls"), N_("Where the floor ends: the leader cannot walk past these lines.")},
        {INS_LINE_FLOOR, N_("Floor"), N_("The triangles of the floor the leader walks on.")},
        {INS_LINE_DOORS, N_("Doors and triggers"), N_("The map's doors (green open, red shut), and the areas that start a script.")},
        {INS_LINE_SIGHT, N_("Enemies' sight"), N_("How far and how wide each enemy sees. Inside it, they come for the party.")},
    };
    for (const auto& o : kAll) {
        const bool on = g_lines & o.bit;
        Item it{_(o.name), _(o.sub), on ? _("On") : _("Off"), on ? c::kHp : c::kText3};
        it.line = o.bit;
        v.push_back(it);
    }
    v.push_back({_("Only in the field"), _("While the leader is yours to walk, with the modern interface.")});
}

std::vector<Item> Items() {
    std::vector<Item> v;
    switch (g_tab) {
    case kRoom: Room(v); break;
    case kPeople: People(v); break;
    case kScripts: Scripts(v); break;
    case kSound: Sound(v); break;
    case kFiles: Files(v); break;
    default: Lines(v); break;
    }
    return v;
}

void Copy(const Item& it) {
    std::string s = it.main;
    if (!it.sub.empty()) s += " | " + it.sub;
    if (!it.tag.empty()) s += " | " + it.tag;
#ifdef XSG_GPU_SDL
    SDL_SetClipboardText(s.c_str());
#endif
    g_copied = s, g_copied_t = ui.t;
    Sfx(PM_SFX_OK);
}

/* OK on a row: a switch goes on or off, anything else is copied */
void Activate(const Item& it) {
    if (!it.line) { Copy(it); return; }
    g_lines ^= it.line;
    if (g_sh) __atomic_store_n(&g_sh->lines, g_lines, __ATOMIC_RELEASE);
    Sfx(PM_SFX_OK);
}

/* ------------------------------------------------------------- the world as lines */
struct Seg { float a[3], b[3]; };
struct World {
    uint32_t seq = 0;
    int32_t room = -1;
    std::vector<Seg> floor, wall;              // every edge once; the edges only one triangle has
    std::vector<MapTri> trig;                  // the triangles of the scripts' triggers
} g_world;

/* The plan, when the game wrote a new one (the seqlock of hud_shared.h) */
void TakeWorld() {
    const MapPlan& src = g_map->plan;
    const uint32_t s = __atomic_load_n(&src.h.seq, __ATOMIC_ACQUIRE);
    if ((s & 1) || s == g_world.seq) return;
    const int32_t n = std::clamp(int32_t(src.n), 0, int32_t(MAP_TRIS)), room = src.room;
    static std::vector<MapTri> t;
    t.resize(size_t(n));
    std::memcpy(static_cast<void*>(t.data()), const_cast<const MapTri*>(src.tri), size_t(n) * sizeof(MapTri));
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&src.h.seq, __ATOMIC_RELAXED) != s) return;
    World w;
    w.seq = s, w.room = room;
    // corners are the same where their places are, to a sixty-fourth (as the minimap's)
    auto key = [](float x, float y, float z) {
        auto q = [](float v) { return uint64_t(int64_t(std::lround(v * 64)) & 0x1fffff); };
        return q(x) | q(y) << 21 | q(z) << 42;
    };
    std::unordered_map<uint64_t, std::pair<Seg, int>> edges;
    for (const MapTri& a : t) {
        if ((a.attr >> 8) & 0x1f) w.trig.push_back(a);
        for (int k = 0; k < 3; ++k) {
            const int k1 = (k + 1) % 3;
            const uint64_t p = key(a.x[k], a.y[k], a.z[k]), q = key(a.x[k1], a.y[k1], a.z[k1]);
            auto& e = edges[std::min(p, q) * 0x9E3779B97F4A7C15ull ^ std::max(p, q)];
            if (!e.second++) e.first = {{a.x[k], a.y[k], a.z[k]}, {a.x[k1], a.y[k1], a.z[k1]}};
        }
    }
    for (const auto& [k, e] : edges) {
        w.floor.push_back(e.first);
        if (e.second == 1) w.wall.push_back(e.first);
    }
    g_world = std::move(w);
}

/* The game camera's view of a point (mouse.cpp Project): x, y, w before the divide */
struct Clip { float x, y, w; };
Clip View(const float* p) {
    const float* m = g_now.view;
    return {p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12], p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13],
            p[0] * m[3] + p[1] * m[7] + p[2] * m[11] + m[15]};
}
constexpr float kNear = 0.1f;          // what is nearer the camera than this is cut off: behind it a point lands mirrored
ImVec2 Window(const HudFrame& f, const Clip& c) {
    const float gx = c.x / c.w * g_now.scale[0] + g_now.offset[0] - 1792, gy = c.y / c.w * g_now.scale[1] + g_now.offset[1] - 1824;
    return {f.gx + gx * f.gw / 512, f.gy + gy * f.gh / 448};
}
void Seg3(const HudFrame& f, const float* a, const float* b, ImU32 col, float th) {
    Clip p = View(a), q = View(b);
    if (p.w < kNear && q.w < kNear) return;
    auto cut = [](Clip& from, const Clip& to) {
        const float t = (kNear - from.w) / (to.w - from.w);
        from = {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, kNear};
    };
    if (p.w < kNear) cut(p, q);
    else if (q.w < kNear) cut(q, p);
    f.dl->AddLine(Window(f, p), Window(f, q), col, th);
}

void WorldDraw(const HudFrame& f) {
    if (!g_now.field || !g_now.cam) return;
    const float th = std::max(1.0f, f.h / 720.0f);
    // the plan's lines only while the game sends where the leader is in it: the player has the controls in this room
    bool plan = false;
    if (g_map && (g_lines & (INS_LINE_WALLS | INS_LINE_FLOOR | INS_LINE_DOORS))) {
        TakeWorld();
        const MapNow& src = g_map->now;
        static MapNow now;
        for (int tries = 0; tries < 8; ++tries) {
            const uint32_t s = __atomic_load_n(&src.h.seq, __ATOMIC_ACQUIRE);
            if (s & 1) continue;
            MapNow copy;
            std::memcpy(static_cast<void*>(&copy), const_cast<const MapNow*>(&src), sizeof copy);
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if (__atomic_load_n(&src.h.seq, __ATOMIC_RELAXED) != s) continue;
            now = copy;
            break;
        }
        const int32_t age = int32_t(g_now.h.frame - now.h.frame);
        plan = now.h.frame && age >= -2 && age <= 6 && now.room == g_world.room;
        if (plan && (g_lines & INS_LINE_DOORS))
            for (int i = 0; i < now.n && i < MAP_MARKS; ++i) {
                const auto& m = now.mark[i];
                if (m.kind != MAP_MARK_DOOR) continue;
                // across it at `turn`: its width runs square to that
                const float ax = std::cos(m.turn) * m.size, az = -std::sin(m.turn) * m.size, h = 2.2f;
                const float p[4][3] = {{m.x - ax, m.y, m.z - az}, {m.x + ax, m.y, m.z + az}, {m.x + ax, m.y + h, m.z + az}, {m.x - ax, m.y + h, m.z - az}};
                const ImU32 col = (m.state & MAP_DOOR_OPEN) ? c::kHp : c::kDown;
                for (int k = 0; k < 4; ++k) Seg3(f, p[k], p[(k + 1) % 4], col, th * 2);
            }
    }
    if (plan && (g_lines & INS_LINE_FLOOR))
        for (const Seg& s : g_world.floor) Seg3(f, s.a, s.b, IM_COL32(255, 255, 255, 80), th);
    if (plan && (g_lines & INS_LINE_DOORS))
        for (const MapTri& t : g_world.trig) {
            const bool off = t.attr & 0xe000;
            const ImU32 edge = off ? IM_COL32(170, 170, 170, 160) : c::kGold, fill = off ? IM_COL32(170, 170, 170, 30) : Fade(c::kGold, 0.22f);
            float p[3][3];
            Clip q[3];
            bool front = true;
            for (int k = 0; k < 3; ++k) p[k][0] = t.x[k], p[k][1] = t.y[k] + 0.02f, p[k][2] = t.z[k], q[k] = View(p[k]), front &= q[k].w >= kNear;
            if (front) f.dl->AddTriangleFilled(Window(f, q[0]), Window(f, q[1]), Window(f, q[2]), fill);
            for (int k = 0; k < 3; ++k) Seg3(f, p[k], p[(k + 1) % 3], edge, th);
        }
    if (plan && (g_lines & INS_LINE_WALLS))
        for (const Seg& s : g_world.wall) {
            // a fence a metre high along the edge, a post at each corner
            const float ta[3] = {s.a[0], s.a[1] + 1, s.a[2]}, tb[3] = {s.b[0], s.b[1] + 1, s.b[2]};
            const ImU32 col = IM_COL32(90, 200, 255, 230);
            Seg3(f, s.a, s.b, col, th * 2), Seg3(f, ta, tb, Fade(col, 0.6f), th), Seg3(f, s.a, ta, Fade(col, 0.6f), th);
        }
    if (g_lines & INS_LINE_SIGHT)
        for (int i = 0; i < g_now.actors && i < INS_ACTORS; ++i) {
            const InsActor& a = g_now.actor[i];
            if (a.sight <= 0 || (a.flags & INS_ACT_HIDDEN)) continue;
            // the fan on its floor: a direction `d` is (sin d, cos d) in x and z, as the game's angles go
            const float half = std::min(a.sight_width, 360.0f) * 0.5f / 57.29578f, y = a.y + 0.05f;
            const float at[3] = {a.x, y, a.z};
            constexpr int kSteps = 24;
            float was[3];
            for (int k = 0; k <= kSteps; ++k) {
                const float d = a.sight_dir - half + 2 * half * float(k) / kSteps;
                const float p[3] = {a.x + std::sin(d) * a.sight, y, a.z + std::cos(d) * a.sight};
                if (k) Seg3(f, was, p, c::kDown, th * 2);
                if ((k == 0 || k == kSteps) && half < 3.14f) Seg3(f, at, p, c::kDown, th * 2);
                std::copy_n(p, 3, was);
            }
        }
}

/* The person in the picture: a ring at its middle and its name beside it */
void Mark(const HudFrame& f, int slot) {
    for (int i = 0; i < g_now.actors && i < INS_ACTORS; ++i) {
        const InsActor& a = g_now.actor[i];
        if (a.slot != slot || !(a.flags & INS_ACT_SEEN)) continue;
        const float x = (f.gx + float(a.sx) / 16 * f.gw / 512) / ui.s, y = (f.gy + float(a.sy) / 16 * f.gh / 448) / ui.s;
        if (g_panel_r.has({x, y})) return;
        const float pulse = ui.motion ? 0.5f + 0.5f * float(std::sin(ui.t * 4)) : 1;
        Ring(x, y, 34 + 4 * pulse, Fade(c::kGold, 0.6f + 0.4f * pulse), 3);
        Disc(x, y, 4, c::kGold);
        const std::string s = Fmt("%d %s", a.slot, a.name);
        const float w = TextW(kLabel, s.c_str()) + 20;
        Round({x + 44, y - 16, w, 32}, IM_COL32(12, 18, 31, 220), 6);
        Text(kLabel, x + 54, y, c::kText, s.c_str());
        return;
    }
}

void Panel_(const R& p, const std::vector<Item>& items, bool fresh) {
    Panel(p);
    R in = p.in(22, 20);
    const R head = in.top(56, 6);
    Icon(kIcoM, ic::kMagnifyingGlass, head.x + 20, head.cy(), c::kGold);
    Text(kHead, head.x + 50, head.cy(), c::kText, _("Inspector"));
    if (!fresh) Text(kLabel, head.r() - 8, head.cy(), c::kText3, _("Waiting for the game"), kRt);
    int tab = g_tab;
    if (Tabs(in.top(46, 14), kTabNames, kTabs, &tab)) g_tab = tab;
    Line(in.x, in.y - 6, in.r(), in.y - 6, c::kLine, 1.5f);
    const R foot = in.bottom(40, 8);
    if (ui.t - g_copied_t < 2.5) Text(kLabel, foot.x + 8, foot.cy(), c::kUp, TS("Copied: %s", g_copied.c_str()).c_str(), kL, foot.w - 16);
    List& l = g_list[g_tab];
    l.sel = std::clamp(l.sel, 0, std::max(0, int(items.size()) - 1));
    const int act = ListRun(l, in, 62, int(items.size()), true, [&](int i, const R& r, Look look) {
        const Item& it = items[size_t(i)];
        if (it.head) {
            Heading(r.x + 16, r.b() - 14, it.main.c_str());
            return;
        }
        Slab(r.in(0, 1), look);
        const float tw = it.tag.empty() ? 0 : TextW(kMicro, it.tag.c_str()) + 22;
        Text(kRow, r.x + 16, r.y + 21, InkOf(look), it.main.c_str(), kL, r.w - 32 - tw);
        Text(kLabel, r.x + 16, r.y + 46, Ink2Of(look), it.sub.c_str(), kL, r.w - 32 - tw);
        if (tw > 0) {
            const R t{r.r() - 12 - tw, r.y + 10, tw, 26};
            Round(t, look == kFocus ? Fade(c::kInk, 0.18f) : Fade(it.tag_col, 0.16f), 5);
            Text(kMicro, t.cx(), t.cy(), look == kFocus ? c::kInk : it.tag_col, it.tag.c_str(), kC);
        }
    });
    if (act >= 0 && act < int(items.size()) && !items[size_t(act)].head) Activate(items[size_t(act)]);
}

}  // namespace

/* ------------------------------------------------------------- menu.cpp's */
void InspectInit(void* shm_base) {
    g_sh = shm_base ? reinterpret_cast<InspectShared*>(static_cast<uint8_t*>(shm_base) + XSG_GPU_INSPECT_OFF) : nullptr;
    g_map = shm_base ? reinterpret_cast<const MapShared*>(static_cast<const uint8_t*>(shm_base) + XSG_GPU_MAP_OFF) : nullptr;
    if (g_sh) __atomic_store_n(&g_sh->lines, 0u, __ATOMIC_RELEASE);
}
bool InspectReady() { return g_sh && xsgcfg::GetBool("display.inspector"); }
bool InspectUp() { return g_up; }
void InspectOpen(bool open) {
    if (open == g_up || (open && !InspectReady())) return;
    g_up = open;
    PointerMark(0);
    if (g_sh) {
        __atomic_store_n(&g_sh->want, open ? 1u : 0u, __ATOMIC_RELEASE);
    }
    if (!open) return;
    g_up_t = -1;
    ViewOpen();
}

void InspectDraw(const HudFrame& f) {
    if (!InspectReady()) { InspectOpen(false); return; }
    ViewBegin(f.dl, f.w, f.h, f.fb, f.now);
    if (g_up_t < 0) g_up_t = ui.t;
    const bool fresh = Read();
    if (Hit(kPrev)) g_tab = (g_tab + kTabs - 1) % kTabs, Sfx(PM_SFX_MOVE);
    if (Hit(kNext)) g_tab = (g_tab + 1) % kTabs, Sfx(PM_SFX_MOVE);
    const std::vector<Item> items = Items();
    List& l = g_list[g_tab];
    const Item* chosen = l.sel >= 0 && l.sel < int(items.size()) && !items[size_t(l.sel)].head ? &items[size_t(l.sel)] : nullptr;
    if (chosen && Hit(kAlt)) Activate(*chosen);
    if (Hit(kMenu) && g_sh) __atomic_add_fetch(&g_sh->gen, 1u, __ATOMIC_RELEASE), Sfx(PM_SFX_OK);
    const int mark = chosen && fresh ? chosen->mark : -1;
    PointerMark(mark >= 0 ? mark + 1 : 0);

    ui.a = Smooth(float(ui.t - g_up_t) / 0.14f);
    const float w = std::clamp(ui.W * 0.42f, 600.0f, 860.0f);
    g_panel_r = {ui.side - (1 - ui.a) * 24, 40, w, 940};
    if (mark >= 0) Mark(f, mark);
    Panel_(g_panel_r, items, fresh);
    // TR: Switch turns a line of the world on or off; Copy puts the row on the clipboard
    Hint(kAlt, chosen && chosen->line ? _("Switch") : _("Copy"));
    Hint(kPrev, _("Tab"));
    Hint(kNext, _("Tab"));
    Hint(kMenu, _("Clear lists"));
    Hint(kBack, _("Close"));
    HintsDraw({ui.side, 1000, ui.W - 2 * ui.side, 44});
    if (Hit(kBack)) InspectOpen(false);
    End();
}

bool InspectEvent(const SDL_Event& e) {
#ifdef XSG_GPU_SDL
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_C && (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
        PressNext(kAlt);
        return true;
    }
#endif
    return pcui::Event(e);
}

bool InspectLines() { return g_lines && InspectReady(); }
void InspectWorld(const HudFrame& f) {
    Read();
    WorldDraw(f);
}

void InspectPreview(const char* s) {
    if (std::strncmp(s, "inspect", 7)) return;
    s += 7;
    int n;
    if (!*s) InspectOpen(!g_up);
    else if (std::sscanf(s, " tab=%d", &n) == 1) g_tab = std::clamp(n, 0, kTabs - 1);
    else if (std::sscanf(s, " row=%d", &n) == 1) g_list[g_tab].sel = n;
    else if (std::sscanf(s, " lines=%d", &n) == 1 && g_sh) g_lines = uint32_t(n) & 15, __atomic_store_n(&g_sh->lines, g_lines, __ATOMIC_RELEASE);
}

}  // namespace xsgui
