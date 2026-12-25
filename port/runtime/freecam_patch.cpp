/*
 * The walls the rooms do not have.  Many are built like a stage: nothing stands where the game's own camera does, since
 * it never looks there.  The third-person camera does.  For those rooms freecam_rooms.h says which piece of the room to
 * put there: a stretch of a wall it has, with its texture and the light painted on it, turned round and repeated as far
 * as it is needed.  The pieces become a model like the room's own, read from it when the room is entered, and are drawn
 * with it (map_1.c MapDraw) while that camera has the picture.
 */
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "freecam.h"
#include "freecam_build.h"
#include "xsg_settings.h"

using namespace freecam;

namespace {

/* A box round the piece to copy, in its own directions: s along the wall, d away from it into the room, h up; and where
   it goes.  The origin of a frame is a point at the wall's foot, its angle the direction of d (degrees, 0 is +z, 90 +x) */
struct Piece {
    int map;
    float x, z, angle, s0, s1, d0, d1, h0, h1;  // the box, h in the room's own heights
    float to_x, to_y, to_z, to_angle;           // to_y: this much higher
    int from, to;                               // the repetitions: from * step .. to * step along s
    float step;                                 // 0: as long as the box
    float dim;                                  // how bright, 1 as it is
    int flags;                                  // 1: mirrored along s, 2: every other one mirrored, 4: only solid blocks;
                                                // 8: nothing to copy, the place is under the open sky (or in space) and stays so;
                                                // 16: a slice from the upper edge of a painted wall, pulled up to be to_y high, where it
                                                // has faded away;
                                                // 32: also with the game's camera, beside the 4:3 picture alone, while it is wider
                                                // and the new engine draws (where the room ends inside 16:9: cf2210's street)
};
const Piece kPieces[] = {
#include "freecam_rooms.h"
    {-1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0},
};

/* The model: two of them in turn, the last one may still be on its way to the screen when a room changes */
constexpr size_t kRoom = 1536 * 1024;
alignas(16) uint8_t g_store[2][kRoom];
int g_turn;
/* ... and those of flag 32 for the game's camera, apart: the third-person one may build its own meanwhile */
constexpr size_t kBeside = 512 * 1024;
alignas(16) uint8_t g_beside[2][kBeside];
int g_beside_turn;

struct Frame {
    float x, z, sn, cs;
    Frame(float x_, float z_, float deg) : x(x_), z(z_), sn(std::sin(deg * 3.14159265f / 180)), cs(std::cos(deg * 3.14159265f / 180)) {}
    /* d = (sn, cs), s = (cs, -sn): to the right for somebody who looks along d ... from above, z down */
    V3 In(V3 p) const { const float a = p.x - x, b = p.z - z; return {a * cs - b * sn, p.y, a * sn + b * cs}; }
    V3 Out(V3 q) const { return {x + q.x * cs + q.z * sn, q.y, z - q.x * sn + q.z * cs}; }
    V3 InDir(V3 p) const { return {p.x * cs - p.z * sn, p.y, p.x * sn + p.z * cs}; }
    V3 OutDir(V3 q) const { return {q.x * cs + q.z * sn, q.y, -q.x * sn + q.z * cs}; }
};

/* What of a triangle lies in the box */
int Clip(Vtx* v, const Piece& p) {
    int n = 3;
    const float lo[3] = {p.s0, p.h0, p.d0}, hi[3] = {p.s1, p.h1, p.d1};
    for (int axis = 0; axis < 3; ++axis)
        for (int side = 0; side < 2; ++side) {
            Vtx out[12];
            int m = 0;
            auto in = [&](const Vtx& a) { return side ? hi[axis] - At(a.p, axis) : At(a.p, axis) - lo[axis]; };
            for (int i = 0; i < n; ++i) {
                const Vtx &a = v[i], &b = v[(i + 1) % n];
                const float da = in(a), db = in(b);
                if (da >= 0) out[m++] = a;
                if ((da > 0 && db < 0) || (da < 0 && db > 0)) out[m++] = Between(a, b, da / (da - db));
            }
            if (m < 3) return 0;
            std::copy(out, out + m, v);
            n = m;
        }
    return n;
}

bool Test(int map, std::vector<Piece>& own) {    // [debug] freecam_patch: a file with such lines, to try them out
    const char* path = xsg_cfg("debug.freecam_patch");
    FILE* f = path && *path ? std::fopen(path, "r") : nullptr;
    if (!f) return false;
    char line[512];
    while (std::fgets(line, sizeof line, f)) {
        Piece p = {};
        const char* s = line;
        while (*s == ' ' || *s == '{' || *s == '\t') ++s;
        if (std::sscanf(s, "%d, %f, %f, %f, %f, %f, %f, %f, %f, %f, %f, %f, %f, %f, %d, %d, %f, %f, %d", &p.map, &p.x, &p.z, &p.angle, &p.s0, &p.s1, &p.d0,
                        &p.d1, &p.h0, &p.h1, &p.to_x, &p.to_y, &p.to_z, &p.to_angle, &p.from, &p.to, &p.step, &p.dim, &p.flags) == 19 && p.map == map)
            own.push_back(p);
    }
    std::fclose(f);
    return true;
}

/* A block's triangles as it has them, in the room: read once, for all pieces and their repeats */
struct Read {
    struct Tri { Vtx v[3]; int state; bool normals; };
    std::vector<Tri> tris;
    std::vector<const uint32_t*> states{nullptr};       // its texture is an atlas in many rooms, and batches between the others say which
    std::vector<int> first, last;                       // part of it to repeat; of each: where it is first, whether its last batch had normals
    void Of(const char* b, const Mat* mats, const float (*place)[4]) {
        tris.clear(), states.assign(1, nullptr), first.assign(1, 0), last.assign(1, 0);
        Batches(b, [&](const Batch& t) {
            if (t.state != states.back())
                first.push_back(int(std::find(states.begin(), states.end(), t.state) - states.begin())), states.push_back(t.state), last.push_back(0);
            if (t.skin || !t.t || !t.rgba) return;
            const int at = first.back();
            last[size_t(at)] = t.normal != nullptr;
            Vtx was[2] = {};
            for (uint32_t j = 0; j < t.n; ++j) {
                Vtx v = {Corner(b, mats, place, t, j), t.at[j][3], t.t[j], {}, {}};
                for (int c = 0; c < 4; ++c) v.c[c] = t.rgba[4 * j + size_t(c)];
                if (t.normal) {
                    v.n = Turn(mats[Get<uint16_t>(b, kIds) - 1], {t.normal[3 * j], t.normal[3 * j + 1], t.normal[3 * j + 2]});
                    if (place) v.n = Turn(place, v.n);
                }
                if (j >= 2) tris.push_back({{was[0], was[1], v}, at, t.normal != nullptr});
                was[0] = was[1], was[1] = v;
            }
        });
    }
};

float Size(const float m[4][4]) {          // how much a matrix makes things larger, at most
    float most = 0;
    for (int i = 0; i < 3; ++i) most = std::max(most, std::sqrt(m[i][0] * m[i][0] + m[i][1] * m[i][1] + m[i][2] * m[i][2]));
    return most;
}
/* Can the block's bounding sphere (in the room) touch the piece's box at all */
bool Touches(const Piece& p, V3 c, float r) {
    const V3 q = Frame(p.x, p.z, p.angle).In(c);
    r = r * 1.01f + 0.05f;
    return q.x > p.s0 - r && q.x < p.s1 + r && q.y > p.h0 - r && q.y < p.h1 + r && q.z > p.d0 - r && q.z < p.d1 + r;
}

}  // namespace

