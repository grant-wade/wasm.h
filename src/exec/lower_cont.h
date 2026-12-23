#ifndef WASM_SRC_EXEC_LOWER_CONT_H
#define WASM_SRC_EXEC_LOWER_CONT_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates op, which t's reader is past: an instruction from cont.new to switch. */
WASM_PRIVATE void wasm__lower_cont(wasm__lower_t* t, uint8_t op);
#endif

#endif /* WASM_SRC_EXEC_LOWER_CONT_H */
