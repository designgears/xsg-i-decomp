/*
 * Stage 5: graphics data path and screenshots.
 *
 *   DMA ch1 (VIF1) / ch2 (GIF) kicks  ->  source-chain walker  ->  VIF1 decoder / GIF
 *   -> software GS (port/third_party/ps2-port-engine-gs)  ->  PNG at vblank.
 *
 * Every entry point takes one mutex: the DMAC stand-in thread (host_main.c)
 * calls xsg_dma_poll() when it sees CHCR.STR set, and the game's thread calls
 * the sceGs* functions and xsg_gs_vblank().  The game's PS2 addresses are
 * identity-mapped in this 32-bit process, so DMA addresses are pointers.
 */
#include <chrono>
#include "xsg_settings.h"
#include <condition_variable>
#include <thread>
#include <fcntl.h>
#include <unistd.h>
#include <csignal>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <array>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <sys/stat.h>
#include <vector>

#include "ps2host/gs.h"
#include "vu1.h"
#include "eg_game.h"
#include "gpu_client.h"
#include "gpu_ipc.h"
#include "freecam.h"
#include "vu1_capture.h"
#include <smmintrin.h>
extern "C" {
unsigned xsg_gpu_draw_keys(void);   /* gpu_client.cpp */
void xsg_gpu_ui_shot(const char* path);   /* gpu_client.cpp */
#include "../render/vu1_ref/vu1_ref.h"
#include "../render/vu1_ref/vu_float.h"
}

namespace ps2host { std::uint32_t g_dma_source = 0; }

extern "C" {
#include "xsg_rt.h"
}

using ps2host::gs::Gs;
using u8 = std::uint8_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

namespace {

std::recursive_mutex g_lock;
Gs* g_gs;

Gs& G() {
    if (!g_gs) g_gs = &ps2host::gs::TheGs();
    return *g_gs;
}

/* Stage 9: XSG_GS=soft (default) | gpu | both.  soft runs the CPU software GS
   in this process; gpu forwards everything to the xsg-gpu renderer process
   (gpu_client.cpp) and never touches the software GS; both does the two and
   compares the displayed frames. */
enum class Mode { Soft, Gpu, Both };
Mode g_mode = Mode::Soft;
bool g_soft = true, g_gpu = false;
bool g_mode_init = false;

void ModeInit() {
    if (g_mode_init) return;
    g_mode_init = true;
    const char* m = xsg_cfg("renderer.gs");
    if (m && !std::strcmp(m, "gpu")) g_mode = Mode::Gpu;
    else if (m && !std::strcmp(m, "both")) g_mode = Mode::Both;
    else if (m && *m && std::strcmp(m, "soft")) xsg_logf("[gs] XSG_GS=%s unknown, using soft\n", m);
    if (g_mode != Mode::Soft) {
        const char* stream = xsg_cfg("debug.stream");
        // gpu only: the renderer feeds the live stream itself (both: the soft GS does).
        if (!xsggpu::Start(g_mode == Mode::Gpu && stream && *stream ? stream : nullptr)) {
            xsg_logf("[gs] XSG_GS=%s but xsg-gpu could not start; stopping\n", m);
            std::_Exit(1);
        }
    }
    g_soft = g_mode != Mode::Gpu;
    g_gpu = g_mode != Mode::Soft;
    xsg_logf("[gs] renderer: %s\n", g_mode == Mode::Soft ? "soft" : g_mode == Mode::Gpu ? "gpu" : "both");
}

}  // namespace

/* First-run setup (disc.c): start xsg-gpu now, as the first GS call would.  1 if it runs. */
extern "C" int xsg_gs_start_gpu(void) {
    std::lock_guard<std::recursive_mutex> l(g_lock);
    ModeInit();
    return g_gpu ? 1 : 0;
}

