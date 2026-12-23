#ifndef WASM_SIMD_VECTOR_H
#define WASM_SIMD_VECTOR_H

#include "../internal/config.h"
#include "native.h"
#include "v128.h"

#if (defined(__SSSE3__) || defined(__AVX__)) && defined(WASM__SIMD_USE_SSE2)
#include <tmmintrin.h>
#endif
#if (defined(__SSE4_1__) || defined(__AVX__)) && defined(WASM__SIMD_USE_SSE2)
#include <smmintrin.h>
#endif

/* Whether a shuffle of any bytes takes a function call, so that common ones deserve ops of their own. */
#if defined(WASM__SIMD_USE_SSE2) && !defined(__SSSE3__) && !defined(__AVX__)
#define WASM__VEC_SLOW_SHUFFLE 1
#else
#define WASM__VEC_SLOW_SHUFFLE 0
#endif

/* Run 0xFD instruction subop, which must belong to the function's shape. */

WASM_PRIVATE wasm__v128_t wasm__simd_unary(uint32_t subop, const wasm__v128_t* x);

WASM_PRIVATE wasm__v128_t wasm__simd_binary(uint32_t subop, const wasm__v128_t* x, const wasm__v128_t* y);

WASM_PRIVATE wasm__v128_t wasm__simd_ternary(uint32_t subop, const wasm__v128_t* x, const wasm__v128_t* y,
                                             const wasm__v128_t* z);

WASM_PRIVATE wasm__v128_t wasm__simd_shift(uint32_t subop, const wasm__v128_t* x, uint32_t count);

/* Returns the i32 result of an any_true, all_true, or bitmask instruction. */
WASM_PRIVATE uint32_t wasm__simd_test(uint32_t subop, const wasm__v128_t* x);

WASM_PRIVATE wasm__v128_t wasm__simd_splat(uint32_t subop, uint64_t scalar);

/* Runs a load, but no lane load, at p. */
WASM_PRIVATE wasm__v128_t wasm__simd_load(uint32_t subop, const uint8_t* p);

#if WASM_REGISTER_VM
/* A v128 in a vector register, where the host has them. */
#if defined(WASM__SIMD_USE_NEON)
typedef uint8x16_t wasm__vec_t;
#elif defined(WASM__SIMD_USE_SSE2)
typedef __m128i wasm__vec_t;
#else
typedef wasm__v128_t wasm__vec_t;
#endif

/* As the functions above, on wasm__vec_t. */

WASM_PRIVATE wasm__vec_t wasm__vec_call1(uint32_t subop, wasm__vec_t x);

WASM_PRIVATE wasm__vec_t wasm__vec_call2(uint32_t subop, wasm__vec_t x, wasm__vec_t y);

WASM_PRIVATE wasm__vec_t wasm__vec_call3(uint32_t subop, wasm__vec_t x, wasm__vec_t y, wasm__vec_t z);

/* lanes points at 16 lane indices. */
WASM_PRIVATE wasm__vec_t wasm__vec_call_shuffle(wasm__vec_t x, wasm__vec_t y, const uint8_t* lanes);

WASM_INLINE wasm__vec_t wasm__vec_load(const uint8_t* p) {
#if defined(WASM__SIMD_USE_NEON)
    return vld1q_u8(p);
#elif defined(WASM__SIMD_USE_SSE2)
    return _mm_loadu_si128((const __m128i*)(const void*)p);
#else
    wasm__v128_t v;

    memcpy(v.bytes, p, sizeof(v.bytes));
    return v;
#endif
}

WASM_INLINE void wasm__vec_store(uint8_t* p, wasm__vec_t v) {
#if defined(WASM__SIMD_USE_NEON)
    vst1q_u8(p, v);
#elif defined(WASM__SIMD_USE_SSE2)
    _mm_storeu_si128((__m128i*)(void*)p, v);
#else
    memcpy(p, v.bytes, sizeof(v.bytes));
#endif
}

/* WASM__VEC_<name> runs the instruction ops_simd.h calls name on x, y, and z, which are wasm__vec_t variables, with
 * the result the function it replaces gives. Shift counts n are less than the width of a lane. */
#if defined(WASM__SIMD_USE_NEON)
#define WASM__S8(v) vreinterpretq_s8_u8(v)
#define WASM__S16(v) vreinterpretq_s16_u8(v)
#define WASM__S32(v) vreinterpretq_s32_u8(v)
#define WASM__S64(v) vreinterpretq_s64_u8(v)
#define WASM__U16(v) vreinterpretq_u16_u8(v)
#define WASM__U32(v) vreinterpretq_u32_u8(v)
#define WASM__U64(v) vreinterpretq_u64_u8(v)
#define WASM__F32(v) vreinterpretq_f32_u8(v)
#define WASM__F64(v) vreinterpretq_f64_u8(v)
#define WASM__FROM_S8(v) vreinterpretq_u8_s8(v)
#define WASM__FROM_S16(v) vreinterpretq_u8_s16(v)
#define WASM__FROM_S32(v) vreinterpretq_u8_s32(v)
#define WASM__FROM_S64(v) vreinterpretq_u8_s64(v)
#define WASM__FROM_U16(v) vreinterpretq_u8_u16(v)
#define WASM__FROM_U32(v) vreinterpretq_u8_u32(v)
#define WASM__FROM_U64(v) vreinterpretq_u8_u64(v)
#define WASM__FROM_F32(v) vreinterpretq_u8_f32(v)
#define WASM__FROM_F64(v) vreinterpretq_u8_f64(v)

WASM_INLINE int wasm__vec_has_nan_f32(wasm__vec_t v) {
    float max = vmaxvq_f32(WASM__F32(v));

    return max != max;
}

WASM_INLINE int wasm__vec_has_nan_f64(wasm__vec_t v) {
    double max = vmaxvq_f64(WASM__F64(v));

    return max != max;
}

WASM_INLINE uint32_t wasm__vec_bitmask8(wasm__vec_t x) {
    static const uint8_t weights[16] = { 1, 2, 4, 8, 16, 32, 64, 128, 1, 2, 4, 8, 16, 32, 64, 128 };
    uint8x16_t bits = vandq_u8(WASM__FROM_S8(vshrq_n_s8(WASM__S8(x), 7)), vld1q_u8(weights));

    return (uint32_t)vaddv_u8(vget_low_u8(bits)) | (uint32_t)vaddv_u8(vget_high_u8(bits)) << 8;
}

WASM_INLINE uint32_t wasm__vec_bitmask16(wasm__vec_t x) {
    static const uint16_t weights[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };

    return vaddvq_u16(vandq_u16(vreinterpretq_u16_s16(vshrq_n_s16(WASM__S16(x), 15)), vld1q_u16(weights)));
}

WASM_INLINE uint32_t wasm__vec_bitmask32(wasm__vec_t x) {
    static const uint32_t weights[4] = { 1, 2, 4, 8 };

    return vaddvq_u32(vandq_u32(vreinterpretq_u32_s32(vshrq_n_s32(WASM__S32(x), 31)), vld1q_u32(weights)));
}

WASM_INLINE wasm__vec_t wasm__vec_mul64(wasm__vec_t x, wasm__vec_t y) {
    uint64_t lo = vgetq_lane_u64(WASM__U64(x), 0) * vgetq_lane_u64(WASM__U64(y), 0);
    uint64_t hi = vgetq_lane_u64(WASM__U64(x), 1) * vgetq_lane_u64(WASM__U64(y), 1);

    return WASM__FROM_U64(vsetq_lane_u64(hi, vdupq_n_u64(lo), 1));
}

WASM_INLINE wasm__vec_t wasm__vec_shuffle(wasm__vec_t x, wasm__vec_t y, const uint8_t* lanes) {
    uint8x16x2_t table;

    table.val[0] = x;
    table.val[1] = y;
    return vqtbl2q_u8(table, vld1q_u8(lanes));
}

#define WASM__VEC_v128_bitselect(x, y, z) vbslq_u8(z, x, y)
#define WASM__VEC_MADD_F32(x, y, z) \
    WASM__FROM_F32(vaddq_f32(vmulq_f32(WASM__F32(x), WASM__F32(y)), WASM__F32(z)))
#define WASM__VEC_NMADD_F32(x, y, z) \
    WASM__FROM_F32(vaddq_f32(vnegq_f32(vmulq_f32(WASM__F32(x), WASM__F32(y))), WASM__F32(z)))
#define WASM__VEC_MADD_F64(x, y, z) \
    WASM__FROM_F64(vaddq_f64(vmulq_f64(WASM__F64(x), WASM__F64(y)), WASM__F64(z)))
#define WASM__VEC_NMADD_F64(x, y, z) \
    WASM__FROM_F64(vaddq_f64(vnegq_f64(vmulq_f64(WASM__F64(x), WASM__F64(y))), WASM__F64(z)))

