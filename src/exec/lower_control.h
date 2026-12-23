#ifndef WASM_SRC_EXEC_LOWER_CONTROL_H
#define WASM_SRC_EXEC_LOWER_CONTROL_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates op, which t's reader is past: a block, branch, call, or return. */
WASM_PRIVATE void wasm__lower_control(wasm__lower_t* t, uint8_t op);

/* Opens the block of the function body, whose results are type's. */
WASM_PRIVATE void wasm__lower_open_body(wasm__lower_t* t, const wasm_functype_t* type);

/* Opens a block of type, whose parameters are the top operands. */
WASM_PRIVATE void wasm__lower_open(wasm__lower_t* t, uint8_t opcode, const wasm__blocktype_t* type);

/* Returns the operand stack and the locals known to be set to what they were when block opened. */
WASM_PRIVATE void wasm__lower_restart(wasm__lower_t* t, const wasm__block_t* block);

/* Ends the innermost block, which is not the body. */
WASM_PRIVATE void wasm__lower_end_block(wasm__lower_t* t);

/* Returns the slot of the first value a branch to block's label passes. */
WASM_PRIVATE uint32_t wasm__lower_label_home(const wasm__lower_t* t, const wasm__block_t* block);

/* Makes the op at base, whose distance word word holds, branch to block's label. */
WASM_PRIVATE void wasm__lower_aim(wasm__lower_t* t, wasm__block_t* block, uint32_t word, uint32_t base);

/* Emits a jump to block's label, absorbing the op before it where an op for both exists. */
WASM_PRIVATE void wasm__lower_goto(wasm__lower_t* t, wasm__block_t* block);

/* Shortens branches to branches, once the body is translated. */
WASM_PRIVATE void wasm__lower_thread_jumps(wasm__lower_t* t);
#endif

#endif /* WASM_SRC_EXEC_LOWER_CONTROL_H */
