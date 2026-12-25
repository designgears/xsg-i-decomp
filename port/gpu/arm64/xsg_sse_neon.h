/*
 * xsg-gpu on 64-bit ARM (the Mac, port/docs/MACOS.md): the SSE intrinsics the renderer's and the software GS's
 * fast paths use, in NEON.  Only those: a file that wants another fails to compile, and gets it added here.
 * The emmintrin.h, smmintrin.h, immintrin.h and x86intrin.h beside this file stand in for the x86 headers;
 * port/gpu/CMakeLists.txt puts this folder on the include path on ARM only, so x86 builds never see it.
 * Results are SSE's to the bit (saturations, shifts past the width, pshufb's zeroing), so pictures and the
 * hashes that name textures come out as on a PC.
 */
#ifndef XSG_SSE_NEON_H
#define XSG_SSE_NEON_H
#if !defined(__aarch64__) && !defined(_M_ARM64)
#error "xsg_sse_neon.h is for 64-bit ARM only"
#endif

#include <arm_neon.h>
#include <stdint.h>
#include <string.h>

typedef int64x2_t __m128i;
typedef float32x4_t __m128;

#define XSG_I32(a) vreinterpretq_s32_s64(a)
#define XSG_U32(a) vreinterpretq_u32_s64(a)
#define XSG_I16(a) vreinterpretq_s16_s64(a)
#define XSG_U8(a) vreinterpretq_u8_s64(a)
#define XSG_M(a) vreinterpretq_s64_s32(a)
#define XSG_MU(a) vreinterpretq_s64_u32(a)

static inline __m128i _mm_set_epi32(int e3, int e2, int e1, int e0) {
    const int32_t v[4] = {e0, e1, e2, e3};
    return XSG_M(vld1q_s32(v));
}
static inline __m128i _mm_set1_epi32(int a) { return XSG_M(vdupq_n_s32(a)); }
static inline __m128i _mm_set_epi8(char e15, char e14, char e13, char e12, char e11, char e10, char e9, char e8, char e7, char e6,
                                   char e5, char e4, char e3, char e2, char e1, char e0) {
    const int8_t v[16] = {e0, e1, e2, e3, e4, e5, e6, e7, e8, e9, e10, e11, e12, e13, e14, e15};
    return vreinterpretq_s64_s8(vld1q_s8(v));
}
static inline __m128 _mm_setzero_ps(void) { return vdupq_n_f32(0.0f); }
static inline __m128 _mm_set1_ps(float a) { return vdupq_n_f32(a); }

static inline __m128i _mm_loadu_si128(const __m128i* p) { return vreinterpretq_s64_u8(vld1q_u8((const uint8_t*)p)); }
static inline void _mm_storeu_si128(__m128i* p, __m128i a) { vst1q_u8((uint8_t*)p, XSG_U8(a)); }
static inline void _mm_storel_epi64(__m128i* p, __m128i a) { vst1_u8((uint8_t*)p, vget_low_u8(XSG_U8(a))); }
static inline __m128 _mm_loadu_ps(const float* p) { return vld1q_f32(p); }
static inline void _mm_storeu_ps(float* p, __m128 a) { vst1q_f32(p, a); }

static inline __m128i _mm_and_si128(__m128i a, __m128i b) { return vandq_s64(a, b); }
static inline __m128i _mm_or_si128(__m128i a, __m128i b) { return vorrq_s64(a, b); }
static inline __m128i _mm_xor_si128(__m128i a, __m128i b) { return veorq_s64(a, b); }
static inline __m128 _mm_and_ps(__m128 a, __m128 b) {
    return vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(a), vreinterpretq_u32_f32(b)));
}
static inline __m128 _mm_or_ps(__m128 a, __m128 b) {
    return vreinterpretq_f32_u32(vorrq_u32(vreinterpretq_u32_f32(a), vreinterpretq_u32_f32(b)));
}
static inline __m128 _mm_andnot_ps(__m128 a, __m128 b) {   // ~a & b
    return vreinterpretq_f32_u32(vbicq_u32(vreinterpretq_u32_f32(b), vreinterpretq_u32_f32(a)));
}

static inline __m128i _mm_add_epi32(__m128i a, __m128i b) { return XSG_M(vaddq_s32(XSG_I32(a), XSG_I32(b))); }
static inline __m128i _mm_sub_epi32(__m128i a, __m128i b) { return XSG_M(vsubq_s32(XSG_I32(a), XSG_I32(b))); }
static inline __m128i _mm_add_epi64(__m128i a, __m128i b) { return vaddq_s64(a, b); }
static inline __m128i _mm_min_epi32(__m128i a, __m128i b) { return XSG_M(vminq_s32(XSG_I32(a), XSG_I32(b))); }
static inline __m128i _mm_max_epi32(__m128i a, __m128i b) { return XSG_M(vmaxq_s32(XSG_I32(a), XSG_I32(b))); }
static inline __m128i _mm_cmpeq_epi32(__m128i a, __m128i b) { return XSG_MU(vceqq_s32(XSG_I32(a), XSG_I32(b))); }
static inline __m128i _mm_cmpgt_epi32(__m128i a, __m128i b) { return XSG_MU(vcgtq_s32(XSG_I32(a), XSG_I32(b))); }
static inline __m128i _mm_mul_epu32(__m128i a, __m128i b) {   // the low halves of the 64-bit lanes, 32 x 32 -> 64
    return vreinterpretq_s64_u64(vmull_u32(vmovn_u64(vreinterpretq_u64_s64(a)), vmovn_u64(vreinterpretq_u64_s64(b))));
}
static inline __m128 _mm_add_ps(__m128 a, __m128 b) { return vaddq_f32(a, b); }
static inline __m128 _mm_mul_ps(__m128 a, __m128 b) { return vmulq_f32(a, b); }
static inline __m128 _mm_cmplt_ps(__m128 a, __m128 b) { return vreinterpretq_f32_u32(vcltq_f32(a, b)); }

