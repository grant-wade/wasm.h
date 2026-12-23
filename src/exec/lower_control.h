#ifndef WASM_SRC_EXEC_LOWER_CONTROL_H
#define WASM_SRC_EXEC_LOWER_CONTROL_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates op, which t's reader is past: a block, branch, call, or return. */
WASM_PRIVATE void wasm__lower_control(wasm__lower_t* t, uint8_t op);

/* Opens the block of the function body, whose results are type's. */
WASM_PRIVATE void wasm__lower_open_body(wasm__lower_t* t, const wasm_functype_t* type);

/* Shortens branches to branches, once the body is translated. */
WASM_PRIVATE void wasm__lower_thread_jumps(wasm__lower_t* t);
#endif

#endif /* WASM_SRC_EXEC_LOWER_CONTROL_H */
