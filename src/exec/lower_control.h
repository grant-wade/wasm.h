#ifndef WASM_SRC_EXEC_LOWER_CONTROL_H
#define WASM_SRC_EXEC_LOWER_CONTROL_H

#include "lower.h"

#if WASM_REGISTER_VM
/* A branch condition: an operand, or the comparison that computed it, taken back out of the code. */
typedef struct wasm__cond_t {
    wasm__operand_t value;
    wasm__last_op_t test; /* kind is WASM__LAST_NONE if there is only the value */
} wasm__cond_t;

/* Branches to label depth, passing it the top operands, if cond is nonzero. */
WASM_PRIVATE void wasm__lower_br_if(wasm__lower_t* t, uint32_t depth, wasm__cond_t cond);

/* Translates op, which t's reader is past: a block, branch, call, or return. */
WASM_PRIVATE void wasm__lower_control(wasm__lower_t* t, uint8_t op);

/* Opens the block of the function body, whose results are type's. */
WASM_PRIVATE void wasm__lower_open_body(wasm__lower_t* t, const wasm_functype_t* type);

/* Shortens branches to branches, once the body is translated. */
WASM_PRIVATE void wasm__lower_thread_jumps(wasm__lower_t* t);
#endif

#endif /* WASM_SRC_EXEC_LOWER_CONTROL_H */
