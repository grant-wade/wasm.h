/* Handlers of accesses to memory 0. */

/* Set p to the address of the n bytes an access touches, whose base operand is b. A computed address that is
 * out of bounds goes to WASM__OUT_OF_BOUNDS with the op's operands intact. */
#define WASM__EA_m32(b, n) \
    uint64_t ea = (uint64_t)(uint32_t)(b) + WASM__WU; \
    if (WASM__UNLIKELY(ea + (n) > msize)) WASM__OUT_OF_BOUNDS(); \
    p = mem + ea
#define WASM__EA_m64(b, n) \
    uint64_t ea = (b); \
    if (WASM__UNLIKELY(ea > msize - ((uint64_t)WASM__WU + (n)))) WASM__OUT_OF_BOUNDS(); \
    p = mem + ea + WASM__WU
#define WASM__EA_m32c(b, n) \
    uint64_t ea = (uint32_t)((uint32_t)(b) + WASM__WU); \
    if (WASM__UNLIKELY(ea + (n) > msize)) WASM__OUT_OF_BOUNDS(); \
    p = mem + ea
#define WASM__EA_m64c(b, n) \
    uint64_t ea = (b) + (uint64_t)WASM__WI; \
    if (WASM__UNLIKELY(ea > msize - (n))) WASM__OUT_OF_BOUNDS(); \
    p = mem + ea
#define WASM__EA_m32o(b, n) \
    uint64_t ea = (uint64_t)(uint32_t)((uint32_t)(b) + (uint32_t)(int16_t)WASM__W2) + WASM__W3; \
    if (WASM__UNLIKELY(ea + (n) > msize)) WASM__OUT_OF_BOUNDS(); \
    p = mem + ea
#define WASM__EA_m64o(b, n) \
    uint64_t ea = (b) + (uint64_t)(int64_t)(int16_t)WASM__W2; \
    if (WASM__UNLIKELY(ea > msize - ((uint64_t)WASM__W3 + (n)))) WASM__OUT_OF_BOUNDS(); \
    p = mem + ea + WASM__W3
#define WASM__EA_m64g(b, n) \
    uint64_t ea = (b); \
    uint64_t end = pc[2] + (n); \
    if (WASM__UNLIKELY(end < (n) || end > msize || ea > msize - end)) WASM__OUT_OF_BOUNDS(); \
    p = mem + ea + pc[2]
#define WASM__EA_k(b, n) p = mem + WASM__WU
#define WASM__EA_x32(B, I, S, n) \
    uint64_t disp = pc[2]; \
    uint64_t ea = (uint32_t)((uint32_t)(B) + (uint32_t)(I) * (uint32_t)(S) + (uint32_t)disp); \
    ea += disp >> 32; \
    if (WASM__UNLIKELY(ea + (n) > msize)) WASM__OUT_OF_BOUNDS(); \
    p = mem + ea
#define WASM__EA_x64(B, I, S, n) \
    uint64_t disp = pc[2]; \
    uint64_t ea = (B) + (I) * (uint64_t)(S) + (uint64_t)(int64_t)(int32_t)(uint32_t)disp; \
    disp >>= 32; \
    if (WASM__UNLIKELY(ea > msize - (disp + (n)))) WASM__OUT_OF_BOUNDS(); \
    p = mem + ea + disp

#define WASM__LOAD_OP(name, b, mode, len, n, c, v) \
    WASM__OP(name) {                               \
        const uint64_t w = pc[1];                  \
        const uint8_t* p;                          \
        WASM__EA_##mode(b, n);                     \
        WASM__SET_##c(WASM__W0, v);                \
        WASM__NEXT(len);                           \
    }