namespace {

/* Every quadword the GS receives goes through here. */
inline void GsQword(int path, u64 lo, u64 hi) {
    if (g_soft) G().Qword(path, lo, hi);
    if (g_gpu) xsggpu::Gif(path, lo, hi);
}

struct Stats {
    u64 gif_kicks = 0, vif_kicks = 0, gif_qw = 0, vif_qw = 0, tags = 0;
    u64 direct_qw = 0, mscal = 0, mscnt = 0, mpg = 0, unpack = 0, bad_vif = 0;
    // PATH1 (XGKICK) validation
    u64 p1_packets = 0, p1_tags = 0, p1_qw = 0, p1_prims = 0, p1_bad = 0;
    u64 p1_prim_type[8] = {};
    u64 p1_nloop = 0;   // vertices-ish: NLOOP of PACKED/REGLIST tags
} st;

/* PS2 DMA/tag address -> host pointer. Bit 31 = scratchpad; 0x2/0x3xxxxxxx
   uncached views of main RAM. Anything else is a host address already. */
const u8* Ptr(u32 a) {
    if (a & 0x80000000u) return reinterpret_cast<const u8*>(uintptr_t(PS2_SPR_BASE + (a & 0x3ff0u)));
    if ((a >> 28) == 2 || (a >> 28) == 3) {
        u32 r = a & 0x0fffffffu;
        if (r < PS2_RAM_SIZE) return reinterpret_cast<const u8*>(uintptr_t(r));
    }
    return reinterpret_cast<const u8*>(uintptr_t(a));
}

/* ---------------------------------------------------------------- GIF */

void GifSend(int path, const u8* p, u32 qwords) {
    if (g_gpu) xsggpu::GifBlock(path, p, qwords);
    if (!g_soft) return;
    Gs& gs = G();
    for (u32 i = 0; i < qwords; ++i, p += 16) {
        u64 lo, hi;
        std::memcpy(&lo, p, 8);
        std::memcpy(&hi, p + 8, 8);
        gs.Qword(path, lo, hi);
    }
}

/* A self-contained GIF packet (tags through EOP) starting at p: its length in quadwords. */
u32 GifPacketLength(const u8* p, u32 limit) {
    u32 n = 0;
    while (n < limit) {
        u64 lo;
        std::memcpy(&lo, p + n * 16, 8);
        u64 hi;
        std::memcpy(&hi, p + n * 16 + 8, 8);
        u32 nloop = u32(lo & 0x7fff), eop = u32(lo >> 15) & 1, flg = u32(lo >> 58) & 3;
        u32 nreg = u32(lo >> 60) & 15;
        if (!nreg) nreg = 16;
        n += 1;
        if (flg == 0) n += nloop * nreg;
        else if (flg == 1) n += (nloop * nreg + 1) / 2;
        else n += nloop;
        if (eop) break;
    }
    return n;
}

/* ---------------------------------------------------------------- VIF1 */

struct Vif {
    u32 code = 0;
    u32 want = 0;       // data words still owed to the current code
    u32 kind = 0;       // 1 DIRECT, 2 MPG, 3 UNPACK, 4 skip
    u32 gif_words[4];
    u32 gif_n = 0;
    u32 addr = 0;       // MPG/UNPACK destination (bytes into VU1 memory)
    // unpack
    u32 upk_vn = 0, upk_vl = 0, upk_usn = 0, upk_elem = 0, upk_bits = 0, upk_acc_n = 0;
    u8 upk_buf[16];
    u32 upk_have = 0;
    u32 cl = 1, wl = 1, cycle = 0, base = 0, ofst = 0, tops = 0, itops = 0;
    u32 row[4] = {}, col[4] = {}, mask = 0, mode = 0;
    bool dbf = false;
    u32 st_kind = 0, st_n = 0;      // STROW(1)/STCOL(2)/STMASK(3) data being received
} vif;

u8* Vu1Micro() { return reinterpret_cast<u8*>(uintptr_t(PS2_VU_BASE + 0x8000)); }
u8* Vu1Data() { return reinterpret_cast<u8*>(uintptr_t(PS2_VU_BASE + 0xC000)); }

void UnpackElement() {
    // One element in upk_buf (upk_elem bytes) -> one VU1 quadword.
    u32 out[4] = {0, 0, 0, 0};
    const u32 n = vif.upk_vn + 1;
    for (u32 c = 0; c < 4; ++c) {
        u32 comp = c < n ? c : (vif.upk_vn == 0 ? 0 : c);     // S_*: broadcast
        if (vif.upk_vn == 3 && vif.upk_vl == 3) {              // V4-5 (RGBA5551)
            u32 v = u32(vif.upk_buf[0]) | u32(vif.upk_buf[1]) << 8;
            out[0] = (v & 31) << 3; out[1] = ((v >> 5) & 31) << 3; out[2] = ((v >> 10) & 31) << 3;
            out[3] = (v >> 15) << 7;
            break;
        }
        if (vif.upk_vn == 0) comp = 0;
        else if (c >= n) { out[c] = (c == 3 && vif.upk_vn == 2) ? 0 : 0; continue; }
        if (vif.upk_vl == 0) std::memcpy(&out[c], vif.upk_buf + comp * 4, 4);
        else if (vif.upk_vl == 1) {
            u32 v = u32(vif.upk_buf[comp * 2]) | u32(vif.upk_buf[comp * 2 + 1]) << 8;
            out[c] = vif.upk_usn ? v : u32(std::int32_t(std::int16_t(v)));
        } else {
            u32 v = vif.upk_buf[comp];
            out[c] = vif.upk_usn ? v : u32(std::int32_t(std::int8_t(v)));
        }
    }
    u32 a = vif.addr & 0x3ff0;
    u32 cur[4];
    std::memcpy(cur, Vu1Data() + a, 16);
    const u32 mrow = vif.cycle < 3 ? vif.cycle : 3;
    const bool use_mask = (vif.code >> 28) & 1;     // UNPACK's M bit
    for (int c = 0; c < 4; ++c) {
        u32 m = use_mask ? (vif.mask >> (mrow * 8 + c * 2)) & 3 : 0;
        if (m == 0) {
            if (vif.mode == 1) out[c] += vif.row[c];
            else if (vif.mode == 2) { vif.row[c] += out[c]; out[c] = vif.row[c]; }
        } else if (m == 1) out[c] = vif.row[c];
        else if (m == 2) out[c] = vif.col[mrow];
        else out[c] = cur[c];
    }
    std::memcpy(Vu1Data() + a, out, 16);
    vif.addr += 16;
    if (vif.cl < vif.wl) {} else if (++vif.cycle == vif.wl) { vif.cycle = 0; vif.addr += (vif.cl - vif.wl) * 16; }
}

/* PATH1: a GIF packet in VU1 data memory from quadword `q` (wrapping) to EOP. */
void Path1Kick(const u8* data, u32 q) {
    st.p1_packets++;
    if (!g_soft) {
        // gpu only: walk the tags to the EOP, then hand the packet over in one or two runs (it may
        // wrap VU1 memory) instead of one ring append per qword (~10% of the game thread in 3D)
        const u32 q0 = q;
        for (u32 guard = 0; guard < 1024; ++guard) {
            u64 lo;
            std::memcpy(&lo, data + (q & 0x3ff) * 16, 8);
            st.p1_tags++;
            const u32 nloop = u32(lo & 0x7fff), eop = u32(lo >> 15) & 1, pre = u32(lo >> 46) & 1;
            const u32 prim = u32(lo >> 47) & 0x7ff, flg = u32(lo >> 58) & 3;
            u32 nreg = u32(lo >> 60) & 15;
            if (!nreg) nreg = 16;
            if (pre) { st.p1_prims++; st.p1_prim_type[prim & 7]++; }
            if (flg != 2) st.p1_nloop += nloop;
            const u32 body = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
            if (body > 1024) { st.p1_bad++; break; }
            q += body + 1;
            st.p1_qw += body + 1;
            if (eop) break;
        }
        u32 n = q - q0, at = q0 & 0x3ff;
        if (n && at + n <= 0x400) { xsggpu::GifPacket(1, data + size_t(at) * 16, n); return; }
        while (n) {
            const u32 k = std::min(n, 0x400 - at);
            xsggpu::GifBlock(1, data + size_t(at) * 16, k);
            n -= k;
            at = (at + k) & 0x3ff;
        }
        return;
    }
    for (u32 guard = 0; guard < 1024; ++guard) {
        u64 lo, hi;
        std::memcpy(&lo, data + (q & 0x3ff) * 16, 8);
        std::memcpy(&hi, data + (q & 0x3ff) * 16 + 8, 8);
        st.p1_tags++;
        const u32 nloop = u32(lo & 0x7fff), eop = u32(lo >> 15) & 1, pre = u32(lo >> 46) & 1;
        const u32 prim = u32(lo >> 47) & 0x7ff, flg = u32(lo >> 58) & 3;
        u32 nreg = u32(lo >> 60) & 15;
        if (!nreg) nreg = 16;
        if (pre) { st.p1_prims++; st.p1_prim_type[prim & 7]++; }
        if (flg != 2) st.p1_nloop += nloop;
        u32 body = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
        if (body > 1024) { st.p1_bad++; break; }
        GsQword(1, lo, hi);
        ++q;
        for (u32 i = 0; i < body; ++i, ++q) {
            std::memcpy(&lo, data + (q & 0x3ff) * 16, 8);
            std::memcpy(&hi, data + (q & 0x3ff) * 16 + 8, 8);
            GsQword(1, lo, hi);
        }
        st.p1_qw += body + 1;
        if (eop) return;
    }
}

/* XSG_GPU_NATIVE=1 (port/docs/NATIVE_RENDERER.md): set-0 strip batches (MSCNT
   0x170 into loop 0x0c18) do not run on the VU1 interpreter.  The C reference
   (port/render/vu1_ref/vu1_set0.c, bit-exact with the interpreter) runs in
   place on VU1 data memory and the register file instead, the batch's inputs go
   to xsg-gpu as GPU_MSG_NATIVE, and then the reference's GIF packet is kicked
   to the GS exactly as XGKICK would have (so paraLLEl-GS still receives the
   same bytes and keeps its frame and Z buffer complete).  The NATIVE message
   comes first, so xsg-gpu knows the PATH1 packet that follows is the native
   batch's own output.  XSG_GPU_NATIVE unset or 0: this is never reached and
   RunVu1 is unchanged.  XSG_GPU_NATIVE_VU1=1 keeps the interpreter (A/B). */
/* Draw identity: the host address of the VIF code being run (the MSCNT inside
   the model's prebuilt geometry REF, stable per material batch), plus its
   occurrence count within the frame (instances sharing geometry).  A batch of
   which nothing is left counts as well: an instance keeps its number whichever
   parts of it are in the picture. */
u32 g_vif_code_at;
u32 g_micro_gen = 1;
void NativeKey(u32* key, u32* occ) {
    /* only for the pictures between two of ours ([display] frame_rate) and motion vectors */
    static const bool wanted = xsg_cfg_on("debug.mv_view") || (xsg_cfg("debug.native_shot") && *xsg_cfg("debug.native_shot"));
    static bool on;
    static u32 frame = ~0u;
    if (frame != xsg_frame) { frame = xsg_frame; on = wanted || xsg_gpu_draw_keys(); }
    *key = *occ = 0;
    if (!on) return;
    /* (up to 50,000 a frame, four of five of them culled: a table of its own, whose entries go stale by themselves) */
    struct Seen { u32 key, frame, n; };
    constexpr u32 kSlots = 1u << 16;
    static std::vector<Seen> seen(kSlots, Seen{0, ~0u, 0});
    *key = g_vif_code_at;
    u32 at = (g_vif_code_at * 2654435761u) >> 16;
    for (u32 k = 0; k < 256; ++k, at = (at + 1) & (kSlots - 1)) {
        Seen& s = seen[at];
        if (s.frame != frame) s = {g_vif_code_at, frame, 0};
        if (s.key != g_vif_code_at) continue;
        *occ = s.n++;
        return;
    }
}

/* The reference's kick k, fed to the GS as Path1Kick would. */
void Kick(const Vu1RefKick& kk) {
    st.p1_packets++;
    if (!g_soft) {   // gpu: one ring append for the packet, as Path1Kick does
        if (kk.nqw) xsggpu::GifPacket(1, kk.qw, kk.nqw);
        st.p1_qw += kk.nqw;
        return;
    }
    for (u32 i = 0; i < kk.nqw; ++i) {
        u64 lo, hi;
        std::memcpy(&lo, kk.qw + 16 * i, 8);
        std::memcpy(&hi, kk.qw + 16 * i + 8, 8);
        GsQword(1, lo, hi);
    }
    st.p1_qw += kk.nqw;
}
void KickRef(const Vu1Ref* R, u32 k) { Kick(R->kick[k]); }

/* The C references (render/vu1_ref, bit-exact with the interpreter) run the VU1
   programs they cover whatever the renderer; the native renderer's messages go
   out only when it is on (g_native_msgs, set per run by RunVu1). */
bool g_native_msgs = false;

int NativeOn() {   /* live: re-read after each settings.ini reload */
    static unsigned gen = ~0u;
    static int on;
    const unsigned g = __atomic_load_n(&xsg_cfg_gen, __ATOMIC_ACQUIRE);
    if (g != gen) {
        gen = g;
        const char* e = xsg_cfg("renderer.engine");     // (all but the GS alone: the engine, or the classic renderer in its place)
        on = !(e && !std::strcmp(e, "ps2"));
    }
    return on;
}

/* The register file is with the references from one batch to the next (TakeRegs); the interpreter has it back
   (GiveRegs) before it runs. */
Vu1Ref* const g_ref = static_cast<Vu1Ref*>(std::calloc(1, sizeof(Vu1Ref)));
bool g_ref_regs = false;
Vu1Ref* TakeRegs() {
    if (!g_ref_regs) xsgvu::SaveRegs(g_ref->regs);
    g_ref_regs = true;
    return g_ref;
}
void GiveRegs() {
    if (g_ref_regs) xsgvu::LoadRegs(g_ref->regs);
    g_ref_regs = false;
}
/* What was written to VU1 data memory: whether the bone palette may be another one, and how often anything may have
   changed the constants (qw 962 up, and the registers loaded from them).  Nearly every batch brings its vertices and
   nothing else. */
bool g_pal_new = true;
u32 g_const_gen = 1;
void VuWrote() { g_pal_new = true; g_const_gen++; }

/* A program of the references on VU1 data memory.  False: it has none for it (and has touched nothing). */
bool RunRef(int set, u32 pc, u32 top, u32 itop) {
    Vu1Ref* const R = TakeRegs();
    R->memp = Vu1Data();
    R->set = set;
    R->pc = pc;
    R->top = top;
    R->itop = itop;
    const unsigned csr = vu_ref_fpu_enter();
    const int rc = vu1_ref_run(R, nullptr);
    vu_ref_fpu_leave(csr);
    if (rc != VU1REF_OK) return false;
    for (u32 i = 0; i < 16; ++i) R->regs.vi[i] &= 0xffff;
    xsgvu::GetStats().runs++;
    return true;
}

/* The ADC bit of a batch's n vertices from its output packet at qw `out` (ST, RGBA, XYZF2 each), as the
   renderer takes them.  False: no triangle is left, and the batch is only announced (GPU_NATIVE_CULLED);
   four of five batches in the field, whose whole vertex streams went to xsg-gpu to be dropped there. */
bool BatchAdc(u32 out, u32 n, std::vector<u32>& adc) {
    adc.assign((n + 31) / 32, 0);
    const u8* d = Vu1Data();
    bool drawn = false;
    for (u32 i = 0; i < n; ++i) {
        u32 xw;
        std::memcpy(&xw, d + ((out + 1 + 3 * i + 2) & 0x3ff) * 16 + 12, 4);
        if (xw & 0x8000) adc[i >> 5] |= 1u << (i & 31);
        else drawn |= i >= 2;
    }
    return drawn;
}
/* The same for the third-person camera (freecam.c): it stands in the middle of the rooms, and the program has no clipper.
   A triangle with one corner behind the camera or far to the side is dropped whole, the floor at her feet and the wall
   beside her.  Here only what lies wholly outside is left out; xsg-gpu's card cuts the others, and for the GS WholePacket
   does.  (Not for the game's own cameras, which never come that near: its close-ups count on the triangles that are
   missing, #3.) */
bool WholeAdc(const u8* m962, const u8* at, u32 n, std::vector<u32>& adc) {
    float m[4][4];
    std::memcpy(m, m962, sizeof m);
    adc.assign((n + 31) / 32, 0);
    unsigned was[2] = {63, 63};         /* the planes the last two corners are beyond */
    bool drawn = false;
    for (u32 i = 0; i < n; ++i) {
        float p[3], c[4];
        std::memcpy(p, at + 16 * i, sizeof p);
        for (int k = 0; k < 4; ++k) c[k] = m[0][k] * p[0] + m[1][k] * p[1] + m[2][k] * p[2] + m[3][k];
        const unsigned now = (c[0] > c[3] ? 1u : 0) | (c[0] < -c[3] ? 2u : 0) | (c[1] > c[3] ? 4u : 0) | (c[1] < -c[3] ? 8u : 0) |
                             (c[2] > c[3] ? 16u : 0) | (c[2] < -c[3] ? 32u : 0);
        if (i < 2 || was[0] & was[1] & now) adc[i >> 5] |= 1u << (i & 31);
        else drawn = true;
        was[0] = was[1], was[1] = now;
    }
    return drawn;
}
/* The GS's packet of a set-0 strip (loop 0x0c18) with the triangles the program left out and `whole` has, cut at the edges
   of what it can draw, behind the program's own vertices.  The arithmetic is the program's (VU1_PROGRAMS.md).
   False: none is missing */
bool WholePacket(u32 top, u32 n, u32 out, const std::vector<u32>& whole, std::vector<u8>& pk) {
    struct Vtx { float c[4], s, t, rgba[4]; };
    const u8* const d = Vu1Data();
    auto Q = [&](u32 q) { return d + (q & 0x3ff) * 16; };
    auto F = [&](u32 q, int l) { float v; std::memcpy(&v, Q(q) + 4 * l, 4); return v; };
    bool any = false;
    for (u32 i = 2; i < n && !any; ++i) {
        u32 xw;
        std::memcpy(&xw, Q(out + 1 + 3 * i + 2) + 12, 4);
        any = xw & 0x8000 && !(whole[i >> 5] >> (i & 31) & 1);
    }
    if (!any) return false;
    pk.assign(Q(1011), Q(1011) + 16);
    for (u32 i = 0; i < 3 * n; ++i) pk.insert(pk.end(), Q(out + 1 + i), Q(out + 1 + i) + 16);
    auto put = [&](const void* p) { pk.insert(pk.end(), static_cast<const u8*>(p), static_cast<const u8*>(p) + 16); };
    u32 total = n;
    for (u32 i = 2; i < n; ++i) {
        u32 xw;
        std::memcpy(&xw, Q(out + 1 + 3 * i + 2) + 12, 4);
        if (!(xw & 0x8000) || whole[i >> 5] >> (i & 31) & 1) continue;
        Vtx v[12], w[12];
        int k = 3;
        for (u32 j = 0; j < 3; ++j) {
            const u32 at = i - 2 + j, p = top + 1 + at;
            for (int l = 0; l < 4; ++l) v[j].c[l] = F(962, l) * F(p, 0) + F(963, l) * F(p, 1) + F(964, l) * F(p, 2) + F(965, l);
            v[j].s = F(p, 3) + F(972, 0), v[j].t = F(p + n, 3) + F(972, 1);
            for (int l = 0; l < 4; ++l) v[j].rgba[l] = F(p + 2 * n, l) * F(971, l);
        }
        for (int plane = 0; plane < 6 && k >= 3; ++plane) {
            auto in = [&](const Vtx& a) { return a.c[3] * 0.9999f + (plane & 1 ? a.c[plane >> 1] : -a.c[plane >> 1]) - 1e-5f; };
            int m = 0;
            for (int a = 0; a < k; ++a) {
                const Vtx &x = v[a], &y = v[(a + 1) % k];
                const float dx = in(x), dy = in(y);
                if (dx >= 0) w[m++] = x;
                if ((dx > 0 && dy < 0) || (dx < 0 && dy > 0)) {
                    const float r = dx / (dx - dy);
                    Vtx& z = w[m++];
                    for (int l = 0; l < 4; ++l) z.c[l] = x.c[l] + (y.c[l] - x.c[l]) * r, z.rgba[l] = x.rgba[l] + (y.rgba[l] - x.rgba[l]) * r;
                    z.s = x.s + (y.s - x.s) * r, z.t = x.t + (y.t - x.t) * r;
                }
            }
            k = m;
            std::copy(w, w + m, v);
        }
        if (k < 3) continue;
        for (int a = 0; a < k; ++a) {       /* 0 1 k-1 2 k-2 ...: a strip over the convex rest */
            const Vtx& x = v[a == 0 ? 0 : a & 1 ? (a + 1) / 2 : k - a / 2];
            const float q = 1 / x.c[3];
            const float st4[4] = {x.s * q, x.t * q, q, 0};
            int32_t col[4], xyz[4];
            for (int l = 0; l < 4; ++l) col[l] = int32_t(std::clamp(x.rgba[l], 0.0f, 255.0f));
            for (int l = 0; l < 3; ++l) xyz[l] = int32_t((F(967, l) + x.c[l] * q * F(966, l)) * 16);
            const float fog = std::max(F(1007, 0), std::min(F(1007, 1), F(1007, 2) + F(1007, 3) * q));
            xyz[3] = (int32_t(fog * 16) & 0xff0) | (a < 2 ? 0x8000 : 0);
            put(st4), put(col), put(xyz);
        }
        total += u32(k);
    }
    const u32 loops = total | 0x8000;       /* NLOOP, EOP */
    std::memcpy(pk.data(), &loops, 4);
    return true;
}
/* n bytes (a multiple of 32) are equal.  (Windows' 32-bit memcmp goes four bytes at a time.) */
bool Same(const u8* a, const u8* b, size_t n) {
    for (size_t i = 0; i < n; i += 32) {
        const __m128i d = _mm_or_si128(
            _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a + i)), _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + i))),
            _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a + i + 16)), _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + i + 16))));
        if (!_mm_testz_si128(d, d)) return false;
    }
    return true;
}
/* The constants the next batches are drawn with, when they are not the last ones sent (made in `b`, kept in `last`). */
template <typename T>
void NativeConst(u32 kind, u32 which, const T& b, T& last, bool& sent) {
    static_assert(sizeof(T) % 32 == 0, "Same");
    if (sent && Same(reinterpret_cast<const u8*>(&b), reinterpret_cast<const u8*>(&last), sizeof b)) return;
    last = b;
    sent = true;
    xsggpu::Native(kind, which, &b, sizeof b);
}
/* A batch's message: its head, and where its vertices go. */
template <typename V>
V* NativeHead(u32 n, u32 words, u32* len) {
    *len = u32(sizeof(GpuNativeHead) + n * sizeof(V) + words * 4);
    GpuNativeHead* h = static_cast<GpuNativeHead*>(xsggpu::NativeBegin(*len));
    NativeKey(&h->key, &h->occ);
    h->frame = xsg_frame;
    h->pad = 0;
    return reinterpret_cast<V*>(h + 1);
}
void NativeCulled(const u8* tag1011, const u8* tag1012) {
    u32 key, occ;
    NativeKey(&key, &occ);
    u8 tags[32];
    std::memcpy(tags, tag1011, 16);
    std::memcpy(tags + 16, tag1012, 16);
    xsggpu::Native(GPU_NATIVE_CULLED, tag1011 == tag1012 ? 1 : 2, tags, sizeof tags);
}

