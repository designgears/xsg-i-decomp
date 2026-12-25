/* Pictures off the disc for the modern UI (GPU_MSG_UI_IMAGE), out of a texture archive: an "XTX", a list of uploads
 * into the GS' memory, which is played into a memory of our own and read as the GS would (rg_title.c, the casino). */
#include "ps2host/gs.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

extern "C" void xsg_ui_image(int id, const void* rgba, int w, int h);   // gpu_client.cpp

namespace {
constexpr uint32_t kBase = 0x3800;   // where ov12 (xrg_bxx_ps2.c) and xglPacketTextureTrans upload textures, in blocks

bool Upload(ps2host::gs::Memory& m, const uint8_t* xtx) {
    struct Entry { uint32_t pos, h; int32_t addr, qwords, offset; };
    int32_t n, first;
    if (std::memcmp(xtx, "XTX", 3)) return false;
    std::memcpy(&n, xtx + 8, 4);
    std::memcpy(&first, xtx + 12, 4);
    for (int i = 0; i < n && i < 64; ++i) {
        Entry e;
        std::memcpy(&e, xtx + first + size_t(i) * sizeof e, sizeof e);
        const uint32_t w = e.pos & 0xffff, bw = e.pos >> 16 ? e.pos >> 16 : (w + 63) >> 6;   // none given: as wide as the upload (xgl_packet.c)
        if (!w || w > 1024 || e.h > 1024 || uint32_t(e.qwords) < w * e.h / 4) return false;
        const uint8_t* px = xtx + e.offset + (size_t(e.qwords) - size_t(w) * e.h / 4) * 16;   // after its own VIF / GIF tags
        std::vector<uint32_t> row(w);
        for (uint32_t y = 0; y < e.h; ++y) {
            std::memcpy(row.data(), px + size_t(y) * w * 4, size_t(w) * 4);
            m.WriteRun(uint32_t(e.addr >> 6) + kBase, bw, 0, y, ps2host::gs::PSMCT32, row.data(), w);
        }
    }
    return true;
}

/* w x h of the texture `tex0` names, from x, y on */
std::vector<uint32_t> Read(const ps2host::gs::Memory& m, unsigned long long tex0, int x, int y, int w, int h) {
    using namespace ps2host::gs;
    const uint32_t tbp = tex0 & 0x3fff, tbw = tex0 >> 14 & 63, psm = tex0 >> 20 & 63, cbp = tex0 >> 37 & 0x3fff;
    uint32_t clut[256];
    if (psm == PSMT4) {     // CSM1's 16 colours: two rows of eight, in order (the data viewer's pictures)
        for (uint32_t i = 0; i < 16; ++i) clut[i] = m.Read(cbp, 1, i % 8, i / 8, PSMCT32);
    } else {
        for (uint32_t i = 0; i < 256; ++i) {   // CSM1's order
            const uint32_t p = (i & 0xe7) | (i & 8) << 1 | (i & 16) >> 1;
            clut[i] = m.Read(cbp, 1, p % 16, p / 16, PSMCT32);
        }
    }
    std::vector<uint32_t> out(size_t(w) * h);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            const uint32_t v = m.Read(tbp, tbw, uint32_t(x + i), uint32_t(y + j), psm);
            out[size_t(j) * w + i] = (psm == PSMT8 ? clut[v & 255] : psm == PSMT4 ? clut[v & 15] : v) | 0xff000000u;
        }
    return out;
}
}  // namespace

/* tex0: XrgBxxPs2Tex0's; the picture is w x h of it from x, y on */
extern "C" void xsg_rg_picture(int id, const void* xtx, unsigned long long tex0, int x, int y, int w, int h) {
    if (!xtx || w <= 0 || h <= 0 || w > 1024 || h > 1024) return;
    const auto m = std::make_unique<ps2host::gs::Memory>();
    if (!Upload(*m, static_cast<const uint8_t*>(xtx))) return;
    xsg_ui_image(id, Read(*m, tex0, x, y, w, h).data(), w, h);
}

/* n pictures of one archive, as ids id0 .. id0 + n - 1: picture i is rect[i] (x, y, w, h) of the texture tex0[i] */
extern "C" void xsg_xtx_pictures(int id0, const void* xtx, const unsigned long long* tex0, const short (*rect)[4], int n) {
    if (!xtx) return;
    const auto m = std::make_unique<ps2host::gs::Memory>();
    if (!Upload(*m, static_cast<const uint8_t*>(xtx))) return;
    for (int i = 0; i < n; ++i) {
        const int w = rect[i][2], h = rect[i][3];
        if (w > 0 && h > 0 && w <= 1024 && h <= 1024) xsg_ui_image(id0 + i, Read(*m, tex0[i], rect[i][0], rect[i][1], w, h).data(), w, h);
    }
}

/* One picture of n parts of the texture tex0 one under the other (rect[i]: x, y, w, h; as wide as the first): the card
   game's pictures lie in bands of their texture (src/ov10/xsg_card_hud.c) */
extern "C" void xsg_xtx_stack(int id, const void* xtx, unsigned long long tex0, const short (*rect)[4], int n) {
    if (!xtx || n <= 0) return;
    const int w = rect[0][2];
    int h = 0;
    for (int i = 0; i < n; ++i) {
        if (rect[i][2] != w || rect[i][3] <= 0) return;
        h += rect[i][3];
    }
    if (w <= 0 || w > 1024 || h > 1024) return;
    const auto m = std::make_unique<ps2host::gs::Memory>();
    if (!Upload(*m, static_cast<const uint8_t*>(xtx))) return;
    std::vector<uint32_t> out;
    out.reserve(size_t(w) * h);
    for (int i = 0; i < n; ++i) {
        const auto part = Read(*m, tex0, rect[i][0], rect[i][1], w, rect[i][3]);
        out.insert(out.end(), part.begin(), part.end());
    }
    xsg_ui_image(id, out.data(), w, h);
}
