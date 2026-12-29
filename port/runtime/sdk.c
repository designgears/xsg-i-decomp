/*
 * SDK stand-ins that are not kernel or disc: SIF/IOP, overlay loading, GS,
 * VIF1 packet builder, pad, memory card, IPU/MPEG, EE soft-float helpers and
 * a few libc extras.  Graphics/input/sound are logging no-ops for now.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include "xsg_settings.h"
#include <fcntl.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

#include "xsg_rt.h"

typedef union ps2_u128 {
    unsigned int w[4];
    unsigned long long d[2];
    float f[4];
    unsigned char b[16];
} __attribute__((aligned(16))) ps2_u128;

/* ---- generated stubs ----------------------------------------------- */
void xsg_autostub_hit(const char *name, unsigned *count, void *ra)
{
    ++*count;
    if (xsg_log_level >= 2 || (xsg_log_level >= 1 && (*count <= XSG_LOG_FIRST || *count % 1000 == 0)))
        xsg_logf("[stub %s #%u] (auto) called from %p\n", name, *count, ra);
}

/* ---- EE soft-float (libgcc fp-bit names used directly by game code) --- */
double fptodp(float f) { return f; }
float dptofp(double d) { return (float)d; }
double dpadd(double a, double b) { return a + b; }
double dpsub(double a, double b) { return a - b; }
double dpmul(double a, double b) { return a * b; }
double dpdiv(double a, double b) { return a / b; }
double litodp(long l) { return (double)l; }
/* mini_g.c (ov11) declares these with a u64 result; it gets the double's bits. */
unsigned long long xsg_dpmul_bits(double a, double b) { union { double d; unsigned long long u; } v; v.d = a * b; return v.u; }
unsigned long long xsg_litodp_bits(long l) { union { double d; unsigned long long u; } v; v.d = (double)l; return v.u; }
long dptoli(double d) { return (long)d; }
int dpcmp(double a, double b) { return a < b ? -1 : a > b; }

/* gnu89 `extern inline` in menu_para_pt_rate_get.c has no out-of-line body */
float ldf_off(void *base, unsigned int o) { return *(float *)((char *)base + o); }

char *strlwr(char *s)
{
    for (char *p = s; *p; p++)
        *p = tolower((unsigned char)*p);
    return s;
}

/* ---- SIF / IOP: iop.c ---------------------------------------------- */

/* Overlay load: "cdrom0:\\OV01.OVL;1" -> activate the linked-in overlay. */
int sceSifLoadElf(const char *name, void *info)
{
    const char *p = strstr(name, "OV");
    int id = p ? atoi(p + 2) : -1;
    xsg_logf("[sif] LoadElf %s -> overlay %d\n", name, id);
    if (info)
        memset(info, 0, 16);
    return xsg_overlay_activate(id);
}

/* ---- GS ------------------------------------------------------------- */
#define GS_PRIV_EARLY(off) (*(volatile uint64_t *)(uintptr_t)(PS2_GSPRIV_BASE + (off)))
/* sceGsResetGraph(mode, inter, omode, ffmd): program the video mode the way the
 * SDK does, so SMODE1 is valid (paraLLEl-GS needs it to pick the scanout mode;
 * it was 0 -> "Unknown video format" every vblank).  omode 2 = NTSC, 3 = PAL. */
void sceGsResetGraph(int a, int b, int c, int d)
{
    STUB_LOG("%d %d %d %d", a, b, c, d);
    GS_PRIV_EARLY(0x10) = (c == 3) ? 0x0000000740836504ull   /* PAL  */
                                   : 0x0000000740834504ull;  /* NTSC */
    GS_PRIV_EARLY(0x20) = (uint64_t)(b & 1) | ((uint64_t)(d & 1) << 1); /* SMODE2: INT, FFMD */
}
void sceGsResetPath(void) { STUB_LOG(""); }
/* Stage 5: the display environment goes to the GS privileged registers (plain
 * memory at 0x12000000, read by the screenshot code), draw environments and
 * image loads go to the software GS (gs_bridge.cpp). */