bool NativeStrip(u32 pc, u32 top, u32 itop) {
    if ((pc & 0x3ff8) != 0x170) return false;
    static const u8 sig[16] = {0x7c, 0x13, 0xe2, 0x81, 0x03, 0x01, 0x40, 0x00,
                               0x7c, 0x1b, 0xf0, 0x81, 0xff, 0x02, 0x00, 0x00};   /* set 0 @ 0x0c18 */
    Vu1Ref* const R = TakeRegs();
    static const bool interp = xsg_cfg("debug.native_vu1") && std::atoi(xsg_cfg("debug.native_vu1"));
    if ((R->regs.vi[15] & 0xffff) * 8 != 0xc18 || std::memcmp(Vu1Micro() + 0xc18, sig, 16)) return false;
    u8* d = Vu1Data();
    auto Q = [&](u32 q) { return d + (q & 0x3ff) * 16; };
    u32 hx, hy;
    std::memcpy(&hx, Q(top), 4);
    std::memcpy(&hy, Q(top) + 4, 4);
    if ((hy & 0xffff) == 0x4000) return false;   /* register batch: interpreter */
    const u32 n = hx & 0x7fff;
    if (!n) return false;
    /* The inputs as the batch header leaves them (morph applied, colours as
       floats) are only there after the run, but the message must precede the
       kick: run first, then build the message, then kick. */
    if (interp) {
        static std::vector<u8> kicks;
        kicks.clear();
        static std::vector<u8>* sink;
        sink = &kicks;
        xsgvu::SetKick([](const u8* data, u32 q) {
            for (u32 guard = 0; guard < 1024; ++guard) {
                u64 lo;
                std::memcpy(&lo, data + (q & 0x3ff) * 16, 8);
                const u32 nloop = u32(lo & 0x7fff), eop = u32(lo >> 15) & 1, flg = u32(lo >> 58) & 3;
                u32 nreg = u32(lo >> 60) & 15;
                if (!nreg) nreg = 16;
                const u32 body = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
                if (body > 1024) break;
                for (u32 i = 0; i <= body; ++i, ++q) sink->insert(sink->end(), data + (q & 0x3ff) * 16, data + (q & 0x3ff) * 16 + 16);
                if (eop) break;
            }
        });
        GiveRegs();
        xsgvu::Run(pc, top, itop);
        xsgvu::SetKick(Path1Kick);
        VuWrote();
        R->nkick = 1;
        R->kick[0].qw = kicks.data();
        R->kick[0].nqw = u32(kicks.size() / 16);
    } else {
        if (!RunRef(0, pc, top, itop)) {   /* cannot happen for loop 0x0c18 */
            xsg_logf("[native] set-0 reference refused pc 0x%x\n", pc);
            return false;
        }
        g_pal_new = true;   /* (its output may lie where set 2 has the palette) */
    }

    static std::vector<u32> adc;   /* (clipped vertices and the two after them, facing) */
    static std::vector<u8> whole;
    u32 out;
    std::memcpy(&out, Q(1017), 4);
    const bool freecam = xsg_freecam_on(), drawn = freecam ? WholeAdc(Q(962), Q(top + 1), n, adc) : BatchAdc(out & 0xffff, n, adc);
    const bool more = freecam && drawn && WholePacket(top, n, out & 0xffff, adc, whole);
    const auto kick = [&] {
        if (more) Kick({0, u32(whole.size() / 16), whole.data()});
        else for (u32 k = 0; k < R->nkick; ++k) KickRef(R, k);
    };
    if (!g_native_msgs || !drawn) {
        if (g_native_msgs) NativeCulled(Q(1011), Q(1011));
        kick();
        return true;
    }
    static GpuNativeBatch b, last;
    static bool sent;
    static u32 gen;
    if (gen != g_const_gen) {
        gen = g_const_gen;
        std::memcpy(b.m, Q(962), 64);
        std::memcpy(b.scale, Q(966), 16);
        std::memcpy(b.offset, Q(967), 16);
        std::memcpy(b.cscale, Q(971), 16);   /* vf24 = qw 971 (loaded by the header) */
        std::memcpy(b.uv, Q(972), 16);
        std::memcpy(b.fog, Q(1007), 16);
        std::memcpy(b.tag, Q(1011), 16);
        NativeConst(GPU_NATIVE_CONST_STRIP, 0, b, last, sent);
    }
    u32 len;
    GpuNativeVertex* v = NativeHead<GpuNativeVertex>(n, u32(adc.size()), &len);
    for (u32 i = 0; i < n; ++i) {
        std::memcpy(v[i].p, Q(top + 1 + i), 16);
        std::memcpy(v[i].c, Q(top + 1 + 2 * n + i), 16);
        std::memcpy(&v[i].t, Q(top + 1 + n + i) + 12, 4);
        v[i].pad[0] = v[i].pad[1] = v[i].pad[2] = 0;
    }
    std::memcpy(v + n, adc.data(), adc.size() * 4);   /* the GS draws no strip triangle a set bit ends */
    xsggpu::NativeEnd(GPU_NATIVE_SET0_STRIP, n, len);
    kick();     /* XGKICK of the packet(s), as Path1Kick feeds them. */
    return true;
}

u32 Crc(const u8* p, size_t n, u32 c = 0xffffffffu);

/* XSG_GPU_NATIVE=1, set 2 (characters; VU1_PROGRAMS.md §2): every MSCNT batch
   (resume 0x0188) into one of the twelve set-2 vertex loops runs the C
   reference (vu1_set2*.c, bit-exact) in place of the interpreter, as
   NativeStrip does for set 0.  Vertex batches also send GPU_MSG_NATIVE
   GPU_NATIVE_SET2: the streams after the header (morph and constant colour
   applied), the constants the loop used, and the ADC bit of every vertex
   (facing test, guard band) taken from the reference's own XYZF2.  The bone
   palette (qw 732..961) goes as GPU_NATIVE_SET2_PALETTE only when it changed;
   VU memory carries it forward across the s_pMatrixCache skip, and so does
   this.  The six-kick env programs get GPU_NATIVE_SET2_ENV after their env A+D
   kicks (0x3fa, 0x3da), so xsg-gpu snapshots the env pass's GS state. */
bool NativeSkin(u32 pc, u32 top, u32 itop) {
    if ((pc & 0x3ff8) != 0x188) return false;
    /* XSG_GPU_NATIVE_SKIN=0: set 2 stays on the interpreter (as does everything with XSG_GPU_NATIVE_VU1=1). */
    static const bool on = !(xsg_cfg("debug.native_skin") && !std::atoi(xsg_cfg("debug.native_skin"))) &&
                           !(xsg_cfg("debug.native_vu1") && std::atoi(xsg_cfg("debug.native_vu1")));
    if (!on) return false;
    static u32 gen = 0;
    static bool is_set2 = false;
    if (gen != g_micro_gen) {   /* re-identify the microcode after every MPG */
        gen = g_micro_gen;
        is_set2 = (Crc(Vu1Micro(), 0x3a68, 0xffffffffu) ^ 0xffffffffu) == 0x9d68d149u;
    }
    if (!is_set2) return false;
    Vu1Ref* const R = TakeRegs();
    const u32 loop = (R->regs.vi[15] & 0xffff) * 8;
    static const u32 loops[] = {0x05f0, 0x0920, 0x0da0, 0x1268, 0x17d0, 0x1ac8, 0x1f00, 0x2378,
                                0x2890, 0x2c28, 0x3098, 0x3550};
    if (std::find(std::begin(loops), std::end(loops), loop) == std::end(loops)) return false;
    u8* d = Vu1Data();
    auto Q = [&](u32 q) { return d + (q & 0x3ff) * 16; };
    auto ilw = [&](u32 q, int l) { u32 v; std::memcpy(&v, Q(q) + 4 * l, 4); return v & 0xffff; };
    const u32 hx = ilw(top, 0), hy = ilw(top, 1);
    const bool vb = hy != 0x4000 && (hx & 0x7fff);
    const u32 ifirst = R->regs.I;
    /* The bone palette as the program finds it (after the run it may hold what a long batch's
       output strip wrote past qw 732): sent before the next batch drawn with it. */
    static u8 pal[GPU_SKIN_PAL_NQW * 16];
    static bool pal_new = true;
    if (g_pal_new && !Same(pal, Q(GPU_SKIN_PAL_QW0), sizeof pal)) {
        std::memcpy(pal, Q(GPU_SKIN_PAL_QW0), sizeof pal);
        pal_new = true;
    }
    g_pal_new = false;
    if (!RunRef(2, pc, top, itop)) {
        xsg_logf("[native] set-2 reference refused pc 0x%x loop 0x%x\n", pc, loop);
        return false;
    }
    const bool env = loop == 0x1268 || loop == 0x2378 || loop == 0x3550;
    const bool two = loop == 0x0da0 || loop == 0x1f00 || loop == 0x3098;
    /* the one or two strips it made reach the palette? */
    if (!vb || ilw(top, 2) > (hx & 0x7fff) || ilw(1017, 0) + (env || two ? 2 : 1) * (3 * (hx & 0x7fff) + 1) > GPU_SKIN_PAL_QW0) g_pal_new = true;
    if (!vb) g_const_gen++;   /* a register batch: 970, 1008, vf24, vf25 */
    static std::vector<u32> adcv;
    const bool drawn = vb && g_native_msgs && (BatchAdc(ilw(1017, 0), hx & 0x7fff, adcv) || (env && R->nkick == 6));
    if (vb && g_native_msgs && !drawn) {
        NativeCulled(Q(1011), two ? Q(1012) : Q(1011));   /* the two-pass programs draw with 1012 too */
    } else if (vb && g_native_msgs) {
        static u32 palseq;
        if (pal_new) xsggpu::Native(GPU_NATIVE_SET2_PALETTE, ++palseq, pal, sizeof pal);
        pal_new = false;
        const u32 n = hx & 0x7fff;
        const Vu1CapRegs& g = R->regs;
        static GpuNativeSkin c, last;   /* (zero what the program has no value for) */
        static bool sent;
        static u32 cgen;
        GpuNativeSkin* const b = &c;
        if (cgen != g_const_gen || b->loop != loop || b->ifirst != ifirst) {
            cgen = g_const_gen;
            b->loop = loop;
            b->fogw = ilw(998, 3);
            std::memcpy(b->m, g.vf[28], 64);
            std::memcpy(b->scale, g.vf[26], 16);
            std::memcpy(b->offset, g.vf[27], 16);
            std::memcpy(b->lmat, g.vf[17], 48);
            std::memcpy(b->lcol, g.vf[20], 64);
            std::memcpy(b->diffuse, g.vf[25], 16);
            std::memcpy(b->env, g.vf[24], 16);
            std::memcpy(b->eye, Q(976), 16);
            std::memcpy(b->c970, Q(970), 16);
            std::memcpy(b->uv, Q(972), 16);
            std::memcpy(b->c1008, Q(1008), 16);
            std::memcpy(&b->mirror[2], Q(1017) + 8, 4);
            std::memcpy(b->e1004, Q(1004), 48);
            std::memcpy(b->c1009, Q(1009), 16);
            std::memcpy(b->tag1010, Q(1010), 16);
            std::memcpy(b->tag1011, Q(1011), 16);
            std::memcpy(b->tag1012, Q(1012), 16);
            b->ifirst = ifirst;
            b->mirror_on = ilw(1017, 2);
            NativeConst(GPU_NATIVE_CONST_SKIN, 0, c, last, sent);
        }
        u32 len;
        GpuNativeSkinVertex* v = NativeHead<GpuNativeSkinVertex>(n, u32(adcv.size()), &len);
        const u32 p = top + 1;
        for (u32 i = 0; i < n; ++i) {
            std::memcpy(v[i].p, Q(p + i), 16);
            std::memcpy(v[i].n, Q(p + n + i), 16);
            std::memcpy(v[i].c, Q(p + 2 * n + i), 16);
            std::memcpy(v[i].b, Q(p + 4 * n + i), 16);
            std::memcpy(v[i].w, Q(p + 5 * n + i), 16);
        }
        std::memcpy(v + n, adcv.data(), adcv.size() * 4);
        xsggpu::NativeEnd(GPU_NATIVE_SET2, n, len);
    }
    for (u32 k = 0; k < R->nkick; ++k) {
        if (vb && g_native_msgs && env && k == 3 && R->nkick == 6) xsggpu::Native(GPU_NATIVE_SET2_ENV, 0, nullptr, 0);
        KickRef(R, k);
    }
    return true;
}

