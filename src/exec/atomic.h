#ifndef WASM_SRC_EXEC_ATOMIC_H
#define WASM_SRC_EXEC_ATOMIC_H

#include "../internal/config.h"

#if !WASM_REGISTER_VM
WASM_PRIVATE wasm_error_t wasm__exec_atomic(wasm_module_t* mod, wasm__call_frame_t* cf);
#endif

#endif /* WASM_SRC_EXEC_ATOMIC_H */
