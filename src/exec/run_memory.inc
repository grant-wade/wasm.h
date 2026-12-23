/* Handlers of memory accesses. */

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
#define WASM__LOAD(name, n, c, v)                                        \
    WASM__LOAD_OP(name##_m32_s, WASM__U(WASM__W1), m32, 2, n, c, v)      \
    WASM__LOAD_OP(name##_m32_a, a, m32, 2, n, c, v)                      \
    WASM__LOAD_OP(name##_m64_s, WASM__U(WASM__W1), m64, 2, n, c, v)      \
    WASM__LOAD_OP(name##_m64_a, a, m64, 2, n, c, v)                      \
    WASM__LOAD_OP(name##_m32c_s, WASM__U(WASM__W1), m32c, 2, n, c, v)    \
    WASM__LOAD_OP(name##_m32c_a, a, m32c, 2, n, c, v)                    \
    WASM__LOAD_OP(name##_m64c_s, WASM__U(WASM__W1), m64c, 2, n, c, v)    \
    WASM__LOAD_OP(name##_m64c_a, a, m64c, 2, n, c, v)                    \
    WASM__LOAD_OP(name##_m64g_s, WASM__U(WASM__W1), m64g, 3, n, c, v)    \
    WASM__LOAD_OP(name##_k, 0, k, 2, n, c, v)
WASM__R_LOADS(WASM__LOAD)
#undef WASM__LOAD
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
WASM__R_LOADS(WASM__LOADX)
#undef WASM__LOADX
#undef WASM__LOADX_OP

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
    WASM__STORE_OP(name##_s, b, mode, len, n, WASM__U(WASM__W1), stmt)         \
    WASM__STORE_OP(name##_a, b, mode, len, n, a, stmt)                         \
    WASM__STORE_OP(name##_i, b, mode, len, n, WASM__IMM16(WASM__W1), stmt)
#define WASM__STORE(name, n, stmt)                                       \
    WASM__STORE3(name##_m32_s, WASM__U(WASM__W0), m32, 2, n, stmt)       \
    WASM__STORE3(name##_m32_a, a, m32, 2, n, stmt)                       \
    WASM__STORE3(name##_m64_s, WASM__U(WASM__W0), m64, 2, n, stmt)       \
    WASM__STORE3(name##_m64_a, a, m64, 2, n, stmt)                       \
    WASM__STORE3(name##_m32c_s, WASM__U(WASM__W0), m32c, 2, n, stmt)     \
    WASM__STORE3(name##_m32c_a, a, m32c, 2, n, stmt)                     \
    WASM__STORE3(name##_m64c_s, WASM__U(WASM__W0), m64c, 2, n, stmt)     \
    WASM__STORE3(name##_m64c_a, a, m64c, 2, n, stmt)                     \
    WASM__STORE3(name##_m64g_s, WASM__U(WASM__W0), m64g, 3, n, stmt)     \
    WASM__STORE3(name##_k, 0, k, 2, n, stmt)
WASM__R_STORES(WASM__STORE)
#undef WASM__STORE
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
    WASM__STOREF_OP(name##_m64g_s, WASM__U(WASM__W0), m64g, 3, n, T, acc, put)    \
    WASM__STOREF_OP(name##_k, 0, k, 2, n, T, acc, put)
WASM__STOREF(st_f32, 4u, uint32_t, sa, wasm__op_put32)
WASM__STOREF(st_f64, 8u, uint64_t, fa, wasm__op_put64)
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
    WASM__STOREX_OP(name##_s, B, I, mode, n, WASM__U(WASM__W0), stmt)        \
    WASM__STOREX_OP(name##_a, B, I, mode, n, a, stmt)                        \
    WASM__STOREX_OP(name##_i, B, I, mode, n, WASM__IMM16(WASM__W0), stmt)
#define WASM__STOREX(name, n, stmt)                                                     \
    WASM__STOREX3(name##_x32_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), x32, n, stmt)    \
    WASM__STOREX3(name##_x32_as, a, WASM__U(WASM__W2), x32, n, stmt)                    \
    WASM__STOREX3(name##_x32_sa, WASM__U(WASM__W1), a, x32, n, stmt)                    \
    WASM__STOREX3(name##_x64_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), x64, n, stmt)    \
    WASM__STOREX3(name##_x64_as, a, WASM__U(WASM__W2), x64, n, stmt)                    \
    WASM__STOREX3(name##_x64_sa, WASM__U(WASM__W1), a, x64, n, stmt)
WASM__R_STORES(WASM__STOREX)
#undef WASM__STOREX
#undef WASM__STOREX3
#undef WASM__STOREX_OP
#undef WASM__IMM16

/* Leaves the host address of the W2 bytes at W1 + the word after the memory's in the accumulator, for the next op. */
#define WASM__MEM_AT(name, T, is_atomic)                                                  \
    WASM__OP(name) {                                                                      \
        const uint64_t w = pc[1];                                                         \
        const wasm_memory_t* const memory = (const wasm_memory_t*)(uintptr_t)pc[2];       \
        const uint64_t offset = pc[3], size = wasm__op_memory_size(memory);               \
        const uint64_t end = offset + WASM__W2;                                           \
        uint64_t ea = (T)WASM__U(WASM__W1);                                               \
        if (WASM__UNLIKELY(end < offset || end > size || ea > size - end))                \
            WASM__TRAP_OP(WASM_ERR_OUT_OF_BOUNDS);                                        \
        ea += offset;                                                                     \
        if ((is_atomic) && WASM__UNLIKELY((ea & (WASM__W2 - 1u)) != 0))                   \
            WASM__TRAP_OP(wasm__run_unaligned_atomic(rt));                                \
        a = (uint64_t)(uintptr_t)(memory->data + ea);                                     \
        WASM__NEXT(4);                                                                    \
    }
WASM__MEM_AT(mem_at32, uint32_t, 0)
WASM__MEM_AT(mem_at64, uint64_t, 0)
WASM__MEM_AT(atomic_at32, uint32_t, 1)
WASM__MEM_AT(atomic_at64, uint64_t, 1)
#undef WASM__MEM_AT

/* Accesses at the host address in the accumulator. */
#define WASM__EA_p(b, n) p = (uint8_t*)(uintptr_t)a
#define WASM__LOAD_AT(name, n, c, v)          \
    WASM__OP(name##_p) {                      \
        const uint64_t w = pc[1];             \
        const uint8_t* p;                     \
        WASM__EA_p(0, n);                     \
        WASM__SET_##c(WASM__W0, v);           \
        WASM__NEXT(2);                        \
    }
#define WASM__STORE_AT(name, n, stmt)         \
    WASM__OP(name##_p) {                      \
        const uint64_t w = pc[1];             \
        const uint64_t v = WASM__U(WASM__W1); \
        uint8_t* p;                           \
        WASM__EA_p(0, n);                     \
        stmt;                                 \
        WASM__NEXT(2);                        \
    }
WASM__R_LOADS(WASM__LOAD_AT)
WASM__R_STORES(WASM__STORE_AT)
#undef WASM__LOAD_AT
#undef WASM__STORE_AT

WASM__OP(mem_size) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = wasm__memory_pages(rt->memory0);
    fa = 0;
    sa = 0;
    WASM__CLEAR_VEC();
    WASM__NEXT(2);
}
WASM__OP(mem_size_n) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = wasm__memory_pages((const wasm_memory_t*)(uintptr_t)pc[2]);
    fa = 0;
    sa = 0;
    WASM__CLEAR_VEC();
    WASM__NEXT(3);
}
WASM__C_OP(mem_grow, wasm__run_grow, 2)
WASM__C_OP(mem_grow_n, wasm__run_grow_n, 3)
WASM__C_OP(copy, wasm__run_copy, 2)
WASM__C_OP(copy_n, wasm__run_copy_n, 4)
WASM__C_OP(fill, wasm__run_fill, 2)
WASM__C_OP(fill_n, wasm__run_fill_n, 3)

/* Copies and zero fills of n bytes, at most the memory's minimum size. */
#define WASM__COPY_N(n, name, T)                                                       \
    WASM__OP(name##n) {                                                                \
        const uint64_t w = pc[1];                                                      \
        const uint64_t dst = (T)WASM__U(WASM__W0), src = (T)WASM__U(WASM__W1);         \
        uint64_t bytes[n / 8];                                                         \
        if (WASM__UNLIKELY(dst > msize - n || src > msize - n)) WASM__OUT_OF_BOUNDS(); \
        memcpy(bytes, mem + src, n);                                                   \
        memcpy(mem + dst, bytes, n);                                                   \
        WASM__NEXT(2);                                                                 \
    }
#define WASM__ZERO_N(n, name, T)                                    \
    WASM__OP(name##n) {                                             \
        const uint64_t w = pc[1];                                   \
        const uint64_t dst = (T)WASM__U(WASM__W0);                  \
        if (WASM__UNLIKELY(dst > msize - n)) WASM__OUT_OF_BOUNDS(); \
        memset(mem + dst, 0, n);                                    \
        WASM__NEXT(2);                                              \
    }
WASM__R_COPY_SIZES(WASM__COPY_N, copy32_, uint32_t)
WASM__R_COPY_SIZES(WASM__COPY_N, copy64_, uint64_t)
WASM__R_COPY_SIZES(WASM__ZERO_N, zero32_, uint32_t)
WASM__R_COPY_SIZES(WASM__ZERO_N, zero64_, uint64_t)
#undef WASM__COPY_N
#undef WASM__ZERO_N
