#ifndef WASM_SRC_EXEC_LOWER_MEMORY_H
#define WASM_SRC_EXEC_LOWER_MEMORY_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates op, which t's reader is past: a scalar load or store, memory.size, or memory.grow. */
WASM_PRIVATE void wasm__lower_memory(wasm__lower_t* t, uint8_t op);

/* Translates memory.copy or, if is_fill, memory.fill. */
WASM_PRIVATE void wasm__lower_bulk_memory(wasm__lower_t* t, int is_fill);
#endif

#endif /* WASM_SRC_EXEC_LOWER_MEMORY_H */
