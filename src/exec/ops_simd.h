#ifndef WASM_SRC_EXEC_OPS_SIMD_H
#define WASM_SRC_EXEC_OPS_SIMD_H

#include "run.h"
#include "../simd/vector.h"

/* Ops of the SIMD instructions, in the format of ops.h: name and 0xFD subopcode of each instruction of a shape. A
 * v128 field names the first of its two slots. Comparisons lt and le run as gt and ge with the operands swapped, and
 * relaxed instructions as the ones they relax. */

/* W0 = W1 op W2, or W1 op a constant. */
#define WASM__R_SIMD_BINS(X)                                                                                \
    X(i8x16_swizzle, 0x0Eu) X(i8x16_eq, 0x23u) X(i8x16_ne, 0x24u) X(i8x16_gt_s, 0x27u) X(i8x16_gt_u, 0x28u) \
    X(i8x16_ge_s, 0x2Bu) X(i8x16_ge_u, 0x2Cu) X(i16x8_eq, 0x2Du) X(i16x8_ne, 0x2Eu) X(i16x8_gt_s, 0x31u)    \
    X(i16x8_gt_u, 0x32u) X(i16x8_ge_s, 0x35u) X(i16x8_ge_u, 0x36u) X(i32x4_eq, 0x37u) X(i32x4_ne, 0x38u)    \
    X(i32x4_gt_s, 0x3Bu) X(i32x4_gt_u, 0x3Cu) X(i32x4_ge_s, 0x3Fu) X(i32x4_ge_u, 0x40u) X(f32x4_eq, 0x41u)  \
    X(f32x4_ne, 0x42u) X(f32x4_gt, 0x44u) X(f32x4_ge, 0x46u) X(f64x2_eq, 0x47u) X(f64x2_ne, 0x48u)          \
    X(f64x2_gt, 0x4Au) X(f64x2_ge, 0x4Cu) X(v128_and, 0x4Eu) X(v128_andnot, 0x4Fu) X(v128_or, 0x50u)        \
    X(v128_xor, 0x51u) X(i8x16_narrow_s, 0x65u) X(i8x16_narrow_u, 0x66u) X(i8x16_add, 0x6Eu)                \
    X(i8x16_add_sat_s, 0x6Fu) X(i8x16_add_sat_u, 0x70u) X(i8x16_sub, 0x71u) X(i8x16_sub_sat_s, 0x72u)       \
    X(i8x16_sub_sat_u, 0x73u) X(i8x16_min_s, 0x76u) X(i8x16_min_u, 0x77u) X(i8x16_max_s, 0x78u)             \
    X(i8x16_max_u, 0x79u) X(i8x16_avgr_u, 0x7Bu) X(i16x8_q15mulr_sat_s, 0x82u) X(i16x8_narrow_s, 0x85u)     \
    X(i16x8_narrow_u, 0x86u) X(i16x8_add, 0x8Eu) X(i16x8_add_sat_s, 0x8Fu) X(i16x8_add_sat_u, 0x90u)        \
    X(i16x8_sub, 0x91u) X(i16x8_sub_sat_s, 0x92u) X(i16x8_sub_sat_u, 0x93u) X(i16x8_mul, 0x95u)             \
    X(i16x8_min_s, 0x96u) X(i16x8_min_u, 0x97u) X(i16x8_max_s, 0x98u) X(i16x8_max_u, 0x99u)                 \
    X(i16x8_avgr_u, 0x9Bu) X(i16x8_extmul_low_s, 0x9Cu) X(i16x8_extmul_high_s, 0x9Du)                       \
    X(i16x8_extmul_low_u, 0x9Eu) X(i16x8_extmul_high_u, 0x9Fu) X(i32x4_add, 0xAEu) X(i32x4_sub, 0xB1u)      \
    X(i32x4_mul, 0xB5u) X(i32x4_min_s, 0xB6u) X(i32x4_min_u, 0xB7u) X(i32x4_max_s, 0xB8u)                   \
    X(i32x4_max_u, 0xB9u) X(i32x4_dot, 0xBAu) X(i32x4_extmul_low_s, 0xBCu) X(i32x4_extmul_high_s, 0xBDu)    \
    X(i32x4_extmul_low_u, 0xBEu) X(i32x4_extmul_high_u, 0xBFu) X(i64x2_add, 0xCEu) X(i64x2_sub, 0xD1u)      \
    X(i64x2_mul, 0xD5u) X(i64x2_eq, 0xD6u) X(i64x2_ne, 0xD7u) X(i64x2_gt_s, 0xD9u) X(i64x2_ge_s, 0xDBu)     \
    X(i64x2_extmul_low_s, 0xDCu) X(i64x2_extmul_high_s, 0xDDu) X(i64x2_extmul_low_u, 0xDEu)                 \
    X(i64x2_extmul_high_u, 0xDFu) X(f32x4_add, 0xE4u) X(f32x4_sub, 0xE5u) X(f32x4_mul, 0xE6u)               \
    X(f32x4_div, 0xE7u) X(f32x4_min, 0xE8u) X(f32x4_max, 0xE9u) X(f32x4_pmin, 0xEAu) X(f32x4_pmax, 0xEBu)   \
    X(f64x2_add, 0xF0u) X(f64x2_sub, 0xF1u) X(f64x2_mul, 0xF2u) X(f64x2_div, 0xF3u) X(f64x2_min, 0xF4u)     \
    X(f64x2_max, 0xF5u) X(f64x2_pmin, 0xF6u) X(f64x2_pmax, 0xF7u) X(i16x8_relaxed_dot, 0x112u)
