#ifndef WASM_SRC_EXEC_OPS_EXCEPTIONS_H
#define WASM_SRC_EXEC_OPS_EXCEPTIONS_H

/* Ops of the exception instructions, in the format of ops.h; all but exn_drop have the operand word of a WASM__C_OP. */
#define WASM__EXCEPTION_OPS(X)                                                                     \
    X(throw)     /* tag; next word: payload slots */                                               \
    X(rethrow)   /* slot of the exception */                                                       \
    X(throw_ref)                                                                                   \
    X(exn_drop)  /* releases the exceptions in the slots from WU up, as many as the lower half */

#endif /* WASM_SRC_EXEC_OPS_EXCEPTIONS_H */
