#ifndef WASM_SRC_EXEC_BULK_H
#define WASM_SRC_EXEC_BULK_H

#include "../internal/config.h"

#if !WASM_REGISTER_VM
WASM_PRIVATE wasm_error_t wasm__exec_bulk(wasm_module_t* mod, wasm__call_frame_t* cf);
#endif

#endif /* WASM_SRC_EXEC_BULK_H */
