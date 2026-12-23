/* Handlers of the atomic instructions. */

#if (defined(__GNUC__) || defined(__clang__)) && !WASM__BIG_ENDIAN
#define WASM__ATOMIC_LOAD(T) __atomic_load_n((const T*)(const void*)p, __ATOMIC_SEQ_CST)
#define WASM__ATOMIC_STORE(T, v) __atomic_store_n((T*)(void*)p, (T)(v), __ATOMIC_SEQ_CST)
#define WASM__ATOMIC_RMW(T, name, kind, v) name((T*)(void*)p, (T)(v), __ATOMIC_SEQ_CST)
#else
#define WASM__ATOMIC_LOAD(T) wasm__atomic_load(p, (uint32_t)sizeof(T))
#define WASM__ATOMIC_STORE(T, v) wasm__atomic_store(p, (uint32_t)sizeof(T), v)
#define WASM__ATOMIC_RMW(T, name, kind, v) wasm__run_atomic_rmw(p, (uint32_t)sizeof(T), kind, v)
#endif

/* Without WASM__OPAQUE, GCC 16.2 loads the old value into the register that holds the address, and goes on to use it. */
#define WASM__ATOMIC_RMW_OP(op, bits, T, name, kind)                              \
    WASM__OP(op##bits) {                                                          \
        const uint64_t w = pc[1];                                                 \
        uint8_t* p = (uint8_t*)(uintptr_t)a;                                      \
        uint64_t old;                                                             \
        WASM__OPAQUE(p);                                                          \
        old = WASM__ATOMIC_RMW(T, name, kind, WASM__U(WASM__W1));                 \
        WASM__SET_i(WASM__W0, old);                                               \
        WASM__NEXT(2);                                                            \
    }
#define WASM__ATOMIC_SIZED(bits, T)                                                         \
    WASM__OP(atomic_load##bits) {                                                           \
        const uint64_t w = pc[1];                                                           \
        const uint8_t* const p = (const uint8_t*)(uintptr_t)a;                              \
        WASM__SET_i(WASM__W0, WASM__ATOMIC_LOAD(T));                                        \
        WASM__NEXT(2);                                                                      \
    }                                                                                       \
    WASM__OP(atomic_store##bits) {                                                          \
        const uint64_t w = pc[1];                                                           \
        uint8_t* const p = (uint8_t*)(uintptr_t)a;                                          \
        WASM__ATOMIC_STORE(T, WASM__U(WASM__W1));                                           \
        WASM__NEXT(2);                                                                      \
    }                                                                                       \
    WASM__ATOMIC_RMW_OP(atomic_add, bits, T, __atomic_fetch_add, WASM__RMW_ADD)             \
    WASM__ATOMIC_RMW_OP(atomic_sub, bits, T, __atomic_fetch_sub, WASM__RMW_SUB)             \
    WASM__ATOMIC_RMW_OP(atomic_and, bits, T, __atomic_fetch_and, WASM__RMW_AND)             \
    WASM__ATOMIC_RMW_OP(atomic_or, bits, T, __atomic_fetch_or, WASM__RMW_OR)                \
    WASM__ATOMIC_RMW_OP(atomic_xor, bits, T, __atomic_fetch_xor, WASM__RMW_XOR)             \
    WASM__ATOMIC_RMW_OP(atomic_xchg, bits, T, __atomic_exchange_n, WASM__RMW_XCHG)          \
    WASM__OP(atomic_cmpxchg##bits) {                                                        \
        const uint64_t w = pc[1];                                                           \
        const uint64_t old = wasm__atomic_compare_exchange((uint8_t*)(uintptr_t)a, sizeof(T), \
                                                           WASM__U(WASM__W1), WASM__U(WASM__W2)); \
        WASM__SET_i(WASM__W0, old);                                                         \
        WASM__NEXT(2);                                                                      \
    }
WASM__ATOMIC_SIZED(8, uint8_t)
WASM__ATOMIC_SIZED(16, uint16_t)
WASM__ATOMIC_SIZED(32, uint32_t)
WASM__ATOMIC_SIZED(64, wasm__op_atomic64_t)
#undef WASM__ATOMIC_SIZED
#undef WASM__ATOMIC_RMW_OP
#undef WASM__ATOMIC_RMW
#undef WASM__ATOMIC_STORE
#undef WASM__ATOMIC_LOAD

WASM__OP(atomic_fence) {
    wasm__atomic_fence();
    WASM__NEXT(2);
}
WASM__C_OP(atomic_notify, wasm__run_atomic_notify, 4)
WASM__C_OP(atomic_wait, wasm__run_atomic_wait, 4)
