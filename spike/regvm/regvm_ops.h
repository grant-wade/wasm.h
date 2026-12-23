#ifndef REGVM_OPS_H
#define REGVM_OPS_H

/* Operand suffixes: s frame slot, a accumulator, i immediate, w 64-bit immediate word; l marks a loop branch. */
#define RV_V6(X, n) X(n##_ss) X(n##_as) X(n##_sa) X(n##_si) X(n##_ai) X(n##_is)
#define RV_V2(X, n) X(n##_s) X(n##_a)
#define RV_VB(X, n)                                                                                          \
    X(n##_ss) X(n##_as) X(n##_sa) X(n##_si) X(n##_ai) X(n##_ssl) X(n##_asl) X(n##_sal) X(n##_sil) X(n##_ail) \
    X(n##_sw) X(n##_aw) X(n##_swl) X(n##_awl)
#define RV_VFB(X, n)                                                                                    \
    X(n##_nz_ss) X(n##_nz_as) X(n##_nz_sa) X(n##_nz_ssl) X(n##_nz_asl) X(n##_nz_sal) X(n##_z_ss)        \
    X(n##_z_as) X(n##_z_sa) X(n##_z_ssl) X(n##_z_asl) X(n##_z_sal)

/* Address modes: m32 and m64 slot + offset, c slot + wrapping constant, g any 64-bit offset, k constant in bounds. */
#define RV_VM(X, n)                                                                                      \
    X(n##_m32_s) X(n##_m32_a) X(n##_m64_s) X(n##_m64_a) X(n##_m32c_s) X(n##_m32c_a) X(n##_m64c_s)        \
    X(n##_m64c_a) X(n##_m64g_s) X(n##_k)
#define RV_V3(X, n) X(n##_s) X(n##_a) X(n##_i)
#define RV_VST(X, n)                                                                                     \
    RV_V3(X, n##_m32_s) RV_V3(X, n##_m32_a) RV_V3(X, n##_m64_s) RV_V3(X, n##_m64_a) RV_V3(X, n##_m32c_s) \
    RV_V3(X, n##_m32c_a) RV_V3(X, n##_m64c_s) RV_V3(X, n##_m64c_a) RV_V3(X, n##_m64g_s) RV_V3(X, n##_k)

/* Accesses at base + index * scale + constant: which of base and index the accumulator holds. */
#define RV_VX(X, n) \
    X(n##_x32_ss) X(n##_x32_as) X(n##_x32_sa) X(n##_x64_ss) X(n##_x64_as) X(n##_x64_sa)
#define RV_VSTX(X, n)                                                                              \
    RV_V3(X, n##_x32_ss) RV_V3(X, n##_x32_as) RV_V3(X, n##_x32_sa) RV_V3(X, n##_x64_ss)            \
    RV_V3(X, n##_x64_as) RV_V3(X, n##_x64_sa)

#define RV_INT_CMPS(X, ...)                 \
    X(eq, x == y, __VA_ARGS__)              \
    X(ne, x != y, __VA_ARGS__)              \
    X(lt_s, (st)x < (st)y, __VA_ARGS__)     \
    X(lt_u, x < y, __VA_ARGS__)             \
    X(gt_s, (st)x > (st)y, __VA_ARGS__)     \
    X(gt_u, x > y, __VA_ARGS__)             \
    X(le_s, (st)x <= (st)y, __VA_ARGS__)    \
    X(le_u, x <= y, __VA_ARGS__)            \
    X(ge_s, (st)x >= (st)y, __VA_ARGS__)    \
    X(ge_u, x >= y, __VA_ARGS__)

#define RV_INT_BINS(X, ...)                                                                  \
    X(add, r = x + y, __VA_ARGS__)                                                           \
    X(sub, r = x - y, __VA_ARGS__)                                                           \
    X(mul, r = x * y, __VA_ARGS__)                                                           \
    X(div_s, RV_DIV0(y); if (y == (ut)-1 && x == (ut)1 << sh) RV_TRAP(WASM_ERR_INT_OVERFLOW); \
      r = (ut)((st)x / (st)y), __VA_ARGS__)                                                  \
    X(div_u, RV_DIV0(y); r = x / y, __VA_ARGS__)                                             \
    X(rem_s, RV_DIV0(y); r = y == (ut)-1 ? 0 : (ut)((st)x % (st)y), __VA_ARGS__)             \
    X(rem_u, RV_DIV0(y); r = x % y, __VA_ARGS__)                                             \
    X(and, r = x & y, __VA_ARGS__)                                                           \
    X(or, r = x | y, __VA_ARGS__)                                                            \
    X(xor, r = x ^ y, __VA_ARGS__)                                                           \
    X(shl, r = x << (y & sh), __VA_ARGS__)                                                   \
    X(shr_s, r = (ut)((st)x >> (y & sh)), __VA_ARGS__)                                       \
    X(shr_u, r = x >> (y & sh), __VA_ARGS__)                                                 \
    X(rotl, r = (x << (y & sh)) | (x >> ((0u - y) & sh)), __VA_ARGS__)                       \
    X(rotr, r = (x >> (y & sh)) | (x << ((0u - y) & sh)), __VA_ARGS__)

#define RV_FLT_CMPS(X, ...)    \
    X(eq, x == y, __VA_ARGS__) \
    X(ne, x != y, __VA_ARGS__) \
    X(lt, x < y, __VA_ARGS__)  \
    X(gt, x > y, __VA_ARGS__)  \
    X(le, x <= y, __VA_ARGS__) \
    X(ge, x >= y, __VA_ARGS__)

#define RV_F64_BINS(X)                              \
    X(f64_add, f64, r = rv_nan64(x + y, x, y))      \
    X(f64_sub, f64, r = rv_nan64(x - y, x, y))      \
    X(f64_mul, f64, r = rv_nan64(x * y, x, y))      \
    X(f64_div, f64, r = rv_nan64(x / y, x, y))      \
    X(f64_min, f64, r = wasm__f64_min(x, y))        \
    X(f64_max, f64, r = wasm__f64_max(x, y))        \
    X(f64_copysign, f64, r = __builtin_copysign(x, y))
#define RV_F32_BINS(X)                              \
    X(f32_add, f32, r = rv_nan32(x + y, x, y))      \
    X(f32_sub, f32, r = rv_nan32(x - y, x, y))      \
    X(f32_mul, f32, r = rv_nan32(x * y, x, y))      \
    X(f32_div, f32, r = rv_nan32(x / y, x, y))      \
    X(f32_min, f32, r = wasm__f32_min(x, y))        \
    X(f32_max, f32, r = wasm__f32_max(x, y))        \
    X(f32_copysign, f32, r = __builtin_copysignf(x, y))

/* Unary operations: name, operand class, result class, body. */
#define RV_TRUNC(fn, t)                         \
    t v_;                                       \
    wasm_error_t e_ = fn((double)x, &v_);       \
    if (RV_UNLIKELY(e_ != WASM_OK)) RV_TRAP(e_); \
    r = v_
#define RV_UNS(X)                                                          \
    X(i32_clz, i32, i, r = wasm__clz32(x))                                 \
    X(i32_ctz, i32, i, r = wasm__ctz32(x))                                 \
    X(i32_popcnt, i32, i, r = wasm__popcnt32(x))                           \
    X(i32_ext8, i32, i, r = (uint32_t)(int32_t)(int8_t)x)                  \
    X(i32_ext16, i32, i, r = (uint32_t)(int32_t)(int16_t)x)                \
    X(i64_clz, i64, i, r = wasm__clz64(x))                                 \
    X(i64_ctz, i64, i, r = wasm__ctz64(x))                                 \
    X(i64_popcnt, i64, i, r = wasm__popcnt64(x))                           \
    X(i64_ext8, i64, i, r = (uint64_t)(int64_t)(int8_t)x)                  \
    X(i64_ext16, i64, i, r = (uint64_t)(int64_t)(int16_t)x)                \
    X(i64_ext32, i64, i, r = (uint64_t)(int64_t)(int32_t)x)                \
    X(wrap, i32, i, r = x)                                                 \
    X(f32_abs, f32, f32, r = __builtin_fabsf(x))                           \
    X(f32_neg, f32, f32, r = -x)                                           \
    X(f32_ceil, f32, f32, r = wasm__ceil_f32(x))                           \
    X(f32_floor, f32, f32, r = wasm__floor_f32(x))                         \
    X(f32_trunc, f32, f32, r = wasm__trunc_f32(x))                         \
    X(f32_nearest, f32, f32, r = wasm__nearest_f32(x))                     \
    X(f32_sqrt, f32, f32, r = wasm__sqrt_f32(x))                           \
    X(f64_abs, f64, f64, r = __builtin_fabs(x))                            \
    X(f64_neg, f64, f64, r = -x)                                           \
    X(f64_ceil, f64, f64, r = wasm__ceil_f64(x))                           \
    X(f64_floor, f64, f64, r = wasm__floor_f64(x))                         \
    X(f64_trunc, f64, f64, r = wasm__trunc_f64(x))                         \
    X(f64_nearest, f64, f64, r = wasm__nearest_f64(x))                     \
    X(f64_sqrt, f64, f64, r = wasm__sqrt_f64(x))                           \
    X(i32_trunc_f32_s, f32, i, RV_TRUNC(wasm__trunc_i32_s, int32_t); r = (uint32_t)r)   \
    X(i32_trunc_f32_u, f32, i, RV_TRUNC(wasm__trunc_i32_u, uint32_t))      \
    X(i32_trunc_f64_s, f64, i, RV_TRUNC(wasm__trunc_i32_s, int32_t); r = (uint32_t)r)   \
    X(i32_trunc_f64_u, f64, i, RV_TRUNC(wasm__trunc_i32_u, uint32_t))      \
    X(i64_trunc_f32_s, f32, i, RV_TRUNC(wasm__trunc_i64_s, int64_t))       \
    X(i64_trunc_f32_u, f32, i, RV_TRUNC(wasm__trunc_i64_u, uint64_t))      \
    X(i64_trunc_f64_s, f64, i, RV_TRUNC(wasm__trunc_i64_s, int64_t))       \
    X(i64_trunc_f64_u, f64, i, RV_TRUNC(wasm__trunc_i64_u, uint64_t))      \
    X(i32_sat_f32_s, f32, i, r = (uint32_t)wasm__trunc_sat_i32_s((double)x)) \
    X(i32_sat_f32_u, f32, i, r = wasm__trunc_sat_i32_u((double)x))         \
    X(i32_sat_f64_s, f64, i, r = (uint32_t)wasm__trunc_sat_i32_s(x))       \
    X(i32_sat_f64_u, f64, i, r = wasm__trunc_sat_i32_u(x))                 \
    X(i64_sat_f32_s, f32, i, r = (uint64_t)wasm__trunc_sat_i64_s((double)x)) \
    X(i64_sat_f32_u, f32, i, r = wasm__trunc_sat_i64_u((double)x))         \
    X(i64_sat_f64_s, f64, i, r = (uint64_t)wasm__trunc_sat_i64_s(x))       \
    X(i64_sat_f64_u, f64, i, r = wasm__trunc_sat_i64_u(x))                 \
    X(f32_conv_i32_s, i32, f32, r = (float)(int32_t)x)                     \
    X(f32_conv_i32_u, i32, f32, r = (float)x)                              \
    X(f32_conv_i64_s, i64, f32, r = (float)(int64_t)x)                     \
    X(f32_conv_i64_u, i64, f32, r = (float)x)                              \
    X(f32_demote, f64, f32, r = rv_demote(x))                              \
    X(f64_conv_i32_s, i32, f64, r = (double)(int32_t)x)                    \
    X(f64_conv_i32_u, i32, f64, r = (double)x)                             \
    X(f64_conv_i64_s, i64, f64, r = (double)(int64_t)x)                    \
    X(f64_conv_i64_u, i64, f64, r = (double)x)                             \
    X(f64_promote, f32, f64, r = rv_promote(x))

/* Loads: name, bytes, result class, value at p. */
#define RV_LOADS(X)                                               \
    X(ld_u32, 4u, i, wasm__load_le32(p))                          \
    X(ld_u64, 8u, i, wasm__load_le64(p))                          \
    X(ld_f32, 4u, f32, rv_f32_of(wasm__load_le32(p)))             \
    X(ld_f64, 8u, f64, rv_f64_of(wasm__load_le64(p)))             \
    X(ld_i32_8s, 1u, i, (uint32_t)(int32_t)(int8_t)*p)            \
    X(ld_u8, 1u, i, *p)                                           \
    X(ld_i32_16s, 2u, i, (uint32_t)(int32_t)(int16_t)wasm__load_le16(p)) \
    X(ld_u16, 2u, i, wasm__load_le16(p))                          \
    X(ld_i64_8s, 1u, i, (uint64_t)(int64_t)(int8_t)*p)            \
    X(ld_i64_16s, 2u, i, (uint64_t)(int64_t)(int16_t)wasm__load_le16(p)) \
    X(ld_i64_32s, 4u, i, (uint64_t)(int64_t)(int32_t)wasm__load_le32(p))
#define RV_STORES(X)                           \
    X(st_8, 1u, *p = (uint8_t)v)               \
    X(st_16, 2u, wasm__store_le16(p, (uint16_t)v)) \
    X(st_32, 4u, wasm__store_le32(p, (uint32_t)v)) \
    X(st_64, 8u, wasm__store_le64(p, v))
#define RV_COPY_SIZES(X, ...) \
    X(8, __VA_ARGS__) X(16, __VA_ARGS__) X(24, __VA_ARGS__) X(32, __VA_ARGS__) X(40, __VA_ARGS__) \
    X(48, __VA_ARGS__) X(64, __VA_ARGS__)

#define RV_MISC_OPS(X)                                                                                     \
    X(unsupported) X(halt) X(unreachable) X(mov) X(mov2) X(const32) X(const64) X(br) X(brl) X(br_nz_s)     \
    X(br_nz_a) X(br_nz_sl) X(br_nz_al) X(br_z_s) X(br_z_a) X(br_z_sl) X(br_z_al) X(br_table_s)             \
    X(br_table_a) X(ret0) X(ret_s) X(ret_a) X(ret_f64) X(ret_f32) X(retn) X(call) X(call_ind) X(call_host) \
    X(ret_call) X(select_s) X(select_a) X(gget32) X(gget64) X(gset32_s) X(gset64_s) X(gset32_a)            \
    X(gset64_a) X(mem_size) X(mem_grow) X(cpy) X(fill)                                                 \
    X(madd32_ss) X(madd32_as) X(madd32_sa) X(madd64_ss) X(madd64_as) X(madd64_sa) X(maddd32_ss)            \
    X(maddd32_as) X(maddd32_sa) X(maddd64_ss) X(maddd64_as) X(maddd64_sa) X(gget32_add) X(gget64_add)      \
    X(b_tst_nz_s) X(b_tst_nz_a) X(b_tst_nz_sl) X(b_tst_nz_al) X(b_tst_z_s) X(b_tst_z_a) X(b_tst_z_sl)      \
    X(b_tst_z_al) X(add32_brl) X(add64_brl) X(mov_br) X(const_br)

#define RV_N_ICMP(n, e, X, p) RV_V6(X, p##n)
#define RV_N_IBIN(n, e, X, p) RV_V6(X, p##n)
#define RV_N_IBR(n, e, X, p) RV_VB(X, p##n)
#define RV_N_FBR(n, e, X, p) RV_VFB(X, p##n)
#define RV_N_FBIN(n, c, e) RV_V6(RV_NAME_X, n)
#define RV_N_UN(n, s, d, e) RV_V2(RV_NAME_X, n)
#define RV_N_LD(n, w, c, e) RV_VM(RV_NAME_X, n)
#define RV_N_ST(n, w, e) RV_VST(RV_NAME_X, n)
#define RV_N_LDX(n, w, c, e) RV_VX(RV_NAME_X, n)
#define RV_N_STX(n, w, e) RV_VSTX(RV_NAME_X, n)
#define RV_N_CPY(n, X, p) X(p##n)

/* Expands RV_NAME_X, which the includer defines, once for each op. */
#define RV_ALL_OPS                                         \
    RV_MISC_OPS(RV_NAME_X)                                 \
    RV_INT_CMPS(RV_N_ICMP, RV_NAME_X, i32_)                \
    RV_INT_CMPS(RV_N_ICMP, RV_NAME_X, i64_)                \
    RV_INT_BINS(RV_N_IBIN, RV_NAME_X, i32_)                \
    RV_INT_BINS(RV_N_IBIN, RV_NAME_X, i64_)                \
    RV_INT_CMPS(RV_N_IBR, RV_NAME_X, b_i32_)               \
    RV_INT_CMPS(RV_N_IBR, RV_NAME_X, b_i64_)               \
    RV_FLT_CMPS(RV_N_ICMP, RV_NAME_X, f32_)                \
    RV_FLT_CMPS(RV_N_ICMP, RV_NAME_X, f64_)                \
    RV_FLT_CMPS(RV_N_FBR, RV_NAME_X, b_f32_)               \
    RV_FLT_CMPS(RV_N_FBR, RV_NAME_X, b_f64_)               \
    RV_F32_BINS(RV_N_FBIN)                                 \
    RV_F64_BINS(RV_N_FBIN)                                 \
    RV_UNS(RV_N_UN)                                        \
    RV_LOADS(RV_N_LD)                                      \
    RV_STORES(RV_N_ST)                                     \
    RV_LOADS(RV_N_LDX)                                     \
    RV_STORES(RV_N_STX)                                    \
    RV_VM(RV_NAME_X, st_f32) RV_VM(RV_NAME_X, st_f64)      \
    RV_COPY_SIZES(RV_N_CPY, RV_NAME_X, cpy32_)             \
    RV_COPY_SIZES(RV_N_CPY, RV_NAME_X, cpy64_)             \
    RV_COPY_SIZES(RV_N_CPY, RV_NAME_X, zero32_)            \
    RV_COPY_SIZES(RV_N_CPY, RV_NAME_X, zero64_)

#endif
