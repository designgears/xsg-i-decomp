/* What the mouse can use in the field: field_use.h, port/docs/MOUSE.md.  The tests are the game's own
   (game.c checkTalk, checkItemBox, CheckGameSymbol; init_map_door.c CheckDoorSwitch), read from its records. */
#include "field_use.h"
#include "xsg_mouse.h"

#include <cmath>
#include <cstddef>
#include <cstring>

extern "C" {
extern char actor[];         // ActRecord actor[64] (src/main/act_1.h)
extern char MapUnit[];       // MapUnitSlot MapUnit[64] (src/main/map_2.h)
extern float D_004D7B94;     // checkItemBox: how far above or below her a box may be
extern float D_004D7B98;     // ... and how far off her facing
int GameFieldUseNow(void);   // game.c
int checkItemBoxDir(unsigned char* actor, void* box);   // game.c: she stands on the box's open side
int GameLocator(int k, float* a, float* b);             // call_java_method.c
int GameLocatorUseNow(void);
}

namespace {

constexpr int kCount = 64;
// ActRecord
constexpr size_t kActStride = 0xa70, kActGroup = 0x80, kActLive = 0x86, kActPos = 0x10, kActFacing = 0x54;
constexpr size_t kActFlags = 0x124, kActTalk = 0x9f4;
// MapUnitSlot (map_2.h, game.c ItemBoxView, init_map_door.h DoorUnit)
constexpr size_t kUnitStride = 0x300, kUnitPos = 0x10, kUnitMatrix = 0x80, kUnitSub = 0xa2, kUnitSerial = 0xa4;
constexpr size_t kUnitExtent = 0xb0, kUnitKind = 0x1a0;
constexpr size_t kDoorPos = 0xc0, kDoorLinked = 0x1a5, kDoorTrigger = 0x1c4;
constexpr uint32_t kUnitShown = 0x10000, kUnitBox = 0x08000000, kUnitSave = 0x20000000, kUnitShop = 0x40000000;
constexpr uint32_t kUnitDoor = 0x80000000u;

template <class T> T Get(const void* p, size_t off) {
    T v;
    std::memcpy(&v, static_cast<const char*>(p) + off, sizeof v);
    return v;
}
const char* Actor(int i) { return actor + size_t(i) * kActStride; }
const char* Unit(int i) { return MapUnit + size_t(i) * kUnitStride; }
const char* Me(const float* player) { return reinterpret_cast<const char*>(player) - kActPos; }

float NearDir(float a) {   // game.c nearDir: the angle's difference folded into -pi..pi
    a = std::fmod(a, 6.2831853f);
    if (a > 3.1415927f) a -= 6.2831853f;
    if (a < -3.1415927f) a += 6.2831853f;
    return a;
}
bool Facing(const float* player, float x, float z, float limit) {
    return std::fabs(NearDir(std::atan2(x - player[0], z - player[2]) - Get<float>(Me(player), kActFacing))) < limit;
}

// checkTalk's people: a talk, the talk flag, not her own party, on her floor
bool Person(int i, const float* player) {
    const char* a = Actor(i);
    return Get<int16_t>(a, kActLive) && Get<int32_t>(a, kActTalk) && (Get<int32_t>(a, kActFlags) & 0x10000) &&
           Get<uint8_t>(a, kActGroup) != Get<uint8_t>(Me(player), kActGroup) &&
           std::fabs(Get<float>(a, kActPos + 4) - player[1]) <= 2.0f;
}
// CheckGameSymbol's save points, shops and exits (symbol kinds 8 and 9)
bool Symbol(int i, const float* player) {
    const char* u = Unit(i);
    const uint32_t f = Get<uint32_t>(u, 0);
    const int16_t kind = Get<int16_t>(u, kUnitKind);
    return Get<int16_t>(u, kUnitSerial) != -1 && (f & kUnitShown) && ((f & (kUnitSave | kUnitShop)) || kind == 8 || kind == 9) &&
           std::fabs(Get<float>(u, kUnitPos + 4) - player[1]) <= 1.5f;
}
// checkItemBox's boxes and switches
bool Box(int i, const float* player) {
    const char* u = Unit(i);
    return Get<int16_t>(u, kUnitSerial) != -1 && (Get<uint32_t>(u, 0) & kUnitBox) && Get<uint8_t>(u, kUnitSub) == 0 &&
           std::fabs(Get<float>(u, kUnitPos + 4) - player[1]) <= D_004D7B94;
}
// a door that is shut (it opens as she comes near, or with CIRCLE facing it)
bool Door(int i, const float* player) {
    const char* u = Unit(i);
    return Get<int16_t>(u, kUnitSerial) != -1 && (Get<uint32_t>(u, 0) & kUnitDoor) && Get<int8_t>(u, kUnitSub) == 0 &&
           std::fabs(Get<float>(u, kDoorPos + 4) - player[1]) <= 2.0f;
}
void DoorPos(int i, float* x, float* z) {   // init_map_door.c CheckDoorPos: between a door's two leaves
    const char* u = Unit(i);
    *x = Get<float>(u, kDoorPos), *z = Get<float>(u, kDoorPos + 8);
    const int8_t link = Get<int8_t>(u, kDoorLinked);
    if (link >= 0 && link < kCount)
        *x -= (*x - Get<float>(Unit(link), kDoorPos)) * 0.5f, *z -= (*z - Get<float>(Unit(link), kDoorPos + 8)) * 0.5f;
}
// a locator CIRCLE fires (Check_Locater's button kinds): its type, its two points
int Spot(int k, float* a, float* b) {
    const int t = GameLocator(k, a, b);
    return t == 1 || t == 3 || t == 4 || t == 5 ? t : 0;
}
float BoxReach(const char* u) {   // checkItemBox: within the larger extent and a metre
    const float ex = Get<float>(u, kUnitExtent), ez = Get<float>(u, kUnitExtent + 8);
    return std::sqrt(std::fmax(ex, ez) * std::fmax(ex, ez) + 1.0f);
}

// an upright column on screen, from y0 to y1 at (x, z), r wide on either side: the pointer in it
bool InColumn(const uint8_t* cam, float x, float y0, float y1, float z, float r, float px, float py) {
    float fx, fy, hx, hy, ax, ay, bx, by;
    const float ym = (y0 + y1) * 0.5f;
    if (!FieldProject(cam, x, y0, z, &fx, &fy) || !FieldProject(cam, x, y1, z, &hx, &hy) ||
        !FieldProject(cam, x + r, ym, z, &ax, &ay) || !FieldProject(cam, x, ym, z + r, &bx, &by))
        return false;
    float cx, cy;
    FieldProject(cam, x, ym, z, &cx, &cy);
    const float w = std::fmax(14.0f, std::fmax(std::hypot(ax - cx, ay - cy), std::hypot(bx - cx, by - cy)));
    const float top = std::fmin(fy, hy) - 4, bot = std::fmax(fy, hy) + 6;
    if (py < top || py > bot) return false;
    const float t = (bot - top) > 1 ? (py - top) / (bot - top) : 0;
    return std::fabs(px - (hx + (fx - hx) * t)) <= w;
}

// a block on the floor seen from any side (above too): the pointer in the screen rectangle around its corners
bool InBlock(const uint8_t* cam, float x, float y0, float y1, float z, float r, float px, float py) {
    float l = 1e9f, t = 1e9f, rt = -1e9f, b = -1e9f;
    for (int k = 0; k < 8; ++k) {
        float sx, sy;
        if (!FieldProject(cam, x + (k & 1 ? r : -r), k & 2 ? y1 : y0, z + (k & 4 ? r : -r), &sx, &sy)) return false;
        l = std::fmin(l, sx), rt = std::fmax(rt, sx), t = std::fmin(t, sy), b = std::fmax(b, sy);
    }
    const float mx = std::fmax(4.0f, (14.0f - (rt - l) * 0.5f)), my = std::fmax(4.0f, (14.0f - (b - t) * 0.5f));
    return px >= l - mx && px <= rt + mx && py >= t - my && py <= b + my;
}

// where to stand for a box: on its open side, within reach, the nearest such spot to her
void BoxSpot(int i, const float* player, FieldUse* u) {
    const char* b = Unit(i);
    const float x = Get<float>(b, kUnitPos), y = Get<float>(b, kUnitPos + 4), z = Get<float>(b, kUnitPos + 8);
    const float r = std::fmax(0.5f, BoxReach(b) - 0.3f);
    u->x = x, u->z = z;
    float best = 1e9f;
    for (int k = 0; k < 16; ++k) {
        const float a = float(k) * 0.39269908f, sx = x + r * std::sin(a), sz = z + r * std::cos(a);
        alignas(16) unsigned char me[0x20] = {};
        const float at[4] = {sx, y, sz, 1.0f};
        std::memcpy(me + 0x10, at, sizeof at);
        if (!checkItemBoxDir(me, const_cast<char*>(b))) continue;
        const float d = std::hypot(sx - player[0], sz - player[2]);
        if (d < best) best = d, u->x = sx, u->z = sz;
    }
}

}  // namespace

