/*
 * The game's models as the third-person camera reads them (freecam_walls.cpp, freecam_patch.cpp): NmlModel and its blocks
 * (src/main/nml_model_set.h), each with one matrix and a list of VIF codes that hold its triangle strips, a batch each
 * (port/docs/VU1_PROGRAMS.md, sets 0 and 2).
 */
#ifndef XSG_FREECAM_MODEL_H
#define XSG_FREECAM_MODEL_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace freecam {

struct V3 { float x, y, z; };
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float At(V3 a, int i) { return i == 0 ? a.x : i == 1 ? a.y : a.z; }

using Mat = float[4][4];        // rows: the axes and the place, as the game has them
inline V3 Turn(const float m[4][4], V3 p) {
    return {m[0][0] * p.x + m[1][0] * p.y + m[2][0] * p.z, m[0][1] * p.x + m[1][1] * p.y + m[2][1] * p.z,
            m[0][2] * p.x + m[1][2] * p.y + m[2][2] * p.z};
}
inline V3 Apply(const float m[4][4], V3 p) { return Turn(m, p) + V3{m[3][0], m[3][1], m[3][2]}; }

template <class T> T Get(const void* p, size_t off) { T v; std::memcpy(&v, static_cast<const char*>(p) + off, sizeof v); return v; }

/* NmlModel, NmlModelBlock */
enum { kParts = 0x40, kBlocks = 0x44, kSamples = 0x48, kMatrices = 0x50, kOffsets = 0xB0 };
enum { kFlags = 0x20, kData = 0x24, kSize = 0x28, kIds = 0x30, kSphere = 0x90, kMaterial = 0xC0, kTex0 = 0x120, kClamp = 0x130, kTexture = 0x150, kHidden = 0x48 };

inline const char* Block(const char* model, int i) { return model + Get<int>(model, kOffsets + 4 * size_t(i)); }
inline bool Solid(const char* block) {  // drawn with the opaque ones (nmlModelEntry), not only blended: no light, no glass, no shadow
    return !(Get<uint32_t>(block, kMaterial) & 2) && (Get<uint64_t>(block, kMaterial) & 0x40004) != 0x40004;
}

/* Walls and ceilings the rooms have, but their scripts hide, because the game's own camera looks in from there
   (stage_2.c -> nmlModelSetPartsVisible).  Most are called so: ten (ceiling) or kabe (wall) and a number */
inline bool Kept(int map, const char* block) {
    static const struct { int map; const char* name; } kMore[] = {
        {39, "polySurface589"}, {39, "polySurface590"}, {41, "polySurface478"}, {41, "polySurface503"}, {41, "polySurface504"},
        {41, "polySurface505"}, {1403, "saisin_polySurface156"}, {1403, "polySurface253"}, {1403, "saisin_polySurface157"},
        {1103, "pCube143"}, {1103, "pCube178"}, {1103, "pCube161"}, {1103, "pCube167"}, {1104, "pPlane8"},
        {1305, "polySurface20"},
        {33, "polySurface399"}, {33, "polySurface463"}, {33, "polySurface460"}, {34, "polySurface399"},
        {34, "polySurface463"}, {34, "polySurface460"}, {35, "polySurface399"}, {35, "polySurface463"},
        {35, "polySurface460"}, {105, "polySurface21"}, {105, "new_obj"}, {105, "polySurface2633"}, {105, "new_obj2"},
        {105, "new_obj3"}, {105, "new_obj4"}, {105, "polySurface2723"}, {105, "polySurface2724"}, {105, "polySurface2631"},
        {105, "pCube20"}, {105, "pCube21"}, {105, "m_h_9"}, {105, "m_h_8"}, {105, "polySurface2646"},
        {105, "polySurface1512"}, {119, "polySurface21"}, {119, "new_obj"}, {119, "polySurface2633"}, {119, "new_obj2"},
        {119, "new_obj3"}, {119, "new_obj4"}, {119, "polySurface2723"}, {119, "polySurface2724"}, {119, "polySurface2631"},
        {119, "pCube20"}, {119, "pCube21"}, {119, "m_h_9"}, {119, "m_h_8"}, {119, "polySurface2646"},
        {119, "polySurface1512"},
    };
    const char* const s = block;
    const auto number = [](char c) { return !c || c == '_' || (c >= '0' && c <= '9'); };
    if (!std::strncmp(s, "ten", 3) && (number(s[3]) || !std::strncmp(s + 3, "jo", 2))) return true;
    if (!std::strncmp(s, "kabe", 4) && number(s[4])) return true;
    for (const auto& m : kMore)
        if (m.map == map && !std::strncmp(s, m.name, 32)) return true;
    return false;
}

/* ... and what it shows twice, whole and broken in the same place, where its camera does not look: the whole one goes */
inline bool Double(int map, const char* block) {
    return map == 50 && (!std::strncmp(block, "kabe02", 32) || !std::strncmp(block, "yuka03", 32));
}