/* XSG_GPU_NATIVE=1, set 0 lit loops (VU1_PROGRAMS.md §2): MSCNT batches (resume
   0x05e8) into loop 0x1458 "lit", 0x1738 "lit_spec" or 0x1fa0 "lit_env" (six kicks) run the C
   reference (vu1_set0_lit.c, bit-exact) as NativeSkin does, and vertex batches
   send GPU_NATIVE_SET0_LIT: a GpuNativeSkin with no bone streams (P and N are
   already object space) plus the loop's fog (vf9 after the run: 1007 for 0x1458,
   whatever an earlier loop left for 0x1fa0).  KOS-MOS's armour, weapon and face
   patches in battle.  debug.native_set0_lit = 0 keeps them on the interpreter. */
bool NativeSet0Lit(u32 pc, u32 top, u32 itop) {
    if ((pc & 0x3ff8) != 0x5e8) return false;
    static const bool on = !(xsg_cfg("debug.native_set0_lit") && !std::atoi(xsg_cfg("debug.native_set0_lit"))) &&
                           !(xsg_cfg("debug.native_vu1") && std::atoi(xsg_cfg("debug.native_vu1")));
    if (!on) return false;
    static u32 gen = 0;
    static bool is_set0 = false;
    if (gen != g_micro_gen) {
        gen = g_micro_gen;
        is_set0 = (Crc(Vu1Micro(), 0x2458, 0xffffffffu) ^ 0xffffffffu) == 0x9dc1acd8u;
    }
    if (!is_set0) return false;
    Vu1Ref* const R = TakeRegs();
    const u32 loop = (R->regs.vi[15] & 0xffff) * 8;
    if (loop != 0x1458 && loop != 0x1fa0 && loop != 0x1738) return false;
    u8* d = Vu1Data();
    auto Q = [&](u32 q) { return d + (q & 0x3ff) * 16; };
    auto ilw = [&](u32 q, int l) { u32 v; std::memcpy(&v, Q(q) + 4 * l, 4); return v & 0xffff; };
    const u32 hx = ilw(top, 0), hy = ilw(top, 1);
    const bool vb = hy != 0x4000 && (hx & 0x7fff);
    const u32 ifirst = R->regs.I;
    if (!RunRef(0, pc, top, itop)) {
        xsg_logf("[native] set-0 lit reference refused pc 0x%x loop 0x%x\n", pc, loop);
        return false;
    }
    VuWrote();
    const bool env = loop == 0x1fa0;
    static std::vector<u32> adcv;
    const bool drawn = vb && g_native_msgs && (BatchAdc(ilw(1017, 0), hx & 0x7fff, adcv) || (env && R->nkick == 6));
    if (vb && g_native_msgs && !drawn) {
        NativeCulled(Q(1011), Q(1011));
    } else if (vb && g_native_msgs) {
        const u32 n = hx & 0x7fff;
        const Vu1CapRegs& g = R->regs;
        static GpuNativeSkin c, last;   /* (zero what the program has no value for) */
        static bool sent;
        GpuNativeSkin* const b = &c;
        b->loop = loop;
        b->fogw = ilw(998, 3);
        std::memcpy(b->m, g.vf[28], 64);
        std::memcpy(b->scale, g.vf[26], 16);
        std::memcpy(b->offset, g.vf[27], 16);
        std::memcpy(b->lmat, g.vf[17], 48);
        std::memcpy(b->lcol, g.vf[20], 64);
        std::memcpy(b->diffuse, g.vf[25], 16);
        std::memcpy(b->env, g.vf[24], 16);
        std::memcpy(b->fog, g.vf[9], 16);
        std::memcpy(b->eye, Q(976), 16);
        std::memcpy(b->c970, Q(970), 16);
        std::memcpy(b->uv, Q(972), 16);
        std::memcpy(b->c1008, Q(1008), 16);
        std::memcpy(b->e1004, Q(1004), 48);
        std::memcpy(b->c1009, Q(1009), 16);
        std::memcpy(b->tag1010, Q(1010), 16);
        std::memcpy(b->tag1011, Q(1011), 16);
        std::memcpy(b->tag1012, Q(1012), 16);
        b->ifirst = ifirst;
        b->mirror_on = 0;   /* set 0 has no mirror */
        if (loop == 0x1458) {   /* loop 0x1458 ignores 1008.z (no renormalise) */
            u32 z = 0;
            std::memcpy(&b->c1008[2], &z, 4);
        }
        NativeConst(GPU_NATIVE_CONST_SKIN, 1, c, last, sent);
        u32 len;
        GpuNativeSkinVertex* v = NativeHead<GpuNativeSkinVertex>(n, u32(adcv.size()), &len);
        const u32 p = top + 1;
        for (u32 i = 0; i < n; ++i) {
            std::memcpy(v[i].p, Q(p + i), 16);
            std::memcpy(v[i].n, Q(p + n + i), 16);
            std::memcpy(v[i].c, Q(p + 2 * n + i), 16);
            std::memset(v[i].b, 0, sizeof v[i].b);
            std::memset(v[i].w, 0, sizeof v[i].w);
        }
        std::memcpy(v + n, adcv.data(), adcv.size() * 4);
        xsggpu::NativeEnd(GPU_NATIVE_SET0_LIT, n, len);
    }
    for (u32 k = 0; k < R->nkick; ++k) {
        if (vb && g_native_msgs && env && k == 3 && R->nkick == 6) xsggpu::Native(GPU_NATIVE_SET2_ENV, 0, nullptr, 0);
        KickRef(R, k);
    }
    return true;
}

/* The microcode set in VU1 micro memory when render/vu1_ref has references for it, else -1. */
static int SetIndex() {
    static const u32 sizes[7] = {0x2458, 0xf78, 0x3a68, 0x1a90, 0x2748, 0x3d30, 0xdc8};
    static const u32 crcs[7] = {0x9dc1acd8u, 0xcc513879u, 0x9d68d149u, 0xb45013b1u, 0x57bd1d1du, 0x5e8387beu, 0x8eae30cbu};
    /* the game swaps sets several times a frame: remember each image by 32 words spread over it
       (the CRCs run once per distinct image) */
    static u32 gen = ~0u;
    static int last = -1;
    if (gen == g_micro_gen) return last;
    gen = g_micro_gen;
    std::array<u32, 32> sample;
    for (u32 i = 0; i < 32; ++i) std::memcpy(&sample[i], Vu1Micro() + i * 0x1f8, 4);
    static std::vector<std::pair<std::array<u32, 32>, int>> seen;
    for (const auto& e : seen)
        if (e.first == sample) return last = e.second;
    int set = -1;
    for (int k = 0; k < 7; ++k)
        if ((Crc(Vu1Micro(), sizes[k], 0xffffffffu) ^ 0xffffffffu) == crcs[k]) { set = k; break; }
    if (seen.size() < 64) seen.push_back({sample, set});
    return last = set;
}

/* The set in VU1 micro memory when render/vu1_ref has references for it, else -1. */
static int RefSet() {
    const int s = SetIndex();
    return s >= 0 && s <= 6 ? s : -1;
}

/* References RefRun may use in place of the interpreter: every loop of sets 0, 2, 4 and 5 the
   references cover, and of sets 1, 3 and 6 the loops checked against the interpreter in game
   (vu1_ref_check) or against captures (test_vu1_ref).  [debug] vu1_ref_unchecked = 1 lifts the
   list (with vu1_ref_check, to check new ones). */
static bool RefChecked(int set, u32 loop) {
    static const bool all = xsg_cfg("debug.vu1_ref_unchecked") && std::atoi(xsg_cfg("debug.vu1_ref_unchecked"));
    if (all) return true;
    if (set == 0 && loop == 0x0e20) return false;   /* written, not yet checked */
    if (set == 4 && loop == 0x0f20) return false;
    if (set == 0 || set == 2 || set == 4 || set == 5) return true;
    static const struct { int set; u32 loop; } ok[] = {
        {1, 0x0730}, {1, 0x08f0}, {1, 0x0af8}, {3, 0x14d8}, {3, 0x1878}, {6, 0x0730},
        {1, 0x0da8}, {6, 0x0938}, {6, 0x0ad8},
    };
    for (const auto& e : ok)
        if (e.set == set && e.loop == loop) return true;
    return false;
}

/* [debug] vu1_ref_check = 1: every VU1 run the C references cover also runs on
   the interpreter; the GIF output, the registers and VU1 data memory are
   compared (the interpreter's result is used).  For checking changes to
   render/vu1_ref. */
bool RefCheck(u32 pc, u32 top, u32 itop) {
    static Vu1Ref* R = static_cast<Vu1Ref*>(std::calloc(1, sizeof(Vu1Ref)));
    static u8* copy = static_cast<u8*>(std::malloc(16384));
    static u32 gen = 0;
    static int set = -1;
    static unsigned long long n, bad;
    if (gen != g_micro_gen) {
        gen = g_micro_gen;
        set = RefSet();
    }
    if (set < 0) return false;
    GiveRegs();
    VuWrote();
    xsgvu::SaveRegs(R->regs);
    const Vu1CapRegs in = R->regs;
    std::memcpy(copy, Vu1Data(), 16384);
    R->memp = copy;
    R->set = set;
    R->pc = pc;
    R->top = top;
    R->itop = itop;
    const unsigned csr = vu_ref_fpu_enter();
    const int rc = vu1_ref_run(R, nullptr);
    vu_ref_fpu_leave(csr);
    if (rc != VU1REF_OK) return false;
    std::vector<u8> ref;
    for (u32 k = 0; k < R->nkick; ++k) ref.insert(ref.end(), R->kick[k].qw, R->kick[k].qw + R->kick[k].nqw * 16);
    /* the interpreter, its kicks captured and passed on */
    static std::vector<u8>* sink;
    std::vector<u8> got;
    sink = &got;
    xsgvu::LoadRegs(in);
    xsgvu::SetKick([](const u8* data, u32 q) {
        const u32 q0 = q;
        for (u32 guard = 0; guard < 1024; ++guard) {
            u64 lo;
            std::memcpy(&lo, data + (q & 0x3ff) * 16, 8);
            const u32 nloop = u32(lo & 0x7fff), eop = u32(lo >> 15) & 1, flg = u32(lo >> 58) & 3;
            u32 nreg = u32(lo >> 60) & 15;
            if (!nreg) nreg = 16;
            const u32 body = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
            if (body > 1024) break;
            for (u32 i = 0; i <= body; ++i, ++q) sink->insert(sink->end(), data + (q & 0x3ff) * 16, data + (q & 0x3ff) * 16 + 16);
            if (eop) break;
        }
        Path1Kick(data, q0);
    });
    xsgvu::Run(pc, top, itop);
    xsgvu::SetKick(Path1Kick);
    Vu1CapRegs out;
    xsgvu::SaveRegs(out);
    n++;
    const bool kdiff = ref != got;
    const bool mdiff = std::memcmp(copy, Vu1Data(), 16384) != 0;
    const bool rdiff = std::memcmp(out.vf, R->regs.vf, sizeof out.vf) || std::memcmp(out.vi, R->regs.vi, sizeof out.vi);
    /* the references keep the microcode's temporaries only as far as later runs read them:
       registers are reported with a difference, not counted as one */
    if (kdiff || mdiff) {
        /* the first difference of each (set, entry, loop) is logged; the rest only counted */
        static std::map<u64, u64> seen;
        const u32 loop = (in.vi[15] & 0xffff) * 8;
        const u64 key = u64(set) << 40 | u64(pc) << 20 | loop;
        if (seen[key]++ == 0 && seen.size() <= 64) {
            size_t at = 0;
            while (at < std::min(ref.size(), got.size()) && ref[at] == got[at]) ++at;
            xsg_logf("[vu1ref] set %d pc 0x%x loop 0x%x: kicks %s (%zu / %zu bytes, first at %zu), memory %s, regs %s\n", set, pc,
                     loop, kdiff ? "differ" : "same", ref.size(), got.size(), at, mdiff ? "differs" : "same",
                     rdiff ? "differ" : "same");
        }
        bad++;
    }
    if (n % 100000 == 0) xsg_logf("[vu1ref] checked %llu runs, %llu differ\n", n, bad);
    return true;
}