#define WASM__VEC_SPLAT8(v) vdupq_n_u8((uint8_t)(v))
#define WASM__VEC_SPLAT16(v) WASM__FROM_U16(vdupq_n_u16((uint16_t)(v)))
#define WASM__VEC_SPLAT32(v) WASM__FROM_U32(vdupq_n_u32((uint32_t)(v)))
#define WASM__VEC_SPLAT64(v) WASM__FROM_U64(vdupq_n_u64(v))
#define WASM__VEC_SPLAT_F32(v) WASM__FROM_F32(vdupq_n_f32(v))
#define WASM__VEC_SPLAT_F64(v) WASM__FROM_F64(vdupq_n_f64(v))
#define WASM__VEC_load8x8_s(p) WASM__FROM_S16(vmovl_s8(vreinterpret_s8_u8(vld1_u8(p))))
#define WASM__VEC_load8x8_u(p) WASM__FROM_U16(vmovl_u8(vld1_u8(p)))
#define WASM__VEC_load16x4_s(p) WASM__FROM_S32(vmovl_s16(vreinterpret_s16_u8(vld1_u8(p))))
#define WASM__VEC_load16x4_u(p) WASM__FROM_U32(vmovl_u16(vreinterpret_u16_u8(vld1_u8(p))))
#define WASM__VEC_load32x2_s(p) WASM__FROM_S64(vmovl_s32(vreinterpret_s32_u8(vld1_u8(p))))
#define WASM__VEC_load32x2_u(p) WASM__FROM_U64(vmovl_u32(vreinterpret_u32_u8(vld1_u8(p))))
#define WASM__VEC_load32_zero(p) WASM__FROM_U32(vsetq_lane_u32(wasm__v128_bits32(p), vdupq_n_u32(0), 0))
#define WASM__VEC_load64_zero(p) vcombine_u8(vld1_u8(p), vdup_n_u8(0))
#define WASM__VEC_i8x16_swizzle(x, y) vqtbl1q_u8(x, y)
#define WASM__VEC_i8x16_eq(x, y) vceqq_u8(x, y)
#define WASM__VEC_i8x16_ne(x, y) vmvnq_u8(vceqq_u8(x, y))
#define WASM__VEC_i8x16_gt_s(x, y) vcgtq_s8(WASM__S8(x), WASM__S8(y))
#define WASM__VEC_i8x16_gt_u(x, y) vcgtq_u8(x, y)
#define WASM__VEC_i8x16_ge_s(x, y) vcgeq_s8(WASM__S8(x), WASM__S8(y))
#define WASM__VEC_i8x16_ge_u(x, y) vcgeq_u8(x, y)
#define WASM__VEC_i16x8_eq(x, y) WASM__FROM_U16(vceqq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i16x8_ne(x, y) vmvnq_u8(WASM__FROM_U16(vceqq_u16(WASM__U16(x), WASM__U16(y))))
#define WASM__VEC_i16x8_gt_s(x, y) WASM__FROM_U16(vcgtq_s16(WASM__S16(x), WASM__S16(y)))
#define WASM__VEC_i16x8_gt_u(x, y) WASM__FROM_U16(vcgtq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i16x8_ge_s(x, y) WASM__FROM_U16(vcgeq_s16(WASM__S16(x), WASM__S16(y)))
#define WASM__VEC_i16x8_ge_u(x, y) WASM__FROM_U16(vcgeq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i32x4_eq(x, y) WASM__FROM_U32(vceqq_u32(WASM__U32(x), WASM__U32(y)))
#define WASM__VEC_i32x4_ne(x, y) vmvnq_u8(WASM__FROM_U32(vceqq_u32(WASM__U32(x), WASM__U32(y))))
#define WASM__VEC_i32x4_gt_s(x, y) WASM__FROM_U32(vcgtq_s32(WASM__S32(x), WASM__S32(y)))
#define WASM__VEC_i32x4_gt_u(x, y) WASM__FROM_U32(vcgtq_u32(WASM__U32(x), WASM__U32(y)))
#define WASM__VEC_i32x4_ge_s(x, y) WASM__FROM_U32(vcgeq_s32(WASM__S32(x), WASM__S32(y)))
#define WASM__VEC_i32x4_ge_u(x, y) WASM__FROM_U32(vcgeq_u32(WASM__U32(x), WASM__U32(y)))
#define WASM__VEC_i64x2_eq(x, y) WASM__FROM_U64(vceqq_u64(WASM__U64(x), WASM__U64(y)))
#define WASM__VEC_i64x2_ne(x, y) vmvnq_u8(WASM__FROM_U64(vceqq_u64(WASM__U64(x), WASM__U64(y))))
#define WASM__VEC_i64x2_gt_s(x, y) WASM__FROM_U64(vcgtq_s64(WASM__S64(x), WASM__S64(y)))
#define WASM__VEC_i64x2_ge_s(x, y) WASM__FROM_U64(vcgeq_s64(WASM__S64(x), WASM__S64(y)))
#define WASM__VEC_f32x4_eq(x, y) WASM__FROM_U32(vceqq_f32(WASM__F32(x), WASM__F32(y)))
#define WASM__VEC_f32x4_ne(x, y) vmvnq_u8(WASM__FROM_U32(vceqq_f32(WASM__F32(x), WASM__F32(y))))
#define WASM__VEC_f32x4_gt(x, y) WASM__FROM_U32(vcgtq_f32(WASM__F32(x), WASM__F32(y)))
#define WASM__VEC_f32x4_ge(x, y) WASM__FROM_U32(vcgeq_f32(WASM__F32(x), WASM__F32(y)))
#define WASM__VEC_f64x2_eq(x, y) WASM__FROM_U64(vceqq_f64(WASM__F64(x), WASM__F64(y)))
#define WASM__VEC_f64x2_ne(x, y) vmvnq_u8(WASM__FROM_U64(vceqq_f64(WASM__F64(x), WASM__F64(y))))
#define WASM__VEC_f64x2_gt(x, y) WASM__FROM_U64(vcgtq_f64(WASM__F64(x), WASM__F64(y)))
#define WASM__VEC_f64x2_ge(x, y) WASM__FROM_U64(vcgeq_f64(WASM__F64(x), WASM__F64(y)))
#define WASM__VEC_v128_and(x, y) vandq_u8(x, y)
#define WASM__VEC_v128_andnot(x, y) vbicq_u8(x, y)
#define WASM__VEC_v128_or(x, y) vorrq_u8(x, y)
#define WASM__VEC_v128_xor(x, y) veorq_u8(x, y)
#define WASM__VEC_i8x16_narrow_s(x, y) WASM__FROM_S8(vcombine_s8(vqmovn_s16(WASM__S16(x)), vqmovn_s16(WASM__S16(y))))
#define WASM__VEC_i8x16_narrow_u(x, y) vcombine_u8(vqmovun_s16(WASM__S16(x)), vqmovun_s16(WASM__S16(y)))
#define WASM__VEC_i8x16_add(x, y) vaddq_u8(x, y)
#define WASM__VEC_i8x16_add_sat_s(x, y) WASM__FROM_S8(vqaddq_s8(WASM__S8(x), WASM__S8(y)))
#define WASM__VEC_i8x16_add_sat_u(x, y) vqaddq_u8(x, y)
#define WASM__VEC_i8x16_sub(x, y) vsubq_u8(x, y)
#define WASM__VEC_i8x16_sub_sat_s(x, y) WASM__FROM_S8(vqsubq_s8(WASM__S8(x), WASM__S8(y)))
#define WASM__VEC_i8x16_sub_sat_u(x, y) vqsubq_u8(x, y)
#define WASM__VEC_i8x16_min_s(x, y) WASM__FROM_S8(vminq_s8(WASM__S8(x), WASM__S8(y)))
#define WASM__VEC_i8x16_min_u(x, y) vminq_u8(x, y)
#define WASM__VEC_i8x16_max_s(x, y) WASM__FROM_S8(vmaxq_s8(WASM__S8(x), WASM__S8(y)))
#define WASM__VEC_i8x16_max_u(x, y) vmaxq_u8(x, y)
#define WASM__VEC_i8x16_avgr_u(x, y) vrhaddq_u8(x, y)
#define WASM__VEC_i16x8_q15mulr_sat_s(x, y) WASM__FROM_S16(vqrdmulhq_s16(WASM__S16(x), WASM__S16(y)))
#define WASM__VEC_i16x8_narrow_s(x, y) \
    WASM__FROM_S16(vcombine_s16(vqmovn_s32(WASM__S32(x)), vqmovn_s32(WASM__S32(y))))
#define WASM__VEC_i16x8_narrow_u(x, y) \
    WASM__FROM_U16(vcombine_u16(vqmovun_s32(WASM__S32(x)), vqmovun_s32(WASM__S32(y))))
#define WASM__VEC_i16x8_add(x, y) WASM__FROM_U16(vaddq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i16x8_add_sat_s(x, y) WASM__FROM_S16(vqaddq_s16(WASM__S16(x), WASM__S16(y)))
#define WASM__VEC_i16x8_add_sat_u(x, y) WASM__FROM_U16(vqaddq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i16x8_sub(x, y) WASM__FROM_U16(vsubq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i16x8_sub_sat_s(x, y) WASM__FROM_S16(vqsubq_s16(WASM__S16(x), WASM__S16(y)))
#define WASM__VEC_i16x8_sub_sat_u(x, y) WASM__FROM_U16(vqsubq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i16x8_mul(x, y) WASM__FROM_U16(vmulq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i16x8_min_s(x, y) WASM__FROM_S16(vminq_s16(WASM__S16(x), WASM__S16(y)))
#define WASM__VEC_i16x8_min_u(x, y) WASM__FROM_U16(vminq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i16x8_max_s(x, y) WASM__FROM_S16(vmaxq_s16(WASM__S16(x), WASM__S16(y)))
#define WASM__VEC_i16x8_max_u(x, y) WASM__FROM_U16(vmaxq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i16x8_avgr_u(x, y) WASM__FROM_U16(vrhaddq_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i16x8_extmul_low_s(x, y) \
    WASM__FROM_S16(vmull_s8(vget_low_s8(WASM__S8(x)), vget_low_s8(WASM__S8(y))))
#define WASM__VEC_i16x8_extmul_high_s(x, y) WASM__FROM_S16(vmull_high_s8(WASM__S8(x), WASM__S8(y)))
#define WASM__VEC_i16x8_extmul_low_u(x, y) WASM__FROM_U16(vmull_u8(vget_low_u8(x), vget_low_u8(y)))
#define WASM__VEC_i16x8_extmul_high_u(x, y) WASM__FROM_U16(vmull_high_u8(x, y))
#define WASM__VEC_i32x4_add(x, y) WASM__FROM_U32(vaddq_u32(WASM__U32(x), WASM__U32(y)))
#define WASM__VEC_i32x4_sub(x, y) WASM__FROM_U32(vsubq_u32(WASM__U32(x), WASM__U32(y)))
#define WASM__VEC_i32x4_mul(x, y) WASM__FROM_U32(vmulq_u32(WASM__U32(x), WASM__U32(y)))
#define WASM__VEC_i32x4_min_s(x, y) WASM__FROM_S32(vminq_s32(WASM__S32(x), WASM__S32(y)))
#define WASM__VEC_i32x4_min_u(x, y) WASM__FROM_U32(vminq_u32(WASM__U32(x), WASM__U32(y)))
#define WASM__VEC_i32x4_max_s(x, y) WASM__FROM_S32(vmaxq_s32(WASM__S32(x), WASM__S32(y)))
#define WASM__VEC_i32x4_max_u(x, y) WASM__FROM_U32(vmaxq_u32(WASM__U32(x), WASM__U32(y)))
#define WASM__VEC_i32x4_dot(x, y) \
    WASM__FROM_U32(vpaddq_u32(vreinterpretq_u32_s32(vmull_s16(vget_low_s16(WASM__S16(x)), \
    vget_low_s16(WASM__S16(y)))), vreinterpretq_u32_s32(vmull_high_s16(WASM__S16(x), WASM__S16(y)))))