#if WASM__VEC_SLOW_SHUFFLE
/* Shuffles, as binary ops: the lanes of the low or high halves of W1 and W2 in turn. */
#define WASM__R_SIMD_INTERLEAVES(X)                                 \
    X(i8x16_interleave_low, 0x0Du) X(i8x16_interleave_high, 0x0Du)  \
    X(i16x8_interleave_low, 0x0Du) X(i16x8_interleave_high, 0x0Du)
/* shuffle32: W0 = the 32-bit lanes at four offsets into the frame, each a half of the next two words, in 32-bit units. */
#define WASM__R_SIMD_SHUFFLE32(X) X(shuffle32)
#else
#define WASM__R_SIMD_INTERLEAVES(X)
#define WASM__R_SIMD_SHUFFLE32(X)
#endif

/* W0 = op W1. */
#define WASM__R_SIMD_UNS(X)                                                                             \
    X(v128_not, 0x4Du) X(f32x4_demote, 0x5Eu) X(f64x2_promote, 0x5Fu) X(i8x16_abs, 0x60u)               \
    X(i8x16_neg, 0x61u) X(i8x16_popcnt, 0x62u) X(f32x4_ceil, 0x67u) X(f32x4_floor, 0x68u)               \
    X(f32x4_trunc, 0x69u) X(f32x4_nearest, 0x6Au) X(f64x2_ceil, 0x74u) X(f64x2_floor, 0x75u)            \
    X(f64x2_trunc, 0x7Au) X(i16x8_extadd_s, 0x7Cu) X(i16x8_extadd_u, 0x7Du) X(i32x4_extadd_s, 0x7Eu)    \
    X(i32x4_extadd_u, 0x7Fu) X(i16x8_abs, 0x80u) X(i16x8_neg, 0x81u) X(i16x8_extend_low_s, 0x87u)       \
    X(i16x8_extend_high_s, 0x88u) X(i16x8_extend_low_u, 0x89u) X(i16x8_extend_high_u, 0x8Au)            \
    X(f64x2_nearest, 0x94u) X(i32x4_abs, 0xA0u) X(i32x4_neg, 0xA1u) X(i32x4_extend_low_s, 0xA7u)        \
    X(i32x4_extend_high_s, 0xA8u) X(i32x4_extend_low_u, 0xA9u) X(i32x4_extend_high_u, 0xAAu)            \
    X(i64x2_abs, 0xC0u) X(i64x2_neg, 0xC1u) X(i64x2_extend_low_s, 0xC7u) X(i64x2_extend_high_s, 0xC8u)  \
    X(i64x2_extend_low_u, 0xC9u) X(i64x2_extend_high_u, 0xCAu) X(f32x4_abs, 0xE0u) X(f32x4_neg, 0xE1u)  \
    X(f32x4_sqrt, 0xE3u) X(f64x2_abs, 0xECu) X(f64x2_neg, 0xEDu) X(f64x2_sqrt, 0xEFu)                   \
    X(i32x4_trunc_sat_f32x4_s, 0xF8u) X(i32x4_trunc_sat_f32x4_u, 0xF9u) X(f32x4_convert_i32x4_s, 0xFAu) \
    X(f32x4_convert_i32x4_u, 0xFBu) X(i32x4_trunc_sat_f64x2_s, 0xFCu) X(i32x4_trunc_sat_f64x2_u, 0xFDu) \
    X(f64x2_convert_low_i32x4_s, 0xFEu) X(f64x2_convert_low_i32x4_u, 0xFFu)