/* [debug] native_miss: the VU1 programs left to the interpreter while the native renderer is
   on (what it draws then reaches only the GS), counted by (pc, loop), logged every 600 frames. */
struct MissCount { u64 runs = 0, ns = 0, ref = 0; };
MissCount* NativeMiss(u32 pc) {
    static const bool on = xsg_cfg("debug.native_miss") && std::atoi(xsg_cfg("debug.native_miss"));
    if (!on) return nullptr;
    static std::map<std::pair<u32, u64>, MissCount> runs;   // (set or microcode CRC, pc << 32 | loop)
    static u32 last = 0, gen = ~0u, crc = 0;
    if (gen != g_micro_gen) {
        gen = g_micro_gen;
        crc = Crc(Vu1Micro(), 0x4000, 0xffffffffu) ^ 0xffffffffu;
        /* the set (port/docs/VU1_PROGRAMS.md §1), by the CRC of its own bytes: 0x500 + set number */
        static const u32 sizes[7] = {0x2458, 0xf78, 0x3a68, 0x1a90, 0x2748, 0x3d30, 0xdc8};
        static const u32 crcs[7] = {0x9dc1acd8u, 0xcc513879u, 0x9d68d149u, 0xb45013b1u, 0x57bd1d1du, 0x5e8387beu, 0x8eae30cbu};
        for (int k = 0; k < 7; ++k)
            if ((Crc(Vu1Micro(), sizes[k], 0xffffffffu) ^ 0xffffffffu) == crcs[k]) { crc = 0x500u + u32(k); break; }
        static std::set<u32> dumped;   // [debug] native_miss_dir: each microcode image once, to tell the sets apart
        const char* dir = xsg_cfg("debug.native_miss_dir");
        if (dir && *dir && dumped.insert(crc).second) {
            char path[512];
            std::snprintf(path, sizeof path, "%s/micro_%08x.bin", dir, crc);
            if (FILE* f = std::fopen(path, "wb")) { std::fwrite(Vu1Micro(), 1, 0x4000, f); std::fclose(f); }
        }
    }
    if (xsg_frame / 600 != last / 600 && !runs.empty()) {   // the last 600 frames, by time spent
        std::vector<std::pair<std::pair<u32, u64>, MissCount>> v(runs.begin(), runs.end());
        std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second.ns > b.second.ns; });
        char b[1536];
        int n = std::snprintf(b, sizeof b, "[native] frame %u: VU1 runs without a native form (ms in 600 frames):", xsg_frame);
        for (size_t i = 0; i < v.size() && i < 12 && n < int(sizeof b) - 64; ++i) {
            const u32 id = v[i].first.first;
            const bool isset = id >= 0x500 && id < 0x507;
            n += std::snprintf(b + n, sizeof b - n, " %s%x pc %#x loop %#x: %.0f ms x%llu%s;", isset ? "set " : "micro ", isset ? id - 0x500 : id,
                               u32(v[i].first.second >> 32), u32(v[i].first.second), double(v[i].second.ns) * 1e-6,
                               (unsigned long long)v[i].second.runs, v[i].second.ref ? " (ref)" : "");
        }
        xsg_logf("%s\n", b);
        runs.clear();
    }
    last = xsg_frame;
    MissCount& m = runs[{crc, u64(pc) << 32 | ((TakeRegs()->regs.vi[15] & 0xffff) * 8)}];
    m.runs++;
    return &m;
}

/* A run no native path took, on its C reference (render/vu1_ref, bit-exact with the interpreter)
   where one exists: set 0's strip_face loop 0x0fd0, its lit loops' Face/Back entries, the
   set-2 programs without a native form...  The interpreter was ~80 % of the game thread in
   the Elsa cutscenes (#3); the references cost a fraction of it.  [debug] vu1_ref_run = 0: the
   interpreter for everything (A/B). */
bool RefRun(u32 pc, u32 top, u32 itop) {
    static const bool on = !(xsg_cfg("debug.vu1_ref_run") && !std::atoi(xsg_cfg("debug.vu1_ref_run")));
    if (!on) return false;
    static u32 gen = 0;
    static int set = -1;
    if (gen != g_micro_gen) {   /* re-identify the microcode after every MPG */
        gen = g_micro_gen;
        set = RefSet();
    }
    if (set < 0 || !RefChecked(set, (TakeRegs()->regs.vi[15] & 0xffff) * 8)) return false;
    if (!RunRef(set, pc, top, itop)) return false;   // the interpreter runs it
    VuWrote();
    for (u32 k = 0; k < g_ref->nkick; ++k) KickRef(g_ref, k);
    return true;
}

/* [debug] vu1_capture_missing: the first 40 MSCNT runs of each (set, entry, loop) without a C
   reference go to the VU1 capture (test_vu1_ref checks new references against them offline). */
static int SetIndex();
bool CapMissingWanted(u32 pc) {
    static const bool on = xsgvu::CapMissing();
    if (!on) return false;
    static std::map<u64, u32> n;
    const u32 loop = (TakeRegs()->regs.vi[15] & 0xffff) * 8;
    return n[u64(SetIndex() & 0xff) << 40 | u64(pc) << 20 | loop]++ < 40;
}

void RunVu1(u32 pc) {
    // TOP/ITOP as VIF1 hands them over; then the double buffer flips.
    const u32 top = vif.tops, itop = vif.itops;
    if (vif.dbf) { vif.dbf = false; vif.tops = vif.base; }
    else { vif.dbf = true; vif.tops = vif.base + vif.ofst; }
    static bool init = false;
    if (!init) { init = true; xsgvu::SetKick(Path1Kick); }
    static const bool off = xsg_cfg("debug.vu1") && !std::atoi(xsg_cfg("debug.vu1"));
    static const bool ref_check = xsg_cfg("debug.vu1_ref_check") && std::atoi(xsg_cfg("debug.vu1_ref_check"));
    if (!off && ref_check && RefCheck(pc, top, itop)) return;
    g_native_msgs = g_mode == Mode::Gpu && NativeOn();
    if (!off && (NativeStrip(pc, top, itop) || NativeSkin(pc, top, itop) || NativeSet0Lit(pc, top, itop))) return;
    MissCount* miss = g_native_msgs ? NativeMiss(pc) : nullptr;
    const auto miss_t0 = miss ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
    /* [debug] native_screen = 0: no screen-space native batches.  The state programs (0x00-0x40:
       nop and the A+D flush kicks) draw nothing; everything else gets the window markers. */
    static const bool screen = !(xsg_cfg("debug.native_screen") && !std::atoi(xsg_cfg("debug.native_screen")));
    const bool win = g_native_msgs && screen && pc > 0x40;
    if (win) xsggpu::Native(GPU_NATIVE_SCREEN_BEGIN, 0, nullptr, 0);
    /* only MSCNT runs (pc = the resume point): their loops end in the stop pair they resumed after, so
       the resume point stays; an MSCAL entry stops where its program does (the interpreter sets it) */
    const bool by_ref = !off && pc == xsgvu::Resume() && pc > 0x40 && RefRun(pc, top, itop);
    if (!off && !by_ref) {
        const bool cap = pc == xsgvu::Resume() && pc > 0x40 && CapMissingWanted(pc);
        if (cap) xsgvu::CapForce(true);
        GiveRegs();
        VuWrote();
        xsgvu::Run(pc, top, itop);
        if (cap) xsgvu::CapForce(false);
    }
    if (miss) {
        miss->ns += u64(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - miss_t0).count());
        miss->ref += by_ref;
    }
    if (win) xsggpu::Native(GPU_NATIVE_SCREEN_END, 0, nullptr, 0);
}

void VifData(u32 w) {
    switch (vif.kind) {
    case 1:
        vif.gif_words[vif.gif_n++] = w;
        if (vif.gif_n == 4) {
            vif.gif_n = 0;
            GsQword(2, u64(vif.gif_words[0]) | u64(vif.gif_words[1]) << 32,
                      u64(vif.gif_words[2]) | u64(vif.gif_words[3]) << 32);
            st.direct_qw++;
        }
        break;
    case 2:
        std::memcpy(Vu1Micro() + (vif.addr & 0x3ffc), &w, 4);
        vif.addr += 4;
        break;
    case 3:
        for (int b = 0; b < 4; ++b) {
            if (vif.upk_acc_n == 0) break;
            vif.upk_buf[vif.upk_have++] = u8(w >> (8 * b));
            if (vif.upk_have == vif.upk_elem) {
                UnpackElement();
                vif.upk_have = 0;
                vif.upk_acc_n--;
            }
        }
        break;
    case 4:
        if (vif.st_kind == 1) vif.row[vif.st_n++ & 3] = w;
        else if (vif.st_kind == 2) vif.col[vif.st_n++ & 3] = w;
        else if (vif.st_kind == 3) vif.mask = w;
        break;
    default:
        break;
    }
    vif.want--;
}

/* The scene camera (GpuNativeCamera): queued by the game at packet build
   (xsg_native_camera_mark), sent when the VIF stream reaches its MARK. */
GpuNativeCamera g_cam_q[64];
u32 g_cam_head, g_cam_tail;
u32 g_entry;    /* the VU1 program started last, not counting those that only kick registers */
/* The new renderer alone (EgAlone): what a model's programs would do is done by it.  They are not run, nor their geometry unpacked, but
   for those it does not know; the constants, and the small programs that kick registers, go on as ever. */
bool g_vu_off;
bool g_marked;              /* a part's MARK came since the last program was started */
const u8* g_leave_out;      /* a part's VIF codes, which come next, */
u32 g_leave_out_qw;         /* and how many there are */

void VifCode(u32 w) {
    const u32 cmd = (w >> 24) & 0x7f, num = (w >> 16) & 0xff, imm = w & 0xffff;
    vif.code = w;
    vif.kind = 0;
    switch (cmd) {
    case 0x00: break;                                       // NOP
    case 0x01: vif.cl = imm & 0xff; vif.wl = (imm >> 8) & 0xff; vif.cycle = 0; break;
    case 0x02: vif.ofst = imm & 0x3ff; vif.dbf = false; vif.tops = vif.base; break;
    case 0x03: vif.base = imm & 0x3ff; break;
    case 0x04: vif.itops = imm & 0x3ff; break;              // ITOP
    case 0x05: vif.mode = imm & 3; break;
    case 0x06: break;                                       // MSKPATH3
    case 0x07:                                              // MARK
        if (imm >= 0xCB00 && imm <= 0xCBFF) {   // the object of the following batches (xsg_native_objects_on): actor + 1, or a hook's 65..255
            if (g_mode == Mode::Gpu && NativeOn() && !EgAlone()) xsggpu::Native(GPU_NATIVE_OBJECT, imm - 0xCB00, nullptr, 0);
        } else if (imm > 0xCD00 && imm <= 0xCDFF) {   // ... and they are a sky (sky_hull.cpp xsg_sky_mark)
            if (g_mode == Mode::Gpu && NativeOn() && !EgAlone()) xsggpu::Native(GPU_NATIVE_SKY, imm - 0xCD00, nullptr, 0);
        } else if (imm >= 0xE000 && imm <= 0xEFFF) {   // a part for the new renderer (eg_game.cpp)
            const bool known = EgMark(imm - 0xE000, Vu1Data(), g_entry, &g_leave_out, &g_leave_out_qw);
            g_marked = true;
            if (!g_vu_off || !known) g_leave_out = nullptr;
            if (g_vu_off && !known) g_vu_off = false, RunVu1(g_entry);
        } else if (imm >= 0xF000 && imm < 0xF400) {     // a texture set in place of its uploads (eg_game.cpp)
            EgLay(imm - 0xF000, [](const void* q, u32 n) { GifSend(2, static_cast<const u8*>(q), n); });
        } else if (imm == 0xCA4E && g_cam_tail != g_cam_head) {   // the scene camera (xsg_native_camera_mark)
            const GpuNativeCamera c = g_cam_q[g_cam_tail++ & 63];
            if (g_mode == Mode::Gpu && NativeOn() && !EgAlone()) xsggpu::Native(GPU_NATIVE_CAMERA, 0, &c, sizeof c);
        }
        break;
    case 0x10: case 0x11: case 0x13: break;                 // FLUSHE/FLUSH/FLUSHA
    case 0x14: case 0x15:
        st.mscal++;
        if (imm * 8 > 0x40) {
            if (g_vu_off && !g_marked) EgUnrun(g_entry);
            g_entry = imm * 8, g_marked = false;
        }
        g_vu_off = EgAlone() && imm * 8 > 0x40;
        if (!g_vu_off) RunVu1(imm * 8);
        break;   // MSCAL/MSCALF
    case 0x17: st.mscnt++; if (!g_vu_off) RunVu1(xsgvu::Resume()); break;     // MSCNT
    case 0x20: vif.st_kind = 3; vif.st_n = 0; vif.want = 1; break;  // STMASK
    case 0x30: vif.st_kind = 1; vif.st_n = 0; vif.want = 4; break;  // STROW
    case 0x31: vif.st_kind = 2; vif.st_n = 0; vif.want = 4; break;  // STCOL
    case 0x4A:
        st.mpg++;
        { static int n = 0; static const bool t = xsg_cfg_on("debug.mpg_trace");
          if (t && n++ < 40) xsg_logf("[vif1] MPG addr 0x%x num %u\n", imm * 8, num ? num : 256); }
        g_micro_gen++;
        VuWrote();
        vif.kind = 2; vif.addr = imm * 8; vif.want = (num ? num : 256) * 2;
        break;
    case 0x50: case 0x51:
        vif.kind = 1; vif.gif_n = 0; vif.want = (imm ? imm : 65536) * 4;
        break;
    default:
        if ((cmd & 0x60) == 0x60) {                         // UNPACK
            st.unpack++;
            xsgvu::CapUnpack(w, vif.cl | vif.wl << 8 | vif.mode << 16);   // XSG_VU1_CAPTURE
            u32 vn = (cmd >> 2) & 3, vl = cmd & 3;
            u32 n = num ? num : 256;
            u32 bits = (32u >> vl) * (vn + 1);
            if (vn == 3 && vl == 3) bits = 16;
            vif.kind = 3;
            vif.upk_vn = vn; vif.upk_vl = vl; vif.upk_usn = (imm >> 14) & 1;
            vif.upk_elem = bits / 8;
            vif.upk_have = 0;
            vif.upk_acc_n = n;
            vif.addr = (imm & 0x3ff) * 16 + ((imm & 0x8000) ? vif.tops * 16 : 0);
            vif.cycle = 0;
            /* the quadwords it reaches */
            const u32 at = (vif.addr >> 4) & 0x3ff, to = at + (vif.wl && vif.cl > vif.wl ? (n - 1) / vif.wl * vif.cl + (n - 1) % vif.wl + 1 : n);
            if (to > GPU_SKIN_PAL_QW0 && at < GPU_SKIN_PAL_QW0 + GPU_SKIN_PAL_NQW) g_pal_new = true;
            if (to > GPU_SKIN_PAL_QW0 + GPU_SKIN_PAL_NQW) g_const_gen++;
            u32 elems = n;
            if (vif.wl > vif.cl && vif.cl) elems = vif.cl * (n / vif.wl) + std::min(n % vif.wl, vif.cl);
            vif.want = (elems * bits + 31) / 32;
            vif.upk_acc_n = elems;
        } else {
            if (st.bad_vif++ < 10) xsg_logf("[vif1] unknown VIF code %08x\n", w);
        }
        break;
    }
    if (cmd == 0x20 || cmd == 0x30 || cmd == 0x31) vif.kind = 4;
    vif.code = w;
}

