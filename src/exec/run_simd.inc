/* Handlers of the SIMD instructions. */

#define WASM__LANES(i) ((const uint8_t*)&fp[i])
#define WASM__VEC_IMM() wasm__vec_load((const uint8_t*)&pc[2])

#define WASM__VEC_BIN_OP(name, n, subop, len, X, Y)       \
    WASM__OP(name) {                                      \
        const uint64_t w = pc[1];                         \
        const wasm__vec_t x = (X), y = (Y);               \
        const wasm__vec_t v = WASM__VEC2(n, subop, x, y); \
        WASM__VS(WASM__W0, v);                            \
        WASM__NEXT(len);                                  \
    }
#define WASM__VEC_BIN(n, subop)                                                                 \
    WASM__VEC_BIN_OP(n##_ss, n, subop, 2, WASM__VL(WASM__W1), WASM__VL(WASM__W2))               \
    WASM__VEC_BIN_OP(n##_sc, n, subop, 4, WASM__VL(WASM__W1), WASM__VEC_IMM())
WASM__OP_SIMD_BINS(WASM__VEC_BIN)
WASM__OP_SIMD_INTERLEAVES(WASM__VEC_BIN)
#undef WASM__VEC_BIN
#if WASM__VEC_ACC
#define WASM__VEC_BIN(n, subop)                                                                 \
    WASM__VEC_BIN_OP(n##_as, n, subop, 2, va, WASM__VL(WASM__W2))                               \
    WASM__VEC_BIN_OP(n##_sa, n, subop, 2, WASM__VL(WASM__W1), va)                               \
    WASM__VEC_BIN_OP(n##_ac, n, subop, 4, va, WASM__VEC_IMM())
WASM__OP_SIMD_BINS(WASM__VEC_BIN)
WASM__OP_SIMD_INTERLEAVES(WASM__VEC_BIN)
#undef WASM__VEC_BIN
#endif
#undef WASM__VEC_BIN_OP

#define WASM__VEC_UN_OP(name, n, subop, X)             \
    WASM__OP(name) {                                   \
        const uint64_t w = pc[1];                      \
        const wasm__vec_t x = (X);                     \
        const wasm__vec_t v = WASM__VEC1(n, subop, x); \
        WASM__VS(WASM__W0, v);                         \
        WASM__NEXT(2);                                 \
    }
#define WASM__VEC_UN(n, subop) WASM__VEC_UN_OP(n##_s, n, subop, WASM__VL(WASM__W1))
WASM__OP_SIMD_UNS(WASM__VEC_UN)
#undef WASM__VEC_UN
#if WASM__VEC_ACC
#define WASM__VEC_UN(n, subop) WASM__VEC_UN_OP(n##_a, n, subop, va)
WASM__OP_SIMD_UNS(WASM__VEC_UN)
#undef WASM__VEC_UN
#endif
#undef WASM__VEC_UN_OP

#define WASM__VEC_TERN(n, subop)                                                                          \
    WASM__OP(n) {                                                                                         \
        const uint64_t w = pc[1];                                                                         \
        const wasm__vec_t x = WASM__VL(WASM__W1), y = WASM__VL(WASM__W2), z = WASM__VL(WASM__W3);         \
        const wasm__vec_t v = WASM__VEC3(n, subop, x, y, z);                                              \
        WASM__VS(WASM__W0, v);                                                                            \
        WASM__NEXT(2);                                                                                    \
    }
WASM__OP_SIMD_TERNS(WASM__VEC_TERN)
#undef WASM__VEC_TERN

#define WASM__VEC_SHIFT_OP(name, n, subop, X, count)               \
    WASM__OP(name) {                                               \
        const uint64_t w = pc[1];                                  \
        const uint32_t bits = (count);                             \
        const wasm__vec_t x = (X);                                 \
        const wasm__vec_t v = WASM__VEC_SHIFT(n, subop, x, bits);  \
        WASM__VS(WASM__W0, v);                                     \
        WASM__NEXT(2);                                             \
    }
#define WASM__VEC_COUNT(subop) ((uint32_t)WASM__U(WASM__W2) & (WASM__VEC_SHIFT_BITS(subop) - 1u))
#define WASM__VEC_SHIFTS(n, subop)                                                      \
    WASM__VEC_SHIFT_OP(n##_ss, n, subop, WASM__VL(WASM__W1), WASM__VEC_COUNT(subop))    \
    WASM__VEC_SHIFT_OP(n##_si, n, subop, WASM__VL(WASM__W1), WASM__WU)
WASM__OP_SIMD_SHIFTS(WASM__VEC_SHIFTS)
#undef WASM__VEC_SHIFTS
#if WASM__VEC_ACC
#define WASM__VEC_SHIFTS(n, subop)                                        \
    WASM__VEC_SHIFT_OP(n##_as, n, subop, va, WASM__VEC_COUNT(subop))      \
    WASM__VEC_SHIFT_OP(n##_ai, n, subop, va, WASM__WU)
WASM__OP_SIMD_SHIFTS(WASM__VEC_SHIFTS)
#undef WASM__VEC_SHIFTS
#endif
#undef WASM__VEC_COUNT
#undef WASM__VEC_SHIFT_OP

#define WASM__VEC_FIND_OP(name, n, subop, X)               \
    WASM__OP(name) {                                       \
        const uint64_t w = pc[1];                          \
        const wasm__vec_t x = (X);                         \
        const uint32_t r = WASM__VEC_TEST(n, subop, x);    \
        WASM__SET_i(WASM__W0, r);                          \
        WASM__NEXT(2);                                     \
    }
#define WASM__VEC_FIND(n, subop) WASM__VEC_FIND_OP(n##_s, n, subop, WASM__VL(WASM__W1))
WASM__OP_SIMD_TESTS(WASM__VEC_FIND)
#undef WASM__VEC_FIND
#if WASM__VEC_ACC
#define WASM__VEC_FIND(n, subop) WASM__VEC_FIND_OP(n##_a, n, subop, va)
WASM__OP_SIMD_TESTS(WASM__VEC_FIND)
#undef WASM__VEC_FIND
#endif
#undef WASM__VEC_FIND_OP

WASM__OP(const_v) {
    const uint64_t w = pc[1];
    WASM__VS(WASM__W0, WASM__VEC_IMM());
    WASM__NEXT(4);
}
#define WASM__SHUFFLE_OP(name, X, Y)                                            \
    WASM__OP(name) {                                                            \
        const uint64_t w = pc[1];                                               \
        const wasm__vec_t x = (X), y = (Y);                                     \
        const wasm__vec_t v = wasm__vec_shuffle(x, y, (const uint8_t*)&pc[2]);  \
        WASM__VS(WASM__W0, v);                                                  \
        WASM__NEXT(4);                                                          \
    }
WASM__SHUFFLE_OP(shuffle_ss, WASM__VL(WASM__W1), WASM__VL(WASM__W2))
#if WASM__VEC_ACC
WASM__SHUFFLE_OP(shuffle_as, va, WASM__VL(WASM__W2))
WASM__SHUFFLE_OP(shuffle_sa, WASM__VL(WASM__W1), va)
#endif
#undef WASM__SHUFFLE_OP

#if WASM__VEC_SLOW_SHUFFLE
WASM__OP(shuffle32) {
    const uint64_t w = pc[1];
    const uint8_t* const p = WASM__LANES(0);
    const wasm__vec_t v = _mm_set_epi32((int)wasm__v128_bits32(p + (pc[3] >> 32) * 4u),
                                        (int)wasm__v128_bits32(p + (uint32_t)pc[3] * 4u),
                                        (int)wasm__v128_bits32(p + (pc[2] >> 32) * 4u),
                                        (int)wasm__v128_bits32(p + (uint32_t)pc[2] * 4u));
    WASM__VS(WASM__W0, v);
    WASM__NEXT(4);
}
#endif

#define WASM__SPLAT_OP(name, make, V)    \
    WASM__OP(name) {                     \
        const uint64_t w = pc[1];        \
        const wasm__vec_t v = make(V);   \
        WASM__VS(WASM__W0, v);           \
        WASM__NEXT(2);                   \
    }
WASM__SPLAT_OP(splat8_s, WASM__VEC_SPLAT8, WASM__U(WASM__W1))
WASM__SPLAT_OP(splat8_a, WASM__VEC_SPLAT8, a)
WASM__SPLAT_OP(splat16_s, WASM__VEC_SPLAT16, WASM__U(WASM__W1))
WASM__SPLAT_OP(splat16_a, WASM__VEC_SPLAT16, a)
WASM__SPLAT_OP(splat32_s, WASM__VEC_SPLAT32, WASM__U(WASM__W1))
WASM__SPLAT_OP(splat32_a, WASM__VEC_SPLAT32, a)
WASM__SPLAT_OP(splat64_s, WASM__VEC_SPLAT64, WASM__U(WASM__W1))
WASM__SPLAT_OP(splat64_a, WASM__VEC_SPLAT64, a)
#if defined(WASM__SIMD_NATIVE)
WASM__SPLAT_OP(splat_f32_a, WASM__VEC_SPLAT_F32, sa)
WASM__SPLAT_OP(splat_f64_a, WASM__VEC_SPLAT_F64, fa)
#else
WASM__SPLAT_OP(splat_f32_a, WASM__VEC_SPLAT32, WASM__U(WASM__W1))
WASM__SPLAT_OP(splat_f64_a, WASM__VEC_SPLAT64, WASM__U(WASM__W1))
#endif
#undef WASM__SPLAT_OP

#define WASM__LANE_OP(name, c, get)                                   \
    WASM__OP(name) {                                                  \
        const uint64_t w = pc[1];                                     \
        const uint8_t* const p = WASM__LANES(WASM__W1) + WASM__WU;    \
        WASM__SET_##c(WASM__W0, get);                                 \
        WASM__NEXT(2);                                                \
    }
WASM__LANE_OP(lane_s8, i, (uint32_t)(int32_t)(int8_t)*p)
WASM__LANE_OP(lane_u8, i, *p)
WASM__LANE_OP(lane_s16, i, (uint32_t)(int32_t)(int16_t)wasm__v128_bits16(p))
WASM__LANE_OP(lane_u16, i, wasm__v128_bits16(p))
WASM__LANE_OP(lane_u32, i, wasm__v128_bits32(p))
WASM__LANE_OP(lane_u64, i, wasm__v128_bits64(p))
WASM__LANE_OP(lane_f32, b32, wasm__v128_bits32(p))
WASM__LANE_OP(lane_f64, b64, wasm__v128_bits64(p))
#undef WASM__LANE_OP

#define WASM__SET_LANE_OP(name, size_log2, make, V)                                    \
    WASM__OP(name) {                                                                   \
        const uint64_t w = pc[1];                                                      \
        const wasm__vec_t x = WASM__VL(WASM__W1), y = make(V);                         \
        const wasm__vec_t v = wasm__vec_blend_lane(x, y, size_log2, WASM__W3);         \
        WASM__VS(WASM__W0, v);                                                         \
        WASM__NEXT(2);                                                                 \
    }
WASM__SET_LANE_OP(set_lane8, 0u, WASM__VEC_SPLAT8, WASM__U(WASM__W2))
WASM__SET_LANE_OP(set_lane16, 1u, WASM__VEC_SPLAT16, WASM__U(WASM__W2))
WASM__SET_LANE_OP(set_lane32, 2u, WASM__VEC_SPLAT32, WASM__U(WASM__W2))
WASM__SET_LANE_OP(set_lane64, 3u, WASM__VEC_SPLAT64, WASM__U(WASM__W2))
#if defined(WASM__SIMD_NATIVE)
WASM__SET_LANE_OP(set_lane_f32_a, 2u, WASM__VEC_SPLAT_F32, sa)
WASM__SET_LANE_OP(set_lane_f64_a, 3u, WASM__VEC_SPLAT_F64, fa)
#else
WASM__SET_LANE_OP(set_lane_f32_a, 2u, WASM__VEC_SPLAT32, WASM__U(WASM__W2))
WASM__SET_LANE_OP(set_lane_f64_a, 3u, WASM__VEC_SPLAT64, WASM__U(WASM__W2))
#endif
#undef WASM__SET_LANE_OP

#define WASM__VLOAD_OP(name, b, mode, len, n, r) \
    WASM__OP(name) {                             \
        const uint64_t w = pc[1];                \
        const uint8_t* p;                        \
        WASM__EA_##mode(b, n);                   \
        {                                        \
            const wasm__vec_t v = r;             \
            WASM__VS(WASM__W0, v);               \
        }                                        \
        WASM__NEXT(len);                         \
    }
#define WASM__VLOAD(n, subop, bytes)                                                                       \
    WASM__VLOAD_OP(n##_m32_s, WASM__U(WASM__W1), m32, 2, bytes, WASM__VEC_LOAD(n, subop, p))               \
    WASM__VLOAD_OP(n##_m32_a, a, m32, 2, bytes, WASM__VEC_LOAD(n, subop, p))                               \
    WASM__VLOAD_OP(n##_m64_s, WASM__U(WASM__W1), m64, 2, bytes, WASM__VEC_LOAD(n, subop, p))               \
    WASM__VLOAD_OP(n##_m64_a, a, m64, 2, bytes, WASM__VEC_LOAD(n, subop, p))                               \
    WASM__VLOAD_OP(n##_p, 0, p, 2, bytes, WASM__VEC_LOAD(n, subop, p))
WASM__OP_SIMD_LOADS(WASM__VLOAD)
#undef WASM__VLOAD
WASM__VLOAD_OP(v128_load_m32_s, WASM__U(WASM__W1), m32, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m32_a, a, m32, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m64_s, WASM__U(WASM__W1), m64, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m64_a, a, m64, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m32c_s, WASM__U(WASM__W1), m32c, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m32c_a, a, m32c, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m64c_s, WASM__U(WASM__W1), m64c, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m64c_a, a, m64c, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m32o_s, WASM__U(WASM__W1), m32o, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m32o_a, a, m32o, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m64o_s, WASM__U(WASM__W1), m64o, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m64o_a, a, m64o, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_m64g_s, WASM__U(WASM__W1), m64g, 3, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_k, 0, k, 2, 16u, wasm__vec_load(p))
WASM__VLOAD_OP(v128_load_p, 0, p, 2, 16u, wasm__vec_load(p))
#undef WASM__VLOAD_OP

#define WASM__VLOADX_OP(name, B, I, mode)              \
    WASM__OP(name) {                                   \
        const uint64_t w = pc[1];                      \
        const uint8_t* p;                              \
        WASM__EA_##mode(B, I, WASM__W3, 16u);          \
        WASM__VS(WASM__W0, wasm__vec_load(p));         \
        WASM__NEXT(3);                                 \
    }
WASM__VLOADX_OP(v128_load_x32_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), x32)
WASM__VLOADX_OP(v128_load_x32_as, a, WASM__U(WASM__W2), x32)
WASM__VLOADX_OP(v128_load_x32_sa, WASM__U(WASM__W1), a, x32)
WASM__VLOADX_OP(v128_load_x64_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), x64)
WASM__VLOADX_OP(v128_load_x64_as, a, WASM__U(WASM__W2), x64)
WASM__VLOADX_OP(v128_load_x64_sa, WASM__U(WASM__W1), a, x64)
#undef WASM__VLOADX_OP

#define WASM__VSTORE_OP(name, b, mode, len, V)         \
    WASM__OP(name) {                                   \
        const uint64_t w = pc[1];                      \
        uint8_t* p;                                    \
        (void)w;                                       \
        WASM__EA_##mode(b, 16u);                       \
        wasm__vec_store(p, V);                         \
        WASM__NEXT(len);                               \
    }
#define WASM__VSTOREX_OP(name, B, I, mode, V)          \
    WASM__OP(name) {                                   \
        const uint64_t w = pc[1];                      \
        uint8_t* p;                                    \
        WASM__EA_##mode(B, I, WASM__W3, 16u);          \
        wasm__vec_store(p, V);                         \
        WASM__NEXT(3);                                 \
    }
/* V is the value of the ops with one address slot, and VX of those with two. */
#define WASM__VSTORES(name, V, VX)                                                       \
    WASM__VSTORE_OP(name##_m32_s, WASM__U(WASM__W0), m32, 2, V)                          \
    WASM__VSTORE_OP(name##_m32_a, a, m32, 2, V)                                          \
    WASM__VSTORE_OP(name##_m64_s, WASM__U(WASM__W0), m64, 2, V)                          \
    WASM__VSTORE_OP(name##_m64_a, a, m64, 2, V)                                          \
    WASM__VSTORE_OP(name##_m32c_s, WASM__U(WASM__W0), m32c, 2, V)                        \
    WASM__VSTORE_OP(name##_m32c_a, a, m32c, 2, V)                                        \
    WASM__VSTORE_OP(name##_m64c_s, WASM__U(WASM__W0), m64c, 2, V)                        \
    WASM__VSTORE_OP(name##_m64c_a, a, m64c, 2, V)                                        \
    WASM__VSTORE_OP(name##_m32o_s, WASM__U(WASM__W0), m32o, 2, V)                        \
    WASM__VSTORE_OP(name##_m32o_a, a, m32o, 2, V)                                        \
    WASM__VSTORE_OP(name##_m64o_s, WASM__U(WASM__W0), m64o, 2, V)                        \
    WASM__VSTORE_OP(name##_m64o_a, a, m64o, 2, V)                                        \
    WASM__VSTORE_OP(name##_m64g_s, WASM__U(WASM__W0), m64g, 3, V)                        \
    WASM__VSTORE_OP(name##_k, 0, k, 2, V)                                                \
    WASM__VSTORE_OP(name##_p, 0, p, 2, V)                                                \
    WASM__VSTOREX_OP(name##_x32_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), x32, VX)       \
    WASM__VSTOREX_OP(name##_x32_as, a, WASM__U(WASM__W2), x32, VX)                       \
    WASM__VSTOREX_OP(name##_x32_sa, WASM__U(WASM__W1), a, x32, VX)                       \
    WASM__VSTOREX_OP(name##_x64_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), x64, VX)       \
    WASM__VSTOREX_OP(name##_x64_as, a, WASM__U(WASM__W2), x64, VX)                       \
    WASM__VSTOREX_OP(name##_x64_sa, WASM__U(WASM__W1), a, x64, VX)
WASM__VSTORES(v128_store, WASM__VL(WASM__W1), WASM__VL(WASM__W0))
#if WASM__VEC_ACC
WASM__VSTORES(v128_store_a, va, va)
#endif
#undef WASM__VSTORES
#undef WASM__VSTOREX_OP
#undef WASM__VSTORE_OP

#define WASM__LOAD_LANE_OP(name, b, mode, size_log2, make, bits)                                                \
    WASM__OP(name) {                                                                                            \
        const uint64_t w = pc[1];                                                                               \
        const uint8_t* p;                                                                                       \
        WASM__EA_##mode(b, 1u << (size_log2));                                                                  \
        {                                                                                                       \
            const wasm__vec_t x = WASM__VL((uint16_t)pc[2]), y = make(bits);                                    \
            const wasm__vec_t v = wasm__vec_blend_lane(x, y, size_log2, (uint16_t)(pc[2] >> 16));               \
            WASM__VS(WASM__W0, v);                                                                              \
        }                                                                                                       \
        WASM__NEXT(3);                                                                                          \
    }
#define WASM__STORE_LANE_OP(name, b, mode, size_log2)                                                           \
    WASM__OP(name) {                                                                                            \
        const uint64_t w = pc[1];                                                                               \
        uint8_t* p;                                                                                             \
        WASM__EA_##mode(b, 1u << (size_log2));                                                                  \
        memcpy(p, WASM__LANES(WASM__W1) + pc[2], (size_t)1 << (size_log2));                                     \
        WASM__NEXT(3);                                                                                          \
    }
#define WASM__LANE_ACCESSES(bits, size_log2, value)                                                             \
    WASM__LOAD_LANE_OP(load_lane##bits##_m32, WASM__U(WASM__W1), m32, size_log2, WASM__VEC_SPLAT##bits, value)  \
    WASM__LOAD_LANE_OP(load_lane##bits##_m64, WASM__U(WASM__W1), m64, size_log2, WASM__VEC_SPLAT##bits, value)  \
    WASM__LOAD_LANE_OP(load_lane##bits##_p, 0, p, size_log2, WASM__VEC_SPLAT##bits, value)                      \
    WASM__STORE_LANE_OP(store_lane##bits##_m32, WASM__U(WASM__W0), m32, size_log2)                              \
    WASM__STORE_LANE_OP(store_lane##bits##_m64, WASM__U(WASM__W0), m64, size_log2)                              \
    WASM__STORE_LANE_OP(store_lane##bits##_p, 0, p, size_log2)
WASM__LANE_ACCESSES(8, 0, *p)
WASM__LANE_ACCESSES(16, 1, wasm__v128_bits16(p))
WASM__LANE_ACCESSES(32, 2, wasm__v128_bits32(p))
WASM__LANE_ACCESSES(64, 3, wasm__v128_bits64(p))
#undef WASM__LANE_ACCESSES
#undef WASM__STORE_LANE_OP
#undef WASM__LOAD_LANE_OP
#undef WASM__VEC_IMM
#undef WASM__LANES
#undef WASM__EA_m32
#undef WASM__EA_m64
#undef WASM__EA_m32c
#undef WASM__EA_m64c
#undef WASM__EA_m32o
#undef WASM__EA_m64o
#undef WASM__EA_m64g
#undef WASM__EA_k
#undef WASM__EA_p
#undef WASM__EA_x32
#undef WASM__EA_x64