/* The two ops of a mode whose bases are in a slot and in the accumulator. */
#define WASM__LOAD_PAIR(name, mode, n, c, v)                             \
    WASM__SAME_OP(name##_a)                                              \
    WASM__LOAD_OP(name##_s, WASM__U(WASM__W1), mode, 2, n, c, v)         \
    WASM__OWN_CODE(WASM__LOAD_OP(name##_a, a, mode, 2, n, c, v))
#define WASM__LOAD(name, n, c, v)                                        \
    WASM__LOAD_OP(name##_m32_s, WASM__U(WASM__W1), m32, 2, n, c, v)      \
    WASM__LOAD_OP(name##_m32_a, a, m32, 2, n, c, v)                      \
    WASM__LOAD_OP(name##_m64_s, WASM__U(WASM__W1), m64, 2, n, c, v)      \
    WASM__LOAD_OP(name##_m64_a, a, m64, 2, n, c, v)                      \
    WASM__LOAD_PAIR(name##_m32c, m32c, n, c, v)                          \
    WASM__LOAD_PAIR(name##_m64c, m64c, n, c, v)                          \
    WASM__LOAD_PAIR(name##_m32o, m32o, n, c, v)                          \
    WASM__LOAD_PAIR(name##_m64o, m64o, n, c, v)                          \
    WASM__LOAD_OP(name##_m64g_s, WASM__U(WASM__W1), m64g, 3, n, c, v)    \
    WASM__LOAD_OP(name##_k, 0, k, 2, n, c, v)
WASM__OP_LOADS(WASM__LOAD)
#undef WASM__LOAD
#undef WASM__LOAD_PAIR
#undef WASM__LOAD_OP

#define WASM__LOADX_OP(name, B, I, mode, n, c, v) \
    WASM__OP(name) {                              \
        const uint64_t w = pc[1];                 \
        const uint8_t* p;                         \
        WASM__EA_##mode(B, I, WASM__W3, n);       \
        WASM__SET_##c(WASM__W0, v);               \
        WASM__NEXT(3);                            \
    }
#define WASM__LOADX(name, n, c, v)                                                              \
    WASM__LOADX_OP(name##_x32_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), x32, n, c, v)           \
    WASM__LOADX_OP(name##_x32_as, a, WASM__U(WASM__W2), x32, n, c, v)                           \
    WASM__LOADX_OP(name##_x32_sa, WASM__U(WASM__W1), a, x32, n, c, v)                           \
    WASM__LOADX_OP(name##_x64_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), x64, n, c, v)           \
    WASM__LOADX_OP(name##_x64_as, a, WASM__U(WASM__W2), x64, n, c, v)                           \
    WASM__LOADX_OP(name##_x64_sa, WASM__U(WASM__W1), a, x64, n, c, v)
WASM__OP_LOADS(WASM__LOADX)
#undef WASM__LOADX
#undef WASM__LOADX_OP

#define WASM__TESTED_u8 uint32_t
#define WASM__TESTED_u32 uint32_t
#define WASM__TESTED_u64 uint64_t
#define WASM__LOAD_TEST(name, kind, mode, n, v, e)                        \
    WASM__OP(name) {                                                      \
        typedef WASM__TESTED_##kind ut;                                   \
        const uint64_t w = pc[1];                                         \
        const uint8_t* p;                                                 \
        ut x, y;                                                          \
        WASM__EA_##mode(WASM__U(WASM__W0), 0u, 0u, n);                    \
        x = (ut)(v);                                                      \
        y = (ut)(int16_t)WASM__W1;                                        \
        if (e) WASM__JUMP(0);                                             \
        WASM__NEXT(3);                                                    \
    }
#define WASM__LOAD_TESTS(n, e, kind, b, v)                                \
    WASM__LOAD_TEST(b_ld_##kind##_##n##_32, kind, x32, b, v, e)           \
    WASM__LOAD_TEST(b_ld_##kind##_##n##_64, kind, x64, b, v, e)
WASM__OP_LOAD_TESTS(WASM__LOAD_TESTS)
#undef WASM__LOAD_TESTS
#undef WASM__LOAD_TEST
#undef WASM__TESTED_u8
#undef WASM__TESTED_u32
#undef WASM__TESTED_u64

/* W0 = the integer of an address's width at W1 + the signed lower half of the next word, wrapping, + its upper half,
 * + W2 * W3 + the last word. */
#define WASM__LOAD_MADD(name, T, mode, n, v)                              \
    WASM__OP(name) {                                                      \
        const uint64_t w = pc[1];                                         \
        const uint8_t* p;                                                 \
        WASM__EA_##mode(WASM__U(WASM__W1), 0u, 0u, n);                    \
        WASM__U(WASM__W0) = a = (T)((T)(v) + (T)WASM__U(WASM__W2) * (T)WASM__W3 + (T)pc[3]); \
        WASM__NEXT(4);                                                    \
    }
WASM__LOAD_MADD(ld_madd32, uint32_t, x32, 4u, wasm__load_le32(p))
WASM__LOAD_MADD(ld_madd64, uint64_t, x64, 8u, wasm__load_le64(p))
#undef WASM__LOAD_MADD

#define WASM__POINTER_LOAD(name, n, v, T, mode, width, get)                          \
    WASM__OP(name) {                                                                 \
        const uint64_t w = pc[1];                                                    \
        const uint8_t* p;                                                            \
        T base;                                                                      \
        uint64_t at;                                                                 \
        {                                                                            \
            WASM__EA_##mode(WASM__U(WASM__W1), 0u, 0u, width);                       \
        }                                                                            \
        base = (T)get(p);                                                            \
        at = (T)(base + (T)WASM__U(WASM__W2) * (T)WASM__W3 + (T)(uint64_t)(int64_t)(int32_t)(uint32_t)pc[3]); \
        if (WASM__UNLIKELY(at > msize - ((pc[3] >> 32) + (n)))) WASM__OUT_OF_BOUNDS_NEXT(); \
        p = mem + at + (pc[3] >> 32);                                                \
        WASM__SET_i(WASM__W0, v);                                                    \
        WASM__NEXT(4);                                                               \
    }
#define WASM__POINTER_LOADS(name, n, v)                                              \
    WASM__POINTER_LOAD(name##_32, n, v, uint32_t, x32, 4u, wasm__load_le32)          \
    WASM__POINTER_LOAD(name##_64, n, v, uint64_t, x64, 8u, wasm__load_le64)
WASM__OP_POINTER_LOADS(WASM__POINTER_LOADS)
#undef WASM__POINTER_LOADS
#undef WASM__POINTER_LOAD

#define WASM__STORE_OP(name, b, mode, len, n, V, stmt) \
    WASM__OP(name) {                                   \
        const uint64_t w = pc[1];                      \
        uint8_t* p;                                    \
        const uint64_t v = (V);                        \
        WASM__EA_##mode(b, n);                         \
        stmt;                                          \
        WASM__NEXT(len);                               \
    }
#define WASM__IMM16(field) ((uint64_t)(int64_t)(int16_t)(field))
#define WASM__STORE3(name, b, mode, len, n, stmt)                              \
    WASM__SAME_OP(name##_a)                                                    \
    WASM__STORE_OP(name##_s, b, mode, len, n, WASM__U(WASM__W1), stmt)         \
    WASM__OWN_CODE(WASM__STORE_OP(name##_a, b, mode, len, n, a, stmt))         \
    WASM__STORE_OP(name##_i, b, mode, len, n, WASM__IMM16(WASM__W1), stmt)
/* The six ops of a mode whose bases are in a slot and in the accumulator. */
#define WASM__STORE_PAIR(name, mode, n, stmt)                                                  \
    WASM__SAME_OP(name##_a_a)                                                                  \
    WASM__SAME_OP(name##_a_s)                                                                  \
    WASM__SAME_OP(name##_s_a)                                                                  \
    WASM__STORE_OP(name##_s_s, WASM__U(WASM__W0), mode, 2, n, WASM__U(WASM__W1), stmt)         \
    WASM__SAME_OP(name##_a_i)                                                                  \
    WASM__STORE_OP(name##_s_i, WASM__U(WASM__W0), mode, 2, n, WASM__IMM16(WASM__W1), stmt)     \
    WASM__OWN_CODE(WASM__STORE_OP(name##_s_a, WASM__U(WASM__W0), mode, 2, n, a, stmt)          \
                   WASM__STORE_OP(name##_a_s, a, mode, 2, n, WASM__U(WASM__W1), stmt)          \
                   WASM__STORE_OP(name##_a_a, a, mode, 2, n, a, stmt)                          \
                   WASM__STORE_OP(name##_a_i, a, mode, 2, n, WASM__IMM16(WASM__W1), stmt))
#define WASM__STORE(name, n, stmt)                                       \
    WASM__STORE3(name##_m32_s, WASM__U(WASM__W0), m32, 2, n, stmt)       \
    WASM__STORE3(name##_m32_a, a, m32, 2, n, stmt)                       \
    WASM__STORE3(name##_m64_s, WASM__U(WASM__W0), m64, 2, n, stmt)       \
    WASM__STORE3(name##_m64_a, a, m64, 2, n, stmt)                       \
    WASM__STORE_PAIR(name##_m32c, m32c, n, stmt)                         \
    WASM__STORE_PAIR(name##_m64c, m64c, n, stmt)                         \
    WASM__STORE_PAIR(name##_m32o, m32o, n, stmt)                         \
    WASM__STORE_PAIR(name##_m64o, m64o, n, stmt)                         \
    WASM__STORE3(name##_m64g_s, WASM__U(WASM__W0), m64g, 3, n, stmt)     \
    WASM__STORE3(name##_k, 0, k, 2, n, stmt)
WASM__OP_STORES(WASM__STORE)
#undef WASM__STORE
#undef WASM__STORE_PAIR
#undef WASM__STORE3
#undef WASM__STORE_OP

/* Stores of the f32 or f64 accumulator. */
#define WASM__STOREF_OP(name, b, mode, len, n, T, acc, put) \
    WASM__OP(name) {                                        \
        const uint64_t w = pc[1];                           \
        uint8_t* p;                                         \
        T bits;                                             \
        WASM__EA_##mode(b, n);                              \
        memcpy(&bits, &acc, sizeof(bits));                  \
        put(p, bits);                                       \
        WASM__NEXT(len);                                    \
    }
#define WASM__STOREF(name, n, T, acc, put)                                        \
    WASM__STOREF_OP(name##_m32_s, WASM__U(WASM__W0), m32, 2, n, T, acc, put)      \
    WASM__STOREF_OP(name##_m32_a, a, m32, 2, n, T, acc, put)                      \
    WASM__STOREF_OP(name##_m64_s, WASM__U(WASM__W0), m64, 2, n, T, acc, put)      \
    WASM__STOREF_OP(name##_m64_a, a, m64, 2, n, T, acc, put)                      \
    WASM__STOREF_OP(name##_m32c_s, WASM__U(WASM__W0), m32c, 2, n, T, acc, put)    \
    WASM__STOREF_OP(name##_m32c_a, a, m32c, 2, n, T, acc, put)                    \
    WASM__STOREF_OP(name##_m64c_s, WASM__U(WASM__W0), m64c, 2, n, T, acc, put)    \
    WASM__STOREF_OP(name##_m64c_a, a, m64c, 2, n, T, acc, put)                    \
    WASM__STOREF_OP(name##_m32o_s, WASM__U(WASM__W0), m32o, 2, n, T, acc, put)    \
    WASM__STOREF_OP(name##_m32o_a, a, m32o, 2, n, T, acc, put)                    \
    WASM__STOREF_OP(name##_m64o_s, WASM__U(WASM__W0), m64o, 2, n, T, acc, put)    \
    WASM__STOREF_OP(name##_m64o_a, a, m64o, 2, n, T, acc, put)                    \
    WASM__STOREF_OP(name##_m64g_s, WASM__U(WASM__W0), m64g, 3, n, T, acc, put)    \
    WASM__STOREF_OP(name##_k, 0, k, 2, n, T, acc, put)
WASM__STOREF(st_f32, 4u, uint32_t, sa, wasm__store_le32)
WASM__STOREF(st_f64, 8u, uint64_t, fa, wasm__store_le64)
#undef WASM__STOREF
#undef WASM__STOREF_OP

#define WASM__STOREX_OP(name, B, I, mode, n, V, stmt) \
    WASM__OP(name) {                                  \
        const uint64_t w = pc[1];                     \
        uint8_t* p;                                   \
        const uint64_t v = (V);                       \
        WASM__EA_##mode(B, I, WASM__W3, n);           \
        stmt;                                         \
        WASM__NEXT(3);                                \
    }
#define WASM__STOREX3(name, B, I, mode, n, stmt)                             \
    WASM__SAME_OP(name##_a)                                                  \
    WASM__STOREX_OP(name##_s, B, I, mode, n, WASM__U(WASM__W0), stmt)        \
    WASM__OWN_CODE(WASM__STOREX_OP(name##_a, B, I, mode, n, a, stmt))        \
    WASM__STOREX_OP(name##_i, B, I, mode, n, WASM__IMM16(WASM__W0), stmt)
#define WASM__STOREX(name, n, stmt)                                                     \
    WASM__STOREX3(name##_x32_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), x32, n, stmt)    \
    WASM__STOREX3(name##_x32_as, a, WASM__U(WASM__W2), x32, n, stmt)                    \
    WASM__STOREX3(name##_x32_sa, WASM__U(WASM__W1), a, x32, n, stmt)                    \
    WASM__STOREX3(name##_x64_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), x64, n, stmt)    \
    WASM__STOREX3(name##_x64_as, a, WASM__U(WASM__W2), x64, n, stmt)                    \
    WASM__STOREX3(name##_x64_sa, WASM__U(WASM__W1), a, x64, n, stmt)
WASM__OP_STORES(WASM__STOREX)
#undef WASM__STOREX
#undef WASM__STOREX3
#undef WASM__STOREX_OP
#undef WASM__IMM16

WASM__OP(mem_size) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = wasm__memory_pages(rt->memory0);
    fa = 0;
    sa = 0;
    WASM__CLEAR_VEC();
    WASM__NEXT(2);
}
WASM__C_OP(mem_grow, wasm__run_grow, 2)
WASM__C_OP(copy, wasm__run_copy, 2)
WASM__C_OP(fill, wasm__run_fill, 2)

#define WASM__SIGNED_FIELD(T, field) ((T)(uint64_t)(int64_t)(int16_t)(field))
/* Copies and zero fills of n bytes, at most the memory's minimum size. */
#define WASM__COPY_N(n, name, T)                                                       \
    WASM__OP(name##n) {                                                                \
        const uint64_t w = pc[1];                                                      \
        const uint64_t dst = (T)((T)WASM__U(WASM__W0) + WASM__SIGNED_FIELD(T, WASM__W2)); \
        const uint64_t src = (T)((T)WASM__U(WASM__W1) + WASM__SIGNED_FIELD(T, WASM__W3)); \
        uint8_t bytes[n];                                                              \
        if (WASM__UNLIKELY(dst > msize - n || src > msize - n)) WASM__OUT_OF_BOUNDS(); \
        memcpy(bytes, mem + src, n);                                                   \
        memcpy(mem + dst, bytes, n);                                                   \
        WASM__NEXT(2);                                                                 \
    }
#define WASM__ZERO_N(n, name, T)                                    \
    WASM__OP(name##n) {                                             \
        const uint64_t w = pc[1];                                   \
        const uint64_t dst = (T)((T)WASM__U(WASM__W0) + (T)(uint64_t)WASM__WI); \
        if (WASM__UNLIKELY(dst > msize - n)) WASM__OUT_OF_BOUNDS(); \
        memset(mem + dst, 0, n);                                    \
        WASM__NEXT(2);                                              \
    }
WASM__OP_COPY_SIZES(WASM__COPY_N, copy32_, uint32_t)
WASM__OP_COPY_SIZES(WASM__COPY_N, copy64_, uint64_t)
WASM__OP_COPY_SIZES(WASM__ZERO_N, zero32_, uint32_t)
WASM__OP_COPY_SIZES(WASM__ZERO_N, zero64_, uint64_t)
#undef WASM__COPY_N
#undef WASM__ZERO_N

/* Copies and fills of any size that charge no fuel: with a constant size, at most the memory's minimum, in the next word,
 * and offsets as above, or with one in slot W2. */
#define WASM__COPY_ANY(name, T)                                                                   \
    WASM__OP(name) {                                                                              \
        const uint64_t w = pc[1];                                                                 \
        const uint64_t dst = (T)WASM__U(WASM__W0), src = (T)WASM__U(WASM__W1), n = (T)WASM__U(WASM__W2); \
        if (WASM__UNLIKELY(n > msize || dst > msize - n || src > msize - n)) WASM__HAND_TO(copy); \
        wasm__run_move(mem + dst, mem + src, n);                                                  \
        fa = 0;                                                                                   \
        sa = 0;                                                                                   \
        WASM__CLEAR_VEC();                                                                        \
        WASM__NEXT(2);                                                                            \
    }                                                                                             \
    WASM__OP(name##_i) {                                                                          \
        const uint64_t w = pc[1];                                                                 \
        const uint64_t dst = (T)((T)WASM__U(WASM__W0) + WASM__SIGNED_FIELD(T, WASM__W2));         \
        const uint64_t src = (T)((T)WASM__U(WASM__W1) + WASM__SIGNED_FIELD(T, WASM__W3));         \
        const uint64_t n = pc[2];                                                                 \
        if (WASM__UNLIKELY(dst > msize - n || src > msize - n)) WASM__OUT_OF_BOUNDS();            \
        memmove(mem + dst, mem + src, (size_t)n);                                                 \
        fa = 0;                                                                                   \
        sa = 0;                                                                                   \
        WASM__CLEAR_VEC();                                                                        \
        WASM__NEXT(3);                                                                            \
    }
WASM__COPY_ANY(copy32, uint32_t)
WASM__COPY_ANY(copy64, uint64_t)
#define WASM__FILL_ANY(name, T)                                                                   \
    WASM__OP(name) {                                                                              \
        const uint64_t w = pc[1];                                                                 \
        const uint64_t dst = (T)WASM__U(WASM__W0), n = (T)WASM__U(WASM__W2);                      \
        if (WASM__UNLIKELY(n > msize || dst > msize - n)) WASM__HAND_TO(fill);                    \
        memset(mem + dst, (uint8_t)WASM__U(WASM__W1), (size_t)n);                                 \
        fa = 0;                                                                                   \
        sa = 0;                                                                                   \
        WASM__CLEAR_VEC();                                                                        \
        WASM__NEXT(2);                                                                            \
    }                                                                                             \
    WASM__OP(name##_i) {                                                                          \
        const uint64_t w = pc[1];                                                                 \
        const uint64_t dst = (T)((T)WASM__U(WASM__W0) + WASM__SIGNED_FIELD(T, WASM__W2));         \
        const uint64_t n = pc[2];                                                                 \
        if (WASM__UNLIKELY(dst > msize - n)) WASM__OUT_OF_BOUNDS();                               \
        memset(mem + dst, (uint8_t)WASM__U(WASM__W1), (size_t)n);                                 \
        fa = 0;                                                                                   \
        sa = 0;                                                                                   \
        WASM__CLEAR_VEC();                                                                        \
        WASM__NEXT(3);                                                                            \
    }
WASM__FILL_ANY(fill32, uint32_t)
WASM__FILL_ANY(fill64, uint64_t)
#undef WASM__FILL_ANY
#undef WASM__COPY_ANY
#undef WASM__SIGNED_FIELD
