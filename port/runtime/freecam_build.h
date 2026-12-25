/*
 * A model like the room's own, made while the game runs: the walls it does not have (freecam_patch.cpp), the edges of its
 * sky (sky_hull.cpp).  Its blocks are the room's, with other triangles: same textures, painted light, fog.
 */
#ifndef XSG_FREECAM_BUILD_H
#define XSG_FREECAM_BUILD_H

#include <vector>

#include "freecam_model.h"

namespace freecam {

struct Vtx { V3 p; float s, t; float c[4]; V3 n; };
inline Vtx Between(const Vtx& a, const Vtx& b, float k) {
    Vtx v = {a.p + (b.p - a.p) * k, a.s + (b.s - a.s) * k, a.t + (b.t - a.t) * k, {}, a.n + (b.n - a.n) * k};
    for (int i = 0; i < 4; ++i) v.c[i] = a.c[i] + (b.c[i] - a.c[i]) * k;
    return v;
}

struct Writer {
    uint8_t *base, *at, *end;
    bool full = false;
    void Put(const void* p, size_t n) {
        if (at + n > end) { full = true; return; }
        std::memcpy(at, p, n), at += n;
    }
    void Word(uint32_t v) { Put(&v, 4); }
    void Align() { while ((at - base) & 15) Word(0); }
};

/* Strips out of triangles that mostly follow one another */
struct Strips {
    Writer& w;
    bool normals;
    float dim;
    std::vector<Vtx> v;
    static constexpr size_t kMax = 48;
    int tris = 0;

    void Flush() {
        const uint32_t n = uint32_t(v.size());
        if (n >= 3) {
            const uint32_t head[4] = {n | 0x8000, n / 4 + 1, 0, 0};
            w.Word(0x01000101);
            w.Word(0x6c008000u | (n + 1) << 16);
            w.Put(head, 16);
            for (const Vtx& a : v) { const float q[4] = {a.p.x, a.p.y, a.p.z, a.s}; w.Put(q, 16); }
            w.Word(0x60008000u | n << 16 | (1 + n));
            for (const Vtx& a : v) w.Put(&a.t, 4);
            w.Word(0x6e00c000u | n << 16 | (1 + 2 * n));
            for (const Vtx& a : v) {
                uint8_t c[4];
                for (int i = 0; i < 4; ++i) c[i] = uint8_t(std::clamp(a.c[i] * (i < 3 ? dim : 1) + 0.5f, 0.0f, 255.0f));
                w.Put(c, 4);
            }
            if (normals) {
                w.Word(0x68008000u | n << 16 | (1 + 3 * n));
                for (const Vtx& a : v) w.Put(&a.n, 12);
            }
            w.Word(0x17000000);
        }
        v.clear();
    }
    static bool Same(const Vtx& a, const Vtx& b) { return !std::memcmp(&a, &b, sizeof a); }
    void Add(const Vtx& a, const Vtx& b, const Vtx& c) {
        ++tris;
        const size_t n = v.size();
        if (n >= 3 && n + 1 <= kMax && Same(v[n - 2], a) && Same(v[n - 1], b)) { v.push_back(c); return; }
        if (n + 5 > kMax) Flush();
        if (!v.empty()) v.push_back(v.back()), v.push_back(a);
        v.push_back(a), v.push_back(b), v.push_back(c);
    }
};

struct Bounds {
    V3 lo = {1e9f, 1e9f, 1e9f}, hi = {-1e9f, -1e9f, -1e9f};
    void Add(V3 p) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    void Put(uint8_t* box, uint8_t* round, float w) const {     // the box's last word is `w`
        const V3 c = (lo + hi) * 0.5f, r = hi - c;
        const float sphere[4] = {c.x, c.y, c.z, std::sqrt(Dot(r, r))}, most[4] = {hi.x, hi.y, hi.z, w}, least[4] = {lo.x, lo.y, lo.z, w};
        std::memcpy(box, most, 16), std::memcpy(box + 16, least, 16), std::memcpy(round, sphere, 16);
    }
};

/* Head, then a block at a time: Begin, triangles by way of Strips, End; then Finish */
struct Build {
    static constexpr int kMost = 1024;
    Writer w;
    uint32_t matrices, offsets[kMost];
    int made = 0;
    Bounds all;
    uint8_t *start = nullptr, *vif = nullptr;

    /* blocks: the most there will be */
    Build(uint8_t* mem, size_t size, const char* room, int blocks) : w{mem, mem, mem + size} {
        // its head: the room's, with one matrix (and its inverse) and room for the offsets
        w.Put(room, kOffsets);
        for (int i = 0; i < blocks; ++i) w.Word(0);
        w.Align();
        matrices = uint32_t(w.at - w.base);
        static const float one[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        w.Put(one, 64), w.Put(one, 64);
    }
    /* The head of block b of the room, or null */
    uint8_t* Begin(const char* b) {
        const uint32_t data = uint32_t(Get<int>(b, kData));
        if (data < 0x190 || data > 0x1000 || made == kMost) return nullptr;
        start = w.at;
        w.Put(b, data);
        w.Align();
        if (w.full) return nullptr;
        const uint32_t flags = Get<uint32_t>(b, kFlags) & ~(6u | 8u);       // seen from both sides, and not hidden
        std::memcpy(start + kFlags, &flags, 4);
        vif = w.at;
        return start;
    }
    /* any: it has triangles, within `in` */
    void End(bool any, const Bounds& in) {
        w.Align();
        if (!any || w.full) { w.at = start; return; }
        const int size = int(w.at - vif), off = int(vif - start);
        const uint16_t ids[48] = {1};
        std::memcpy(start + kData, &off, 4), std::memcpy(start + kSize, &size, 4), std::memcpy(start + kIds, ids, sizeof ids);
        in.Put(start + 0x70, start + kSphere, 1);       // (the box is in the last 32 bytes of the ids' room, the sphere behind them)
        offsets[made++] = uint32_t(start - w.base);
        all.Add(in.lo), all.Add(in.hi);
    }
    const char* Finish() {
        if (!made) return nullptr;
        const int parts = 1, none = 0;
        const uint32_t inverse = matrices + 64, behind = matrices + 128;
        uint8_t* const h = w.base;
        h[0x3f] = 0;            // (nmlModelLexDataCheck: no text behind the last block)
        std::memcpy(h + kParts, &parts, 4), std::memcpy(h + kBlocks, &made, 4), std::memcpy(h + kSamples, &none, 4);
        std::memcpy(h + kMatrices, &matrices, 4), std::memcpy(h + 0x54, &inverse, 4), std::memcpy(h + 0x58, &behind, 4), std::memcpy(h + 0x5c, &behind, 4);
        std::memcpy(h + 0x60, &matrices, 4);
        all.Put(h + 0x70, h + 0x90, 0);
        std::memcpy(h + kOffsets, offsets, 4 * size_t(made));
        return reinterpret_cast<const char*>(h);
    }
};

}  // namespace freecam

#endif
