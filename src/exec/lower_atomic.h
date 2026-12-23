#ifndef WASM_SRC_EXEC_LOWER_ATOMIC_H
#define WASM_SRC_EXEC_LOWER_ATOMIC_H

#include "lower.h"

/* Translates a 0xFE instruction, whose opcode t's reader is past. */
WASM_PRIVATE void wasm__lower_atomic(wasm__lower_t* t);

#endif /* WASM_SRC_EXEC_LOWER_ATOMIC_H */
