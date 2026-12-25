/* The button icon catalogue: see glyphs.h. */
#include "glyphs.h"
#include "menu/cfg.h"
#include "gs_texture.h"
#include "gs_interface.hpp"
#include <map>

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <sys/stat.h>

namespace xsgglyph {
namespace {

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[glyphs] %s\n", b);
}

uint32_t Bits(uint64_t v, int lo, int n) { return uint32_t((v >> lo) & ((1ull << n) - 1)); }

/* GIF parse state per path. */
struct Path {
    uint32_t left = 0, nreg = 0, idx = 0, flg = 0;
    uint64_t regs = 0;
} g_path[4];
uint64_t g_prim, g_tex0[2], g_uv, g_texa;
uint32_t g_nvtx;
struct V { int x, y, u, v; } g_vtx[2];
ParallelGS::GSInterface* g_gs;
std::map<std::string, int> g_icons;   // catalogued sprite keys
int g_icon_n;
bool g_log;
std::string g_dir;

/* A small textured sprite: an icon candidate (decode its rectangle). */
void Sprite() {
    const uint64_t tex0 = g_tex0[Bits(g_prim, 9, 1)];
    const V& a = g_vtx[0];
    const V& b = g_vtx[1];
    const int u0 = std::min(a.u, b.u) >> 4, u1 = (std::max(a.u, b.u) + 15) >> 4;
    const int v0 = std::min(a.v, b.v) >> 4, v1 = (std::max(a.v, b.v) + 15) >> 4;
    const int sw = std::abs(a.x - b.x) >> 4, sh = std::abs(a.y - b.y) >> 4;
    if (u1 - u0 < 6 || v1 - v0 < 6 || u1 - u0 > 64 || v1 - v0 > 64 || sw > 96 || sh > 96) return;
    char key[160];
    std::snprintf(key, sizeof key, "%04x_%02x_%04x_%d_%d_%d_%d", Bits(tex0, 0, 14), Bits(tex0, 20, 6), Bits(tex0, 37, 14), u0, v0,
                  u1 - u0, v1 - v0);
    if (g_icons.count(key)) return;
    const int id = g_icon_n++;
    g_icons[key] = id;
    if (!g_gs) return;
    g_gs->flush();
    const uint8_t* vram = static_cast<const uint8_t*>(g_gs->map_vram_read(0, 4u << 20));
    uint32_t tw, th;
    std::vector<uint32_t> px = xsgtex::DecodeTexture(vram, tex0, g_texa, &tw, &th);
    {   // the whole sheet, once per texture + palette
        static std::set<std::string> sheets;
        char sk[64];
        std::snprintf(sk, sizeof sk, "%04x_%04x", Bits(tex0, 0, 14), Bits(tex0, 37, 14));
        if (sheets.insert(sk).second) {
            std::vector<uint8_t> all(size_t(tw) * th * 4);
            for (size_t i = 0; i < px.size(); ++i) {
                all[i * 4] = uint8_t(px[i]); all[i * 4 + 1] = uint8_t(px[i] >> 8); all[i * 4 + 2] = uint8_t(px[i] >> 16);
                all[i * 4 + 3] = uint8_t(std::min(255u, (px[i] >> 24) * 2));
            }
            char sn[512];
            std::snprintf(sn, sizeof sn, "%s/sheet_%s_%04d.png", g_dir.c_str(), sk, id);
            stbi_write_png(sn, int(tw), int(th), 4, all.data(), int(tw * 4));
        }
    }
    const int w = u1 - u0, h = v1 - v0;
    std::vector<uint8_t> img(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint32_t c = px[size_t((v0 + y) % th) * tw + size_t((u0 + x) % tw)];
            uint8_t* o = &img[(size_t(y) * w + x) * 4];
            o[0] = uint8_t(c); o[1] = uint8_t(c >> 8); o[2] = uint8_t(c >> 16);
            o[3] = uint8_t(std::min(255u, (c >> 24) * 2));
        }
    char name[512];
    std::snprintf(name, sizeof name, "%s/spr_%04d_%s.png", g_dir.c_str(), id, key);
    stbi_write_png(name, w, h, 4, img.data(), w * 4);
    Log("sprite %d %s tex0 %#llx screen %dx%d at (%d,%d)", id, key, (unsigned long long)tex0, sw, sh, std::min(a.x, b.x) >> 4,
        std::min(a.y, b.y) >> 4);
}

void Vertex(uint64_t xyz) {
    const uint32_t type = Bits(g_prim, 0, 3);
    if (type != 6 || !Bits(g_prim, 4, 1) || !Bits(g_prim, 8, 1)) { g_nvtx = 0; return; }   // TME FST sprites
    V& v = g_vtx[g_nvtx & 1];
    v.x = int(Bits(xyz, 0, 16));
    v.y = int(Bits(xyz, 16, 16));
    v.u = int(Bits(g_uv, 0, 14));
    v.v = int(Bits(g_uv, 16, 14));
    if (++g_nvtx == 2) { g_nvtx = 0; Sprite(); }
}

void SetReg(uint32_t a, uint64_t v) {
    switch (a) {
    case 0x00: g_prim = v; g_nvtx = 0; break;
    case 0x03: g_uv = v; break;
    case 0x04: case 0x05: case 0x0c: case 0x0d: Vertex(v); break;
    case 0x06: g_tex0[0] = v; break;
    case 0x07: g_tex0[1] = v; break;
    case 0x3b: g_texa = v; break;
    default: break;
    }
}

}  // namespace

