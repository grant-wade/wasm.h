#ifndef WASM_SRC_EXEC_LOWER_GC_H
#define WASM_SRC_EXEC_LOWER_GC_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates op, which t's reader is past: a 0xFB instruction, ref.eq, ref.as_non_null, br_on_null, or br_on_non_null. */
WASM_PRIVATE void wasm__lower_gc(wasm__lower_t* t, uint8_t op);
#endif

#endif /* WASM_SRC_EXEC_LOWER_GC_H */