#define WASM__VEC_i32x4_extmul_low_s(x, y) \
    WASM__FROM_S32(vmull_s16(vget_low_s16(WASM__S16(x)), vget_low_s16(WASM__S16(y))))
#define WASM__VEC_i32x4_extmul_high_s(x, y) WASM__FROM_S32(vmull_high_s16(WASM__S16(x), WASM__S16(y)))
#define WASM__VEC_i32x4_extmul_low_u(x, y) \
    WASM__FROM_U32(vmull_u16(vget_low_u16(WASM__U16(x)), vget_low_u16(WASM__U16(y))))
#define WASM__VEC_i32x4_extmul_high_u(x, y) WASM__FROM_U32(vmull_high_u16(WASM__U16(x), WASM__U16(y)))
#define WASM__VEC_i64x2_add(x, y) WASM__FROM_U64(vaddq_u64(WASM__U64(x), WASM__U64(y)))
#define WASM__VEC_i64x2_sub(x, y) WASM__FROM_U64(vsubq_u64(WASM__U64(x), WASM__U64(y)))
#define WASM__VEC_i64x2_mul(x, y) wasm__vec_mul64(x, y)
#define WASM__VEC_i64x2_extmul_low_s(x, y) \
    WASM__FROM_S64(vmull_s32(vget_low_s32(WASM__S32(x)), vget_low_s32(WASM__S32(y))))
#define WASM__VEC_i64x2_extmul_high_s(x, y) WASM__FROM_S64(vmull_high_s32(WASM__S32(x), WASM__S32(y)))
#define WASM__VEC_i64x2_extmul_low_u(x, y) \
    WASM__FROM_U64(vmull_u32(vget_low_u32(WASM__U32(x)), vget_low_u32(WASM__U32(y))))
#define WASM__VEC_i64x2_extmul_high_u(x, y) WASM__FROM_U64(vmull_high_u32(WASM__U32(x), WASM__U32(y)))
#define WASM__VEC_f32x4_add(x, y) \
    wasm__vec_f32_or2(0xE4u, WASM__FROM_F32(vaddq_f32(WASM__F32(x), WASM__F32(y))), x, y)
#define WASM__VEC_f32x4_sub(x, y) \
    wasm__vec_f32_or2(0xE5u, WASM__FROM_F32(vsubq_f32(WASM__F32(x), WASM__F32(y))), x, y)
#define WASM__VEC_f32x4_mul(x, y) \
    wasm__vec_f32_or2(0xE6u, WASM__FROM_F32(vmulq_f32(WASM__F32(x), WASM__F32(y))), x, y)
#define WASM__VEC_f32x4_div(x, y) \
    wasm__vec_f32_or2(0xE7u, WASM__FROM_F32(vdivq_f32(WASM__F32(x), WASM__F32(y))), x, y)
#define WASM__VEC_f32x4_min(x, y) \
    wasm__vec_f32_or2(0xE8u, WASM__FROM_F32(vminq_f32(WASM__F32(x), WASM__F32(y))), x, y)
#define WASM__VEC_f32x4_max(x, y) \
    wasm__vec_f32_or2(0xE9u, WASM__FROM_F32(vmaxq_f32(WASM__F32(x), WASM__F32(y))), x, y)
#define WASM__VEC_f32x4_pmin(x, y) vbslq_u8(WASM__FROM_U32(vcltq_f32(WASM__F32(y), WASM__F32(x))), y, x)
#define WASM__VEC_f32x4_pmax(x, y) vbslq_u8(WASM__FROM_U32(vcltq_f32(WASM__F32(x), WASM__F32(y))), y, x)
#define WASM__VEC_f64x2_add(x, y) \
    wasm__vec_f64_or2(0xF0u, WASM__FROM_F64(vaddq_f64(WASM__F64(x), WASM__F64(y))), x, y)
#define WASM__VEC_f64x2_sub(x, y) \
    wasm__vec_f64_or2(0xF1u, WASM__FROM_F64(vsubq_f64(WASM__F64(x), WASM__F64(y))), x, y)
#define WASM__VEC_f64x2_mul(x, y) \
    wasm__vec_f64_or2(0xF2u, WASM__FROM_F64(vmulq_f64(WASM__F64(x), WASM__F64(y))), x, y)
#define WASM__VEC_f64x2_div(x, y) \
    wasm__vec_f64_or2(0xF3u, WASM__FROM_F64(vdivq_f64(WASM__F64(x), WASM__F64(y))), x, y)
#define WASM__VEC_f64x2_min(x, y) \
    wasm__vec_f64_or2(0xF4u, WASM__FROM_F64(vminq_f64(WASM__F64(x), WASM__F64(y))), x, y)
#define WASM__VEC_f64x2_max(x, y) \
    wasm__vec_f64_or2(0xF5u, WASM__FROM_F64(vmaxq_f64(WASM__F64(x), WASM__F64(y))), x, y)
#define WASM__VEC_f64x2_pmin(x, y) vbslq_u8(WASM__FROM_U64(vcltq_f64(WASM__F64(y), WASM__F64(x))), y, x)
#define WASM__VEC_f64x2_pmax(x, y) vbslq_u8(WASM__FROM_U64(vcltq_f64(WASM__F64(x), WASM__F64(y))), y, x)
#define WASM__VEC_i16x8_relaxed_dot(x, y) \
    WASM__FROM_U16(vpaddq_u16(vreinterpretq_u16_s16(vmull_s8(vget_low_s8(WASM__S8(x)), vget_low_s8(WASM__S8(y)))), \
    vreinterpretq_u16_s16(vmull_high_s8(WASM__S8(x), WASM__S8(y)))))
#define WASM__VEC_v128_not(x) vmvnq_u8(x)
#define WASM__VEC_f32x4_demote(x) \
    wasm__vec_f32_or(0x5Eu, WASM__FROM_F32(vcombine_f32(vcvt_f32_f64(WASM__F64(x)), vdup_n_f32(0.0f))), x)
#define WASM__VEC_f64x2_promote(x) \
    wasm__vec_f64_or(0x5Fu, WASM__FROM_F64(vcvt_f64_f32(vget_low_f32(WASM__F32(x)))), x)
#define WASM__VEC_i8x16_abs(x) vminq_u8(x, vsubq_u8(vdupq_n_u8(0), x))
#define WASM__VEC_i8x16_neg(x) vsubq_u8(vdupq_n_u8(0), x)
#define WASM__VEC_i8x16_popcnt(x) vcntq_u8(x)
#define WASM__VEC_f32x4_ceil(x) wasm__vec_f32_or(0x67u, WASM__FROM_F32(vrndpq_f32(WASM__F32(x))), x)
#define WASM__VEC_f32x4_floor(x) wasm__vec_f32_or(0x68u, WASM__FROM_F32(vrndmq_f32(WASM__F32(x))), x)
#define WASM__VEC_f32x4_trunc(x) wasm__vec_f32_or(0x69u, WASM__FROM_F32(vrndq_f32(WASM__F32(x))), x)
#define WASM__VEC_f32x4_nearest(x) wasm__vec_f32_or(0x6Au, WASM__FROM_F32(vrndnq_f32(WASM__F32(x))), x)
#define WASM__VEC_f64x2_ceil(x) wasm__vec_f64_or(0x74u, WASM__FROM_F64(vrndpq_f64(WASM__F64(x))), x)
#define WASM__VEC_f64x2_floor(x) wasm__vec_f64_or(0x75u, WASM__FROM_F64(vrndmq_f64(WASM__F64(x))), x)
#define WASM__VEC_f64x2_trunc(x) wasm__vec_f64_or(0x7Au, WASM__FROM_F64(vrndq_f64(WASM__F64(x))), x)
#define WASM__VEC_f64x2_nearest(x) wasm__vec_f64_or(0x94u, WASM__FROM_F64(vrndnq_f64(WASM__F64(x))), x)
#define WASM__VEC_i16x8_extadd_s(x) WASM__FROM_S16(vpaddlq_s8(WASM__S8(x)))
#define WASM__VEC_i16x8_extadd_u(x) WASM__FROM_U16(vpaddlq_u8(x))
#define WASM__VEC_i32x4_extadd_s(x) WASM__FROM_S32(vpaddlq_s16(WASM__S16(x)))
#define WASM__VEC_i32x4_extadd_u(x) WASM__FROM_U32(vpaddlq_u16(WASM__U16(x)))
#define WASM__VEC_i16x8_abs(x) WASM__FROM_U16(vminq_u16(WASM__U16(x), vsubq_u16(vdupq_n_u16(0), WASM__U16(x))))
#define WASM__VEC_i16x8_neg(x) WASM__FROM_U16(vsubq_u16(vdupq_n_u16(0), WASM__U16(x)))
#define WASM__VEC_i16x8_extend_low_s(x) WASM__FROM_S16(vmovl_s8(vget_low_s8(WASM__S8(x))))
#define WASM__VEC_i16x8_extend_high_s(x) WASM__FROM_S16(vmovl_high_s8(WASM__S8(x)))
#define WASM__VEC_i16x8_extend_low_u(x) WASM__FROM_U16(vmovl_u8(vget_low_u8(x)))
#define WASM__VEC_i16x8_extend_high_u(x) WASM__FROM_U16(vmovl_high_u8(x))
#define WASM__VEC_i32x4_abs(x) WASM__FROM_U32(vminq_u32(WASM__U32(x), vsubq_u32(vdupq_n_u32(0), WASM__U32(x))))
#define WASM__VEC_i32x4_neg(x) WASM__FROM_U32(vsubq_u32(vdupq_n_u32(0), WASM__U32(x)))
#define WASM__VEC_i32x4_extend_low_s(x) WASM__FROM_S32(vmovl_s16(vget_low_s16(WASM__S16(x))))
#define WASM__VEC_i32x4_extend_high_s(x) WASM__FROM_S32(vmovl_high_s16(WASM__S16(x)))
#define WASM__VEC_i32x4_extend_low_u(x) WASM__FROM_U32(vmovl_u16(vget_low_u16(WASM__U16(x))))
#define WASM__VEC_i32x4_extend_high_u(x) WASM__FROM_U32(vmovl_high_u16(WASM__U16(x)))
#define WASM__VEC_i64x2_abs(x) \
    vbslq_u8(WASM__FROM_U64(vcltq_s64(WASM__S64(x), vdupq_n_s64(0))), WASM__FROM_U64(vsubq_u64(vdupq_n_u64(0), \
    WASM__U64(x))), x)