void xsg_gs_send_packet(const void *p);
void xsg_gs_send(const void *p, uint32_t qwords);
void xsg_dma_poll(void);
#define GS_PRIV(off) (*(volatile uint64_t *)(uintptr_t)(PS2_GSPRIV_BASE + (off)))
void sceGsSetDefDispEnv(void *e, int psm, int w, int h, int dx, int dy)
{
    uint64_t *d = e;
    int magh = w ? 2560 / w - 1 : 4;
    STUB_LOG("psm=%d %dx%d", psm, w, h);
    d[0] = 0x3 | (1ull << 2) /* MMOD */ | (0x80ull << 8);               /* PMODE EN1 EN2 */
    d[1] = 1;                                                             /* SMODE2 INT, frame mode */
    d[2] = ((uint64_t)((w + 63) / 64) << 9) | ((uint64_t)(psm & 31) << 15); /* DISPFB */
    d[3] = (uint64_t)(636 + dx * (magh + 1)) | ((uint64_t)(50 + dy) << 12) | ((uint64_t)magh << 23) |
           ((uint64_t)(w * (magh + 1) - 1) << 32) | ((uint64_t)(h - 1) << 44); /* DISPLAY */
    d[4] = 0;                                                             /* BGCOLOR */
}
void sceGsPutDispEnv(void *e)
{
    uint64_t *d = e;
    STUB_LOG("%p", e);
    GS_PRIV(0x00) = d[0];
    GS_PRIV(0x20) = d[1];
    GS_PRIV(0x70) = d[2];
    GS_PRIV(0x80) = d[3];
    GS_PRIV(0xE0) = d[4];
    /* libgraph's sceGsPutDispEnv sets circuit 2 (DISPFB2/DISPLAY2) as well.
     * xglRenderDispEnvMove then writes DISPFB1/DISPLAY1 itself; its field
     * interpolation mode (defocus type 9, e.g. Shion's dream) shows the
     * EXTBUF write-back of circuit 2, which xsg-gpu copies at vsync. */
    GS_PRIV(0x90) = d[2];
    GS_PRIV(0xA0) = d[3];
}
int sceGsSetDefDrawEnv(void *e, int psm, int w, int h, int zt, int zp) { STUB_LOG("psm=%d %dx%d", psm, w, h); (void)e; (void)zt; (void)zp; return 8; }
int sceGsPutDrawEnv(void *e) { STUB_LOG("%p", e); xsg_gs_send_packet(e); return 0; }
static void def_image(void *li, int bp, int bw, int psm, int x, int y, int w, int h, int dir)
{
    uint64_t *q = li;
    static const int bpp[64] = {[0] = 32, [1] = 24, [2] = 16, [0xA] = 16, [0x13] = 8, [0x14] = 4,
                                [0x1B] = 32, [0x24] = 32, [0x2C] = 32, [0x30] = 32, [0x31] = 24,
                                [0x32] = 16, [0x3A] = 16};
    uint64_t bits = (uint64_t)w * h * (bpp[psm & 63] ? bpp[psm & 63] : 32);
    q[0] = 4 | (1ull << 60); q[1] = 0xE;                                    /* GIFtag A+D x4 */
    q[2] = dir ? ((uint64_t)bp | (uint64_t)bw << 16 | (uint64_t)psm << 24)
               : ((uint64_t)bp << 32 | (uint64_t)bw << 48 | (uint64_t)psm << 56);
    q[3] = 0x50;
    q[4] = dir ? ((uint64_t)x | (uint64_t)y << 16) : ((uint64_t)x << 32 | (uint64_t)y << 48);
    q[5] = 0x51;
    q[6] = (uint64_t)w | (uint64_t)h << 32; q[7] = 0x52;
    q[8] = dir; q[9] = 0x53;
    q[10] = ((bits + 127) / 128) | (1ull << 15) | (2ull << 58);             /* IMAGE, EOP */
    q[11] = 0;
}
void sceGsSetDefLoadImage(void *li, int bp, int bw, int psm, int x, int y, int w, int h) { STUB_LOG("%dx%d", w, h); def_image(li, bp, bw, psm, x, y, w, h, 0); }
void sceGsSetDefStoreImage(void *si, int bp, int bw, int psm, int x, int y, int w, int h) { STUB_LOG("%dx%d", w, h); def_image(si, bp, bw, psm, x, y, w, h, 1); }
int sceGsExecLoadImage(void *li, void *src)
{
    uint64_t *q = li;
    STUB_LOG("%p %p", li, src);
    xsg_dma_poll();
    xsg_gs_send(q, 6);
    xsg_gs_send(src, (uint32_t)(q[10] & 0x7fff));
    return 0;
}
void xsg_gs_store_image(const void *si, void *dst);
int sceGsExecStoreImage(void *si, void *dst) { STUB_LOG("%p %p", si, dst); xsg_gs_store_image(si, dst); return 0; }
int sceGsSyncPath(int mode, unsigned short timeout) { (void)mode; (void)timeout; return 0; }

/* ---- VIF1 packet builder (libvifpk semantics; gs_bridge.cpp consumes it) --- */
typedef struct {
    unsigned *pCurrent;
    ps2_u128 *pBase;
    ps2_u128 *pDmaTag;
    unsigned *pVifCode;
    unsigned numlen;
    unsigned *pGifTag;
} sceVif1Packet;

