#ifndef WASM_SRC_EXEC_OPS_H
#define WASM_SRC_EXEC_OPS_H

#include "ops_atomic.h"
#include "ops_bulk.h"
#include "ops_cont.h"
#include "ops_exceptions.h"
#include "ops_gc.h"
#include "ops_simd.h"
#include "../internal/config.h"
#include "../module.h"

/* Low slots a wide frame, one of more than 65536 slots, reserves for moving other slots through. */
#define WASM__WIDE_SCRATCH 6u

/* An op is its handler word, an operand word of 16-bit fields W0 to W3 from its low bits, whose upper half is also
 * WU (unsigned) or WI (signed), and any further words. */

/* Operand suffixes: s frame slot, a accumulator, i immediate, w 64-bit immediate in the next word; l marks a branch
 * that polls for interrupts. */
#define WASM__OP_V6(X, n) X(n##_ss) X(n##_as) X(n##_sa) X(n##_si) X(n##_ai) X(n##_is)
#define WASM__OP_V2(X, n) X(n##_s) X(n##_a)
#define WASM__OP_V3(X, n) X(n##_s) X(n##_a) X(n##_i)
#define WASM__OP_VBR(X, n)                                                                              \
    X(n##_ss) X(n##_as) X(n##_sa) X(n##_si) X(n##_ai) X(n##_ssl) X(n##_asl) X(n##_sal) X(n##_sil)       \
    X(n##_ail) X(n##_sw) X(n##_aw) X(n##_swl) X(n##_awl)
#define WASM__OP_VFBR(X, n)                                                                             \
    X(n##_nz_ss) X(n##_nz_as) X(n##_nz_sa) X(n##_nz_ssl) X(n##_nz_asl) X(n##_nz_sal) X(n##_z_ss)        \
    X(n##_z_as) X(n##_z_sa) X(n##_z_ssl) X(n##_z_asl) X(n##_z_sal)

/* Address modes, 32 or 64 for the index type: m32 and m64 slot + WU, m32c and m64c slot + WI wrapping, m32o and m64o
 * slot + signed W2 wrapping + W3, m64g slot + the next word, k the address WU, within the memory's minimum size. */
#define WASM__OP_VMEM(X, n)                                                                             \
    X(n##_m32_s) X(n##_m32_a) X(n##_m64_s) X(n##_m64_a) X(n##_m32c_s) X(n##_m32c_a) X(n##_m64c_s)       \
    X(n##_m64c_a) X(n##_m32o_s) X(n##_m32o_a) X(n##_m64o_s) X(n##_m64o_a) X(n##_m64g_s) X(n##_k)
#define WASM__OP_VMEM_ST(X, n)                                                                              \
    WASM__OP_V3(X, n##_m32_s) WASM__OP_V3(X, n##_m32_a) WASM__OP_V3(X, n##_m64_s) WASM__OP_V3(X, n##_m64_a) \
    WASM__OP_V3(X, n##_m32c_s) WASM__OP_V3(X, n##_m32c_a) WASM__OP_V3(X, n##_m64c_s)                        \
    WASM__OP_V3(X, n##_m64c_a) WASM__OP_V3(X, n##_m32o_s) WASM__OP_V3(X, n##_m32o_a)                        \
    WASM__OP_V3(X, n##_m64o_s) WASM__OP_V3(X, n##_m64o_a) WASM__OP_V3(X, n##_m64g_s) WASM__OP_V3(X, n##_k)
/* Accesses at W1 + W2 * W3 + a signed 32-bit addend, wrapping, + a 32-bit offset; the next word holds the last two.
 * The suffix says which of base and index the accumulator holds. */
#define WASM__OP_VX(X, n) X(n##_x32_ss) X(n##_x32_as) X(n##_x32_sa) X(n##_x64_ss) X(n##_x64_as) X(n##_x64_sa)
#define WASM__OP_VX_ST(X, n)                                                                            \
    WASM__OP_V3(X, n##_x32_ss) WASM__OP_V3(X, n##_x32_as) WASM__OP_V3(X, n##_x32_sa)                    \
    WASM__OP_V3(X, n##_x64_ss) WASM__OP_V3(X, n##_x64_as) WASM__OP_V3(X, n##_x64_sa)

/* Name and value of x op y; ut and st are the unsigned and signed operand types and sh the largest shift count. */
#define WASM__OP_INT_CMPS(X, p, T, S)     \
    X(eq, x == y, p, T, S)                \
    X(ne, x != y, p, T, S)                \
    X(lt_s, (st)x < (st)y, p, T, S)       \
    X(lt_u, x < y, p, T, S)               \
    X(gt_s, (st)x > (st)y, p, T, S)       \
    X(gt_u, x > y, p, T, S)               \
    X(le_s, (st)x <= (st)y, p, T, S)      \
    X(le_u, x <= y, p, T, S)              \
    X(ge_s, (st)x >= (st)y, p, T, S)      \
    X(ge_u, x >= y, p, T, S)

#define WASM__OP_INT_BINS(X, p, T, S)                                                                      \
    X(add, r = x + y, p, T, S)                                                                             \
    X(sub, r = x - y, p, T, S)                                                                             \
    X(mul, r = x * y, p, T, S)                                                                             \
    X(div_s, WASM__DIV0(y); if (y == (ut)-1 && x == (ut)1 << sh) WASM__TRAP_OP(WASM_ERR_INT_OVERFLOW);     \
      r = (ut)((st)x / (st)y), p, T, S)                                                                    \
    X(div_u, WASM__DIV0(y); r = x / y, p, T, S)                                                            \
    X(rem_s, WASM__DIV0(y); r = y == (ut)-1 ? 0 : (ut)((st)x % (st)y), p, T, S)                            \
    X(rem_u, WASM__DIV0(y); r = x % y, p, T, S)                                                            \
    X(and, r = x & y, p, T, S)                                                                             \
    X(or, r = x | y, p, T, S)                                                                              \
    X(xor, r = x ^ y, p, T, S)                                                                             \
    X(shl, r = x << (y & sh), p, T, S)                                                                     \
    X(shr_s, r = (ut)((st)x >> (y & sh)), p, T, S)                                                         \
    X(shr_u, r = x >> (y & sh), p, T, S)                                                                   \
    X(rotl, r = (x << (y & sh)) | (x >> ((0u - y) & sh)), p, T, S)                                         \
    X(rotr, r = (x >> (y & sh)) | (x << ((0u - y) & sh)), p, T, S)

/* Branches on the equality with immediate W1 of what a load reads at W0 + the signed lower half of the next word,
 * wrapping, + its upper half, for each index type. */
#define WASM__OP_LOAD_TESTS(X)                                                                          \
    X(eq, x == y, u8, 1u, *p) X(ne, x != y, u8, 1u, *p)                                                 \
    X(eq, x == y, u32, 4u, wasm__load_le32(p)) X(ne, x != y, u32, 4u, wasm__load_le32(p))               \
    X(eq, x == y, u64, 8u, wasm__load_le64(p)) X(ne, x != y, u64, 8u, wasm__load_le64(p))

/* Loads at a pointer that a load of an address's width gives from W1 + the next word as above, + W2 * W3 + the signed lower
 * half of the last word, wrapping, + its upper half. The word after the first is marked with the second load. */
#define WASM__OP_POINTER_LOADS(X)                                                                          \
    X(ld_ptr_u8, 1u, *p) X(ld_ptr_u32, 4u, wasm__load_le32(p)) X(ld_ptr_u64, 8u, wasm__load_le64(p))

/* count: W0 += the signed lower half of the next word; if W0 then compares to W1, a slot or immediate, goes to the start
 * of a loop's body, which that word's upper half is past where the loop starts. */
#define WASM__OP_VCOUNT(X, n) X(n##_s) X(n##_i)
/* The comparisons count has ops for, those from 1 to 5 of WASM__OP_INT_CMPS. */
#define WASM__OP_COUNT_CMPS(X, p, T, S)   \
    X(ne, x != y, p, T, S)                \
    X(lt_s, (st)x < (st)y, p, T, S)       \
    X(lt_u, x < y, p, T, S)               \
    X(gt_s, (st)x > (st)y, p, T, S)       \
    X(gt_u, x > y, p, T, S)

#define WASM__OP_FLT_CMPS(X, c) \
    X(eq, x == y, c)            \
    X(ne, x != y, c)            \
    X(lt, x < y, c)             \
    X(gt, x > y, c)             \
    X(le, x <= y, c)            \
    X(ge, x >= y, c)

/* Float binary operations: name, class of the operands and result, statement. */
#define WASM__OP_F32_BINS(X)                         \
    X(f32_add, f32, r = wasm__f32_checked(x + y, x, y)) \
    X(f32_sub, f32, r = wasm__f32_checked(x - y, x, y)) \
    X(f32_mul, f32, r = wasm__f32_checked(x * y, x, y)) \
    X(f32_div, f32, r = wasm__f32_checked(x / y, x, y)) \
    X(f32_min, f32, r = wasm__f32_min(x, y))        \
    X(f32_max, f32, r = wasm__f32_max(x, y))        \
    X(f32_copysign, b32, r = (x & 0x7FFFFFFFu) | (y & 0x80000000u))
#define WASM__OP_F64_BINS(X)                         \
    X(f64_add, f64, r = wasm__f64_checked(x + y, x, y)) \
    X(f64_sub, f64, r = wasm__f64_checked(x - y, x, y)) \
    X(f64_mul, f64, r = wasm__f64_checked(x * y, x, y)) \
    X(f64_div, f64, r = wasm__f64_checked(x / y, x, y)) \
    X(f64_min, f64, r = wasm__f64_min(x, y))        \
    X(f64_max, f64, r = wasm__f64_max(x, y))        \
    X(f64_copysign, b64, r = (x & UINT64_C(0x7FFFFFFFFFFFFFFF)) | (y & UINT64_C(0x8000000000000000)))

/* Unary operations: name, operand class, result class, statement. b32 and b64 are the bits of a float. */
#define WASM__OP_UNS(X)                                                                          \
    X(i32_clz, i32, i, r = wasm__clz32(x))                                                   \
    X(i32_ctz, i32, i, r = wasm__ctz32(x))                                                   \
    X(i32_popcnt, i32, i, r = wasm__popcnt32(x))                                             \
    X(i32_ext8, i32, i, r = (uint32_t)(int32_t)(int8_t)x)                                       \
    X(i32_ext16, i32, i, r = (uint32_t)(int32_t)(int16_t)x)                                     \
    X(i64_clz, i64, i, r = wasm__clz64(x))                                                   \
    X(i64_ctz, i64, i, r = wasm__ctz64(x))                                                   \
    X(i64_popcnt, i64, i, r = wasm__popcnt64(x))                                             \
    X(i64_ext8, i64, i, r = (uint64_t)(int64_t)(int8_t)x)                                       \
    X(i64_ext16, i64, i, r = (uint64_t)(int64_t)(int16_t)x)                                     \
    X(i64_ext32, i64, i, r = (uint64_t)(int64_t)(int32_t)x)                                     \
    X(wrap, i32, i, r = x)                                                                      \
    X(f32_abs, b32, b32, r = x & 0x7FFFFFFFu)                                                   \
    X(f32_neg, b32, b32, r = x ^ 0x80000000u)                                                   \
    X(f32_ceil, f32, f32, r = wasm__ceil_f32(x))                                                \
    X(f32_floor, f32, f32, r = wasm__floor_f32(x))                                              \
    X(f32_trunc, f32, f32, r = wasm__trunc_f32(x))                                              \
    X(f32_nearest, f32, f32, r = wasm__nearest_f32(x))                                          \
    X(f32_sqrt, f32, f32, r = wasm__sqrt_f32(x))                                                \
    X(f64_abs, b64, b64, r = x & UINT64_C(0x7FFFFFFFFFFFFFFF))                                  \
    X(f64_neg, b64, b64, r = x ^ UINT64_C(0x8000000000000000))                                  \
    X(f64_ceil, f64, f64, r = wasm__ceil_f64(x))                                                \
    X(f64_floor, f64, f64, r = wasm__floor_f64(x))                                              \
    X(f64_trunc, f64, f64, r = wasm__trunc_f64(x))                                              \
    X(f64_nearest, f64, f64, r = wasm__nearest_f64(x))                                          \
    X(f64_sqrt, f64, f64, r = wasm__sqrt_f64(x))                                                \
    X(i32_trunc_f32_s, f32, i, WASM__TRUNC(wasm__trunc_i32_s, int32_t); r = (uint32_t)v_)       \
    X(i32_trunc_f32_u, f32, i, WASM__TRUNC(wasm__trunc_i32_u, uint32_t); r = v_)                \
    X(i32_trunc_f64_s, f64, i, WASM__TRUNC(wasm__trunc_i32_s, int32_t); r = (uint32_t)v_)       \
    X(i32_trunc_f64_u, f64, i, WASM__TRUNC(wasm__trunc_i32_u, uint32_t); r = v_)                \
    X(i64_trunc_f32_s, f32, i, WASM__TRUNC(wasm__trunc_i64_s, int64_t); r = (uint64_t)v_)       \
    X(i64_trunc_f32_u, f32, i, WASM__TRUNC(wasm__trunc_i64_u, uint64_t); r = v_)                \
    X(i64_trunc_f64_s, f64, i, WASM__TRUNC(wasm__trunc_i64_s, int64_t); r = (uint64_t)v_)       \
    X(i64_trunc_f64_u, f64, i, WASM__TRUNC(wasm__trunc_i64_u, uint64_t); r = v_)                \
    X(i32_sat_f32_s, f32, i, r = (uint32_t)wasm__trunc_sat_i32_s((double)x))                    \
    X(i32_sat_f32_u, f32, i, r = wasm__trunc_sat_i32_u((double)x))                              \
    X(i32_sat_f64_s, f64, i, r = (uint32_t)wasm__trunc_sat_i32_s(x))                            \
    X(i32_sat_f64_u, f64, i, r = wasm__trunc_sat_i32_u(x))                                      \
    X(i64_sat_f32_s, f32, i, r = (uint64_t)wasm__trunc_sat_i64_s((double)x))                    \
    X(i64_sat_f32_u, f32, i, r = wasm__trunc_sat_i64_u((double)x))                              \
    X(i64_sat_f64_s, f64, i, r = (uint64_t)wasm__trunc_sat_i64_s(x))                            \
    X(i64_sat_f64_u, f64, i, r = wasm__trunc_sat_i64_u(x))                                      \
    X(f32_conv_i32_s, i32, f32, r = (float)(int32_t)x)                                          \
    X(f32_conv_i32_u, i32, f32, r = (float)x)                                                   \
    X(f32_conv_i64_s, i64, f32, r = (float)(int64_t)x)                                          \
    X(f32_conv_i64_u, i64, f32, r = (float)x)                                                   \
    X(f32_demote, b64, b32, r = wasm__f32_demote_bits(x))                                       \
    X(f64_conv_i32_s, i32, f64, r = (double)(int32_t)x)                                         \
    X(f64_conv_i32_u, i32, f64, r = (double)x)                                                  \
    X(f64_conv_i64_s, i64, f64, r = (double)(int64_t)x)                                         \
    X(f64_conv_i64_u, i64, f64, r = (double)x)                                                  \
    X(f64_promote, b32, b64, r = wasm__f64_promote_bits(x))

/* Loads: name, bytes, result class, value at p. */
#define WASM__OP_LOADS(X)                                                         \
    X(ld_u32, 4u, i, wasm__load_le32(p))                                          \
    X(ld_u64, 8u, i, wasm__load_le64(p))                                          \
    X(ld_f32, 4u, b32, wasm__load_le32(p))                                        \
    X(ld_f64, 8u, b64, wasm__load_le64(p))                                        \
    X(ld_i32_8s, 1u, i, (uint32_t)(int32_t)(int8_t)*p)                           \
    X(ld_u8, 1u, i, *p)                                                          \
    X(ld_i32_16s, 2u, i, (uint32_t)(int32_t)(int16_t)wasm__load_le16(p))          \
    X(ld_u16, 2u, i, wasm__load_le16(p))                                          \
    X(ld_i64_8s, 1u, i, (uint64_t)(int64_t)(int8_t)*p)                           \
    X(ld_i64_16s, 2u, i, (uint64_t)(int64_t)(int16_t)wasm__load_le16(p))          \
    X(ld_i64_32s, 4u, i, (uint64_t)(int64_t)(int32_t)wasm__load_le32(p))
/* Stores of the integer v at p: name, bytes, statement. */
#define WASM__OP_STORES(X)                       \
    X(st_8, 1u, *p = (uint8_t)v)                \
    X(st_16, 2u, wasm__store_le16(p, (uint16_t)v)) \
    X(st_32, 4u, wasm__store_le32(p, (uint32_t)v)) \
    X(st_64, 8u, wasm__store_le64(p, v))
/* Byte counts of memory.copy and memory.fill that have ops of their own: copies of W1 + signed W3 to W0 + signed W2,
 * and zeros at W0 + WI. */
#define WASM__OP_COPY_SIZES(X, p, T)                                                                  \
    X(2, p, T) X(4, p, T) X(8, p, T) X(12, p, T) X(16, p, T) X(24, p, T) X(32, p, T) X(40, p, T) X(48, p, T) \
    X(64, p, T)

/* Where calls from the host and from other modules return to, and where a frame resumes whose host tail call yielded. */
#define WASM__OP_RETURN_STUBS(X) X(exit) X(reload) X(yielded)
/* Starts a basic block of metered code; its operand word is the fuel the block's instructions cost. */
#define WASM__OP_CHARGES(X) X(charge)
/* Moves of v128 values: operands as in mov, select_s, gget64, gset64_s, and ret_s, each naming the first of two slots. */
#define WASM__OP_V128_MOVES(X) X(mov_v) X(select_v) X(gget_v) X(gset_v) X(ret_v)
/* Moves of slot WU to and from a low slot and into the accumulator, for frames of more than 65536 slots. */
#define WASM__OP_WIDE_MOVES(X) X(get_wide) X(put_wide) X(lda)
/* Calls with the callee's frame at slot W0, or for _w the 32-bit lower half; the _out forms call any module. call_mov
 * first moves W1 to the slot of the frame in the low byte of W3, then W2 to that in its high byte, and call_const the
 * signed W1 to that in W3. _framed calls a function whose first op is enter64. */
#define WASM__OP_CALLS(X)                                                                                 \
    X(call) X(call_mov) X(call_const) X(call_framed) X(call_mov_framed) X(call_const_framed) X(call_w) X(call_import) X(call_indirect_s) X(call_indirect_a) X(call_indirect_w)             \
    X(call_indirect_out) X(call_ref_s) X(call_ref_a) X(call_ref_w) X(call_ref_out)
/* Tail calls with WU slots of arguments from the slot in the lower half; the accumulator holds the operand of the last
 * two. */
#define WASM__OP_TAIL_CALLS(X) X(tail_call) X(tail_import) X(tail_indirect) X(tail_ref)
/* 128-bit results in W0, low, and the slot after it, from the i64s in W1 and up, the last of four in the next word. */
#define WASM__OP_WIDE_ARITHMETIC(X) X(add128) X(sub128) X(mul_wide_s) X(mul_wide_u)
/* Ops on any memory: the word after the operands points at it. mem_at checks an access and leaves its host address in
 * the accumulator for the next op, an atomic one or one with suffix _p. */
#define WASM__OP_MEMORIES(X) X(mem_at32) X(mem_at64) X(mem_size_n) X(mem_grow_n) X(copy_n) X(fill_n)
#define WASM__OP_MISC(X)                                                                                   \
    WASM__OP_RETURN_STUBS(X) WASM__OP_CHARGES(X) WASM__OP_V128_MOVES(X)                     \
    WASM__OP_WIDE_MOVES(X) WASM__OP_CALLS(X) WASM__OP_TAIL_CALLS(X)                                          \
    X(unreachable) X(mov) X(mov2) X(movn) X(const32) X(const64) X(br) X(brl) X(br_nz_s) X(br_nz_a)        \
    X(br_nz_sl) X(br_nz_al) X(br_z_s) X(br_z_a) X(br_z_sl) X(br_z_al) X(br_table_s) X(br_table_a) X(ret0) \
    X(ret_s) X(ret_a) X(ret_f64) X(ret_f32) X(retn) X(select_s) X(select_a) X(gget32) X(gget64)           \
    X(gget_func) X(gset32_s) X(gset64_s) X(gset32_a) X(gset64_a) X(gset_ref) X(ref_func) X(mem_size)      \
    X(mem_grow) X(copy) X(fill) X(copy32) X(copy64) X(copy32_i) X(copy64_i) X(fill32) X(fill64) X(fill32_i) \
    X(fill64_i) X(madd32_ss) X(madd32_as) X(madd32_sa) X(madd64_ss) X(madd64_as)          \
    X(madd64_sa) X(maddd32_ss) X(maddd32_as) X(maddd32_sa) X(maddd64_ss) X(maddd64_as) X(maddd64_sa)      \
    X(mul_add32_s) X(mul_add32_a) X(mul_add64_s) X(mul_add64_a) X(step32) X(step64) X(ld_madd32)         \
    X(ld_madd64) X(i32_xor_rotl_ss) X(i32_xor_rotl_as) X(i64_xor_rotl_ss) X(i64_xor_rotl_as)              \
    X(gget32_add) X(gget64_add) X(gadd32) X(gadd64) X(gset32_sum) X(gset64_sum) X(gset32_ret0)            \
    X(gset64_ret0) X(gset32_ret) X(gset64_ret) X(enter32) X(enter64)                                      \
    X(b_tst_nz_s) X(b_tst_nz_a) X(b_tst_nz_sl) X(b_tst_nz_al) X(b_tst_z_s)    \
    X(b_tst_z_a) X(b_tst_z_sl) X(b_tst_z_al) X(add32_brl) X(add64_brl) X(mov_br) X(const_br)              \
    WASM__OP_WIDE_ARITHMETIC(X) WASM__OP_MEMORIES(X)

#define WASM__OP_N_V6(n, e, p, T, S) WASM__OP_V6(WASM__OP_NAME, p##n)
#define WASM__OP_N_BR(n, e, p, T, S) WASM__OP_VBR(WASM__OP_NAME, p##n)
#define WASM__OP_N_LTEST(n, e, w, b, v) WASM__OP_NAME(b_ld_##w##_##n##_32) WASM__OP_NAME(b_ld_##w##_##n##_64)
#define WASM__OP_N_LDPTR(n, b, v) WASM__OP_NAME(n##_32) WASM__OP_NAME(n##_64)
#define WASM__OP_N_COUNT(n, e, p, T, S) WASM__OP_VCOUNT(WASM__OP_NAME, p##n)
#define WASM__OP_N_FCMP(n, e, c) WASM__OP_V6(WASM__OP_NAME, c##_##n)
#define WASM__OP_N_FBR(n, e, c) WASM__OP_VFBR(WASM__OP_NAME, b_##c##_##n)
#define WASM__OP_N_FBIN(n, c, e) WASM__OP_V6(WASM__OP_NAME, n)
#define WASM__OP_N_UN(n, s, d, e) WASM__OP_V2(WASM__OP_NAME, n)
#define WASM__OP_N_LD(n, w, c, e) WASM__OP_VMEM(WASM__OP_NAME, n)
#define WASM__OP_N_ST(n, w, e) WASM__OP_VMEM_ST(WASM__OP_NAME, n)
#define WASM__OP_N_LDP(n, w, c, e) WASM__OP_NAME(n##_p)
#define WASM__OP_N_STP(n, w, e) WASM__OP_NAME(n##_p)
#define WASM__OP_N_LDX(n, w, c, e) WASM__OP_VX(WASM__OP_NAME, n)
#define WASM__OP_N_STX(n, w, e) WASM__OP_VX_ST(WASM__OP_NAME, n)
#define WASM__OP_N_COPY(n, p, T) WASM__OP_NAME(p##n)

/* Expands WASM__OP_NAME, which the includer defines, once for each op. */
#define WASM__ALL_OPS                                                             \
    WASM__OP_MISC(WASM__OP_NAME)                                                  \
    WASM__OP_INT_CMPS(WASM__OP_N_V6, i32_, 0, 0)                                  \
    WASM__OP_INT_CMPS(WASM__OP_N_V6, i64_, 0, 0)                                  \
    WASM__OP_INT_BINS(WASM__OP_N_V6, i32_, 0, 0)                                  \
    WASM__OP_INT_BINS(WASM__OP_N_V6, i64_, 0, 0)                                  \
    WASM__OP_INT_CMPS(WASM__OP_N_BR, b_i32_, 0, 0)                                \
    WASM__OP_INT_CMPS(WASM__OP_N_BR, b_i64_, 0, 0)                                \
    WASM__OP_LOAD_TESTS(WASM__OP_N_LTEST)                                         \
    WASM__OP_POINTER_LOADS(WASM__OP_N_LDPTR)                                      \
    WASM__OP_COUNT_CMPS(WASM__OP_N_COUNT, count32_, 0, 0)                         \
    WASM__OP_COUNT_CMPS(WASM__OP_N_COUNT, count64_, 0, 0)                         \
    WASM__OP_FLT_CMPS(WASM__OP_N_FCMP, f32)                                       \
    WASM__OP_FLT_CMPS(WASM__OP_N_FCMP, f64)                                       \
    WASM__OP_FLT_CMPS(WASM__OP_N_FBR, f32)                                        \
    WASM__OP_FLT_CMPS(WASM__OP_N_FBR, f64)                                        \
    WASM__OP_F32_BINS(WASM__OP_N_FBIN)                                            \
    WASM__OP_F64_BINS(WASM__OP_N_FBIN)                                            \
    WASM__OP_UNS(WASM__OP_N_UN)                                                   \
    WASM__OP_LOADS(WASM__OP_N_LD)                                                 \
    WASM__OP_STORES(WASM__OP_N_ST)                                                \
    WASM__OP_LOADS(WASM__OP_N_LDX)                                                \
    WASM__OP_STORES(WASM__OP_N_STX)                                               \
    WASM__OP_LOADS(WASM__OP_N_LDP)                                                \
    WASM__OP_STORES(WASM__OP_N_STP)                                               \
    WASM__OP_VMEM(WASM__OP_NAME, st_f32) WASM__OP_VMEM(WASM__OP_NAME, st_f64)     \
    WASM__OP_COPY_SIZES(WASM__OP_N_COPY, copy32_, 0)                              \
    WASM__OP_COPY_SIZES(WASM__OP_N_COPY, copy64_, 0)                              \
    WASM__OP_COPY_SIZES(WASM__OP_N_COPY, zero32_, 0)                              \
    WASM__OP_COPY_SIZES(WASM__OP_N_COPY, zero64_, 0)                              \
    WASM__GC_OPS(WASM__OP_NAME)                                                   \
    WASM__BULK_OPS(WASM__OP_NAME)                                                 \
    WASM__EXCEPTION_OPS(WASM__OP_NAME)                                            \
    WASM__CONT_OPS(WASM__OP_NAME)                                                 \
    WASM__SIMD_OPS(WASM__OP_NAME)                                                 \
    WASM__ATOMIC_OPS(WASM__OP_NAME)

enum {
#define WASM__OP_NAME(n) WASM__OP_##n,
    WASM__ALL_OPS
#undef WASM__OP_NAME
    WASM__OP_COUNT
};

/* What a relocated word points at. */
enum {
    WASM__RELOC_FUNC,   /* a wasm_func_t of the instance */
    WASM__RELOC_TABLE,  /* the table a table index names, through any import */
    WASM__RELOC_MEMORY, /* the memory a memory index names, through any import */
    WASM__RELOC_GLOBAL, /* a wasm_global_t of the instance */
    WASM__RELOC_CELL,   /* the value of a global, through any import */
    WASM__RELOC_TYPE,   /* a wasm_comptype_t of the instance */
    WASM__RELOC_TYPE_ID /* the canonical id of a type, itself the word */
};

/* Kinds of wasm__catch_t; the first four are numbered as in try_table. */
enum {
    WASM__CATCH_TAG,
    WASM__CATCH_TAG_REF,
    WASM__CATCH_ALL,
    WASM__CATCH_ALL_REF,
    WASM__CATCH_DELEGATE
};
#define WASM__CATCH_HOLDS 8u /* a legacy clause whose exception a rethrow in it needs */
#define WASM__CATCH_KIND 7u  /* the bits of the kind */
#define WASM__CATCH_HELD_SHIFT 4u

#endif /* WASM_SRC_EXEC_OPS_H */