/* Stage 10b: UNPACK/MPG data in bulk (same results as VifData word by word).
   Starts only on an element boundary at a word boundary; returns the words
   consumed (0 = take the word-by-word path). */
u32 VifBulk(const u8* p, u32 words) {
    u32 n = std::min(words, vif.want);
    if (vif.kind == 1) {
        /* DIRECT/DIRECTHL: whole quadwords to the GIF in one block (most of the
           VIF stream in battle effects; word by word it was the game thread's
           top function).  A partial quadword keeps the per-word path. */
        if (vif.gif_n != 0 || n < 4) return 0;
        const u32 q = n / 4;
        GifSend(2, p, q);
        st.direct_qw += q;
        vif.want -= q * 4;
        return q * 4;
    }
    if (vif.kind == 2) {
        u8* m = Vu1Micro();
        for (u32 i = 0; i < n;) {   // whole runs up to the end of micro memory (the game swaps sets several times a frame)
            const u32 at = vif.addr & 0x3ffc, k = std::min(n - i, (0x4000 - at) / 4);
            std::memcpy(m + at, p + 4 * i, size_t(k) * 4);
            vif.addr += k * 4;
            i += k;
        }
        vif.want -= n;
        return n;
    }
    if (vif.kind != 3 || vif.upk_have != 0 || !vif.upk_acc_n) return 0;
    const u32 elem = vif.upk_elem;
    const u32 bytes = n * 4;
    u32 k = std::min(vif.upk_acc_n, bytes / elem);
    if (!k) return 0;
    const bool plain = vif.mode == 0 && !((vif.code >> 28) & 1);   // no row/col arithmetic, no write mask
    const u8* q = p;
    /* The plain formats (not V4-5): one decoder for the run, as UnpackElement does it (missing components 0, S_*
       broadcast). */
    if (plain && vif.upk_vl <= 2) {
        u8* const data = Vu1Data();
        auto run = [&](auto decode) {
            u32 addr = vif.addr, cycle = vif.cycle;
            const bool row = vif.cl == vif.wl;   // no gaps
            const u32 wl = vif.wl, skip = (vif.cl - wl) * 16, cl = vif.cl;
            for (u32 e = 0; e < k; ++e, q += elem) {
                _mm_storeu_si128(reinterpret_cast<__m128i*>(data + (addr & 0x3ff0)), decode(q));
                addr += 16;
                if (row || cl < wl) continue;
                if (++cycle == wl) { cycle = 0; addr += skip; }
            }
            if (row) cycle = wl ? (cycle + k) % wl : cycle + k;
            vif.addr = addr;
            vif.cycle = cycle;
        };
        const bool usn = vif.upk_usn;
        auto parts = [&](auto n, auto wide) {   // n bytes of components, each to 32 bits, the rest zero
            run([=](const u8* a) {
                u64 v = 0;
                std::memcpy(&v, a, n());
                const __m128i x = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(&v));
                if constexpr (wide()) return usn ? _mm_cvtepu16_epi32(x) : _mm_cvtepi16_epi32(x);
                else return usn ? _mm_cvtepu8_epi32(x) : _mm_cvtepi8_epi32(x);
            });
        };
        using std::integral_constant;
        switch (vif.upk_vl << 2 | vif.upk_vn) {
        case 0: run([](const u8* a) { u32 v; std::memcpy(&v, a, 4); return _mm_set1_epi32(int(v)); }); break;
        case 1: run([](const u8* a) { return _mm_loadl_epi64(reinterpret_cast<const __m128i*>(a)); }); break;
        case 2: run([](const u8* a) {
                    return _mm_unpacklo_epi64(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(a)), _mm_loadu_si32(a + 8));
                }); break;
        case 3: run([](const u8* a) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(a)); }); break;
        case 4: run([&](const u8* a) { const u32 v = u32(a[0]) | u32(a[1]) << 8; return _mm_set1_epi32(usn ? int(v) : int(std::int16_t(v))); }); break;
        case 5: parts(integral_constant<int, 4>(), std::true_type()); break;
        case 6: parts(integral_constant<int, 6>(), std::true_type()); break;
        case 7: parts(integral_constant<int, 8>(), std::true_type()); break;
        case 8: run([=](const u8* a) { return _mm_set1_epi32(usn ? int(a[0]) : int(std::int8_t(a[0]))); }); break;
        case 9: parts(integral_constant<int, 2>(), std::false_type()); break;
        case 10: parts(integral_constant<int, 3>(), std::false_type()); break;
        case 11: parts(integral_constant<int, 4>(), std::false_type()); break;
        }
    } else {
        for (u32 e = 0; e < k; ++e, q += elem) {
            std::memcpy(vif.upk_buf, q, elem);
            UnpackElement();
        }
    }
    vif.upk_acc_n -= k;
    u32 used = k * elem;
    u32 w = (used + 3) / 4;
    if (vif.upk_acc_n && (used & 3)) {
        // the rest of the last word starts the next element
        const u32 rest = 4 - (used & 3);
        u32 take = std::min(rest, elem);   // rest < elem here (k is maximal)
        std::memcpy(vif.upk_buf, p + used, take);
        vif.upk_have = take;
    }
    vif.want -= w;
    return w;
}

void VifWords(const u8* p, u32 words) {
    for (u32 i = 0; i < words;) {
        if (vif.want) {
            if (vif.kind >= 1 && vif.kind <= 3) {
                const u32 n = VifBulk(p + i * 4, words - i);
                if (n) { i += n; continue; }
            }
            u32 w;
            std::memcpy(&w, p + i * 4, 4);
            VifData(w);
        } else {
            u32 w;
            std::memcpy(&w, p + i * 4, 4);
            g_vif_code_at = u32(uintptr_t(p + i * 4));
            VifCode(w);
        }
        ++i;
    }
}

/* ---------------------------------------------------------------- DMA */

struct Chan { volatile u32* chcr; volatile u32* madr; volatile u32* qwc; volatile u32* tadr; };
Chan ChanRegs(u32 base) {
    auto r = [](u32 a) { return reinterpret_cast<volatile u32*>(uintptr_t(a)); };
    return {r(base), r(base + 0x10), r(base + 0x20), r(base + 0x30)};
}

void Deliver(int ch, const u8* p, u32 qwords) {
    if (!qwords) return;
    if (ch == 2) { st.gif_qw += qwords; GifSend(3, p, qwords); }
    else {
        st.vif_qw += qwords;
        if (g_leave_out && p == g_leave_out && qwords == g_leave_out_qw && !vif.want) { g_leave_out = nullptr; return; }
        VifWords(p, qwords * 4);
    }
}

void RunChannel(int ch, u32 base) {
    Chan c = ChanRegs(base);
    u32 chcr = *c.chcr;
    const u32 mode = (chcr >> 2) & 3;
    const bool tte = (chcr >> 6) & 1;
    if (ch == 2) st.gif_kicks++; else st.vif_kicks++;
    if (mode == 0) {                        // normal
        Deliver(ch, Ptr(*c.madr), *c.qwc & 0xffff);
        *c.qwc = 0;
        return;
    }
    if (mode != 1) {
        xsg_logf("[dma] ch%d mode %u not supported\n", ch, mode);
        return;
    }
    // A pending QWC before the chain (as the hardware would send first).
    if (*c.qwc & 0xffff) Deliver(ch, Ptr(*c.madr), *c.qwc & 0xffff);
    u32 tadr = *c.tadr;
    u32 asr[2];
    int asp = 0;
    for (u32 n = 0; n < (1u << 20); ++n) {
        const u8* t = Ptr(tadr);
        u32 tag[4];
        std::memcpy(tag, t, 16);
        st.tags++;
        static const bool trace = xsg_cfg_on("debug.dma_trace");
        if (trace) xsg_logf("[dma] ch%d tag @%08x: %08x %08x %08x %08x\n", ch, tadr, tag[0], tag[1], tag[2], tag[3]);
        const u32 qwc = tag[0] & 0xffff, id = (tag[0] >> 28) & 7, addr = tag[1] & 0xfffffff0u;
        if (tte && ch == 1) VifWords(t + 8, 2);
        bool end = false;
        switch (id) {
        case 0: Deliver(ch, Ptr(addr), qwc); end = true; break;                 // refe
        case 1: Deliver(ch, t + 16, qwc); tadr += 16 + qwc * 16; break;         // cnt
        case 2: Deliver(ch, t + 16, qwc); tadr = addr; break;                   // next
        case 3: case 4: Deliver(ch, Ptr(addr), qwc); tadr += 16; break;         // ref/refs
        case 5:                                                                 // call
            Deliver(ch, t + 16, qwc);
            if (asp < 2) asr[asp++] = tadr + 16 + qwc * 16;
            tadr = addr;
            break;
        case 6:                                                                 // ret
            Deliver(ch, t + 16, qwc);
            if (asp) tadr = asr[--asp];
            else end = true;
            break;
        case 7: Deliver(ch, t + 16, qwc); end = true; break;                    // end
        }
        if (end) break;
        if ((tag[0] >> 31) && (chcr & 0x80)) break;                             // IRQ with TIE
    }
    *c.tadr = tadr;
    *c.qwc = 0;
}

/* ---------------------------------------------------------------- PNG */

u32 Crc(const u8* p, size_t n, u32 c) {
    static u32 table[256];
    if (!table[1])
        for (u32 i = 0; i < 256; ++i) {
            u32 v = i;
            for (int k = 0; k < 8; ++k) v = v & 1 ? 0xedb88320u ^ (v >> 1) : v >> 1;
            table[i] = v;
        }
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 255] ^ (c >> 8);
    return c;
}

void Be32(std::vector<u8>& o, u32 v) {
    o.push_back(u8(v >> 24)); o.push_back(u8(v >> 16)); o.push_back(u8(v >> 8)); o.push_back(u8(v));
}

void Chunk(std::FILE* f, const char* type, const std::vector<u8>& data) {
    std::vector<u8> b;
    Be32(b, u32(data.size()));
    b.insert(b.end(), type, type + 4);
    b.insert(b.end(), data.begin(), data.end());
    Be32(b, Crc(b.data() + 4, b.size() - 4) ^ 0xffffffffu);
    std::fwrite(b.data(), 1, b.size(), f);
}

