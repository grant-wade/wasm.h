#ifndef WASM_SRC_EXEC_OPS_EXCEPTIONS_H
#define WASM_SRC_EXEC_OPS_EXCEPTIONS_H

/* Ops of the exception instructions, in the format of ops.h. throw has its payload from slot WASM__C_OP's operand word
 * names, the tag in its upper half, and the slots of the payload in the next word; rethrow has the slot that holds its
 * exception in the upper half. exn_drop releases what the slots from WU up, as many as the lower half says, hold. */
#define WASM__R_EXCEPTION_OPS(X) X(throw) X(rethrow) X(throw_ref) X(exn_drop)

#endif /* WASM_SRC_EXEC_OPS_EXCEPTIONS_H */
