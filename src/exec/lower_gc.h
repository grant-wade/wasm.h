#ifndef WASM_SRC_EXEC_LOWER_GC_H
#define WASM_SRC_EXEC_LOWER_GC_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates op, which t's reader is past: a 0xFB instruction, ref.eq, ref.as_non_null, br_on_null, or br_on_non_null. */
WASM_PRIVATE void wasm__lower_gc(wasm__lower_t* t, uint8_t op);

/* Emits a branch, whose distance word is the one after its first, taken if the reference test in test passes or, if
 * on_zero, fails; is_loop marks one that polls. */
WASM_PRIVATE void wasm__lower_ref_branch(wasm__lower_t* t, const wasm__last_op_t* test, int on_zero, int is_loop);
#endif

#endif /* WASM_SRC_EXEC_LOWER_GC_H */
