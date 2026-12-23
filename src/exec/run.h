#ifndef WASM_SRC_EXEC_RUN_H
#define WASM_SRC_EXEC_RUN_H

#include "../internal/config.h"

#if WASM_REGISTER_VM
/* Returns the handler word of op, one of ops.h's. */
WASM_PRIVATE uint64_t wasm__op_word(uint32_t op);
#endif

#endif /* WASM_SRC_EXEC_RUN_H */