FieldUse FieldUseAt(const uint8_t* cam, const float* player, int pick, float px, float py) {
    FieldUse u;
    float best = 1e9f;
    auto take = [&](int kind, int i, int id, float x, float z) {
        const float d = std::hypot(x - player[0], z - player[2]);
        if (d >= best) return;
        best = d;
        u = FieldUse();
        u.kind = kind, u.index = i, u.id = id, u.x = u.fx = x, u.z = u.fz = z;
    };
    const bool ids = pick >= 0;   // the engine draws object ids: a model is picked by its own pixels
    for (int i = 0; i < kCount; ++i) {
        if (!Person(i, player)) continue;
        const char* a = Actor(i);
        const float x = Get<float>(a, kActPos), y = Get<float>(a, kActPos + 4), z = Get<float>(a, kActPos + 8);
        if (ids && pick == i + 1) { best = 1e9f, take(kUsePerson, i, i + 1, x, z); break; }
        // an invisible one (a desk, a sign to read) has no pixels: by its column
        if ((!ids || !FieldIdDrawn(i + 1)) && InColumn(cam, x, y, y + 1.7f, z, 0.0f, px, py)) take(kUsePerson, i, i + 1, x, z);
    }
    if (u.kind == kUsePerson && ids && pick == u.index + 1) {
        // one behind a counter talks through an unseen stand-in at its front edge (the hotel's shopkeeper, cf2050):
        // she can never come within checkTalk's reach of the one drawn
        const float near = std::hypot(u.x - player[0], u.z - player[2]);
        for (int i = 0; i < kCount; ++i) {
            if (i == u.index || !Person(i, player) || FieldIdDrawn(i + 1)) continue;
            const float x = Get<float>(Actor(i), kActPos), z = Get<float>(Actor(i), kActPos + 8);
            if (std::hypot(x - u.x, z - u.z) < 1.3f && std::hypot(x - player[0], z - player[2]) < near) {
                u.index = i, u.id = i + 1, u.x = u.fx = x, u.z = u.fz = z;
                break;
            }
        }
        u.arrive = 0.95f;
        return u;
    }
    for (int i = 0; i < kCount; ++i) {
        const char* m = Unit(i);
        const float x = Get<float>(m, kUnitPos), y = Get<float>(m, kUnitPos + 4), z = Get<float>(m, kUnitPos + 8);
        const int id = XSG_OBJ_UNIT + i;
        const bool hit = ids && pick == id;
        if (hit) best = 1e9f;   // its own pixels win over any column
        if (Symbol(i, player)) {
            // the glowing block is see-through and may draw no id: also by its column
            if (hit || InColumn(cam, x, y, y + 1.6f, z, 0.45f, px, py)) take(kUseSymbol, i, id, x, z);
        } else if (Box(i, player)) {
            const float ey = Get<float>(m, kUnitExtent + 4);
            const float r = std::fmax(Get<float>(m, kUnitExtent), Get<float>(m, kUnitExtent + 8));
            if (hit || ((!ids || !FieldIdDrawn(id)) && InBlock(cam, x, y, y + std::fmax(0.6f, ey), z, r, px, py)))
                take(kUseBox, i, id, x, z);
        } else if (Door(i, player)) {
            float dx, dz;
            DoorPos(i, &dx, &dz);
            const float ey = Get<float>(m, kUnitExtent + 4), ex = Get<float>(m, kUnitExtent);
            if (InColumn(cam, dx, Get<float>(m, kDoorPos + 4), Get<float>(m, kDoorPos + 4) + std::fmin(3.0f, 2 * ey), dz, ex, px, py))
                take(kUseDoor, i, 0, dx, dz);
        }
        if (hit) break;
    }
    int high = -1;           // a line whose taller column holds the pointer: the Foundation's island map floats its
    float high_x = 0, high_z = 0;   // entrance signs 2.5 to 3.3 over their lines; taken only when the click hits nothing else
    for (int k = 0; k < 50; ++k) {   // the floor's button locators: a column over the line's middle or the region
        float a[3], b[3];
        const int t = GameLocator(k, a, b);
        if (!t) break;
        if (!Spot(k, a, b) || std::fabs(a[1] - player[1]) > 2.0f) continue;
        const float half = std::hypot(b[0] - a[0], b[2] - a[2]) * (t == 1 ? 0.5f : 1.0f);
        const float cx = t == 1 ? (a[0] + b[0]) * 0.5f : a[0], cz = t == 1 ? (a[2] + b[2]) * 0.5f : a[2];
        if (u.kind != kUsePerson || pick != u.index + 1) {
            if (InColumn(cam, cx, a[1], a[1] + 1.6f, cz, std::fmin(half, 1.5f), px, py)) take(kUseSpot, k, 0, cx, cz);
            else if (high < 0 && InColumn(cam, cx, a[1], a[1] + 3.6f, cz, std::fmin(half, 1.5f), px, py))
                high = k, high_x = cx, high_z = cz;
        }
    }
    if (!u.kind && high >= 0) take(kUseSpot, high, 0, high_x, high_z);
    if (u.kind == kUsePerson) u.arrive = 0.95f;
    else if (u.kind == kUseSpot) u.arrive = 0.3f;
    else if (u.kind == kUseSymbol) u.arrive = 0.25f;
    else if (u.kind == kUseBox) BoxSpot(u.index, player, &u), u.arrive = 0.3f;
    else if (u.kind == kUseDoor) u.arrive = std::fmax(0.6f, Get<float>(Unit(u.index), kDoorTrigger) - 0.5f);
    return u;
}