struct Batch {
    uint32_t n;                 // vertices, one strip
    const float (*at)[4];       // x, y, z and the texture's s; set 2: bones from 4n on, weights from 5n on
    bool skin;                  // set 2
    const float* t;             // the texture's t; null: not known
    const uint8_t* rgba;        // null: not known
    const float* normal;        // three each; null: it has none
    const uint32_t* state;      // nine quadwords that switch the texture (the part of it to repeat) before it; null: as the block has it
};

/* Calls out(batch) for each batch of the block */
template <class F> void Batches(const char* block, F&& out) {
    static float mem[1024][4];
    static uint8_t have[1024];
    const uint32_t *head_at = nullptr, *state = nullptr;
    struct { const uint32_t *t, *c, *nrm; uint32_t tq, cq, nq, tn, cn, nn; } s = {};
    const uint32_t* w = reinterpret_cast<const uint32_t*>(block + Get<int>(block, kData));
    const uint32_t* const end = w + Get<int>(block, kSize) / 4;
    int cl = 1, wl = 1;
    std::memset(have, 0, sizeof have);
    while (w < end) {
        const uint32_t code = *w++, cmd = code >> 24 & 0x7f, num = code >> 16 & 0xff ? code >> 16 & 0xff : 256;
        if (cmd >= 0x60) {
            const int vn = cmd >> 2 & 3, vl = cmd & 3;
            const uint32_t words = (uint32_t(32 >> vl) * uint32_t(vn + 1) * num + 31) / 32, to = code & 0x3ff;
            if (w + words > end) return;
            if (cmd == 0x6c && !to) head_at = num == 9 ? w : nullptr;
            if (cmd == 0x6c)            // V4-32: header, places, bones, weights
                for (uint32_t i = 0; i < num; ++i) {
                    const uint32_t q = to + (cl > wl ? i / uint32_t(wl) * uint32_t(cl) + i % uint32_t(wl) : i);
                    if (q < 1024) std::memcpy(mem[q], w + 4 * i, 16), have[q] = 1;
                }
            else if (cmd == 0x60) s.t = w, s.tq = to, s.tn = num;
            else if (cmd == 0x6e) s.c = w, s.cq = to, s.cn = num;
            else if (cmd == 0x68) s.nrm = w, s.nq = to, s.nn = num;
            w += words;
            continue;
        }
        switch (cmd) {
        case 0x01: cl = int(code & 0xff), wl = std::max(1, int(code >> 8 & 0xff)); break;
        case 0x20: w += 1; break;
        case 0x30: case 0x31: w += 4; break;
        case 0x4a: w += num * 2; break;
        case 0x50: case 0x51: w += (code & 0xffff ? code & 0xffff : 65536) * 4; break;
        case 0x14: case 0x15: case 0x17: {
            uint32_t head[4];
            std::memcpy(head, mem[0], 16);
            const uint32_t n = head[0] & 0x7fff;
            if (have[0] && head[1] == 0x4000) state = head_at;
            if (have[0] && head[1] != 0x4000 && n >= 3 && n <= 160) {
                Batch b = {n, mem + 1, 1 + 6 * n <= 1024 && have[1 + 4 * n] && have[1 + 5 * n], nullptr, nullptr, nullptr, state};
                if (s.t && s.tq == 1 + n && s.tn == n) b.t = reinterpret_cast<const float*>(s.t);
                if (s.c && s.cq == 1 + 2 * n && s.cn == n) b.rgba = reinterpret_cast<const uint8_t*>(s.c);
                if (s.nrm && s.nq == 1 + 3 * n && s.nn == n) b.normal = reinterpret_cast<const float*>(s.nrm);
                out(static_cast<const Batch&>(b));
            }
            std::memset(have, 0, sizeof have);
            s = {};
            break;
        }
        default: break;
        }
    }
}

/* Where vertex i of a batch is.  mats: the model's matrices; place: where the model is, or null */
inline V3 Corner(const char* block, const Mat* mats, const float (*place)[4], const Batch& b, uint32_t i) {
    const uint16_t* const ids = reinterpret_cast<const uint16_t*>(block + kIds);
    V3 q = {b.at[i][0], b.at[i][1], b.at[i][2]};
    if (b.skin) {
        V3 s = {};
        for (int k = 0; k < 4; ++k) {
            int32_t at;
            std::memcpy(&at, &b.at[4 * b.n + i][k], 4);
            if (at < 732 || at >= 732 + 4 * 48) break;
            const uint16_t id = ids[(at - 732) / 4];
            if (!id) break;
            s = s + Apply(mats[id - 1], q) * b.at[5 * b.n + i][k];
        }
        q = s;
    }
    q = Apply(mats[ids[0] - 1], q);
    return place ? Apply(place, q) : q;
}

template <class F> void Triangles(const char* block, const Mat* mats, const float (*place)[4], F&& out) {
    if (!Get<uint16_t>(block, kIds)) return;
    Batches(block, [&](const Batch& b) {
        V3 p[2] = {};
        for (uint32_t i = 0; i < b.n; ++i) {
            const V3 q = Corner(block, mats, place, b, i);
            if (i >= 2) {
                const V3 c = Cross(p[1] - p[0], q - p[0]);
                if (Dot(c, c) > 1e-10f) out(p[0], p[1], q);
            }
            p[0] = p[1], p[1] = q;
        }
    });
}

}  // namespace freecam

#endif
