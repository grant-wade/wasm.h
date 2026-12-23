#ifndef WASM_SRC_EXEC_OPS_CONT_H
#define WASM_SRC_EXEC_OPS_CONT_H

/* Ops of the stack switching instructions, in the format of ops.h, each with the upper half of its WASM__C_OP's operand
 * word and the lower and upper halves of the next word. */
#define WASM__R_CONT_OPS(X)                                                                   \
    X(cont_new)         /* type index of the continuation */                                  \
    X(cont_bind)        /* argument slots, type index of the result */                        \
    X(suspend)          /* tag, payload slots */                                              \
    X(cont_switch)      /* argument slots, type index of the continuation passed on, tag */   \
    X(resume)           /* slots below the continuation, number of handlers */                \
    X(resume_throw)     /* slots below the continuation, number of handlers, tag thrown */    \
    X(resume_throw_ref) /* slots below the continuation, number of handlers */                \
    X(cont_exit)        /* where the first frame of a continuation returns to */

#define WASM__RESUME_WORDS 3u /* words of a resume before its handlers */
/* Words of a handler, by halves from the low one: tag, 1 if for switch; type index of the continuation, legacy catch
 * clauses open around the label; slot the payload goes to, distance from the resume to the label. */
#define WASM__RESUME_HANDLER_WORDS 3u

#endif /* WASM_SRC_EXEC_OPS_CONT_H */