void FieldUseIds(const float* player, uint32_t* bits) {
    for (int i = 0; i < kCount; ++i) {
        if (Person(i, player)) bits[i >> 5] |= 1u << (i & 31);
        if (Symbol(i, player) || Box(i, player)) {
            const int b = XSG_OBJ_UNIT + i - 1;
            bits[b >> 5] |= 1u << (b & 31);
        }
    }
}

bool FieldUseStill(const FieldUse& u, const float* player) {
    switch (u.kind) {
    case kUsePerson: return Person(u.index, player);
    case kUseSymbol: return Symbol(u.index, player);
    case kUseBox: return Box(u.index, player);
    case kUseDoor: return Door(u.index, player);
    case kUseSpot: {
        float a[3], b[3];
        return Spot(u.index, a, b) != 0;
    }
    }
    return false;
}

bool FieldUseReady(const FieldUse& u, const float* player) {
    const int now = GameFieldUseNow();
    switch (u.kind) {
    case kUsePerson: return now == u.index + 1;
    case kUseBox: return now == 65 + u.index;
    case kUseSymbol: {   // CheckGameSymbol: within 0.7 of it (the flag it set names no unit)
        const char* m = Unit(u.index);
        const float dx = Get<float>(m, kUnitPos) - player[0], dy = Get<float>(m, kUnitPos + 4) - player[1],
                    dz = Get<float>(m, kUnitPos + 8) - player[2];
        return now == -1 && dx * dx + dy * dy + dz * dz < 0.49f;
    }
    case kUseSpot: return GameLocatorUseNow() == u.index + 1;
    case kUseDoor:   // CheckDoorSwitch: near, facing it, and CIRCLE would do nothing else
        return now == 0 && std::hypot(u.fx - player[0], u.fz - player[2]) < Get<float>(Unit(u.index), kDoorTrigger) &&
               Facing(player, u.fx, u.fz, 1.04719758f);
    }
    return false;
}
