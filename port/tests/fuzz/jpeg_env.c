/* What the game's JPEG decoder (src/main/xgl_jpeg.c) needs around it to run in a test, without a file of
 * the game's: the header and tables it shares with the encoder, built here from the JPEG standard (ITU T.81
 * annex K, which is what the game's are); its work area at the PS2 scratchpad's address, 16 KB with pages
 * that may not be touched on both sides, so that the decoder going outside it stops the test; and the VU0
 * and GS calls, which do nothing here: their results only make up the picture, not where it is written. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

unsigned char headerALL[0x26F], LQTableOrg_1[64], CQTableOrg_2[64], ZigZag[64];
unsigned char ffdct_0[256], imm0_3[128], imm1_4[96];

static const unsigned char kDcCounts[2][16] = {
    {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0}, {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0}};
static const unsigned char kAcCounts[2][16] = {
    {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7D}, {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77}};
static const unsigned char kAcFirst[2][44] = {
    {0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71,
     0x14, 0x32, 0x81, 0x91, 0xA1, 0x08, 0x23, 0x42, 0xB1, 0xC1, 0x15, 0x52, 0xD1, 0xF0, 0x24, 0x33, 0x62, 0x72,
     0x82},
    {0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22,
     0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xA1, 0xB1, 0xC1, 0x09, 0x23, 0x33, 0x52, 0xF0, 0x15, 0x62, 0x72, 0xD1,
     0x0A, 0x16, 0x24, 0x34, 0xE1, 0x25, 0xF1, 0x17}};
static const int kAcFirstN[2] = {37, 44};
static const unsigned char kZigZag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
static const unsigned char kLuma[64] = {
    16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};

static size_t put(size_t at, const void *d, size_t n)
{
    memcpy(headerALL + at, d, n);
    return at + n;
}

/* An AC table's values: the first ones as listed, then, for each row 1 to F (2 to F for the luma one),
 * the sizes 1 to A of the row, skipping those already listed. */
static size_t ac_values(size_t at, int c)
{
    unsigned char seen[256] = {0};
    at = put(at, kAcFirst[c], (size_t)kAcFirstN[c]);
    for (int i = 0; i < kAcFirstN[c]; ++i)
        seen[kAcFirst[c][i]] = 1;
    for (int run = 0; run < 16; ++run)
        for (int size = 1; size <= 10; ++size)
            if (!seen[run << 4 | size])
                headerALL[at++] = (unsigned char)(run << 4 | size);
    return at;
}

static void build_header(void)
{
    static const unsigned char app0[] = {0xFF, 0xD8, 0xFF, 0xE0, 0, 0x10, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 0x64, 0, 0x7D, 0, 0};
    static const unsigned char sof[] = {0xFF, 0xC0, 0, 0x11, 8, 0xFF, 0xFF, 0xFF, 0xFF, 3, 1, 0xFF, 0, 2, 0x11, 1, 3, 0x11, 1};
    static const unsigned char sos[] = {0xFF, 0xDA, 0, 0x0C, 3, 1, 0, 2, 0x11, 3, 0x11, 0, 0x3F, 0};
    size_t at = put(0, app0, sizeof app0);
    for (int c = 0; c < 2; ++c) {
        const unsigned char dqt[] = {0xFF, 0xDB, 0, 0x43, (unsigned char)c};
        at = put(at, dqt, sizeof dqt);
        for (int i = 0; i < 64; ++i)
            headerALL[at++] = c ? 99 : kLuma[kZigZag[i]];
    }
    at = put(at, sof, sizeof sof);
    for (int c = 0; c < 2; ++c) {
        const unsigned char dc[] = {0xFF, 0xC4, 0, 0x1F, (unsigned char)c};
        const unsigned char ac[] = {0xFF, 0xC4, 0, 0xB5, (unsigned char)(0x10 | c)};
        at = put(at, dc, sizeof dc);
        at = put(at, kDcCounts[c], 16);
        for (int i = 0; i < 12; ++i)
            headerALL[at++] = (unsigned char)i;
        at = put(at, ac, sizeof ac);
        at = put(at, kAcCounts[c], 16);
        at = ac_values(at, c);
    }
    at = put(at, sos, sizeof sos);
    if (at != sizeof headerALL) {
        fprintf(stderr, "jpeg_env: the header came out %zu bytes long\n", at);
        exit(2);
    }
}

