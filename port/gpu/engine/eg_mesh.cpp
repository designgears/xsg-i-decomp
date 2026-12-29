/*
 * A block's VIF codes into vertices and triangles, once.  The codes fill a batch's half of VU1 memory and start the program for
 * each strip (VU1_PROGRAMS.md, sections 1 and 2); here they fill a memory of their own, and what the program would find is read.
 */
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "eg_frame.h"
#include "eg_light.h"

namespace eg {
namespace {

struct Vif {
    uint32_t mem[1024][4] = {};
    uint32_t cl = 1, wl = 1, mask = 0, mode = 0, row[4] = {}, col[4] = {};

    /* An UNPACK's data; the words it takes */
    uint32_t Unpack(uint32_t code, const uint8_t* p) {
        const uint32_t cmd = code >> 24 & 0x7f, vn = cmd >> 2 & 3, vl = cmd & 3, num = code >> 16 & 0xff ? code >> 16 & 0xff : 256;
        const bool usn = code >> 14 & 1, masked = cmd >> 4 & 1;
        const uint32_t size = vn == 3 && vl == 3 ? 2 : (4u >> vl) * (vn + 1);
        uint32_t at = code & 0x3ff, cycle = 0, data = 0;
        for (uint32_t i = 0; i < num; ++i) {
            const bool has = cycle < cl || cl >= wl;        // (filling: writes beyond CL have no data)
            uint32_t v[4] = {};
            if (has) {
                const uint8_t* const q = p + size_t(data++) * size;
                for (uint32_t c = 0; c < 4; ++c) {
                    if (vn == 3 && vl == 3) {
                        uint16_t w;
                        std::memcpy(&w, q, 2);
                        v[c] = c == 3 ? uint32_t(w >> 15) << 7 : (w >> 5 * c & 31u) << 3;
                        continue;
                    }
                    const uint32_t from = vn ? c : 0;
                    if (from > vn) continue;
                    if (vl == 0) std::memcpy(&v[c], q + 4 * from, 4);
                    else if (vl == 1) { uint16_t w; std::memcpy(&w, q + 2 * from, 2); v[c] = usn ? w : uint32_t(int32_t(int16_t(w))); }
                    else v[c] = usn ? q[from] : uint32_t(int32_t(int8_t(q[from])));
                }
            }
            uint32_t* const o = mem[at & 1023];
            const uint32_t m = std::min(cycle, 3u);
            for (uint32_t c = 0; c < 4; ++c)
                switch (masked ? mask >> (8 * m + 2 * c) & 3 : 0) {
                case 0: o[c] = mode == 1 ? v[c] + row[c] : mode == 2 ? row[c] += v[c] : v[c]; break;
                case 1: o[c] = row[c]; break;
                case 2: o[c] = col[m]; break;
                }
            ++at;
            if (++cycle == wl) { cycle = 0; if (cl > wl) at += cl - wl; }
        }
        return (data * size + 3) / 4;
    }
};

float F(uint32_t v) { float f; std::memcpy(&f, &v, 4); return f; }

/* Normals for a room's strips, which have none: a corner's is that of all triangles that meet there within 40 degrees of its own strip's.
   Strips turn either way, so a neighbour's normal counts in the direction that fits. */
void Normals(Mesh& m) {
    struct V { float x, y, z; };
    auto dot = [](const V& a, const V& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    auto unit = [&](V a) { const float l = std::sqrt(dot(a, a)); return l > 0 ? V{a.x / l, a.y / l, a.z / l} : V{0, 0, 0}; };
    std::vector<V> face(m.index.size() / 3), own(m.v.size(), V{0, 0, 0});
    for (size_t i = 0; i < face.size(); ++i) {
        const float *const a = m.v[m.index[3 * i]].p, *const b = m.v[m.index[3 * i + 1]].p, *const c = m.v[m.index[3 * i + 2]].p;
        const V u = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, w = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        face[i] = {u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x};       // (as long as the triangle is large)
        for (int k = 0; k < 3; ++k) { V& o = own[m.index[3 * i + size_t(k)]]; o.x += face[i].x, o.y += face[i].y, o.z += face[i].z; }
    }
    std::unordered_map<uint64_t, std::vector<uint32_t>> at;     // the triangles at a place
    auto place = [&](uint32_t v) {
        uint64_t h = 0;
        for (int k = 0; k < 3; ++k) h = (h ^ uint64_t(int64_t(std::floor(m.v[v].p[k] * 1024.0f + 0.5f)))) * 0x9e3779b97f4a7c15ull, h ^= h >> 31;
        return h;
    };
    for (uint32_t i = 0; i < m.index.size(); ++i) at[place(m.index[i])].push_back(i / 3);
    for (uint32_t v = 0; v < m.v.size(); ++v) {
        const V n = unit(own[v]);
        V sum = {0, 0, 0};
        if (const auto it = at.find(place(v)); it != at.end())
            for (const uint32_t t : it->second) {
                const float c = dot(unit(face[t]), n);
                if (std::fabs(c) < 0.766f) continue;
                const float s = c < 0 ? -1.0f : 1.0f;
                sum.x += s * face[t].x, sum.y += s * face[t].y, sum.z += s * face[t].z;
            }
        const V o = unit(dot(sum, sum) > 0 ? sum : own[v]);
        m.v[v].w[0] = o.x, m.v[v].w[1] = o.y, m.v[v].w[2] = o.z;
    }
}
/* Painted evenly, and lighter than a wall in lamplight ever is; or called a lamp and not painted dark (it may be switched off) */
bool Glows(const Mesh& m) {
    const int named = NamedGlow(m.Name(), m.Texture());
    if (named < 0) return false;
    float least = 1e9f, most = 0, sum = 0;
    for (const Vertex& v : m.v) {
        const float l = std::max({v.c[0], v.c[1], v.c[2]});
        least = std::min(least, l), most = std::max(most, l), sum += l;
    }
    if (named > 0 && sum >= 60.0f * float(m.v.size())) return !m.v.empty();
    return !m.v.empty() && least >= 120.0f && most - least <= 8.0f;
}

/* MeshBox's bones and weights of a batch's vertices */
void Bones(const Vertex* v, uint32_t n, MeshBox* box) {
    box->bones = box->bones01 = 0, box->most[0] = box->most[1] = 0.0f;
    auto add = [&](uint32_t a) {
        const int i = int(a & 0x3ffu) - 732;
        if (i < 0 || i > 226 || box->bones == 0xff) return;        // (one beyond them is not read)
        for (uint8_t k = 0; k < box->bones; ++k) if (box->bone[k] == i) return;
        if (box->bones == 8) box->bones = 0xff;
        else box->bone[box->bones++] = int16_t(i);
    };
    auto weight = [](float w) { return std::isfinite(w) && w >= 0.0f ? w : NAN; };
    auto most = [](float& m, float x) { m = std::isnan(m) || std::isnan(x) ? NAN : std::max(m, x); };      // (a NaN stays)
    for (int pass = 0; pass < 2; ++pass) {
        for (uint32_t k = 0; k < n; ++k) {
            const uint32_t* b = v[k].b;
            if (pass == 0) {
                add(b[0] & 0xffff), add(b[1] & 0xffff);
                float z, w;
                std::memcpy(&z, &b[2], 4), std::memcpy(&w, &b[3], 4);
                most(box->most[1], weight(z) + weight(w));
                float sum = 0.0f;
                for (int s = 0; s < 4; ++s) {
                    sum += weight(v[k].w[s]);
                    if (s < 3 && !(b[s + 1] & 0xffff)) break;
                }
                most(box->most[0], sum);
            } else {
                for (int s = 1; s < 4 && (b[s] & 0xffff); ++s) add(b[s] & 0xffff);
            }
        }
        if (pass == 0) box->bones01 = box->bones;
    }
}

}  // namespace

void ParseMesh(Mesh& m, int layout) {
    m.layout = layout;
    m.v.clear(), m.index.clear(), m.runs.clear(), m.boxes.clear(), m.changes.clear(), m.morphs.clear(), m.keys.clear();
    static Vif vif;
    vif = Vif();
    int32_t change = -1;
    const uint8_t* const p = m.codes.data();
    const uint32_t end = uint32_t(m.codes.size() / 4);
    auto word = [&](uint32_t i) { uint32_t v; std::memcpy(&v, p + size_t(i) * 4, 4); return v; };
    for (uint32_t i = 0; i < end;) {
        const uint32_t code = word(i++), cmd = code >> 24 & 0x7f, imm = code & 0xffff, num = code >> 16 & 0xff ? code >> 16 & 0xff : 256;
        if (cmd >= 0x60) { i += vif.Unpack(code, p + size_t(i) * 4); continue; }
        switch (cmd) {
        case 0x01: vif.cl = imm & 0xff, vif.wl = std::max(1u, imm >> 8 & 0xff); continue;
        case 0x05: vif.mode = imm & 3; continue;
        case 0x20: vif.mask = word(i++); continue;
        case 0x30: for (auto& v : vif.row) v = word(i++); continue;
        case 0x31: for (auto& v : vif.col) v = word(i++); continue;
        case 0x4a: i += num * 2; continue;
        case 0x50: case 0x51: i += (imm ? imm : 65536) * 4; continue;
        case 0x14: case 0x15: case 0x17: break;
        default: continue;
        }
        const uint32_t* const head = vif.mem[0];
        if ((head[1] & 0xffff) == 0x4000) {     // registers (the texture's window, mostly), perhaps constants
            MeshChange c = {};
            for (int k = 0; k < 3; ++k) std::memcpy(c.ad[k], vif.mem[2 + k], 16);
            c.consts = (head[2] & 0xffff) == 0x4000;
            for (int k = 0; k < 4; ++k) std::memcpy(c.q[k], vif.mem[5 + k], 16);
            change = int32_t(m.changes.size());
            m.changes.push_back(c);
            continue;
        }
        const uint32_t n = head[0] & 0x7fff, keys = head[3] & 0xffff;
        if (n < 3 || n > 160) continue;
        const uint32_t base = uint32_t(m.v.size()), fill = head[2] & 0xffff;
        const uint32_t *const P = vif.mem[1], *const A = vif.mem[1 + n], *const C = vif.mem[1 + 2 * n], *const N3 = vif.mem[1 + 3 * n];
        for (uint32_t k = 0; k < n; ++k) {
            Vertex v = {};
            std::memcpy(v.p, P + 4 * k, 16);
            if (layout == kStrip) {
                std::memcpy(v.n, N3 + 4 * k, 12);
                v.n[3] = F(A[4 * k + 3]);
                for (int l = 0; l < 4; ++l) v.c[l] = float(int32_t(C[4 * k + l]));
                v.b[0] = A[4 * k] & 0xffff, v.b[1] = A[0] & 0xffff;     // a normal's number (EG_NORMALS), and the batch's first
            } else {
                std::memcpy(v.n, A + 4 * k, 16);
                std::memcpy(v.c, C + (k < fill ? 0 : 4 * k), 16);
                if (layout == kSkin) {
                    std::memcpy(v.b, vif.mem[1 + 4 * n + k], 16);
                    std::memcpy(v.w, vif.mem[1 + 5 * n + k], 16);
                } else {
                    std::memcpy(v.w, N3 + 4 * k, 12);
                }
            }
            m.v.push_back(v);
        }
        if (keys) {           // pairs of streams between keys: places and what follows them, or colours
            m.morphs.push_back({base, n, keys, uint32_t(m.keys.size())});
            const uint32_t from = 1 + 6 * n, all = 2 * n * (keys + 1);
            for (uint32_t k = 0; k < all; ++k) for (int l = 0; l < 4; ++l) m.keys.push_back(F(vif.mem[(from + k) & 1023][l]));
        }
        if (m.runs.empty() || m.runs.back().change != change) m.runs.push_back({uint32_t(m.index.size()), 0, change, uint32_t(m.boxes.size()), 0});
        MeshBox box = {uint32_t(m.index.size()), 3 * (n - 2), {INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};
        /* The strip's triangles turn the same way; the vertex that ends one in the strip comes first (it says whether the triangle
           is there where a program tests that by vertex). */
        for (uint32_t k = 2; k < n; ++k) {
            const uint32_t a = base + k, b = base + k - 2, c = base + k - 1;
            m.index.insert(m.index.end(), {a, k & 1 ? c : b, k & 1 ? b : c});
        }
        m.runs.back().n = uint32_t(m.index.size()) - m.runs.back().first;
        for (uint32_t k = 0; k < n; ++k)
            for (int l = 0; l < 3; ++l) {      // (a place that is not a number makes the box none, which stays so)
                const float x = m.v[base + k].p[l];
                box.lo[l] = std::isfinite(x) ? std::min(box.lo[l], x) : NAN, box.hi[l] = std::isfinite(x) ? std::max(box.hi[l], x) : NAN;
            }
        if (layout == kSkin) Bones(m.v.data() + base, n, &box);
        m.boxes.push_back(box), m.runs.back().boxes++;
    }
    if (layout == kStrip) Normals(m), m.glows = Glows(m);
    m.metal = NamedMetal(m.Name(), m.Texture()), m.stuff = NamedStuff(m.Name(), m.Texture());
}

}  // namespace eg