void sceVif1PkInit(sceVif1Packet *p, ps2_u128 *base)
{
    p->pBase = base;
    p->pCurrent = (unsigned *)base;
    p->pDmaTag = 0;
    p->pVifCode = 0;
    p->pGifTag = 0;
}
void sceVif1PkReset(sceVif1Packet *p)
{
    p->pCurrent = (unsigned *)p->pBase;
    p->pDmaTag = 0;
    p->pVifCode = 0;
}
unsigned *sceVif1PkReserve(sceVif1Packet *p, unsigned n) { unsigned *r = p->pCurrent; p->pCurrent += n; return r; }
void sceVif1PkAddCode(sceVif1Packet *p, unsigned code) { *p->pCurrent++ = code; }
void sceVif1PkAddData(sceVif1Packet *p, unsigned d) { *p->pCurrent++ = d; }
void sceVif1PkAddDataN(sceVif1Packet *p, const unsigned *d, unsigned n)
{
    memcpy(p->pCurrent, d, n * 4);
    p->pCurrent += n;
}
void sceVif1PkAddDirectDataN(sceVif1Packet *p, const ps2_u128 *d, unsigned n)
{
    memcpy(p->pCurrent, d, n * 16);
    p->pCurrent += n * 4;
}
void sceVif1PkAddUpkData128(sceVif1Packet *p, ps2_u128 d) { memcpy(p->pCurrent, &d, 16); p->pCurrent += 4; }
void sceVif1PkAddUpkData128N(sceVif1Packet *p, const ps2_u128 *d, unsigned n) { sceVif1PkAddDirectDataN(p, d, n); }
void sceVif1PkAddGsData(sceVif1Packet *p, unsigned long long d) { memcpy(p->pCurrent, &d, 8); p->pCurrent += 2; }
void sceVif1PkAddGsAD(sceVif1Packet *p, unsigned addr, unsigned long long d)
{
    memcpy(p->pCurrent, &d, 8);
    p->pCurrent[2] = addr;
    p->pCurrent[3] = 0;
    p->pCurrent += 4;
}
void sceVif1PkAddGsPacked(sceVif1Packet *p, ps2_u128 d) { memcpy(p->pCurrent, &d, 16); p->pCurrent += 4; }
static void align_qw(sceVif1Packet *p)
{
    while (((uintptr_t)p->pCurrent & 15) != 0)
        *p->pCurrent++ = 0;
}
/* Close the open CNT/END tag: its QWC is the data written since it. */
static void close_tag(sceVif1Packet *p)
{
    align_qw(p);
    if (p->pDmaTag) {
        unsigned *t = (unsigned *)p->pDmaTag;
        unsigned qwc = (unsigned)(((char *)p->pCurrent - (char *)t) / 16 - 1);
        t[0] = (t[0] & 0xffff0000u) | (qwc & 0xffff);
        p->pDmaTag = 0;
    }
}
static void open_tag(sceVif1Packet *p, unsigned id, unsigned opt)
{
    close_tag(p);
    p->pDmaTag = (ps2_u128 *)p->pCurrent;
    p->pCurrent[0] = id | (opt ? 0x80000000u : 0);
    p->pCurrent[1] = 0;
    p->pCurrent += 2; /* the tag's upper half: two VIF codes the caller adds */
}
void sceVif1PkCnt(sceVif1Packet *p, unsigned opt) { open_tag(p, 0x10000000, opt); }
void sceVif1PkEnd(sceVif1Packet *p, unsigned opt) { open_tag(p, 0x70000000, opt); }
/* (a mod's part can be longer than the tag's 16 bits: the ten unused bits above them go on, gs_bridge.cpp RunChannel) */
void sceVif1PkRef(sceVif1Packet *p, void *addr, unsigned size, unsigned o1, unsigned o2, unsigned f)
{
    close_tag(p);
    p->pCurrent[0] = 0x30000000 | (size & 0x3ffffff) | (f ? 0x80000000u : 0);
    p->pCurrent[1] = (unsigned)(uintptr_t)addr;
    p->pCurrent[2] = o1;
    p->pCurrent[3] = o2;
    p->pCurrent += 4;
}
/* CNT tag with DIRECT 6 (A+D BITBLTBUF/TRXPOS/TRXREG/TRXDIR + IMAGE GIFtag), then REF to the image. */
void sceVif1PkRefLoadImage(sceVif1Packet *p, unsigned short bp, unsigned char psm, unsigned short bw,
                           void *img, unsigned size, unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned long long q[12];
    close_tag(p);
    p->pCurrent[0] = 0x10000006;
    p->pCurrent[1] = 0;
    p->pCurrent[2] = 0;
    p->pCurrent[3] = 0x50000006;
    q[0] = 4 | (1ull << 60); q[1] = 0xE;
    q[2] = (unsigned long long)bp << 32 | (unsigned long long)bw << 48 | (unsigned long long)psm << 56; q[3] = 0x50;
    q[4] = (unsigned long long)x << 32 | (unsigned long long)y << 48; q[5] = 0x51;
    q[6] = w | (unsigned long long)h << 32; q[7] = 0x52;
    q[8] = 0; q[9] = 0x53;
    q[10] = (size & 0x7fff) | (1ull << 15) | (2ull << 58); q[11] = 0;
    memcpy(p->pCurrent + 4, q, sizeof q);
    p->pCurrent += 4 + 24;
    p->pCurrent[0] = 0x30000000 | (size & 0xffff);
    p->pCurrent[1] = (unsigned)(uintptr_t)img;
    p->pCurrent[2] = 0;
    p->pCurrent[3] = 0x50000000 | (size & 0xffff);
    p->pCurrent += 4;
}
unsigned sceVif1PkTerminate(sceVif1Packet *p) { close_tag(p); return ((char *)p->pCurrent - (char *)p->pBase) / 16; }
unsigned sceVif1PkSize(sceVif1Packet *p) { return ((char *)p->pCurrent - (char *)p->pBase + 15) / 16; }
void sceVif1PkAlign(sceVif1Packet *p, unsigned bit, unsigned pos)
{
    unsigned mask = (1u << bit) - 1;
    while ((((uintptr_t)p->pCurrent >> 2) & mask) != pos)
        *p->pCurrent++ = 0;
}
/* libvifpk first pads with VIF NOPs to word 3 of a qword (sceVif1PkAlign(p, 2, 3)),
 * so the DIRECT code ends the qword and the GIF data after it is qword-aligned.
 * Callers that build a packet as Cnt + OpenDirectCode (no explicit VIF code in
 * between, e.g. the casino's ov11 sprites) depend on it. */
