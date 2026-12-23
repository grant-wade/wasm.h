#ifndef WASM_SRC_EXEC_LOWER_SIMD_H
#define WASM_SRC_EXEC_LOWER_SIMD_H

#include "lower.h"

/* Translates a 0xFD instruction, whose opcode t's reader is past. */
WASM_PRIVATE void wasm__lower_simd(wasm__lower_t* t);

#endif /* WASM_SRC_EXEC_LOWER_SIMD_H */