#define WASM__VEC_i64x2_neg(x) WASM__FROM_U64(vsubq_u64(vdupq_n_u64(0), WASM__U64(x)))
#define WASM__VEC_i64x2_extend_low_s(x) WASM__FROM_S64(vmovl_s32(vget_low_s32(WASM__S32(x))))
#define WASM__VEC_i64x2_extend_high_s(x) WASM__FROM_S64(vmovl_high_s32(WASM__S32(x)))
#define WASM__VEC_i64x2_extend_low_u(x) WASM__FROM_U64(vmovl_u32(vget_low_u32(WASM__U32(x))))
#define WASM__VEC_i64x2_extend_high_u(x) WASM__FROM_U64(vmovl_high_u32(WASM__U32(x)))
#define WASM__VEC_f32x4_abs(x) WASM__FROM_F32(vabsq_f32(WASM__F32(x)))
#define WASM__VEC_f32x4_neg(x) WASM__FROM_F32(vnegq_f32(WASM__F32(x)))
#define WASM__VEC_f32x4_sqrt(x) wasm__vec_f32_or(0xE3u, WASM__FROM_F32(vsqrtq_f32(WASM__F32(x))), x)
#define WASM__VEC_f64x2_abs(x) WASM__FROM_F64(vabsq_f64(WASM__F64(x)))
#define WASM__VEC_f64x2_neg(x) WASM__FROM_F64(vnegq_f64(WASM__F64(x)))
#define WASM__VEC_f64x2_sqrt(x) wasm__vec_f64_or(0xEFu, WASM__FROM_F64(vsqrtq_f64(WASM__F64(x))), x)
#define WASM__VEC_i32x4_trunc_sat_f32x4_s(x) WASM__FROM_S32(vcvtq_s32_f32(WASM__F32(x)))
#define WASM__VEC_i32x4_trunc_sat_f32x4_u(x) WASM__FROM_U32(vcvtq_u32_f32(WASM__F32(x)))
#define WASM__VEC_f32x4_convert_i32x4_s(x) WASM__FROM_F32(vcvtq_f32_s32(WASM__S32(x)))
#define WASM__VEC_f32x4_convert_i32x4_u(x) WASM__FROM_F32(vcvtq_f32_u32(WASM__U32(x)))
#define WASM__VEC_i32x4_trunc_sat_f64x2_s(x) \
    WASM__FROM_S32(vcombine_s32(vqmovn_s64(vcvtq_s64_f64(WASM__F64(x))), vdup_n_s32(0)))
#define WASM__VEC_i32x4_trunc_sat_f64x2_u(x) \
    WASM__FROM_U32(vcombine_u32(vqmovn_u64(vcvtq_u64_f64(WASM__F64(x))), vdup_n_u32(0)))
#define WASM__VEC_f64x2_convert_low_i32x4_s(x) WASM__FROM_F64(vcvtq_f64_s64(vmovl_s32(vget_low_s32(WASM__S32(x)))))
#define WASM__VEC_f64x2_convert_low_i32x4_u(x) WASM__FROM_F64(vcvtq_f64_u64(vmovl_u32(vget_low_u32(WASM__U32(x)))))
#define WASM__VEC_i8x16_shl(x, n) vshlq_u8(x, vdupq_n_s8((int8_t)(n)))
#define WASM__VEC_i8x16_shr_s(x, n) WASM__FROM_S8(vshlq_s8(WASM__S8(x), vdupq_n_s8((int8_t)-(int32_t)(n))))
#define WASM__VEC_i8x16_shr_u(x, n) vshlq_u8(x, vdupq_n_s8((int8_t)-(int32_t)(n)))
#define WASM__VEC_i16x8_shl(x, n) WASM__FROM_U16(vshlq_u16(WASM__U16(x), vdupq_n_s16((int16_t)(n))))
#define WASM__VEC_i16x8_shr_s(x, n) WASM__FROM_S16(vshlq_s16(WASM__S16(x), vdupq_n_s16((int16_t)-(int32_t)(n))))
#define WASM__VEC_i16x8_shr_u(x, n) WASM__FROM_U16(vshlq_u16(WASM__U16(x), vdupq_n_s16((int16_t)-(int32_t)(n))))
#define WASM__VEC_i32x4_shl(x, n) WASM__FROM_U32(vshlq_u32(WASM__U32(x), vdupq_n_s32((int32_t)(n))))
#define WASM__VEC_i32x4_shr_s(x, n) WASM__FROM_S32(vshlq_s32(WASM__S32(x), vdupq_n_s32(-(int32_t)(n))))
#define WASM__VEC_i32x4_shr_u(x, n) WASM__FROM_U32(vshlq_u32(WASM__U32(x), vdupq_n_s32(-(int32_t)(n))))
#define WASM__VEC_i64x2_shl(x, n) WASM__FROM_U64(vshlq_u64(WASM__U64(x), vdupq_n_s64((int64_t)(n))))
#define WASM__VEC_i64x2_shr_s(x, n) WASM__FROM_S64(vshlq_s64(WASM__S64(x), vdupq_n_s64(-(int64_t)(n))))
#define WASM__VEC_i64x2_shr_u(x, n) WASM__FROM_U64(vshlq_u64(WASM__U64(x), vdupq_n_s64(-(int64_t)(n))))
#define WASM__VEC_v128_any_true(x) (vmaxvq_u32(WASM__U32(x)) != 0u)
#define WASM__VEC_i8x16_all_true(x) (vminvq_u8(x) != 0u)
#define WASM__VEC_i8x16_bitmask(x) wasm__vec_bitmask8(x)
#define WASM__VEC_i16x8_all_true(x) (vminvq_u16(WASM__U16(x)) != 0u)
#define WASM__VEC_i16x8_bitmask(x) wasm__vec_bitmask16(x)
#define WASM__VEC_i32x4_all_true(x) (vminvq_u32(WASM__U32(x)) != 0u)
#define WASM__VEC_i32x4_bitmask(x) wasm__vec_bitmask32(x)
#define WASM__VEC_i64x2_all_true(x) (vgetq_lane_u64(WASM__U64(x), 0) != 0u && vgetq_lane_u64(WASM__U64(x), 1) != 0u)
#define WASM__VEC_i64x2_bitmask(x) \
    ((uint32_t)(vgetq_lane_u64(WASM__U64(x), 0) >> 63) | (uint32_t)(vgetq_lane_u64(WASM__U64(x), 1) >> 63) << 1)

#elif defined(WASM__SIMD_USE_SSE2)
#define WASM__VEC_NOT(v) _mm_xor_si128(v, _mm_set1_epi32(-1))
#define WASM__SSE_COUNT(n) _mm_cvtsi32_si128((int)(n))
#define WASM__SSE_LOW_S8(v) _mm_srai_epi16(_mm_unpacklo_epi8(v, v), 8)
#define WASM__SSE_HIGH_S8(v) _mm_srai_epi16(_mm_unpackhi_epi8(v, v), 8)
#define WASM__SSE_LOW_U8(v) _mm_unpacklo_epi8(v, _mm_setzero_si128())
#define WASM__SSE_HIGH_U8(v) _mm_unpackhi_epi8(v, _mm_setzero_si128())
#define WASM__SSE_EVEN_S8(v) _mm_srai_epi16(_mm_slli_epi16(v, 8), 8)
#if defined(__SSE4_1__) || defined(__AVX__)
#define WASM__SSE_ROUND_F32(subop, mode) \
    wasm__vec_f32_or(subop, _mm_castps_si128(_mm_round_ps(_mm_castsi128_ps(x), (mode) | _MM_FROUND_NO_EXC)), x)
#define WASM__SSE_ROUND_F64(subop, mode) \
    wasm__vec_f64_or(subop, _mm_castpd_si128(_mm_round_pd(_mm_castsi128_pd(x), (mode) | _MM_FROUND_NO_EXC)), x)
#else
#define WASM__SSE_ROUND_F32(subop, mode) wasm__vec_call1(subop, x)
#define WASM__SSE_ROUND_F64(subop, mode) wasm__vec_call1(subop, x)
#endif

WASM_INLINE int wasm__vec_has_nan_f32(wasm__vec_t v) {
    return _mm_movemask_ps(_mm_cmpunord_ps(_mm_castsi128_ps(v), _mm_castsi128_ps(v))) != 0;
}

WASM_INLINE int wasm__vec_has_nan_f64(wasm__vec_t v) {
    return _mm_movemask_pd(_mm_cmpunord_pd(_mm_castsi128_pd(v), _mm_castsi128_pd(v))) != 0;
}

WASM_INLINE __m128i wasm__sse_sign_epi64(__m128i v) {
    return _mm_shuffle_epi32(_mm_srai_epi32(v, 31), _MM_SHUFFLE(3, 3, 1, 1));
}

WASM_INLINE __m128i wasm__sse_cmpgt_epi64(__m128i x, __m128i y) {
    __m128i r = _mm_and_si128(_mm_cmpeq_epi32(x, y), _mm_sub_epi64(y, x));

    return wasm__sse_sign_epi64(_mm_or_si128(r, _mm_cmpgt_epi32(x, y)));
}

WASM_INLINE __m128i wasm__sse_swizzle(__m128i x, __m128i y) {
#if defined(__SSSE3__) || defined(__AVX__)
    return _mm_shuffle_epi8(x, _mm_adds_epu8(y, _mm_set1_epi8(0x70)));
#else
    return wasm__vec_call2(0x0Eu, x, y);
#endif
}

WASM_INLINE __m128i wasm__vec_shuffle(__m128i x, __m128i y, const uint8_t* lanes) {
#if defined(__SSSE3__) || defined(__AVX__)
    __m128i index = _mm_loadu_si128((const __m128i*)(const void*)lanes);

    return _mm_or_si128(_mm_shuffle_epi8(x, _mm_adds_epu8(index, _mm_set1_epi8(0x70))),
                        _mm_shuffle_epi8(y, _mm_sub_epi8(index, _mm_set1_epi8(16))));
#else
    return wasm__vec_call_shuffle(x, y, lanes);
#endif
}