void sceVif1PkOpenDirectCode(sceVif1Packet *p, int i) { sceVif1PkAlign(p, 2, 3); p->pVifCode = p->pCurrent; *p->pCurrent++ = 0x50000000u | (i ? 0x80000000u : 0); }
void sceVif1PkOpenDirectHLCode(sceVif1Packet *p, int i) { sceVif1PkAlign(p, 2, 3); p->pVifCode = p->pCurrent; *p->pCurrent++ = 0x51000000u | (i ? 0x80000000u : 0); }
static unsigned close_direct(sceVif1Packet *p)
{
    unsigned qw;
    if (!p->pVifCode)
        return 0;
    qw = (unsigned)(((char *)p->pCurrent - (char *)(p->pVifCode + 1)) / 16);
    *p->pVifCode = (*p->pVifCode & 0xffff0000u) | (qw & 0xffff);
    p->pVifCode = 0;
    return qw;
}
unsigned sceVif1PkCloseDirectCode(sceVif1Packet *p) { return close_direct(p); }
unsigned sceVif1PkCloseDirectHLCode(sceVif1Packet *p) { return close_direct(p); }
/* UNPACK code: cmd (vn/vl/m bits), VU address; NUM is set on close from the data size. */
void sceVif1PkOpenUpkCode(sceVif1Packet *p, unsigned short addr, unsigned mode, int cl, int wl, int usn, int flg)
{
    (void)cl; (void)wl; (void)usn; (void)flg;
    p->pVifCode = p->pCurrent;
    *p->pCurrent++ = ((mode & 0xff) << 24) | (addr & 0xffff);
}
unsigned sceVif1PkCloseUpkCode(sceVif1Packet *p)
{
    unsigned code, vn, vl, bits, words, num;
    if (!p->pVifCode)
        return 0;
    code = *p->pVifCode;
    vn = (code >> 26) & 3; vl = (code >> 24) & 3;
    bits = (vn == 3 && vl == 3) ? 16 : (32u >> vl) * (vn + 1);
    words = (unsigned)(p->pCurrent - (p->pVifCode + 1));
    num = words * 32 / bits;
    *p->pVifCode = (code & 0xff00ffffu) | ((num & 0xff) << 16);
    p->pVifCode = 0;
    return num;
}
void sceVif1PkOpenGifTag(sceVif1Packet *p, ps2_u128 tag)
{
    p->pGifTag = p->pCurrent;
    memcpy(p->pCurrent, &tag, 16);
    p->pCurrent += 4;
}
/* NLOOP from the data written since the tag, as libvifpk computes it: in
 * 64-bit units for REGLIST, qwords otherwise, rounded up to whole loops (IMAGE:
 * the qword count).  Then the packet is padded with zero words to the next
 * qword, so a following GIF tag / VIF code is aligned again.  The casino
 * (ov11 MakeSprite) writes a one-register REGLIST tag with a single 64-bit
 * value: truncating to whole qwords gave NLOOP 0 and left the next tag half a
 * qword off, desyncing PATH2 for the rest of the run. */
unsigned sceVif1PkCloseGifTag(sceVif1Packet *p)
{
    unsigned *t = p->pGifTag, n64, units, nreg, flg, nloop;
    if (!t)
        return 0;
    n64 = (unsigned)((p->pCurrent - (t + 4)) / 2);
    nreg = (t[1] >> 28) & 15;
    if (!nreg)
        nreg = 16;
    flg = (t[1] >> 26) & 3;
    units = flg == 1 ? n64 : n64 / 2;
    nloop = flg == 2 ? units : (units + nreg - 1) / nreg;
    t[0] = (t[0] & ~0x7fffu) | (nloop & 0x7fff);
    p->pGifTag = 0;
    while (((uintptr_t)p->pCurrent & 15) != 0)
        *p->pCurrent++ = 0;
    return nloop;
}