/* Shifts by a count (SSE takes any; at or past the width a logical one gives 0, an arithmetic one the sign) */
static inline __m128i _mm_srli_epi32(__m128i a, int n) {
    return n > 31 ? vdupq_n_s64(0) : XSG_MU(vshlq_u32(XSG_U32(a), vdupq_n_s32(-n)));
}
static inline __m128i _mm_srai_epi32(__m128i a, int n) { return XSG_M(vshlq_s32(XSG_I32(a), vdupq_n_s32(-(n > 31 ? 31 : n)))); }
static inline __m128i _mm_srli_epi64(__m128i a, int n) {
    return n > 63 ? vdupq_n_s64(0)
                  : vreinterpretq_s64_u64(vshlq_u64(vreinterpretq_u64_s64(a), vdupq_n_s64(-n)));
}

/* Immediates the x86 instruction takes as constants: macros, so the lane picks stay constants */
#define _mm_shuffle_epi32(a, imm)                                                                                      \
    XSG_M(__builtin_shufflevector(XSG_I32(a), XSG_I32(a), (imm) & 3, ((imm) >> 2) & 3, ((imm) >> 4) & 3, ((imm) >> 6) & 3))
#define _mm_blend_epi16(a, b, imm)                                                                                     \
    vreinterpretq_s64_s16(__builtin_shufflevector(XSG_I16(a), XSG_I16(b), ((imm) & 1) ? 8 : 0, ((imm) & 2) ? 9 : 1,      \
                                                  ((imm) & 4) ? 10 : 2, ((imm) & 8) ? 11 : 3, ((imm) & 16) ? 12 : 4,        \
                                                  ((imm) & 32) ? 13 : 5, ((imm) & 64) ? 14 : 6, ((imm) & 128) ? 15 : 7))
#define _mm_extract_epi32(a, imm) vgetq_lane_s32(XSG_I32(a), (imm) & 3)

static inline __m128i _mm_shuffle_epi8(__m128i a, __m128i m) {   // a byte with its top bit set gives 0
    return vreinterpretq_s64_u8(vqtbl1q_u8(XSG_U8(a), vandq_u8(XSG_U8(m), vdupq_n_u8(0x8f))));
}
static inline __m128i _mm_packs_epi32(__m128i a, __m128i b) {
    return vreinterpretq_s64_s16(vcombine_s16(vqmovn_s32(XSG_I32(a)), vqmovn_s32(XSG_I32(b))));
}
static inline __m128i _mm_packus_epi32(__m128i a, __m128i b) {
    return vreinterpretq_s64_u16(vcombine_u16(vqmovun_s32(XSG_I32(a)), vqmovun_s32(XSG_I32(b))));
}
static inline __m128i _mm_move_epi64(__m128i a) { return vcombine_s64(vget_low_s64(a), vdup_n_s64(0)); }
static inline __m128i _mm_unpacklo_epi64(__m128i a, __m128i b) { return vzip1q_s64(a, b); }
static inline __m128i _mm_unpackhi_epi64(__m128i a, __m128i b) { return vzip2q_s64(a, b); }
static inline __m128i _mm_unpacklo_epi16(__m128i a, __m128i b) { return vreinterpretq_s64_s16(vzip1q_s16(XSG_I16(a), XSG_I16(b))); }
static inline __m128i _mm_unpackhi_epi16(__m128i a, __m128i b) { return vreinterpretq_s64_s16(vzip2q_s16(XSG_I16(a), XSG_I16(b))); }

static inline __m128i _mm_castps_si128(__m128 a) { return vreinterpretq_s64_f32(a); }
static inline __m128 _mm_castsi128_ps(__m128i a) { return vreinterpretq_f32_s64(a); }
static inline int _mm_cvtsi128_si32(__m128i a) { return vgetq_lane_s32(XSG_I32(a), 0); }
static inline __m128 _mm_cvtsi32_ss(__m128 a, int b) { return vsetq_lane_f32((float)b, a, 0); }
static inline int _mm_movemask_ps(__m128 a) {   // the four sign bits
    static const int32_t lane_bit[4] = {0, 1, 2, 3};
    const uint32x4_t s = vshrq_n_u32(vreinterpretq_u32_f32(a), 31);
    return (int)vaddvq_u32(vshlq_u32(s, vld1q_s32(lane_bit)));
}

/* The time-stamp counter's stand-in: the generic timer (native_prof.cpp calibrates its rate). */
static inline uint64_t __rdtsc(void) {
    uint64_t t;
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(t));
    return t;
}

#endif /* XSG_SSE_NEON_H */
