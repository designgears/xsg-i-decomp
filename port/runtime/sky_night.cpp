/*
 * A night sky over Kukai's streets for the third-person camera.  The game's own cameras there never look above the roofs, and the
 * rooms have nothing there: the free camera saw black.  Kukai lies in space (cf2020's sky, MC_KUK02 `utyuu`, is stars), so it
 * gets a dark sky with stars: a ball all round the camera, drawn with the room (map_1.c MapDraw) while that camera has the
 * picture.  Only its place is made here; the new engine paints it (sky_kinds.h NIGHT, port/gpu/sky.glsl), whatever its texture.
 * A renderer that knows no NIGHT (engine = ps2) shows the texture under a light so dim that it is a dark sky without stars.
 */
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>

#include "freecam.h"
#include "freecam_build.h"

using namespace freecam;

extern "C" unsigned char GameLoopState[];

namespace {

const int kMaps[] = {1302, 1306, 1319, 1323};       // cf2030, cf2070, cf2160, cf2210
constexpr float kRadius = 100;                      // round the camera (sky_kinds.h round): only so far that no wall of the room is behind it
constexpr int kAround = 32, kUp = 16;
constexpr float kDim = 12;                          // the light on it, of 128

constexpr size_t kStore = 128 * 1024;
alignas(16) uint8_t g_store[2][kStore];             // (in turn, as in freecam_patch.cpp)
int g_turn;
struct {
    const char* model = nullptr;
    int map = -1;
    const char* ball = nullptr;
} g_now;

/* A block of the room to lend its head (texture, GS state) and a texel it draws, whole: one it draws with the opaque ones, lit as
   painted (no normals: the light on the ball is its own) */
const char* Lender(const char* model, const Mat* mats, const float (*place)[4], Vtx* texel, const uint32_t** state) {
    for (int i = 0; i < Get<int>(model, kBlocks); ++i) {
        const char* const b = Block(model, i);
        if (!Get<uint16_t>(b, kIds) || !Solid(b) || Get<uint32_t>(b, kFlags) & kHidden) continue;
        bool found = false;
        Batches(b, [&](const Batch& t) {
            if (found || t.skin || !t.t || !t.rgba || t.normal) return;
            *texel = {Corner(b, mats, place, t, 0), t.at[0][3], t.t[0], {}, {}};
            *state = t.state, found = true;
        });
        if (found) return b;
    }
    return nullptr;
}

const char* Make(int map, const char* model, const Mat* mats, const float (*place)[4]) {
    Vtx texel;
    const uint32_t* state = nullptr;
    const char* const lender = Lender(model, mats, place, &texel, &state);
    if (!lender) return std::fprintf(stderr, "[sky] room %d: no block to lend a night sky its texture\n", map), nullptr;
    Build build(g_store[g_turn ^= 1], kStore, model, 1);
    uint8_t* const head = build.Begin(lender);
    if (!head) return nullptr;
    char name[32] = "xsg_night";                    // what sky_kinds.h knows it by
    std::memcpy(head, name, sizeof name);
    Writer& w = build.w;
    if (state) w.Word(0x01000101), w.Word(0x6c098000), w.Put(state, 144), w.Word(0x17000000);
    Strips out = {w, false, 1, {}};
    Bounds in;
    const auto at = [&](int i, int j) {             // the middle of the ball is the room's 0, 0 (sky_kinds.h x, z): it goes with the camera
        const float round = float(i) * 6.2831853f / kAround, up = float(j) * 3.1415927f / kUp - 1.5707963f;
        Vtx v = texel;
        v.p = {kRadius * std::cos(up) * std::sin(round), kRadius * std::sin(up), kRadius * std::cos(up) * std::cos(round)};
        v.c[0] = v.c[1] = v.c[2] = kDim, v.c[3] = 128;
        in.Add(v.p);
        return v;
    };
    for (int j = 0; j < kUp; ++j)
        for (int i = 0; i < kAround; ++i) {
            const Vtx a = at(i, j), b = at(i + 1, j), c = at(i, j + 1), d = at(i + 1, j + 1);
            if (j > 0) out.Add(a, c, b);            // (so that each goes on the strip of the one before)
            if (j + 1 < kUp) out.Add(c, b, d);
        }
    out.Flush();
    build.End(out.tris != 0, in);
    std::fprintf(stderr, "[sky] room %d: a night sky of %d triangles, with %.32s's texture %.32s%s\n", map, out.tris, lender, lender + kTexture,
                 w.full ? ", FULL" : "");
    return build.Finish();
}

}  // namespace

/* map_1.c: to be drawn with the room, or null */
extern "C" const void* xsg_sky_night(const void** place) {
    const int map = Get<short>(GameLoopState, 0x50);
    if (!xsg_freecam_on() || std::find(std::begin(kMaps), std::end(kMaps), map) == std::end(kMaps)) return nullptr;
    const char* const res = Get<const char*>(GameLoopState, 0x54);
    const char* const model = res ? Get<const char*>(res, 4) : nullptr;
    if (!model) return nullptr;
    if (model != g_now.model || map != g_now.map)
        g_now.model = model, g_now.map = map,
        g_now.ball = Make(map, model, reinterpret_cast<const Mat*>(model + Get<int>(model, kMatrices)), Get<const float (*)[4]>(res, 0));
    if (!g_now.ball) return nullptr;
    *place = g_now.ball + Get<int>(g_now.ball, kMatrices);
    return g_now.ball;
}