WASM_INLINE __m128i wasm__sse_q15mulr_epi16(__m128i x, __m128i y) {
    __m128i lo = _mm_mullo_epi16(x, y);
    __m128i hi = _mm_mulhi_epi16(x, y);
    __m128i half = _mm_set1_epi32(0x4000);

    return _mm_packs_epi32(_mm_srai_epi32(_mm_add_epi32(_mm_unpacklo_epi16(lo, hi), half), 15),
                           _mm_srai_epi32(_mm_add_epi32(_mm_unpackhi_epi16(lo, hi), half), 15));
}

WASM_INLINE __m128i wasm__sse_packus_epi32(__m128i x, __m128i y) {
    __m128i bias = _mm_set1_epi32(0x8000);

    x = _mm_sub_epi32(_mm_andnot_si128(_mm_srai_epi32(x, 31), x), bias);
    y = _mm_sub_epi32(_mm_andnot_si128(_mm_srai_epi32(y, 31), y), bias);
    return _mm_xor_si128(_mm_packs_epi32(x, y), _mm_set1_epi16((short)INT16_MIN));
}

WASM_INLINE __m128i wasm__sse_mullo_epi32(__m128i x, __m128i y) {
    __m128i even = _mm_mul_epu32(x, y);
    __m128i odd = _mm_mul_epu32(_mm_srli_epi64(x, 32), _mm_srli_epi64(y, 32));

    return _mm_unpacklo_epi32(_mm_shuffle_epi32(even, _MM_SHUFFLE(0, 0, 2, 0)),
                              _mm_shuffle_epi32(odd, _MM_SHUFFLE(0, 0, 2, 0)));
}

WASM_INLINE __m128i wasm__sse_mullo_epi64(__m128i x, __m128i y) {
    __m128i cross = _mm_add_epi64(_mm_mul_epu32(_mm_srli_epi64(x, 32), y), _mm_mul_epu32(x, _mm_srli_epi64(y, 32)));

    return _mm_add_epi64(_mm_mul_epu32(x, y), _mm_slli_epi64(cross, 32));
}

/* Returns the signed products of the even 32-bit lanes. */
WASM_INLINE __m128i wasm__sse_mul_epi32(__m128i x, __m128i y) {
    __m128i excess = _mm_add_epi32(_mm_and_si128(_mm_srai_epi32(x, 31), y), _mm_and_si128(_mm_srai_epi32(y, 31), x));

    return _mm_sub_epi64(_mm_mul_epu32(x, y), _mm_slli_epi64(excess, 32));
}

WASM_INLINE __m128i wasm__sse_popcnt_epi8(__m128i x) {
    __m128i ones = _mm_set1_epi8(0x55);
    __m128i pairs = _mm_set1_epi8(0x33);

    x = _mm_sub_epi8(x, _mm_and_si128(_mm_srli_epi16(x, 1), ones));
    x = _mm_add_epi8(_mm_and_si128(x, pairs), _mm_and_si128(_mm_srli_epi16(x, 2), pairs));
    return _mm_and_si128(_mm_add_epi8(x, _mm_srli_epi16(x, 4)), _mm_set1_epi8(0x0F));
}

WASM_INLINE __m128i wasm__sse_sra_epi8(__m128i x, uint32_t n) {
    __m128i count = WASM__SSE_COUNT(n + 8u);

    return _mm_packs_epi16(_mm_sra_epi16(_mm_unpacklo_epi8(x, x), count),
                           _mm_sra_epi16(_mm_unpackhi_epi8(x, x), count));
}

WASM_INLINE __m128i wasm__sse_sra_epi64(__m128i x, uint32_t n) {
    __m128i count = WASM__SSE_COUNT(n);
    __m128i sign = _mm_srl_epi64(_mm_slli_epi64(_mm_set1_epi32(1), 63), count);

    return _mm_sub_epi64(_mm_xor_si128(_mm_srl_epi64(x, count), sign), sign);
}

WASM_INLINE __m128i wasm__sse_trunc_sat_s(__m128 x) {
    __m128 numbers = _mm_and_ps(x, _mm_cmpord_ps(x, x));
    __m128 too_big = _mm_cmpge_ps(x, _mm_set1_ps(2147483648.0f));

    return _mm_xor_si128(_mm_cvttps_epi32(numbers), _mm_castps_si128(too_big));
}

WASM_INLINE __m128i wasm__sse_trunc_sat_u(__m128 x) {
    __m128 limit = _mm_set1_ps(2147483648.0f);
    __m128 positive = _mm_max_ps(x, _mm_setzero_ps());
    __m128 above = _mm_sub_ps(positive, limit);
    __m128i high = _mm_xor_si128(_mm_cvttps_epi32(above), _mm_castps_si128(_mm_cmple_ps(limit, above)));

    high = _mm_andnot_si128(_mm_srai_epi32(high, 31), high);
    return _mm_add_epi32(_mm_cvttps_epi32(positive), high);
}

WASM_INLINE __m128i wasm__sse_cvtepu32_ps(__m128i x) {
    __m128 high = _mm_mul_ps(_mm_cvtepi32_ps(_mm_srli_epi32(x, 16)), _mm_set1_ps(65536.0f));

    return _mm_castps_si128(_mm_add_ps(high, _mm_cvtepi32_ps(_mm_and_si128(x, _mm_set1_epi32(0xFFFF)))));
}

WASM_INLINE __m128i wasm__sse_cvtepu32_pd(__m128i x) {
    __m128d biased = _mm_castsi128_pd(_mm_unpacklo_epi32(x, _mm_set1_epi32(0x43300000)));

    return _mm_castpd_si128(_mm_sub_pd(biased, _mm_set1_pd(4503599627370496.0)));
}

#define WASM__VEC_i8x16_interleave_low(x, y) _mm_unpacklo_epi8(x, y)
#define WASM__VEC_i8x16_interleave_high(x, y) _mm_unpackhi_epi8(x, y)
#define WASM__VEC_i16x8_interleave_low(x, y) _mm_unpacklo_epi16(x, y)
#define WASM__VEC_i16x8_interleave_high(x, y) _mm_unpackhi_epi16(x, y)
#define WASM__VEC_v128_bitselect(x, y, z) wasm__sse_select_si128(z, x, y)
#define WASM__VEC_MADD_F32(x, y, z)                                                                              \
    _mm_castps_si128(_mm_add_ps(_mm_mul_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y)), _mm_castsi128_ps(z)))
#define WASM__VEC_NMADD_F32(x, y, z)                                                                             \
    _mm_castps_si128(_mm_add_ps(wasm__sse_neg_ps(_mm_mul_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y))),          \
                                _mm_castsi128_ps(z)))
#define WASM__VEC_MADD_F64(x, y, z)                                                                              \
    _mm_castpd_si128(_mm_add_pd(_mm_mul_pd(_mm_castsi128_pd(x), _mm_castsi128_pd(y)), _mm_castsi128_pd(z)))
#define WASM__VEC_NMADD_F64(x, y, z)                                                                             \
    _mm_castpd_si128(_mm_add_pd(wasm__sse_neg_pd(_mm_mul_pd(_mm_castsi128_pd(x), _mm_castsi128_pd(y))),          \
                                _mm_castsi128_pd(z)))

#define WASM__VEC_SPLAT8(v) _mm_set1_epi8((char)(v))
#define WASM__VEC_SPLAT16(v) _mm_set1_epi16((short)(v))
#define WASM__VEC_SPLAT32(v) _mm_set1_epi32((int)(v))
#define WASM__VEC_SPLAT64(v) wasm__sse_splat_epi64(v)
#define WASM__VEC_SPLAT_F32(v) _mm_castps_si128(_mm_set1_ps(v))
#define WASM__VEC_SPLAT_F64(v) _mm_castpd_si128(_mm_set1_pd(v))
#define WASM__SSE_LOADL(p) _mm_loadl_epi64((const __m128i*)(const void*)(p))
#define WASM__VEC_load8x8_s(p) _mm_srai_epi16(_mm_unpacklo_epi8(_mm_setzero_si128(), WASM__SSE_LOADL(p)), 8)
#define WASM__VEC_load8x8_u(p) _mm_unpacklo_epi8(WASM__SSE_LOADL(p), _mm_setzero_si128())
#define WASM__VEC_load16x4_s(p) _mm_srai_epi32(_mm_unpacklo_epi16(_mm_setzero_si128(), WASM__SSE_LOADL(p)), 16)
#define WASM__VEC_load16x4_u(p) _mm_unpacklo_epi16(WASM__SSE_LOADL(p), _mm_setzero_si128())
#define WASM__VEC_load32x2_s(p) wasm__sse_extend_epi32(WASM__SSE_LOADL(p))
#define WASM__VEC_load32x2_u(p) _mm_unpacklo_epi32(WASM__SSE_LOADL(p), _mm_setzero_si128())
#define WASM__VEC_load32_zero(p) _mm_cvtsi32_si128((int)wasm__v128_bits32(p))
#define WASM__VEC_load64_zero(p) WASM__SSE_LOADL(p)

WASM_INLINE __m128i wasm__sse_splat_epi64(uint64_t v) {
    __m128i low = _mm_loadl_epi64((const __m128i*)(const void*)&v);

    return _mm_unpacklo_epi64(low, low);
}

WASM_INLINE __m128i wasm__sse_extend_epi32(__m128i v) {
    return _mm_unpacklo_epi32(v, _mm_srai_epi32(v, 31));
}