void Init() {
    g_log = xsgcfg::GetBool("debug.glyph_log");
    const char* d = xsgcfg::CStr("debug.glyph_dir");
    g_dir = d && *d ? d : "/tmp/xsg_glyphs";
    if (g_log) {
        ::mkdir(g_dir.c_str(), 0755);
        Log("logging icon sprites to %s", g_dir.c_str());
    }
}

void SetGs(ParallelGS::GSInterface* gs) { g_gs = gs; }

void Feed(uint32_t path, const uint8_t* data, uint32_t len) {
    if (!g_log) return;
    Path& p = g_path[path & 3];
    for (uint32_t i = 0; i + 16 <= len; i += 16) {
        uint64_t lo, hi;
        std::memcpy(&lo, data + i, 8);
        std::memcpy(&hi, data + i + 8, 8);
        if (!p.left) {
            const uint32_t nloop = Bits(lo, 0, 15);
            if (Bits(lo, 46, 1) && Bits(lo, 58, 2) == 0) SetReg(0x00, Bits(lo, 47, 11));   // PRE
            p.flg = Bits(lo, 58, 2);
            p.nreg = Bits(lo, 60, 4);
            if (!p.nreg) p.nreg = 16;
            p.regs = hi;
            p.idx = 0;
            p.left = p.flg == 0 ? nloop * p.nreg : p.flg == 1 ? (nloop * p.nreg + 1) / 2 : nloop;
            continue;
        }
        if (p.flg >= 2) {   // IMAGE: skip it whole (most of the stream's bytes)
            const uint32_t n = std::min<uint32_t>(p.left, (len - i) / 16);
            p.left -= n;
            i += (n - 1) * 16;
            continue;
        }
        p.left--;
        if (p.flg == 0) {
            const uint32_t d = uint32_t(p.regs >> (4 * p.idx)) & 15;
            p.idx = (p.idx + 1) % p.nreg;
            switch (d) {
            case 0x0: SetReg(0x00, lo & 0x7ff); break;
            case 0x3: SetReg(0x03, (lo & 0x3fff) | (Bits(lo, 32, 14) << 16)); break;
            case 0x4: case 0x5: Vertex(Bits(lo, 0, 16) | uint64_t(Bits(lo, 32, 16)) << 16); break;
            case 0xe: SetReg(uint32_t(hi & 0xff), lo); break;
            default: break;
            }
        } else {   // REGLIST: two raw register writes per qword
            for (int k = 0; k < 2; ++k) {
                const uint32_t d = uint32_t(p.regs >> (4 * p.idx)) & 15;
                p.idx = (p.idx + 1) % p.nreg;
                const uint64_t v = k ? hi : lo;
                if (d == 0x5 || d == 0x4 || d == 0xc || d == 0xd) Vertex(v);
                else if (d != 0xe && d != 0xf) SetReg(d, v);
            }
        }
    }
}

}  // namespace xsgglyph