/* The work area at 0x70000000, between two pages nobody may touch. */
static void map_scratchpad(void)
{
    char *const at = (char *)0x70000000 - 4096;
    if (mmap(at, 16384 + 8192, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != at ||
        mprotect(at + 4096, 16384, PROT_READ | PROT_WRITE)) {
        fprintf(stderr, "jpeg_env: the scratchpad's address is taken\n");
        exit(2);
    }
}

__attribute__((constructor)) static void jpeg_env(void)
{
    build_header();
    memcpy(ZigZag, kZigZag, 64);
    memcpy(LQTableOrg_1, kLuma, 64);
    memset(CQTableOrg_2, 99, 64);
    map_scratchpad();
}

/* xgl_2.c's conversions */
float I2F(int v) { return (float)v; }
int F2I(float v) { return v > 2147483520.0f ? 0x7FFFFFFF : v < -2147483648.0f ? (int)0x80000000 : (int)v; }

/* VU0, the EE's registers and the GS: nothing to do here */
typedef struct { unsigned w[4]; } Gpr;
Gpr xsg_ee_gpr[32];
const Gpr xsg_ee_zero;
unsigned long long xsg_vu0_blocks;
void xsg_ee_set32(Gpr *d, unsigned v) { d->w[0] = v; }
void vu0_ctc2(int reg, const Gpr *rt) { (void)reg, (void)rt; }
void vu0_ftoi(int shift, int dest, int ft, int fs) { (void)shift, (void)dest, (void)ft, (void)fs; }
void vu0_lqc2(int ft, const void *ea) { (void)ft, (void)ea; }
void vu0_sqc2(int fs, void *ea) { (void)fs, (void)ea; }
void vu0_qmfc2(Gpr *rt, int fs) { memset(rt, 0, sizeof *rt), (void)fs; }
void xsg_vu0_mul_b(int a, int b, int c, int d, int e) { (void)a, (void)b, (void)c, (void)d, (void)e; }
void xsg_vu0_madd_b(int a, int b, int c, int d, int e) { (void)a, (void)b, (void)c, (void)d, (void)e; }
void xsg_mmi_pmaxw(Gpr *d, const Gpr *s, const Gpr *t) { (void)s, (void)t, memset(d, 0, sizeof *d); }
void xsg_mmi_pminw(Gpr *d, const Gpr *s, const Gpr *t) { (void)s, (void)t, memset(d, 0, sizeof *d); }
void xsg_mmi_ppacb(Gpr *d, const Gpr *s, const Gpr *t) { (void)s, (void)t, memset(d, 0, sizeof *d); }
void xsg_mmi_ppach(Gpr *d, const Gpr *s, const Gpr *t) { (void)s, (void)t, memset(d, 0, sizeof *d); }
int sceGsExecStoreImage(void *image, void *buffer) { (void)image, (void)buffer; return 0; }
int sceGsSetDefStoreImage(void *image, short x, short y, short psm, short fbp, short fbw, short w, short h)
{
    (void)image, (void)x, (void)y, (void)psm, (void)fbp, (void)fbw, (void)w, (void)h;
    return 0;
}
void sceGsExecLoadImage(void *image, void *data) { (void)image, (void)data; }
void sceGsSetDefLoadImage(void *image, short fbp, short fbw, short psm, short x, short y, short w, short h)
{
    (void)image, (void)fbp, (void)fbw, (void)psm, (void)x, (void)y, (void)w, (void)h;
}