/* The model of the pieces for this room, or null.  *open: the camera may look and stand where there is nothing.  beside: only
   those of flag 32, for the game's camera */
const char* xsg_patch_build(int map, const char* model, const Mat* mats, const float (*place)[4], bool* open, bool beside) {
    std::vector<Piece> own;
    if (!Test(map, own))
        for (const Piece& p : kPieces)
            if (p.map == map) own.push_back(p);
    if (beside) own.erase(std::remove_if(own.begin(), own.end(), [](const Piece& p) { return !(p.flags & 32); }), own.end());
    const auto sky = std::remove_if(own.begin(), own.end(), [](const Piece& p) { return p.flags & 8; });
    *open = sky != own.end();
    own.erase(sky, own.end());
    if (own.empty()) return nullptr;

    int& turn = beside ? g_beside_turn : g_turn;
    turn ^= 1;
    const int blocks = Get<int>(model, kBlocks);
    Build build(beside ? g_beside[turn] : g_store[turn], beside ? kBeside : kRoom, model, blocks);
    Writer& w = build.w;
    int tris = 0;
    static Read read;
    std::vector<const Piece*> near;
    struct Cut { Vtx v[12]; int n; bool normals; };
    std::vector<Cut> cuts;

    for (int i = 0; i < blocks && !w.full; ++i) {
        const char* b = Block(model, i);
        if (!Get<uint16_t>(b, kIds) || (Get<uint32_t>(b, kFlags) & kHidden && !Kept(map, b))) continue;
        const float (*const m)[4] = mats[Get<uint16_t>(b, kIds) - 1];
        V3 c = Apply(m, {Get<float>(b, kSphere), Get<float>(b, kSphere + 4), Get<float>(b, kSphere + 8)});
        float r = Get<float>(b, kSphere + 12) * Size(m);
        if (place) c = Apply(place, c), r *= Size(place);
        near.clear();
        for (const Piece& p : own)
            if (!(p.flags & 4 && !Solid(b)) && !(p.flags & 16 && Get<uint32_t>(b, kMaterial) & 6) &&      // (what has holes would be in stripes)
                Touches(p, c, r))
                near.push_back(&p);
        if (near.empty() || !build.Begin(b)) continue;
        read.Of(b, mats, place);
        Bounds in;
        int here = 0;
        for (size_t state = 0; state < read.states.size(); ++state) {
            bool set = !read.states[state];
            for (const Piece* const pp : near) {
                const Piece& p = *pp;
                const Frame src(p.x, p.z, p.angle), dst(p.to_x, p.to_z, p.to_angle);
                const float step = p.step > 0 ? p.step : p.s1 - p.s0, mid = (p.s0 + p.s1) / 2;
                cuts.clear();
                for (const Read::Tri& t : read.tris) {
                    if (t.state != read.first[state]) continue;
                    Cut cut;
                    for (int k = 0; k < 3; ++k) {
                        cut.v[k] = t.v[k], cut.v[k].p = src.In(t.v[k].p);
                        if (t.normals) cut.v[k].n = src.InDir(t.v[k].n);
                    }
                    if ((cut.n = Clip(cut.v, p))) cut.normals = t.normals, cuts.push_back(cut);
                }
                if (!cuts.empty() && !set) w.Word(0x01000101), w.Word(0x6c098000), w.Put(read.states[state], 144), w.Word(0x17000000), set = true;
                for (int k = p.from; k <= p.to; ++k) {
                    const bool mirror = (p.flags & 1) != ((p.flags & 2) && (k & 1));
                    Strips out = {w, false, p.dim, {}};
                    for (Cut c : cuts) {
                        for (int m = 0; m < c.n; ++m) {
                            float s = c.v[m].p.x;
                            if (mirror) s = 2 * mid - s, c.v[m].n.x = -c.v[m].n.x;
                            float y = c.v[m].p.y + p.to_y;
                            if (p.flags & 16) {
                                const float up = (c.v[m].p.y - p.h0) / (p.h1 - p.h0);
                                y = p.h0 + up * p.to_y;
                                for (int q = 0; q < 3; ++q) c.v[m].c[q] *= 1 - up;
                            }
                            c.v[m].p = dst.Out({s + float(k) * step, y, c.v[m].p.z});
                            c.v[m].n = dst.OutDir(c.v[m].n);
                            in.Add(c.v[m].p);
                        }
                        out.normals = c.normals;
                        for (int m = 2; m < c.n; ++m) out.Add(c.v[0], c.v[m - 1], c.v[m]);
                    }
                    out.normals = read.last[size_t(read.first[state])] != 0;
                    out.Flush();
                    here += out.tris;
                }
            }
        }
        build.End(here != 0, in);
        if (w.full) break;
        tris += here;
    }
    std::fprintf(stderr, "[freecam] room %d: %d pieces%s, %d blocks, %d triangles, %u KB%s\n", map, int(own.size()), beside ? " beside 4:3" : "", build.made, tris,
                 unsigned((w.at - w.base) / 1024), w.full ? ", FULL" : "");
    return build.Finish();
}

/* eg_game.cpp: whether a block is one of those pieces, to be drawn beside the 4:3 picture alone */
extern "C" int xsg_patch_beside(const void* block) {
    const uint8_t* const b = static_cast<const uint8_t*>(block);
    return b >= g_beside[0] && b < g_beside[0] + sizeof g_beside;
}
