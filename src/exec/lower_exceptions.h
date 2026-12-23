#ifndef WASM_SRC_EXEC_LOWER_EXCEPTIONS_H
#define WASM_SRC_EXEC_LOWER_EXCEPTIONS_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates op, which t's reader is past: try, catch, catch_all, delegate, rethrow, throw, throw_ref, or try_table. */
WASM_PRIVATE void wasm__lower_exceptions(wasm__lower_t* t, uint8_t op);

/* Must run where block ends: adds the clauses of a try_table or a delegate, which cover the ops up to here, and
 * resolves the delegates to block. */
WASM_PRIVATE void wasm__lower_end_covered(wasm__lower_t* t, wasm__block_t* block);

/* Makes the clauses that branch to the end of block land here. */
WASM_PRIVATE void wasm__lower_land(wasm__lower_t* t, wasm__block_t* block);

/* Puts the clauses of the translated body in the order wasm_func_t has them. */
WASM_PRIVATE void wasm__lower_order_catches(wasm__lower_t* t);

/* Returns whether a branch to block's label leaves legacy catch clauses that may hold their exceptions. */
WASM_PRIVATE int wasm__lower_leaves_held(const wasm__lower_t* t, const wasm__block_t* block);

/* Emits the release of the exceptions that the legacy catch clauses a branch to block's label leaves hold. */
WASM_PRIVATE void wasm__lower_drop_held(wasm__lower_t* t, const wasm__block_t* block);
#endif

#endif /* WASM_SRC_EXEC_LOWER_EXCEPTIONS_H */