/* ---- pad -------------------------------------------------------------- */
int scePadInit(int m) { STUB_LOG("%d", m); return 1; }
int scePadPortOpen(int port, int slot, void *buf) { STUB_LOG("%d %d %p", port, slot, buf); return 1; }
int scePadGetState(int port, int slot) { (void)port; (void)slot; return 6; /* stable */ }
int scePadGetReqState(int port, int slot) { (void)port; (void)slot; return 0; /* complete */ }
int xsg_gpu_pad_read(unsigned *buttons, unsigned char stick[4], unsigned char press[12]); /* gpu_client.cpp */
static int pad_live_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *v = xsg_cfg("debug.pad_live");
        on = !(v && v[0] == '0' && !v[1]);
    }
    return on;
}
/* XSG_PAD_STICK=FROM-TO:LX,LY[:RX,RY],... (vblanks, bytes 0..255, 128 =
 * centre): scripted analog sticks for automation; while an entry is active
 * it replaces the live sticks. */
static int pad_script_sticks(unsigned char *st)
{
    typedef struct { unsigned from, to; int v[4]; } StickEv;
    static StickEv ev[64];
    static int nev = -1;
    int i;
    if (nev < 0) {
        const char *s = xsg_cfg("debug.pad_stick");
        char *e;
        nev = 0;
        while (s && *s && nev < 64) {
            StickEv x = {0, 0, {128, 128, 128, 128}};
            int k;
            x.from = strtoul(s, &e, 0);
            s = e;
            if (*s++ != '-') break;
            x.to = strtoul(s, &e, 0);
            s = e;
            for (k = 0; k < 4 && (*s == ':' || *s == ','); k++) {
                s++;
                x.v[k] = (int)strtol(s, &e, 0);
                s = e;
            }
            ev[nev++] = x;
            if (*s != ',' && *s != ';') break;
            s++;
        }
    }
    for (i = 0; i < nev; i++)
        if (xsg_frame >= ev[i].from && xsg_frame < ev[i].to) {
            st[2] = (unsigned char)ev[i].v[0]; /* left x, y */
            st[3] = (unsigned char)ev[i].v[1];
            st[0] = (unsigned char)ev[i].v[2]; /* right x, y */
            st[1] = (unsigned char)ev[i].v[3];
            return 1;
        }
    return 0;
}
/* XSG_PAD_LOG=1: also log each change of the live buttons/sticks, and every
 * 60 vblanks the player actor's position (GameLoopState[1] + 0x10) while
 * it is set, so a movement test can be read off the log. */
static void pad_log_live(unsigned live, const unsigned char *data)
{
    static int log_on = -1;
    static unsigned last_b = ~0u, last_s;
    unsigned s;
    if (log_on < 0) {
        const char *l = xsg_cfg("debug.pad_log");
        log_on = l && *l && *l != '0';
    }
    if (!log_on)
        return;
    s = data[4] | data[5] << 8 | data[6] << 16 | (unsigned)data[7] << 24;
    if (live != last_b || s != last_s)
        xsg_logf("[pad] vblank %u: live 0x%04x sticks R %02x,%02x L %02x,%02x\n", xsg_frame, live, data[4], data[5],
                 data[6], data[7]);
    last_b = live;
    last_s = s;
    static unsigned last_pos = ~0u;
    if (xsg_frame % 60 == 0 && xsg_frame != last_pos) {
        last_pos = xsg_frame;
        extern unsigned int GameLoopState[];
        const float *p = (const float *)(uintptr_t)GameLoopState[1];
        if (p)
            xsg_logf("[pad] vblank %u: player at %.2f %.2f %.2f\n", xsg_frame, p[4], p[5], p[6]);
    }
}
/* [debug] remote_pad = PATH (the status site's web controller,
 * STATUS_SITE.md): a 32-byte little-endian record, replaced atomically
 * (temp file + rename) by the writer:
 *   0  "XSGP" magic                    4  u32 sequence
 *   8  u32 SCE_PAD button mask         12 u8 lx, ly, rx, ry (128 = centre)
 *   16 u8 pressure[12] (scePadRead order; 0 = full for held buttons)
 *   28 u32 writer time, CLOCK_REALTIME milliseconds (low 32 bits)
 * Re-opened every vblank (a rename gives a new inode; open+pread+close is a
 * few us); a missing, short or bad record, or one older than 1 s (the writer
 * refreshes it every 200 ms), reads as a released pad. */