/* RGB rows -> PNG with stored (uncompressed) deflate blocks. */
bool WritePng(const std::string& path, const std::vector<u8>& rgb, u32 w, u32 h) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    static const u8 sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    std::fwrite(sig, 1, 8, f);
    std::vector<u8> ihdr;
    Be32(ihdr, w); Be32(ihdr, h);
    ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
    Chunk(f, "IHDR", ihdr);
    std::vector<u8> raw;
    raw.reserve(size_t(h) * (w * 3 + 1));
    for (u32 y = 0; y < h; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgb.begin() + size_t(y) * w * 3, rgb.begin() + size_t(y + 1) * w * 3);
    }
    std::vector<u8> z = {0x78, 0x01};
    u32 a = 1, b = 0;
    for (u8 c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    for (size_t off = 0; off < raw.size() || off == 0;) {
        size_t n = std::min<size_t>(65535, raw.size() - off);
        bool last = off + n >= raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(u8(n)); z.push_back(u8(n >> 8)); z.push_back(u8(~n)); z.push_back(u8(~n >> 8));
        z.insert(z.end(), raw.begin() + off, raw.begin() + off + n);
        off += n;
        if (last) break;
    }
    Be32(z, (b << 16) | a);
    Chunk(f, "IDAT", z);
    Chunk(f, "IEND", {});
    std::fclose(f);
    return true;
}

/* ---------------------------------------------------------------- screenshots */

std::set<u32> shot_frames;
u32 shot_every = 0;
bool shot_vram = false;
std::string shot_dir;
bool shot_init = false;

void ShotInit() {
    shot_init = true;
    if (const char* s = xsg_cfg("debug.shot"))
        for (const char* p = s; *p;) {
            char* e;
            unsigned long v = std::strtoul(p, &e, 0);
            if (e == p) break;
            shot_frames.insert(u32(v));
            p = *e ? e + 1 : e;
        }
    if (const char* s = xsg_cfg("debug.shot_every")) shot_every = u32(std::strtoul(s, nullptr, 0));
    shot_vram = xsg_cfg("debug.shot_vram") && std::atoi(xsg_cfg("debug.shot_vram"));
    const char* d = xsg_cfg("debug.shot_dir");
    shot_dir = d ? d : XSG_DEFAULT_SHOT_DIR;
    if (!shot_frames.empty() || shot_every) {
        mkdir(shot_dir.c_str(), 0755);
        xsg_logf("[shot] %zu frames, every %u, vram %d -> %s\n", shot_frames.size(), shot_every, int(shot_vram),
                 shot_dir.c_str());
    }
}

u64 Priv(u32 off) { return *reinterpret_cast<volatile u64*>(uintptr_t(PS2_GSPRIV_BASE + off)); }

/* Where displayed pixels come from: the software GS, or a copy of xsg-gpu's
   local memory (decoded with the same swizzle code). */
struct PixelSource {
    const Gs* soft = nullptr;
    const ps2host::gs::Memory* mem = nullptr;
    u32 operator()(u32 fbp, u32 fbw, u32 psm, u32 x, u32 y) const {
        if (soft) return soft->FramePixel(fbp, fbw, psm, x, y);
        const u32 c = mem->Read(fbp * 32, fbw, x, y, psm);
        if (psm == 0x02 || psm == 0x0A)
            return ((c & 31) << 3) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 19) | ((c & 0x8000) ? 0x80000000u : 0);
        if (psm == 0x01) return (c & 0xFFFFFF) | 0x80000000u;
        return c;
    }
};

PixelSource SoftSource() {
    PixelSource s;
    G().Finish();
    s.soft = &G();
    return s;
}

ps2host::gs::Memory* g_gpu_mem;
PixelSource GpuSource() {
    if (!g_gpu_mem) g_gpu_mem = new ps2host::gs::Memory;
    std::memcpy(g_gpu_mem->data(), xsggpu::ReadVram(), 4u << 20);
    PixelSource s;
    s.mem = g_gpu_mem;
    return s;
}

/* The displayed buffer (DISPFB of the enabled circuit). */
struct Shown { u32 fbp, fbw, psm, dbx, dby, w, h; };
Shown Displayed(bool fixed_512) {
    const u64 pmode = Priv(0x00);
    int circ = (pmode & 1) ? 1 : (pmode & 2) ? 2 : 1;
    u64 dispfb = Priv(circ == 1 ? 0x70 : 0x90), display = Priv(circ == 1 ? 0x80 : 0xA0);
    if (circ == 1 && dispfb == 0 && display == 0) { dispfb = Priv(0x90); display = Priv(0xA0); }
    Shown d;
    d.fbp = u32(dispfb & 0x1ff); d.fbw = u32(dispfb >> 9) & 63; d.psm = u32(dispfb >> 15) & 31;
    d.dbx = u32(dispfb >> 32) & 0x7ff; d.dby = u32(dispfb >> 43) & 0x7ff;
    u32 magh = u32(display >> 23) & 15, dw = u32(display >> 32) & 0xfff, dh = u32(display >> 44) & 0x7ff;
    d.w = (dw + 1) / (magh + 1); d.h = dh + 1;
    if (!display || fixed_512) { d.w = 512; d.h = 448; }
    if (!d.fbw) d.fbw = fixed_512 ? 8 : (d.w + 63) / 64;
    if (d.w > 1024) d.w = 1024;
    if (d.h > 1024) d.h = 1024;
    return d;
}

std::vector<u8> Grab(const PixelSource& px, const Shown& d) {
    std::vector<u8> rgb(size_t(d.w) * d.h * 3);
    for (u32 y = 0; y < d.h; ++y)
        for (u32 x = 0; x < d.w; ++x) {
            u32 p = px(d.fbp, d.fbw, d.psm, x + d.dbx, y + d.dby);
            u8* o = &rgb[(size_t(y) * d.w + x) * 3];
            o[0] = u8(p); o[1] = u8(p >> 8); o[2] = u8(p >> 16);
        }
    return rgb;
}

/* XSG_STREAM=<fifo>: every vblank, the displayed buffer as raw 512x448 RGB24
   on a FIFO (for the status site's live video).  A writer thread takes the
   latest frame; frames are dropped while it is busy or no reader is attached. */
struct Stream {
    std::string path;
    std::mutex m;
    std::condition_variable cv;
    std::vector<u8> buf, out;
    bool ready = false;
    int fd = -1;
};
Stream* g_stream = nullptr;

void StreamWriter() {
    Stream& s = *g_stream;
    for (;;) {
        {
            std::unique_lock<std::mutex> l(s.m);
            s.cv.wait(l, [&] { return s.ready; });
            s.out.swap(s.buf);
            s.ready = false;
        }
        if (s.fd < 0) {
            s.fd = ::open(s.path.c_str(), O_WRONLY | O_NONBLOCK);
            if (s.fd < 0) continue;  // no reader yet
            ::fcntl(s.fd, F_SETFL, ::fcntl(s.fd, F_GETFL) & ~O_NONBLOCK);
        }
        size_t off = 0;
        while (off < s.out.size()) {
            ssize_t n = ::write(s.fd, s.out.data() + off, s.out.size() - off);
            if (n <= 0) { ::close(s.fd); s.fd = -1; break; }  // reader went away
            off += size_t(n);
        }
    }
}

void StreamFrame() {
    if (!g_stream) return;
    {
        std::lock_guard<std::mutex> l(g_stream->m);
        if (g_stream->ready) return;  // writer still busy: drop
    }
    std::vector<u8> v = Grab(SoftSource(), Displayed(true));
    std::lock_guard<std::mutex> l(g_stream->m);
    g_stream->buf.swap(v);
    g_stream->ready = true;
    g_stream->cv.notify_one();
}

void StreamInit() {
    const char* p = xsg_cfg("debug.stream");
    if (!p || !*p) return;
    ::signal(SIGPIPE, SIG_IGN);
    g_stream = new Stream;
    g_stream->path = p;
    std::thread(StreamWriter).detach();
    xsg_logf("[stream] raw 512x448 rgb24 -> %s\n", p);
}

void Shot(u32 frame, const PixelSource& px, const char* tag) {
    const u64 pmode = Priv(0x00), smode2 = Priv(0x20);
    const Shown d = Displayed(false);
    const u32 fbp = d.fbp, fbw = d.fbw, psm = d.psm, w = d.w, h = d.h;
    std::vector<u8> rgb = Grab(px, d);
    char name[512];
    std::snprintf(name, sizeof name, "%s/frame%06u%s.png", shot_dir.c_str(), frame, tag);
    WritePng(name, rgb, w, h);
    xsg_logf("[shot] dispfb1 %llx dispfb2 %llx\n", (unsigned long long)Priv(0x70), (unsigned long long)Priv(0x90));
    xsg_logf("[shot] %s pmode %llx smode2 %llx FBP 0x%x fbw %u psm %u %ux%u\n", name,
             (unsigned long long)pmode, (unsigned long long)smode2, fbp, fbw, psm, w, h);
    // XSG_SHOT_FBP=base[:fbw[:psm]],... (FBP as FRAME has it, in 2048-word pages, hex): extra buffers, 512x448.
    if (const char* e = xsg_cfg("debug.shot_fbp"))
        for (const char* p = e; *p;) {
            char* q;
            u32 b = u32(std::strtoul(p, &q, 16)), bw = 8, ps = 0;
            if (q == p) break;
            if (*q == ':') bw = u32(std::strtoul(q + 1, &q, 0));
            if (*q == ':') ps = u32(std::strtoul(q + 1, &q, 0));
            std::vector<u8> v(512 * 448 * 3);
            for (u32 y = 0; y < 448; ++y)
                for (u32 x = 0; x < 512; ++x) {
                    u32 c = px(b, bw, ps, x, y);
                    u8* o = &v[(size_t(y) * 512 + x) * 3];
                    o[0] = u8(c); o[1] = u8(c >> 8); o[2] = u8(c >> 16);
                }
            std::snprintf(name, sizeof name, "%s/fb%03x_%06u%s.png", shot_dir.c_str(), b, frame, tag);
            WritePng(name, v, 512, 448);
            p = *q ? q + 1 : q;
        }
    if (shot_vram) {
        std::vector<u8> v(1024 * 1024 * 3);
        for (u32 y = 0; y < 1024; ++y)
            for (u32 x = 0; x < 1024; ++x) {
                u32 p = px(0, 16, 0, x, y);
                u8* o = &v[(size_t(y) * 1024 + x) * 3];
                o[0] = u8(p); o[1] = u8(p >> 8); o[2] = u8(p >> 16);
            }
        std::snprintf(name, sizeof name, "%s/vram%06u%s.png", shot_dir.c_str(), frame, tag);
        WritePng(name, v, 1024, 1024);
    }
}

/* The new engine alone: no GS memory to read, so the finished picture as the window shows it (xsg-gpu writes it at its next
   vsync; shot_fbp and shot_vram have nothing to show). */
void EngineShot(u32 frame) {
    char name[512];
    std::snprintf(name, sizeof name, "%s/frame%06u.png", shot_dir.c_str(), frame);
    xsg_gpu_ui_shot(name);
    xsg_logf("[shot] %s: the new engine's picture\n", name);
}

/* XSG_GS=both: the displayed frame of the two renderers, compared. */
u64 cmp_n = 0, cmp_bad = 0;
void Compare(u32 frame) {
    const Shown d = Displayed(true);
    std::vector<u8> a = Grab(SoftSource(), d), b = Grab(GpuSource(), d);
    u64 sum = 0;
    u32 diff = 0, maxd = 0;
    for (size_t i = 0; i < a.size(); i += 3) {
        u32 m = 0;
        for (int c = 0; c < 3; ++c) {
            u32 e = u32(std::abs(int(a[i + c]) - int(b[i + c])));
            sum += e;
            m = std::max(m, e);
        }
        if (m > 8) diff++;
        maxd = std::max(maxd, m);
    }
    const double pct = 100.0 * diff / (a.size() / 3), mae = double(sum) / a.size();
    cmp_n++;
    if (pct > 1.0) cmp_bad++;
    xsg_logf("[cmp] vblank %u FBP 0x%x: %.2f%% pixels differ by >8, mean abs %.3f, max %u (%llu/%llu frames >1%%)\n",
             frame, d.fbp, pct, mae, maxd, (unsigned long long)cmp_bad, (unsigned long long)cmp_n);
}

}  // namespace

/* ---------------------------------------------------------------- C API */

