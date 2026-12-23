/* Handlers of ops on any memory, which their second word points at. */

/* Leaves the host address of the W2 bytes at W1 + the word after the memory's in the accumulator, for the next op. The
 * address must have none of the bits in W0. */
#define WASM__MEM_AT(name, T)                                                             \
    WASM__OP(name) {                                                                      \
        const uint64_t w = pc[1];                                                         \
        const wasm_memory_t* const memory = (const wasm_memory_t*)(uintptr_t)pc[2];       \
        const uint64_t offset = pc[3], size = wasm__op_memory_size(memory);               \
        const uint64_t end = offset + WASM__W2;                                           \
        uint64_t ea = (T)WASM__U(WASM__W1);                                               \
        if (WASM__UNLIKELY(end < offset || end > size || ea > size - end))                \
            WASM__TRAP_OP(WASM_ERR_OUT_OF_BOUNDS);                                        \
        ea += offset;                                                                     \
        if (WASM__UNLIKELY((ea & WASM__W0) != 0))                                         \
            WASM__TRAP_OP(wasm__run_unaligned_atomic(rt));                                \
        a = (uint64_t)(uintptr_t)(memory->data + ea);                                     \
        WASM__NEXT(4);                                                                    \
    }
WASM__MEM_AT(mem_at32, uint32_t)
WASM__MEM_AT(mem_at64, uint64_t)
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
WASM__OP_LOADS(WASM__LOAD_AT)
WASM__OP_STORES(WASM__STORE_AT)
#undef WASM__LOAD_AT
#undef WASM__STORE_AT

WASM__OP(mem_size_n) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = wasm__memory_pages((const wasm_memory_t*)(uintptr_t)pc[2]);
    fa = 0;
    sa = 0;
    WASM__CLEAR_VEC();
    WASM__NEXT(3);
}
WASM__C_OP(mem_grow_n, wasm__run_grow_n, 3)
WASM__C_OP(copy_n, wasm__run_copy_n, 4)
WASM__C_OP(fill_n, wasm__run_fill_n, 3)