static int pad_remote(unsigned *buttons, unsigned char st[4], unsigned char press[12])
{
    static const char *path;
    static int init, warned;
    unsigned char r[32];
    int fd, n;
    if (!init) {
        init = 1;
        path = xsg_cfg("debug.remote_pad");
        if (path && !*path)
            path = 0;
        if (path)
            xsg_logf("[pad] remote pad file %s\n", path);
    }
    if (!path || (fd = open(path, O_RDONLY | O_CLOEXEC)) < 0)
        return 0;
    n = (int)pread(fd, r, sizeof r, 0);
    close(fd);
    if (n != 32 || r[0] != 'X' || r[1] != 'S' || r[2] != 'G' || r[3] != 'P') {
        if (n > 0 && !warned++)
            xsg_logf("[pad] remote pad: bad record (%d bytes)\n", n);
        return 0;
    }
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    unsigned now = (unsigned)((unsigned long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
    unsigned t = r[28] | r[29] << 8 | r[30] << 16 | (unsigned)r[31] << 24;
    int age = (int)(now - t);
    if (age > 1000 || age < -5000)
        return 0; /* stale: the writer is gone */
    *buttons = (r[8] | r[9] << 8) & 0xffff;
    st[0] = r[14], st[1] = r[15], st[2] = r[12], st[3] = r[13]; /* scePadRead order: RX RY LX LY */
    memcpy(press, r + 16, 12);
    return 1;
}
static int stick_off_centre(const unsigned char *s)
{
    int x = s[0] - 128, y = s[1] - 128;
    return x > 24 || x < -24 || y > 24 || y < -24;
}
int scePadRead(int port, int slot, unsigned char *data)
{
    /* DualShock 2 reply: 2 status bytes, 2 active-low button bytes, 4 stick
     * bytes, then 12 pressure bytes (right, left, up, down, triangle, circle,
     * cross, square, L1, R1, L2, R2), filled for held buttons. */
    static const unsigned short press_bit[12] = {
        0x2000, 0x8000, 0x1000, 0x4000, 0x0010, 0x0020,
        0x0040, 0x0080, 0x0004, 0x0008, 0x0001, 0x0002,
    };
    (void)slot;
    memset(data, 0, 32);
    data[1] = 0x73; /* DualShock 2 analog (xglPadRead derives pressures) */
    data[2] = data[3] = 0xff;
    data[4] = data[5] = data[6] = data[7] = 0x80;
    if (port == 0) {
        unsigned m = xsg_pad_script_buttons(), live = 0;
        unsigned char stick[4], press[12];
        /* Stage 10: live keyboard/gamepad from xsg-gpu (STAGE10_INPUT.md),
         * OR'ed with the XSG_PAD script; XSG_PAD_LIVE=0 ignores it. */
        if (pad_live_on() && xsg_gpu_pad_read(&live, stick, press)) {
            memcpy(data + 4, stick, 4);
            memcpy(data + 8, press, 12);
        }
        /* remote pad (web controller): buttons OR'ed; per stick, the
         * remote one wins while it is off centre */
        unsigned rb = 0;
        unsigned char rst[4], rpr[12];
        if (pad_remote(&rb, rst, rpr)) {
            for (int k = 0; k < 4; k += 2)
                if (stick_off_centre(rst + k))
                    data[4 + k] = rst[k], data[5 + k] = rst[k + 1];
            for (int i = 0; i < 12; i++) {
                unsigned char v = rpr[i] ? rpr[i] : 0xff;
                if ((rb & press_bit[i]) && data[8 + i] < v)
                    data[8 + i] = v;
            }
            live |= rb;
        }
        unsigned taps = 0;
        {   /* the mouse's taps (mouse.cpp, port/docs/MOUSE.md) */
            extern unsigned xsg_mouse_pad_buttons(void);
            extern void xsg_mouse_pad_used(void);
            static unsigned prev_live;
            static int prev_stick;
            /* a new d-pad / L1 / R1 press (or the left stick tipped) from the keyboard or a pad
               moves a cursor: mouse hover must not pull it back */
            const int stick = stick_off_centre(data + 6);
            if (((live | m) & ~prev_live & 0xF00C) || (stick && !prev_stick))
                xsg_mouse_pad_used();
            prev_live = live | m;
            prev_stick = stick;
            taps = xsg_mouse_pad_buttons();
            for (int i = 0; i < 12; i++)
                if (taps & press_bit[i])
                    data[8 + i] = 0xff;
            live |= taps;
        }
        pad_script_sticks(data + 4); /* XSG_PAD_STICK overrides the sticks */
        {   /* [debug] agent: a connected controller replaces the pad (agent.c) */
            extern int xsg_agent_pad(unsigned *mask, unsigned char st[4]);
            unsigned am;
            unsigned char ast[4];
            const int agent = xsg_agent_pad(&am, ast);
            if (agent && xsg_cfg_on("debug.agent_keys")) {
                m |= am;                /* ... or goes along with the keyboard and the mouse */
            } else if (agent) {
                m = am;
                live = taps;            /* the port's own presses, not the player's */
                data[6] = ast[0], data[7] = ast[1], data[4] = ast[2], data[5] = ast[3];   /* RX RY LX LY */
                memset(data + 8, 0, 12);
            }
        }
        {   /* "Quit to title" (pcmenu/pm_system.c) presses the game's own reset chord */
            extern unsigned xsg_pm_reset_chord(void);
            const unsigned chord = xsg_pm_reset_chord();
            if (chord)
                m = chord, live = 0;
        }
        {   /* [gamepad] rumble switches the vibration here; a save's own switch (PadData + 0x56, set from
             * SaveData) would silence it with no option in sight */
            extern unsigned char PadData[];
            PadData[0x56] = 0;
        }
        data[2] &= ~((m | live) >> 8);  /* buttons are active low; SCE_PAD masks are */
        data[3] &= ~((m | live) & 0xff); /* 0xffff ^ (data[2] << 8 | data[3]) */
        for (int i = 0; i < 12; i++)
            if (m & press_bit[i])
                data[8 + i] = 0xff;
        pad_log_live(live, data);
    } else if (port == 1) {     /* a minigame for two: the second gamepad */
        extern int xsg_pad2_read(unsigned *buttons, unsigned char stick[4]);    /* hud_agws.c */
        unsigned m = 0;
        if (xsg_pad2_read(&m, data + 4)) {
            data[2] &= ~(m >> 8);
            data[3] &= ~(m & 0xff);
            for (int i = 0; i < 12; i++)
                if (m & press_bit[i])
                    data[8 + i] = 0xff;
        }
    }
    return 32;
}

/* XSG_PAD: scripted input on port 0, a comma-separated list of
 *   FRAME:BUTTONS[:HOLD][*COUNT[@EVERY]]
 * FRAME   vblank of the first press (decimal or 0x hex)
 * BUTTONS '+'-joined names (CROSS, CIRCLE, SQUARE, TRIANGLE, START, SELECT,
 *         UP, DOWN, LEFT, RIGHT, L1, L2, L3, R1, R2, R3; aliases X, O, OK,
 *         TRI, SQ) or a numeric SCE_PAD mask (0x0040 CROSS, 0x0020 CIRCLE...)
 * HOLD    vblanks held (default 6)
 * COUNT   number of presses (default 1), EVERY vblanks apart (default 60)
 * e.g. XSG_PAD=300:START,11000:CROSS*20@90,20000:UP+CROSS:10
 * XSG_PAD_LOG=1 logs every change of the scripted mask. */
static const struct { const char *name; unsigned mask; } pad_names[] = {
    {"SELECT", 0x0100}, {"L3", 0x0200}, {"R3", 0x0400}, {"START", 0x0800},
    {"UP", 0x1000}, {"RIGHT", 0x2000}, {"DOWN", 0x4000}, {"LEFT", 0x8000},
    {"L2", 0x0001}, {"R2", 0x0002}, {"L1", 0x0004}, {"R1", 0x0008},
    {"TRIANGLE", 0x0010}, {"CIRCLE", 0x0020}, {"CROSS", 0x0040}, {"SQUARE", 0x0080},
    {"TRI", 0x0010}, {"O", 0x0020}, {"OK", 0x0020}, {"X", 0x0040}, {"SQ", 0x0080},
};
#define PAD_NNAMES (int)(sizeof pad_names / sizeof pad_names[0])

/* local helpers: libc's ctype/str* may be shadowed by game symbols */
static int pad_alnum(int c) { return (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z'); }
static int pad_name_eq(const char *name, const char *s, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (!name[i] || (name[i] | 0x20) != (s[i] | 0x20))
            return 0;
    return name[n] == 0;
}

static int pad_parse_mask(const char **sp, unsigned *mask)
{
    const char *s = *sp;
    *mask = 0;
    for (;;) {
        if (*s >= '0' && *s <= '9') {
            char *e;
            *mask |= strtoul(s, &e, 0);
            s = e;
        } else {
            int n = 0, i;
            while (pad_alnum((unsigned char)s[n]))
                n++;
            for (i = 0; i < PAD_NNAMES; i++)
                if (pad_name_eq(pad_names[i].name, s, n))
                    break;
            if (!n || i == PAD_NNAMES)
                return 0;
            *mask |= pad_names[i].mask;
            s += n;
        }
        if (*s != '+')
            break;
        s++;
    }
    *sp = s;
    return 1;
}

unsigned xsg_pad_script_buttons(void)
{
    /* "+N:..." entries count from the test-room jump (rooms.c, debug.jump). */
    typedef struct { unsigned frame, mask, hold, count, every, rel; } PadEv;
    extern volatile unsigned xsg_room_frame;
    static PadEv ev[512];
    static int nev = -1;
    static int log_on;
    static unsigned last;
    if (nev < 0) {
        extern const char *xsg_room_pad(void);
        const char *s = xsg_cfg("debug.pad"), *l = xsg_cfg("debug.pad_log");
        const char *more = xsg_room_pad();   /* rooms.c: debug.room's entries */
        log_on = l && *l && *l != '0';
        nev = 0;
        if (!(s && *s))
            s = more, more = 0;
    again:
        while (s && *s && nev < 512) {
            PadEv e = {0, 0, 6, 1, 60, 0};
            char *end;
            if (*s == '+') { e.rel = 1; s++; }
            e.frame = strtoul(s, &end, 0);
            s = end;
            if (*s != ':' || (s++, !pad_parse_mask(&s, &e.mask))) {
                xsg_logf("[pad] XSG_PAD: bad entry at \"%s\"\n", s);
                break;
            }
            while (*s == ':' || *s == '*' || *s == '@') {
                char c = *s++;
                unsigned v = strtoul(s, &end, 0);
                s = end;
                if (c == ':') e.hold = v;
                else if (c == '*') e.count = v ? v : 1;
                else e.every = v;
            }
            ev[nev++] = e;
            if (*s != ',')
                break;
            s++;
        }
        if (more) {
            s = more;
            more = 0;
            goto again;
        }
        if (nev)
            xsg_logf("[pad] %d scripted entries\n", nev);
    }
    unsigned m = 0, f = xsg_frame;
    for (int i = 0; i < nev; i++) {
        unsigned at = ev[i].frame;
        if (ev[i].rel) {
            if (!xsg_room_frame)
                continue;
            at += xsg_room_frame;
        }
        if (f < at)
            continue;
        unsigned k = ev[i].every ? (f - at) / ev[i].every : 0;
        if (k >= ev[i].count)
            k = ev[i].count - 1;
        if (f - (at + k * ev[i].every) < ev[i].hold)
            m |= ev[i].mask;
    }
    if (log_on && m != last) {
        /* the game's pad record (xgl_pad.h): +0x28 buttons, +0x2a pressed
         * (after the button_map remap of the low byte), +0x58 button_map */
        extern unsigned char PadData[];
        const unsigned char *bm = PadData + 0x58;
        xsg_logf("[pad] vblank %u: buttons 0x%04x (game: held 0x%04x, map %02x %02x %02x %02x %02x %02x %02x %02x)\n",
                 f, m, *(unsigned short *)(PadData + 0x28),
                 bm[0], bm[1], bm[2], bm[3], bm[4], bm[5], bm[6], bm[7]);
    }
    last = m;
    return m;
}
int scePadInfoMode(int port, int slot, int term, int offs) { (void)port; (void)slot; (void)offs; return term == 1 ? 7 : term == 2 ? 1 : 0; }
int scePadSetMainMode(int port, int slot, int mode, int lock) { STUB_LOG("%d %d", mode, lock); (void)port; (void)slot; return 1; }
int scePadInfoAct(int port, int slot, int act, int term) { (void)slot; (void)act; (void)term; return port == 0 ? 2 : 0; }
int scePadSetActAlign(int port, int slot, const unsigned char *d) { (void)port; (void)slot; (void)d; return 1; }
/* d[0]: the small motor, on or off; d[1]: the large one's speed (act_align_0).  Called with every pad read. */
int scePadSetActDirect(int port, int slot, const unsigned char *d)
{
    extern void xsg_gpu_rumble(unsigned motors); /* gpu_client.cpp */
    (void)slot;
    if (port == 0)
        xsg_gpu_rumble(d[1] | (d[0] ? 0x100u : 0));
    return 1;
}
int scePadInfoPressMode(int port, int slot) { (void)port; (void)slot; return 1; }
int scePadEnterPressMode(int port, int slot) { (void)port; (void)slot; return 1; }

/* memory card: memcard.c */

/* ---- IPU / MPEG: every movie ends immediately ------------------------ */
void sceIpuInit(void) { STUB_LOG(""); }
/* The IPU model (ipu.cpp) runs commands synchronously; -1 only if one is still
 * waiting for input that will never come (the end of the stream). */
int xsg_ipu_busy(void);
int sceIpuSync(int mode, unsigned short timeout) { (void)timeout; return mode ? xsg_ipu_busy() : (xsg_ipu_busy() ? -1 : 0); }

/* XSG_TWIN_LOG=1: TWSYS_update (src/main/twsys_init.c, PORT_HOST) reports each
 * text-window component's flags/state every frame; log the changes. */
void xsg_twin_trace(int slot, unsigned flags, unsigned state, unsigned kg, unsigned grp)
{
    static int on = -1;
    static unsigned last[4][4];
    if (on < 0) {
        const char *e = xsg_cfg("debug.twin_log");
        on = e && *e && *e != '0';
    }
    if (!on || slot < 0 || slot > 3)
        return;
    if (last[slot][0] == flags && last[slot][1] == state && last[slot][2] == kg && last[slot][3] == grp)
        return;
    last[slot][0] = flags, last[slot][1] = state, last[slot][2] = kg, last[slot][3] = grp;
    xsg_logf("[twin] vblank %u slot %d: flags 0x%x state %u kind/group 0x%x group status 0x%x\n",
             xsg_frame, slot, flags, state, kg, grp);
}