/* W0 = op(W1, W2, W3). */
#define WASM__R_SIMD_TERNS(X)                                                                     \
    X(v128_bitselect, 0x52u) X(f32x4_relaxed_madd, 0x105u) X(f32x4_relaxed_nmadd, 0x106u)         \
    X(f64x2_relaxed_madd, 0x107u) X(f64x2_relaxed_nmadd, 0x108u) X(i32x4_relaxed_dot_add, 0x113u)

/* W0 = W1 shifted by the i32 in W2 or by WU, which is less than the width of a lane. */
#define WASM__VEC_SHIFT_BITS(subop) (8u << (((subop) >> 5) - 3u)) /* width of its lanes */
#define WASM__R_SIMD_SHIFTS(X)                                                            \
    X(i8x16_shl, 0x6Bu) X(i8x16_shr_s, 0x6Cu) X(i8x16_shr_u, 0x6Du) X(i16x8_shl, 0x8Bu)   \
    X(i16x8_shr_s, 0x8Cu) X(i16x8_shr_u, 0x8Du) X(i32x4_shl, 0xABu) X(i32x4_shr_s, 0xACu) \
    X(i32x4_shr_u, 0xADu) X(i64x2_shl, 0xCBu) X(i64x2_shr_s, 0xCCu) X(i64x2_shr_u, 0xCDu)

/* W0 = the i32 an instruction finds in W1. */
#define WASM__R_SIMD_TESTS(X)                                                                         \
    X(v128_any_true, 0x53u) X(i8x16_all_true, 0x63u) X(i8x16_bitmask, 0x64u) X(i16x8_all_true, 0x83u) \
    X(i16x8_bitmask, 0x84u) X(i32x4_all_true, 0xA3u) X(i32x4_bitmask, 0xA4u) X(i64x2_all_true, 0xC3u) \
    X(i64x2_bitmask, 0xC4u)

/* Loads of 16 bytes, and their address modes. */
#define WASM__R_SIMD_LOADS(X)                                                                                \
    X(load8x8_s, 0x01u, 8u) X(load8x8_u, 0x02u, 8u) X(load16x4_s, 0x03u, 8u) X(load16x4_u, 0x04u, 8u)        \
    X(load32x2_s, 0x05u, 8u) X(load32x2_u, 0x06u, 8u) X(load8_splat, 0x07u, 1u) X(load16_splat, 0x08u, 2u)   \
    X(load32_splat, 0x09u, 4u) X(load64_splat, 0x0Au, 8u) X(load32_zero, 0x5Cu, 4u) X(load64_zero, 0x5Du, 8u)
#define WASM__R_VMEM_FEW(X, n) X(n##_m32_s) X(n##_m32_a) X(n##_m64_s) X(n##_m64_a) X(n##_p)

/* const_v: W0 = the next two words. shuffle: W0 = the bytes of W1 and W2 the 16 indices in the next two words pick.
 * splat: W0 = lanes of W1. lane: W0 = the lane at byte WU of W1. set_lane: W0 = W1 with the lane at byte W3 set to W2.
 * load_lane: W0 = the lanes the next word's W0 names, with the one at byte W1 of it loaded from W1 + WU; store_lane:
 * stores the lane at byte W0 of the next word of W1 at W0 + WU. */
