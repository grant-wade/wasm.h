#ifndef WASM_SRC_EXEC_OPS_CONT_H
#define WASM_SRC_EXEC_OPS_CONT_H

/* Ops of the stack switching instructions, in the format of ops.h. The operand word is that of a WASM__C_OP. Its upper
 * half and the lower and upper halves of the next word are
 *   cont_new: the type index of the continuation;
 *   cont_bind: the slots of the arguments, the type index of the result;
 *   suspend: the tag, the slots of the payload;
 *   cont_switch: the slots of the arguments, the type index of the continuation it passes, the tag;
 *   resume, resume_throw, resume_throw_ref: the slots below the continuation, how many handlers follow, the tag thrown.
 * Continuations return to cont_exit. */
#define WASM__R_CONT_OPS(X)                                                                          \
    X(cont_new) X(cont_bind) X(suspend) X(cont_switch) X(resume) X(resume_throw) X(resume_throw_ref) \
    X(cont_exit)

/* Words of a resume before its handlers, and of each handler: the tag, with 1 in the upper half if it handles switch;
 * the type index of the continuation and how many legacy catch clauses run around the label; the slot the payload
 * starts at and the distance from the resume to the label. */
#define WASM__RESUME_WORDS 3u
#define WASM__RESUME_HANDLER_WORDS 3u

#endif /* WASM_SRC_EXEC_OPS_CONT_H */