#define WASM__VEC_i8x16_swizzle(x, y) wasm__sse_swizzle(x, y)
#define WASM__VEC_i8x16_eq(x, y) _mm_cmpeq_epi8(x, y)
#define WASM__VEC_i8x16_ne(x, y) WASM__VEC_NOT(_mm_cmpeq_epi8(x, y))
#define WASM__VEC_i8x16_gt_s(x, y) _mm_cmpgt_epi8(x, y)
#define WASM__VEC_i8x16_gt_u(x, y) wasm__sse_cmpgt_epu8(x, y)
#define WASM__VEC_i8x16_ge_s(x, y) WASM__VEC_NOT(_mm_cmpgt_epi8(y, x))
#define WASM__VEC_i8x16_ge_u(x, y) _mm_cmpeq_epi8(_mm_max_epu8(x, y), x)
#define WASM__VEC_i16x8_eq(x, y) _mm_cmpeq_epi16(x, y)
#define WASM__VEC_i16x8_ne(x, y) WASM__VEC_NOT(_mm_cmpeq_epi16(x, y))
#define WASM__VEC_i16x8_gt_s(x, y) _mm_cmpgt_epi16(x, y)
#define WASM__VEC_i16x8_gt_u(x, y) wasm__sse_cmpgt_epu16(x, y)
#define WASM__VEC_i16x8_ge_s(x, y) WASM__VEC_NOT(_mm_cmpgt_epi16(y, x))
#define WASM__VEC_i16x8_ge_u(x, y) _mm_cmpeq_epi16(_mm_subs_epu16(y, x), _mm_setzero_si128())
#define WASM__VEC_i32x4_eq(x, y) _mm_cmpeq_epi32(x, y)
#define WASM__VEC_i32x4_ne(x, y) WASM__VEC_NOT(_mm_cmpeq_epi32(x, y))
#define WASM__VEC_i32x4_gt_s(x, y) _mm_cmpgt_epi32(x, y)
#define WASM__VEC_i32x4_gt_u(x, y) wasm__sse_cmpgt_epu32(x, y)
#define WASM__VEC_i32x4_ge_s(x, y) WASM__VEC_NOT(_mm_cmpgt_epi32(y, x))
#define WASM__VEC_i32x4_ge_u(x, y) WASM__VEC_NOT(wasm__sse_cmpgt_epu32(y, x))
#define WASM__VEC_i64x2_eq(x, y) wasm__sse_cmpeq_epi64(x, y)
#define WASM__VEC_i64x2_ne(x, y) WASM__VEC_NOT(wasm__sse_cmpeq_epi64(x, y))
#define WASM__VEC_i64x2_gt_s(x, y) wasm__sse_cmpgt_epi64(x, y)
#define WASM__VEC_i64x2_ge_s(x, y) WASM__VEC_NOT(wasm__sse_cmpgt_epi64(y, x))
#define WASM__VEC_f32x4_eq(x, y) _mm_castps_si128(_mm_cmpeq_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y)))
#define WASM__VEC_f32x4_ne(x, y) _mm_castps_si128(_mm_cmpneq_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y)))
#define WASM__VEC_f32x4_gt(x, y) _mm_castps_si128(_mm_cmplt_ps(_mm_castsi128_ps(y), _mm_castsi128_ps(x)))
#define WASM__VEC_f32x4_ge(x, y) _mm_castps_si128(_mm_cmple_ps(_mm_castsi128_ps(y), _mm_castsi128_ps(x)))
#define WASM__VEC_f64x2_eq(x, y) _mm_castpd_si128(_mm_cmpeq_pd(_mm_castsi128_pd(x), _mm_castsi128_pd(y)))
#define WASM__VEC_f64x2_ne(x, y) _mm_castpd_si128(_mm_cmpneq_pd(_mm_castsi128_pd(x), _mm_castsi128_pd(y)))
#define WASM__VEC_f64x2_gt(x, y) _mm_castpd_si128(_mm_cmplt_pd(_mm_castsi128_pd(y), _mm_castsi128_pd(x)))
#define WASM__VEC_f64x2_ge(x, y) _mm_castpd_si128(_mm_cmple_pd(_mm_castsi128_pd(y), _mm_castsi128_pd(x)))
#define WASM__VEC_v128_and(x, y) _mm_and_si128(x, y)
#define WASM__VEC_v128_andnot(x, y) _mm_andnot_si128(y, x)
#define WASM__VEC_v128_or(x, y) _mm_or_si128(x, y)
#define WASM__VEC_v128_xor(x, y) _mm_xor_si128(x, y)
#define WASM__VEC_i8x16_narrow_s(x, y) _mm_packs_epi16(x, y)
#define WASM__VEC_i8x16_narrow_u(x, y) _mm_packus_epi16(x, y)
#define WASM__VEC_i8x16_add(x, y) _mm_add_epi8(x, y)
#define WASM__VEC_i8x16_add_sat_s(x, y) _mm_adds_epi8(x, y)
#define WASM__VEC_i8x16_add_sat_u(x, y) _mm_adds_epu8(x, y)
#define WASM__VEC_i8x16_sub(x, y) _mm_sub_epi8(x, y)
#define WASM__VEC_i8x16_sub_sat_s(x, y) _mm_subs_epi8(x, y)
#define WASM__VEC_i8x16_sub_sat_u(x, y) _mm_subs_epu8(x, y)
#define WASM__VEC_i8x16_min_s(x, y) wasm__sse_select_si128(_mm_cmpgt_epi8(x, y), y, x)
#define WASM__VEC_i8x16_min_u(x, y) _mm_min_epu8(x, y)
#define WASM__VEC_i8x16_max_s(x, y) wasm__sse_select_si128(_mm_cmpgt_epi8(x, y), x, y)
#define WASM__VEC_i8x16_max_u(x, y) _mm_max_epu8(x, y)
#define WASM__VEC_i8x16_avgr_u(x, y) _mm_avg_epu8(x, y)
#define WASM__VEC_i16x8_q15mulr_sat_s(x, y) wasm__sse_q15mulr_epi16(x, y)
#define WASM__VEC_i16x8_narrow_s(x, y) _mm_packs_epi32(x, y)
#define WASM__VEC_i16x8_narrow_u(x, y) wasm__sse_packus_epi32(x, y)
#define WASM__VEC_i16x8_add(x, y) _mm_add_epi16(x, y)
#define WASM__VEC_i16x8_add_sat_s(x, y) _mm_adds_epi16(x, y)
#define WASM__VEC_i16x8_add_sat_u(x, y) _mm_adds_epu16(x, y)
#define WASM__VEC_i16x8_sub(x, y) _mm_sub_epi16(x, y)
#define WASM__VEC_i16x8_sub_sat_s(x, y) _mm_subs_epi16(x, y)
#define WASM__VEC_i16x8_sub_sat_u(x, y) _mm_subs_epu16(x, y)
#define WASM__VEC_i16x8_mul(x, y) _mm_mullo_epi16(x, y)
#define WASM__VEC_i16x8_min_s(x, y) _mm_min_epi16(x, y)
#define WASM__VEC_i16x8_min_u(x, y) _mm_sub_epi16(x, _mm_subs_epu16(x, y))
#define WASM__VEC_i16x8_max_s(x, y) _mm_max_epi16(x, y)
#define WASM__VEC_i16x8_max_u(x, y) _mm_add_epi16(y, _mm_subs_epu16(x, y))
#define WASM__VEC_i16x8_avgr_u(x, y) _mm_avg_epu16(x, y)
#define WASM__VEC_i16x8_extmul_low_s(x, y) _mm_mullo_epi16(WASM__SSE_LOW_S8(x), WASM__SSE_LOW_S8(y))
#define WASM__VEC_i16x8_extmul_high_s(x, y) _mm_mullo_epi16(WASM__SSE_HIGH_S8(x), WASM__SSE_HIGH_S8(y))
#define WASM__VEC_i16x8_extmul_low_u(x, y) _mm_mullo_epi16(WASM__SSE_LOW_U8(x), WASM__SSE_LOW_U8(y))
#define WASM__VEC_i16x8_extmul_high_u(x, y) _mm_mullo_epi16(WASM__SSE_HIGH_U8(x), WASM__SSE_HIGH_U8(y))
#define WASM__VEC_i32x4_add(x, y) _mm_add_epi32(x, y)
#define WASM__VEC_i32x4_sub(x, y) _mm_sub_epi32(x, y)
#define WASM__VEC_i32x4_mul(x, y) wasm__sse_mullo_epi32(x, y)
#define WASM__VEC_i32x4_min_s(x, y) wasm__sse_select_si128(_mm_cmpgt_epi32(x, y), y, x)
#define WASM__VEC_i32x4_min_u(x, y) wasm__sse_select_si128(wasm__sse_cmpgt_epu32(x, y), y, x)
#define WASM__VEC_i32x4_max_s(x, y) wasm__sse_select_si128(_mm_cmpgt_epi32(x, y), x, y)
#define WASM__VEC_i32x4_max_u(x, y) wasm__sse_select_si128(wasm__sse_cmpgt_epu32(x, y), x, y)
#define WASM__VEC_i32x4_dot(x, y) _mm_madd_epi16(x, y)
#define WASM__VEC_i32x4_extmul_low_s(x, y) _mm_unpacklo_epi16(_mm_mullo_epi16(x, y), _mm_mulhi_epi16(x, y))
#define WASM__VEC_i32x4_extmul_high_s(x, y) _mm_unpackhi_epi16(_mm_mullo_epi16(x, y), _mm_mulhi_epi16(x, y))
#define WASM__VEC_i32x4_extmul_low_u(x, y) _mm_unpacklo_epi16(_mm_mullo_epi16(x, y), _mm_mulhi_epu16(x, y))
#define WASM__VEC_i32x4_extmul_high_u(x, y) _mm_unpackhi_epi16(_mm_mullo_epi16(x, y), _mm_mulhi_epu16(x, y))
#define WASM__VEC_i64x2_add(x, y) _mm_add_epi64(x, y)
#define WASM__VEC_i64x2_sub(x, y) _mm_sub_epi64(x, y)
#define WASM__VEC_i64x2_mul(x, y) wasm__sse_mullo_epi64(x, y)
#define WASM__VEC_i64x2_extmul_low_s(x, y) wasm__sse_mul_epi32(_mm_unpacklo_epi32(x, x), _mm_unpacklo_epi32(y, y))
#define WASM__VEC_i64x2_extmul_high_s(x, y) wasm__sse_mul_epi32(_mm_unpackhi_epi32(x, x), _mm_unpackhi_epi32(y, y))
#define WASM__VEC_i64x2_extmul_low_u(x, y) _mm_mul_epu32(_mm_unpacklo_epi32(x, x), _mm_unpacklo_epi32(y, y))
#define WASM__VEC_i64x2_extmul_high_u(x, y) _mm_mul_epu32(_mm_unpackhi_epi32(x, x), _mm_unpackhi_epi32(y, y))
#define WASM__VEC_f32x4_add(x, y) \
    wasm__vec_f32_or2(0xE4u, _mm_castps_si128(_mm_add_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y))), x, y)
#define WASM__VEC_f32x4_sub(x, y) \
    wasm__vec_f32_or2(0xE5u, _mm_castps_si128(_mm_sub_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y))), x, y)
#define WASM__VEC_f32x4_mul(x, y) \
    wasm__vec_f32_or2(0xE6u, _mm_castps_si128(_mm_mul_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y))), x, y)
#define WASM__VEC_f32x4_div(x, y) \
    wasm__vec_f32_or2(0xE7u, _mm_castps_si128(_mm_div_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y))), x, y)