#define WASM__R_SIMD_LANES(X)                                                                                    \
    X(const_v) X(splat8_s) X(splat8_a) X(splat16_s) X(splat16_a) X(splat32_s) X(splat32_a)            \
    X(splat64_s) X(splat64_a) X(splat_f32_a) X(splat_f64_a) X(lane_s8) X(lane_u8) X(lane_s16) X(lane_u16)        \
    X(lane_u32) X(lane_u64) X(lane_f32) X(lane_f64) X(set_lane8) X(set_lane16) X(set_lane32) X(set_lane64)       \
    X(set_lane_f32_a) X(set_lane_f64_a)                                                                          \
    X(load_lane8_m32) X(load_lane8_m64) X(load_lane8_p) X(load_lane16_m32) X(load_lane16_m64) X(load_lane16_p)   \
    X(load_lane32_m32) X(load_lane32_m64) X(load_lane32_p) X(load_lane64_m32) X(load_lane64_m64)                 \
    X(load_lane64_p) X(store_lane8_m32) X(store_lane8_m64) X(store_lane8_p) X(store_lane16_m32)                  \
    X(store_lane16_m64) X(store_lane16_p) X(store_lane32_m32) X(store_lane32_m64) X(store_lane32_p)              \
    X(store_lane64_m32) X(store_lane64_m64) X(store_lane64_p)

/* Operand suffixes: s frame slot, a accumulator, i immediate, c the 16 bytes in the next two words. */
#if WASM__VEC_ACC
#define WASM__R_N_VEC_BIN(n, subop)                                                                      \
    WASM__R_NAME(n##_ss) WASM__R_NAME(n##_sc) WASM__R_NAME(n##_as) WASM__R_NAME(n##_sa) WASM__R_NAME(n##_ac)
#define WASM__R_N_VEC_UN(n, subop) WASM__R_NAME(n##_s) WASM__R_NAME(n##_a)
#define WASM__R_N_VEC_SHIFT(n, subop)                                                                    \
    WASM__R_NAME(n##_ss) WASM__R_NAME(n##_si) WASM__R_NAME(n##_as) WASM__R_NAME(n##_ai)
#define WASM__R_SIMD_ACC_OPS(X)                                                                          \
    X(shuffle_as) X(shuffle_sa) WASM__R_VMEM(X, v128_store_a) X(v128_store_a_p) WASM__R_VX(X, v128_store_a)
#else
#define WASM__R_N_VEC_BIN(n, subop) WASM__R_NAME(n##_ss) WASM__R_NAME(n##_sc)
#define WASM__R_N_VEC_UN(n, subop) WASM__R_NAME(n##_s)
#define WASM__R_N_VEC_SHIFT(n, subop) WASM__R_NAME(n##_ss) WASM__R_NAME(n##_si)
#define WASM__R_SIMD_ACC_OPS(X)
#endif
#define WASM__R_N_VEC(n, subop) WASM__R_NAME(n)
#define WASM__R_N_VEC_LOAD(n, subop, bytes) WASM__R_VMEM_FEW(WASM__R_NAME, n)
#define WASM__R_SIMD_OPS(X)                                                              \
    WASM__R_SIMD_BINS(WASM__R_N_VEC_BIN)                                                 \
    WASM__R_SIMD_INTERLEAVES(WASM__R_N_VEC_BIN) WASM__R_SIMD_SHUFFLE32(X)                \
    WASM__R_SIMD_UNS(WASM__R_N_VEC_UN)                                                   \
    WASM__R_SIMD_TERNS(WASM__R_N_VEC)                                                    \
    WASM__R_SIMD_SHIFTS(WASM__R_N_VEC_SHIFT)                                             \
    WASM__R_SIMD_TESTS(WASM__R_N_VEC_UN)                                                 \
    WASM__R_SIMD_LOADS(WASM__R_N_VEC_LOAD)                                               \
    WASM__R_SIMD_LANES(X)                                                                \
    WASM__R_VMEM(X, v128_load) X(v128_load_p) WASM__R_VX(X, v128_load)                   \
    WASM__R_VMEM(X, v128_store) X(v128_store_p) WASM__R_VX(X, v128_store)                \
    X(shuffle_ss) WASM__R_SIMD_ACC_OPS(X)

#endif /* WASM_SRC_EXEC_OPS_SIMD_H */