extern "C" {

/* Called by the DMAC stand-in for a started channel (CHCR.STR set). Runs the
   transfer for ch1/ch2 and clears STR. */
void xsg_dma_run(int ch, uint32_t base) {
    ModeInit();
    std::lock_guard<std::recursive_mutex> l(g_lock);
    volatile u32* chcr = reinterpret_cast<volatile u32*>(uintptr_t(base));
    if ((ch == 1 || ch == 2) && (*chcr & 0x100)) {
        RunChannel(ch, base);
        __atomic_fetch_and(chcr, ~0x100u, __ATOMIC_SEQ_CST);
    }
}

/* Any started VIF1/GIF transfer, run now (keeps sceGs* calls in order). */
void xsg_dma_poll(void) {
    ModeInit();
    std::lock_guard<std::recursive_mutex> l(g_lock);
    static const u32 bases[3] = {0, 0x10009000, 0x1000A000};
    for (int ch = 1; ch <= 2; ++ch) {
        volatile u32* chcr = reinterpret_cast<volatile u32*>(uintptr_t(bases[ch]));
        if (*chcr & 0x100) {
            RunChannel(ch, bases[ch]);
            __atomic_fetch_and(chcr, ~0x100u, __ATOMIC_SEQ_CST);
        }
    }
}

/* xglDmaDirectNormal / xglDmaDirectSrcChain (channel index 0..2): run the
   transfer synchronously on the game's thread, right at the CHCR write. */
void xsg_dma_kick(uint32_t channel) {
    if (channel == 0)   // VIF0: VU0's microcode, once at the start (vu0.c does not read it)
        __atomic_fetch_and(reinterpret_cast<volatile u32*>(uintptr_t(0x10008000)), ~0x100u, __ATOMIC_SEQ_CST);
    if (channel != 1 && channel != 2) return;
    xsg_dma_poll();
}

/* A GIF packet (through EOP) on PATH3, as sceGsPutDrawEnv/ExecLoadImage send it. */
void xsg_gs_send_packet(const void* p) {
    ModeInit();
    std::lock_guard<std::recursive_mutex> l(g_lock);
    xsg_dma_poll();
    const u8* b = static_cast<const u8*>(p);
    GifSend(3, b, GifPacketLength(b, 1u << 20));
}

void xsg_gs_send(const void* p, uint32_t qwords) {
    ModeInit();
    std::lock_guard<std::recursive_mutex> l(g_lock);
    GifSend(3, static_cast<const u8*>(p), qwords);
}

/* sceGsExecStoreImage: a local->host transfer (TRXDIR 1) set up by the
   sceGsSetDefStoreImage packet `si` (GIF tag + BITBLTBUF/TRXPOS/TRXREG/TRXDIR,
   then the IMAGE tag whose NLOOP is the size).  The data lands at `dst`. */
void xsg_gs_store_image(const void* si, void* dst) {
    ModeInit();
    std::lock_guard<std::recursive_mutex> l(g_lock);
    xsg_dma_poll();
    u64 q[12];
    std::memcpy(q, si, sizeof q);
    const u32 qwords = u32(q[10] & 0x7fff);
    u64 pkt[10];
    std::memcpy(pkt, q, sizeof pkt);
    pkt[0] |= 1ull << 15;   // EOP on the A+D tag: no IMAGE data follows
    if (g_gpu) xsggpu::GifBlock(3, pkt, 5);
    std::vector<u8> soft;
    if (g_soft) {
        Gs& gs = G();
        for (int i = 0; i < 5; ++i) gs.Qword(3, pkt[i * 2], pkt[i * 2 + 1]);
        gs.Finish();
        // The software GS has no local->host path: read the rectangle out here.
        const u64 bb = q[2], pos = q[4], reg = q[6];
        const u32 sbp = u32(bb & 0x3fff), sbw = u32(bb >> 16) & 63, spsm = u32(bb >> 24) & 63;
        const u32 sx = u32(pos & 0x7ff), sy = u32(pos >> 16) & 0x7ff;
        const u32 w = u32(reg & 0xfff), h = u32(reg >> 32) & 0xfff;
        soft.assign(size_t(qwords) * 16, 0);
        u64 bit = 0;
        for (u32 y = 0; y < h; ++y)
            for (u32 x = 0; x < w; ++x) {
                const u32 v = gs.memory.Read(sbp, sbw, sx + x, sy + y, spsm);
                u32 bits = 32;
                switch (spsm) {
                case 0x01: case 0x31: bits = 24; break;
                case 0x02: case 0x0A: case 0x32: case 0x3A: bits = 16; break;
                case 0x13: bits = 8; break;
                case 0x14: bits = 4; break;
                default: break;
                }
                for (u32 b = 0; b < bits; b += 4, bit += 4) {
                    const size_t byte = size_t(bit >> 3);
                    if (byte >= soft.size()) break;
                    soft[byte] |= u8(((v >> b) & 15) << (bit & 4));
                }
            }
    }
    if (g_gpu) {
        std::vector<u8> gpu(size_t(qwords) * 16);
        xsggpu::ReadFifo(gpu.data(), qwords);
        if (g_soft) {
            if (std::memcmp(gpu.data(), soft.data(), gpu.size()) != 0) xsg_logf("[cmp] store image of %u qw differs\n", qwords);
        } else {
            std::memcpy(dst, gpu.data(), gpu.size());
            return;
        }
    }
    std::memcpy(dst, soft.data(), soft.size());
}

void xsg_gs_vblank(unsigned frame) {
    ModeInit();
    if (!shot_init) ShotInit();
    // XSG_FPS=N: every N vblanks, wall-clock vblanks/s and game frames/s (DISPFB1 flips).
    static const long fps_every = xsg_cfg("debug.fps") ? std::atol(xsg_cfg("debug.fps")) : 0;
    if (fps_every > 0) {
        static u64 last_fb = ~0ull, flips = 0;
        static u32 base_frame = frame;
        static auto t0 = std::chrono::steady_clock::now();
        const u64 fb = Priv(0x70);
        if (fb != last_fb) { flips++; last_fb = fb; }
        if (frame - base_frame >= u32(fps_every)) {
            const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            xsg_logf("[fps] vblank %u: %.1f vblanks/s, %.1f game frames/s (%s)\n", frame, (frame - base_frame) / dt,
                     flips / dt, g_mode == Mode::Soft ? "soft" : g_mode == Mode::Gpu ? "gpu" : "both");
            base_frame = frame;
            flips = 0;
            t0 = std::chrono::steady_clock::now();
        }
    }
    // XSG_GS_TRACE=N: the software GS's primitive/transfer trace for frame N only (stderr).
    static const long trace_frame = xsg_cfg("debug.gs_trace") ? std::atol(xsg_cfg("debug.gs_trace")) : -1;
    if (trace_frame >= 0 && (frame == u32(trace_frame) || frame == u32(trace_frame) + 1)) {
        std::lock_guard<std::recursive_mutex> l(g_lock);
        if (g_soft) G().trace = frame == u32(trace_frame);
    }
    static const long vu_dump = xsg_cfg("debug.vu_dump") ? std::atol(xsg_cfg("debug.vu_dump")) : -1;
    if (long(frame) == vu_dump) {
        std::lock_guard<std::recursive_mutex> l(g_lock);
        if (!shot_init) ShotInit();
        std::string n = shot_dir + "/vu1_micro.bin";
        if (std::FILE* f = std::fopen(n.c_str(), "wb")) { std::fwrite(Vu1Micro(), 1, 0x4000, f); std::fclose(f); }
        n = shot_dir + "/vu1_data.bin";
        if (std::FILE* f = std::fopen(n.c_str(), "wb")) { std::fwrite(Vu1Data(), 1, 0x4000, f); std::fclose(f); }
        xsg_logf("[vu1] dumped VU1 memories to %s\n", shot_dir.c_str());
    }
    static const long vu_log = xsg_cfg("debug.vu_log") ? std::atol(xsg_cfg("debug.vu_log")) : 0;
    if (vu_log > 0 && frame % u32(vu_log) == 0) {
        std::lock_guard<std::recursive_mutex> l(g_lock);
        static xsgvu::Stats last;
        static u64 lp = 0, lprims = 0, lpq = 0;
        static u64 lt[8];
        auto& v = xsgvu::GetStats();
        xsg_logf("[vu1] frame %u: runs %llu pairs %llu kicks %llu (tags %llu, qw %llu, prims %llu: pt %llu ln %llu ls %llu "
                 "tri %llu ts %llu tf %llu spr %llu) flagreads %llu clipreads %llu bad %llu\n", frame,
                 (unsigned long long)(v.runs - last.runs), (unsigned long long)(v.pairs - last.pairs),
                 (unsigned long long)(v.kicks - last.kicks), (unsigned long long)(st.p1_tags - lp),
                 (unsigned long long)(st.p1_qw - lpq), (unsigned long long)(st.p1_prims - lprims),
                 (unsigned long long)(st.p1_prim_type[0] - lt[0]), (unsigned long long)(st.p1_prim_type[1] - lt[1]),
                 (unsigned long long)(st.p1_prim_type[2] - lt[2]), (unsigned long long)(st.p1_prim_type[3] - lt[3]),
                 (unsigned long long)(st.p1_prim_type[4] - lt[4]), (unsigned long long)(st.p1_prim_type[5] - lt[5]),
                 (unsigned long long)(st.p1_prim_type[6] - lt[6]), (unsigned long long)(v.flag_reads - last.flag_reads),
                 (unsigned long long)(v.clip_reads - last.clip_reads), (unsigned long long)v.bad);
        last = v; lp = st.p1_tags; lprims = st.p1_prims; lpq = st.p1_qw;
        for (int i = 0; i < 8; ++i) lt[i] = st.p1_prim_type[i];
        if (frame % (u32(vu_log) * 100) == 0) xsgvu::DumpHistogram();
    }
    static bool stream_init = false;
    if (!stream_init) { stream_init = true; if (g_soft) StreamInit(); }
    if (g_stream && g_soft) {
        std::lock_guard<std::recursive_mutex> l(g_lock);
        xsg_dma_poll();
        StreamFrame();
    }
    if (g_gpu) {
        std::lock_guard<std::recursive_mutex> l(g_lock);
        xsg_dma_poll();
        xsggpu::Vsync(frame, frame & 1);
        EgVsync(g_mode == Mode::Gpu && NativeOn());
        // XSG_GS_COMPARE=N: compare every N vblanks in both mode (default 60, 0 = only at shots).
        static const long every = xsg_cfg("debug.gs_compare") ? std::atol(xsg_cfg("debug.gs_compare")) : 60;
        if (g_soft && every > 0 && frame % u32(every) == 0) Compare(frame);
    }
    if (!shot_frames.count(frame) && !(shot_every && frame % shot_every == 0)) return;
    std::lock_guard<std::recursive_mutex> l(g_lock);
    xsg_dma_poll();
    if (g_soft) Shot(frame, SoftSource(), "");
    if (g_gpu && EgAlone()) EngineShot(frame);
    else if (g_gpu) Shot(frame, GpuSource(), g_soft ? "_gpu" : "");
    if (g_soft && g_gpu) Compare(frame);
    xsg_logf("[gs] frame %u: GIF kicks %llu (%llu qw), VIF1 kicks %llu (%llu qw), tags %llu, DIRECT %llu qw, "
             "MSCAL %llu, MSCNT %llu, MPG %llu, UNPACK %llu\n",
             frame, (unsigned long long)st.gif_kicks, (unsigned long long)st.gif_qw,
             (unsigned long long)st.vif_kicks, (unsigned long long)st.vif_qw, (unsigned long long)st.tags,
             (unsigned long long)st.direct_qw, (unsigned long long)st.mscal, (unsigned long long)st.mscnt,
             (unsigned long long)st.mpg, (unsigned long long)st.unpack);
}

}  // extern "C"

/* nmlPacketAddParts (PORT_HOST): the scene camera for the native renderer's shadows.
   Queued only when it changes; the MARK in the packet sends it in stream order. */
extern "C" int xsg_native_camera_mark(const float* vp, const float* scale, const float* offset) {
    static GpuNativeCamera last;
    static bool have;
    GpuNativeCamera c;
    std::memcpy(c.vp, vp, 64);
    std::memcpy(c.scale, scale, 16);
    std::memcpy(c.offset, offset, 16);
    if (have && !std::memcmp(&c, &last, sizeof c)) return 0;
    if (g_cam_head - g_cam_tail >= 64) return 0;
    last = c;
    have = true;
    g_cam_q[g_cam_head++ & 63] = c;
    return 1;
}

/* nmlPacketAddParts (PORT_HOST): 1 when the native renderer takes object ids (actor + 1 of
   the following batches, for its picking and outlines): put the MARK 0xCB00 + id in the packet. */
extern "C" int xsg_native_objects_on(void) {
    return g_mode == Mode::Gpu && NativeOn();
}

/* ACT_DrawShadow (PORT_HOST): the blob shadow is skipped while the native renderer
   draws real shadows. */
extern "C" int xsg_native_real_shadows(void) {
    static unsigned gen = ~0u;
    static int on;
    const unsigned g = __atomic_load_n(&xsg_cfg_gen, __ATOMIC_ACQUIRE);
    if (g != gen) {
        gen = g;
        const char* s = xsg_cfg("renderer.shadows");
        on = s && std::atoi(s) > 0;
    }
    return on && g_mode == Mode::Gpu && NativeOn();
}
