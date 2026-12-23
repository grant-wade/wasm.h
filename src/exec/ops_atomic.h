#ifndef WASM_SRC_EXEC_OPS_ATOMIC_H
#define WASM_SRC_EXEC_OPS_ATOMIC_H

/* Ops of the atomic instructions, in the format of ops.h. All but the last two follow an atomic_at, which leaves the
 * host address: loads put it in W0, stores take W1, the read-modify-writes put the old value in W0 and take W1, and
 * cmpxchg also takes W2, the replacement. notify and wait are WASM__C_OPs followed by the memory and the offset; the
 * immediate of wait is the size of the value. */
#define WASM__R_ATOMIC_SIZES(X, n) X(n##8) X(n##16) X(n##32) X(n##64)
#define WASM__R_ATOMIC_OPS(X)                                                                                      \
    WASM__R_ATOMIC_SIZES(X, atomic_load) WASM__R_ATOMIC_SIZES(X, atomic_store) WASM__R_ATOMIC_SIZES(X, atomic_add) \
    WASM__R_ATOMIC_SIZES(X, atomic_sub) WASM__R_ATOMIC_SIZES(X, atomic_and) WASM__R_ATOMIC_SIZES(X, atomic_or)     \
    WASM__R_ATOMIC_SIZES(X, atomic_xor) WASM__R_ATOMIC_SIZES(X, atomic_xchg)                                       \
    WASM__R_ATOMIC_SIZES(X, atomic_cmpxchg) X(atomic_fence) X(atomic_notify) X(atomic_wait)

#endif /* WASM_SRC_EXEC_OPS_ATOMIC_H */
