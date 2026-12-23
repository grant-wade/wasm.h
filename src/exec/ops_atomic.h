#ifndef WASM_SRC_EXEC_OPS_ATOMIC_H
#define WASM_SRC_EXEC_OPS_ATOMIC_H

/* Ops of the atomic instructions, in the format of ops.h. */
#define WASM__OP_ATOMIC_SIZES(X, n) X(n##8) X(n##16) X(n##32) X(n##64)
/* Accesses at the host address a mem_at left. W0 = the value there, for all but stores; W1 is the operand, and W2 the
 * replacement of cmpxchg. */
#define WASM__OP_ATOMIC_ACCESSES(X)                                                                                   \
    WASM__OP_ATOMIC_SIZES(X, atomic_load) WASM__OP_ATOMIC_SIZES(X, atomic_store) WASM__OP_ATOMIC_SIZES(X, atomic_add) \
    WASM__OP_ATOMIC_SIZES(X, atomic_sub) WASM__OP_ATOMIC_SIZES(X, atomic_and) WASM__OP_ATOMIC_SIZES(X, atomic_or)     \
    WASM__OP_ATOMIC_SIZES(X, atomic_xor) WASM__OP_ATOMIC_SIZES(X, atomic_xchg)                                        \
    WASM__OP_ATOMIC_SIZES(X, atomic_cmpxchg)
/* WASM__C_OPs followed by the memory and the offset; the immediate of wait is the size of the value. */
#define WASM__OP_ATOMIC_WAITS(X) X(atomic_notify) X(atomic_wait)
#define WASM__ATOMIC_OPS(X) WASM__OP_ATOMIC_ACCESSES(X) X(atomic_fence) WASM__OP_ATOMIC_WAITS(X)

#endif /* WASM_SRC_EXEC_OPS_ATOMIC_H */