#define WASM__VEC_f32x4_min(x, y) wasm__sse_min_f32x4(x, y)
#define WASM__VEC_f32x4_max(x, y) wasm__sse_max_f32x4(x, y)
#define WASM__VEC_f32x4_pmin(x, y) _mm_castps_si128(_mm_min_ps(_mm_castsi128_ps(y), _mm_castsi128_ps(x)))
#define WASM__VEC_f32x4_pmax(x, y) _mm_castps_si128(_mm_max_ps(_mm_castsi128_ps(y), _mm_castsi128_ps(x)))
#define WASM__VEC_f64x2_add(x, y) \
    wasm__vec_f64_or2(0xF0u, _mm_castpd_si128(_mm_add_pd(_mm_castsi128_pd(x), _mm_castsi128_pd(y))), x, y)
#define WASM__VEC_f64x2_sub(x, y) \
    wasm__vec_f64_or2(0xF1u, _mm_castpd_si128(_mm_sub_pd(_mm_castsi128_pd(x), _mm_castsi128_pd(y))), x, y)
#define WASM__VEC_f64x2_mul(x, y) \
    wasm__vec_f64_or2(0xF2u, _mm_castpd_si128(_mm_mul_pd(_mm_castsi128_pd(x), _mm_castsi128_pd(y))), x, y)
#define WASM__VEC_f64x2_div(x, y) \
    wasm__vec_f64_or2(0xF3u, _mm_castpd_si128(_mm_div_pd(_mm_castsi128_pd(x), _mm_castsi128_pd(y))), x, y)
#define WASM__VEC_f64x2_min(x, y) wasm__sse_min_f64x2(x, y)
#define WASM__VEC_f64x2_max(x, y) wasm__sse_max_f64x2(x, y)
#define WASM__VEC_f64x2_pmin(x, y) _mm_castpd_si128(_mm_min_pd(_mm_castsi128_pd(y), _mm_castsi128_pd(x)))
#define WASM__VEC_f64x2_pmax(x, y) _mm_castpd_si128(_mm_max_pd(_mm_castsi128_pd(y), _mm_castsi128_pd(x)))
#define WASM__VEC_i16x8_relaxed_dot(x, y) \
    _mm_add_epi16(_mm_mullo_epi16(WASM__SSE_EVEN_S8(x), WASM__SSE_EVEN_S8(y)), _mm_mullo_epi16(_mm_srai_epi16(x, 8), \
    _mm_srai_epi16(y, 8)))
#define WASM__VEC_v128_not(x) WASM__VEC_NOT(x)
#define WASM__VEC_f32x4_demote(x) wasm__vec_f32_or(0x5Eu, _mm_castps_si128(_mm_cvtpd_ps(_mm_castsi128_pd(x))), x)
#define WASM__VEC_f64x2_promote(x) wasm__vec_f64_or(0x5Fu, _mm_castpd_si128(_mm_cvtps_pd(_mm_castsi128_ps(x))), x)
#define WASM__VEC_i8x16_abs(x) _mm_min_epu8(x, _mm_sub_epi8(_mm_setzero_si128(), x))
#define WASM__VEC_i8x16_neg(x) _mm_sub_epi8(_mm_setzero_si128(), x)
#define WASM__VEC_i8x16_popcnt(x) wasm__sse_popcnt_epi8(x)
#define WASM__VEC_f32x4_ceil(x) WASM__SSE_ROUND_F32(0x67u, _MM_FROUND_TO_POS_INF)
#define WASM__VEC_f32x4_floor(x) WASM__SSE_ROUND_F32(0x68u, _MM_FROUND_TO_NEG_INF)
#define WASM__VEC_f32x4_trunc(x) WASM__SSE_ROUND_F32(0x69u, _MM_FROUND_TO_ZERO)
#define WASM__VEC_f32x4_nearest(x) WASM__SSE_ROUND_F32(0x6Au, _MM_FROUND_TO_NEAREST_INT)
#define WASM__VEC_f64x2_ceil(x) WASM__SSE_ROUND_F64(0x74u, _MM_FROUND_TO_POS_INF)
#define WASM__VEC_f64x2_floor(x) WASM__SSE_ROUND_F64(0x75u, _MM_FROUND_TO_NEG_INF)
#define WASM__VEC_f64x2_trunc(x) WASM__SSE_ROUND_F64(0x7Au, _MM_FROUND_TO_ZERO)
#define WASM__VEC_f64x2_nearest(x) WASM__SSE_ROUND_F64(0x94u, _MM_FROUND_TO_NEAREST_INT)
#define WASM__VEC_i16x8_extadd_s(x) _mm_add_epi16(WASM__SSE_EVEN_S8(x), _mm_srai_epi16(x, 8))
#define WASM__VEC_i16x8_extadd_u(x) _mm_add_epi16(_mm_and_si128(x, _mm_set1_epi16(0xFF)), _mm_srli_epi16(x, 8))
#define WASM__VEC_i32x4_extadd_s(x) _mm_madd_epi16(x, _mm_set1_epi16(1))
#define WASM__VEC_i32x4_extadd_u(x) _mm_add_epi32(_mm_and_si128(x, _mm_set1_epi32(0xFFFF)), _mm_srli_epi32(x, 16))
#define WASM__VEC_i16x8_abs(x) _mm_max_epi16(x, _mm_sub_epi16(_mm_setzero_si128(), x))
#define WASM__VEC_i16x8_neg(x) _mm_sub_epi16(_mm_setzero_si128(), x)
#define WASM__VEC_i16x8_extend_low_s(x) WASM__SSE_LOW_S8(x)
#define WASM__VEC_i16x8_extend_high_s(x) WASM__SSE_HIGH_S8(x)
#define WASM__VEC_i16x8_extend_low_u(x) WASM__SSE_LOW_U8(x)
#define WASM__VEC_i16x8_extend_high_u(x) WASM__SSE_HIGH_U8(x)
#define WASM__VEC_i32x4_abs(x) _mm_sub_epi32(_mm_xor_si128(x, _mm_srai_epi32(x, 31)), _mm_srai_epi32(x, 31))
#define WASM__VEC_i32x4_neg(x) _mm_sub_epi32(_mm_setzero_si128(), x)
#define WASM__VEC_i32x4_extend_low_s(x) _mm_srai_epi32(_mm_unpacklo_epi16(x, x), 16)
#define WASM__VEC_i32x4_extend_high_s(x) _mm_srai_epi32(_mm_unpackhi_epi16(x, x), 16)
#define WASM__VEC_i32x4_extend_low_u(x) _mm_unpacklo_epi16(x, _mm_setzero_si128())
#define WASM__VEC_i32x4_extend_high_u(x) _mm_unpackhi_epi16(x, _mm_setzero_si128())
#define WASM__VEC_i64x2_abs(x) _mm_sub_epi64(_mm_xor_si128(x, wasm__sse_sign_epi64(x)), wasm__sse_sign_epi64(x))
#define WASM__VEC_i64x2_neg(x) _mm_sub_epi64(_mm_setzero_si128(), x)
#define WASM__VEC_i64x2_extend_low_s(x) _mm_unpacklo_epi32(x, _mm_srai_epi32(x, 31))
#define WASM__VEC_i64x2_extend_high_s(x) _mm_unpackhi_epi32(x, _mm_srai_epi32(x, 31))
#define WASM__VEC_i64x2_extend_low_u(x) _mm_unpacklo_epi32(x, _mm_setzero_si128())
#define WASM__VEC_i64x2_extend_high_u(x) _mm_unpackhi_epi32(x, _mm_setzero_si128())
#define WASM__VEC_f32x4_abs(x) _mm_castps_si128(wasm__sse_abs_ps(_mm_castsi128_ps(x)))
#define WASM__VEC_f32x4_neg(x) _mm_castps_si128(wasm__sse_neg_ps(_mm_castsi128_ps(x)))
#define WASM__VEC_f32x4_sqrt(x) wasm__vec_f32_or(0xE3u, _mm_castps_si128(_mm_sqrt_ps(_mm_castsi128_ps(x))), x)
#define WASM__VEC_f64x2_abs(x) _mm_castpd_si128(wasm__sse_abs_pd(_mm_castsi128_pd(x)))
#define WASM__VEC_f64x2_neg(x) _mm_castpd_si128(wasm__sse_neg_pd(_mm_castsi128_pd(x)))
#define WASM__VEC_f64x2_sqrt(x) wasm__vec_f64_or(0xEFu, _mm_castpd_si128(_mm_sqrt_pd(_mm_castsi128_pd(x))), x)
#define WASM__VEC_i32x4_trunc_sat_f32x4_s(x) wasm__sse_trunc_sat_s(_mm_castsi128_ps(x))
#define WASM__VEC_i32x4_trunc_sat_f32x4_u(x) wasm__sse_trunc_sat_u(_mm_castsi128_ps(x))
#define WASM__VEC_f32x4_convert_i32x4_s(x) _mm_castps_si128(_mm_cvtepi32_ps(x))
#define WASM__VEC_f32x4_convert_i32x4_u(x) wasm__sse_cvtepu32_ps(x)
#define WASM__VEC_i32x4_trunc_sat_f64x2_s(x) wasm__vec_call1(0xFCu, x)
#define WASM__VEC_i32x4_trunc_sat_f64x2_u(x) wasm__vec_call1(0xFDu, x)
#define WASM__VEC_f64x2_convert_low_i32x4_s(x) _mm_castpd_si128(_mm_cvtepi32_pd(x))
#define WASM__VEC_f64x2_convert_low_i32x4_u(x) wasm__sse_cvtepu32_pd(x)
#define WASM__VEC_i8x16_shl(x, n) \
    _mm_and_si128(_mm_sll_epi16(x, WASM__SSE_COUNT(n)), _mm_set1_epi8((char)(0xFFu << (n))))
#define WASM__VEC_i8x16_shr_s(x, n) wasm__sse_sra_epi8(x, n)
#define WASM__VEC_i8x16_shr_u(x, n) \
    _mm_and_si128(_mm_srl_epi16(x, WASM__SSE_COUNT(n)), _mm_set1_epi8((char)(0xFFu >> (n))))
