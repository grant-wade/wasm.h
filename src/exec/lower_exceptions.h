#ifndef WASM_SRC_EXEC_LOWER_EXCEPTIONS_H
#define WASM_SRC_EXEC_LOWER_EXCEPTIONS_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates op, which t's reader is past: try, catch, catch_all, delegate, rethrow, throw, throw_ref, or try_table. */
WASM_PRIVATE void wasm__lower_exceptions(wasm__lower_t* t, uint8_t op);
#endif

#endif /* WASM_SRC_EXEC_LOWER_EXCEPTIONS_H */
