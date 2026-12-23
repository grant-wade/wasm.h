#ifndef WASM_SRC_EXEC_LOWER_SIMD_H
#define WASM_SRC_EXEC_LOWER_SIMD_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates op, which t's reader is past: a 0xFD instruction. */
WASM_PRIVATE void wasm__lower_simd(wasm__lower_t* t, uint8_t op);
#endif

#endif /* WASM_SRC_EXEC_LOWER_SIMD_H */