#define WASM__VEC_i16x8_shl(x, n) _mm_sll_epi16(x, WASM__SSE_COUNT(n))
#define WASM__VEC_i16x8_shr_s(x, n) _mm_sra_epi16(x, WASM__SSE_COUNT(n))
#define WASM__VEC_i16x8_shr_u(x, n) _mm_srl_epi16(x, WASM__SSE_COUNT(n))
#define WASM__VEC_i32x4_shl(x, n) _mm_sll_epi32(x, WASM__SSE_COUNT(n))
#define WASM__VEC_i32x4_shr_s(x, n) _mm_sra_epi32(x, WASM__SSE_COUNT(n))
#define WASM__VEC_i32x4_shr_u(x, n) _mm_srl_epi32(x, WASM__SSE_COUNT(n))
#define WASM__VEC_i64x2_shl(x, n) _mm_sll_epi64(x, WASM__SSE_COUNT(n))
#define WASM__VEC_i64x2_shr_s(x, n) wasm__sse_sra_epi64(x, n)
#define WASM__VEC_i64x2_shr_u(x, n) _mm_srl_epi64(x, WASM__SSE_COUNT(n))
#define WASM__VEC_v128_any_true(x) (_mm_movemask_epi8(_mm_cmpeq_epi8(x, _mm_setzero_si128())) != 0xFFFF)
#define WASM__VEC_i8x16_all_true(x) (_mm_movemask_epi8(_mm_cmpeq_epi8(x, _mm_setzero_si128())) == 0)
#define WASM__VEC_i8x16_bitmask(x) ((uint32_t)_mm_movemask_epi8(x))
#define WASM__VEC_i16x8_all_true(x) (_mm_movemask_epi8(_mm_cmpeq_epi16(x, _mm_setzero_si128())) == 0)
#define WASM__VEC_i16x8_bitmask(x) ((uint32_t)_mm_movemask_epi8(_mm_packs_epi16(x, _mm_setzero_si128())))
#define WASM__VEC_i32x4_all_true(x) (_mm_movemask_epi8(_mm_cmpeq_epi32(x, _mm_setzero_si128())) == 0)
#define WASM__VEC_i32x4_bitmask(x) ((uint32_t)_mm_movemask_ps(_mm_castsi128_ps(x)))
#define WASM__VEC_i64x2_all_true(x) (_mm_movemask_epi8(wasm__sse_cmpeq_epi64(x, _mm_setzero_si128())) == 0)
#define WASM__VEC_i64x2_bitmask(x) ((uint32_t)_mm_movemask_pd(_mm_castsi128_pd(x)))
#endif

#if defined(WASM__SIMD_USE_NEON) || defined(WASM__SIMD_USE_SSE2)
#define WASM__SIMD_NATIVE 1

#define WASM__VEC_load8_splat(p) WASM__VEC_SPLAT8(*(p))
#define WASM__VEC_load16_splat(p) WASM__VEC_SPLAT16(wasm__v128_bits16(p))
#define WASM__VEC_load32_splat(p) WASM__VEC_SPLAT32(wasm__v128_bits32(p))
#define WASM__VEC_load64_splat(p) WASM__VEC_SPLAT64(wasm__v128_bits64(p))

/* Return r, computed from x, y, and z, or if a lane of it is a NaN, the result of 0xFD instruction subop. */

WASM_INLINE wasm__vec_t wasm__vec_f32_or(uint32_t subop, wasm__vec_t r, wasm__vec_t x) {
    return wasm__vec_has_nan_f32(r) ? wasm__vec_call1(subop, x) : r;
}

WASM_INLINE wasm__vec_t wasm__vec_f64_or(uint32_t subop, wasm__vec_t r, wasm__vec_t x) {
    return wasm__vec_has_nan_f64(r) ? wasm__vec_call1(subop, x) : r;
}

WASM_INLINE wasm__vec_t wasm__vec_f32_or2(uint32_t subop, wasm__vec_t r, wasm__vec_t x, wasm__vec_t y) {
    return wasm__vec_has_nan_f32(r) ? wasm__vec_call2(subop, x, y) : r;
}

WASM_INLINE wasm__vec_t wasm__vec_f64_or2(uint32_t subop, wasm__vec_t r, wasm__vec_t x, wasm__vec_t y) {
    return wasm__vec_has_nan_f64(r) ? wasm__vec_call2(subop, x, y) : r;
}

WASM_INLINE wasm__vec_t wasm__vec_f32_or3(uint32_t subop, wasm__vec_t r, wasm__vec_t x, wasm__vec_t y, wasm__vec_t z) {
    return wasm__vec_has_nan_f32(r) ? wasm__vec_call3(subop, x, y, z) : r;
}

WASM_INLINE wasm__vec_t wasm__vec_f64_or3(uint32_t subop, wasm__vec_t r, wasm__vec_t x, wasm__vec_t y, wasm__vec_t z) {
    return wasm__vec_has_nan_f64(r) ? wasm__vec_call3(subop, x, y, z) : r;
}

#if defined(WASM__SIMD_USE_SSE2)
WASM_INLINE __m128i wasm__sse_min_f32x4(__m128i x, __m128i y) {
    __m128 a = _mm_castsi128_ps(x);
    __m128 b = _mm_castsi128_ps(y);

    if (_mm_movemask_ps(_mm_cmpunord_ps(a, b)) != 0) return wasm__vec_call2(0xE8u, x, y);
    return _mm_castps_si128(_mm_or_ps(_mm_min_ps(a, b), _mm_min_ps(b, a)));
}

WASM_INLINE __m128i wasm__sse_max_f32x4(__m128i x, __m128i y) {
    __m128 a = _mm_castsi128_ps(x);
    __m128 b = _mm_castsi128_ps(y);

    if (_mm_movemask_ps(_mm_cmpunord_ps(a, b)) != 0) return wasm__vec_call2(0xE9u, x, y);
    return _mm_castps_si128(_mm_and_ps(_mm_max_ps(a, b), _mm_max_ps(b, a)));
}

WASM_INLINE __m128i wasm__sse_min_f64x2(__m128i x, __m128i y) {
    __m128d a = _mm_castsi128_pd(x);
    __m128d b = _mm_castsi128_pd(y);

    if (_mm_movemask_pd(_mm_cmpunord_pd(a, b)) != 0) return wasm__vec_call2(0xF4u, x, y);
    return _mm_castpd_si128(_mm_or_pd(_mm_min_pd(a, b), _mm_min_pd(b, a)));
}

WASM_INLINE __m128i wasm__sse_max_f64x2(__m128i x, __m128i y) {
    __m128d a = _mm_castsi128_pd(x);
    __m128d b = _mm_castsi128_pd(y);

    if (_mm_movemask_pd(_mm_cmpunord_pd(a, b)) != 0) return wasm__vec_call2(0xF5u, x, y);
    return _mm_castpd_si128(_mm_and_pd(_mm_max_pd(a, b), _mm_max_pd(b, a)));
}
#endif

#define WASM__VEC_f32x4_relaxed_madd(x, y, z) wasm__vec_f32_or3(0x105u, WASM__VEC_MADD_F32(x, y, z), x, y, z)
#define WASM__VEC_f32x4_relaxed_nmadd(x, y, z) wasm__vec_f32_or3(0x106u, WASM__VEC_NMADD_F32(x, y, z), x, y, z)
#define WASM__VEC_f64x2_relaxed_madd(x, y, z) wasm__vec_f64_or3(0x107u, WASM__VEC_MADD_F64(x, y, z), x, y, z)
#define WASM__VEC_f64x2_relaxed_nmadd(x, y, z) wasm__vec_f64_or3(0x108u, WASM__VEC_NMADD_F64(x, y, z), x, y, z)
#define WASM__VEC_i32x4_relaxed_dot_add(x, y, z) wasm__vec_call3(0x113u, x, y, z)

/* Returns x with the 1 << size_log2 bytes from offset on, a lane, taken from y. */
WASM_INLINE wasm__vec_t wasm__vec_blend_lane(wasm__vec_t x, wasm__vec_t y, uint32_t size_log2, uint32_t offset) {
    static const uint8_t masks[4][32] = {
        { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255 },
        { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255, 255 },
        { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255, 255, 255, 255 },
        { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255 }
    };
    wasm__vec_t mask = wasm__vec_load(masks[size_log2] + 15u - offset);

    return WASM__VEC_v128_bitselect(y, x, mask);
}
#endif

/* Each runs the instruction name, whose subopcode is subop, on vectors, a shift count, or the bytes at p. */
#if defined(WASM__SIMD_NATIVE)
#define WASM__VEC1(name, subop, x) WASM__VEC_##name(x)
#define WASM__VEC2(name, subop, x, y) WASM__VEC_##name(x, y)
#define WASM__VEC3(name, subop, x, y, z) WASM__VEC_##name(x, y, z)
#define WASM__VEC_SHIFT(name, subop, x, n) WASM__VEC_##name(x, n)
#define WASM__VEC_TEST(name, subop, x) ((uint32_t)WASM__VEC_##name(x))
#define WASM__VEC_LOAD(name, subop, p) WASM__VEC_##name(p)
#else
#define WASM__VEC1(name, subop, x) wasm__simd_unary(subop, &(x))
#define WASM__VEC2(name, subop, x, y) wasm__simd_binary(subop, &(x), &(y))
#define WASM__VEC3(name, subop, x, y, z) wasm__simd_ternary(subop, &(x), &(y), &(z))
#define WASM__VEC_SHIFT(name, subop, x, n) wasm__simd_shift(subop, &(x), n)
#define WASM__VEC_TEST(name, subop, x) wasm__simd_test(subop, &(x))
#define WASM__VEC_LOAD(name, subop, p) wasm__simd_load(subop, p)
#define WASM__VEC_SPLAT8(v) wasm__simd_splat(0x0Fu, v)
#define WASM__VEC_SPLAT16(v) wasm__simd_splat(0x10u, v)
#define WASM__VEC_SPLAT32(v) wasm__simd_splat(0x11u, v)
#define WASM__VEC_SPLAT64(v) wasm__simd_splat(0x12u, v)

WASM_INLINE wasm__v128_t wasm__vec_shuffle(wasm__v128_t x, wasm__v128_t y, const uint8_t* lanes) {
    return wasm__vec_call_shuffle(x, y, lanes);
}

WASM_INLINE wasm__v128_t wasm__vec_blend_lane(wasm__v128_t x, wasm__v128_t y, uint32_t size_log2, uint32_t offset) {
    memcpy(x.bytes + offset, y.bytes + offset, (size_t)1 << size_log2);
    return x;
}
#endif
#endif /* WASM_REGISTER_VM */

#endif /* WASM_SIMD_VECTOR_H */
