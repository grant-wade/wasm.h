#ifndef WASM_SRC_EXEC_RUN_H
#define WASM_SRC_EXEC_RUN_H

#include "../internal/config.h"
#include "../internal/slot.h"

/* How handlers reach the next one; WASM_VM_DISPATCH forces a choice. */
#define WASM__DISPATCH_TAIL 1   /* functions that tail call each other */
#define WASM__DISPATCH_GOTO 2   /* labels of one function, reached by computed goto */
#define WASM__DISPATCH_SWITCH 3 /* cases of one switch, in standard C */
#ifdef WASM_VM_DISPATCH
#define WASM__DISPATCH_MODE WASM_VM_DISPATCH
#elif defined(__has_attribute) && (defined(__aarch64__) || defined(__x86_64__)) && \
    (defined(__clang__) || !defined(_WIN32))
#if __has_attribute(musttail) && (__has_attribute(preserve_none) || !defined(_WIN32))
#define WASM__DISPATCH_MODE WASM__DISPATCH_TAIL
#endif
#endif
#ifndef WASM__DISPATCH_MODE
#if (defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))) || (defined(__x86_64__) && defined(__clang__))
#define WASM__DISPATCH_MODE WASM__DISPATCH_GOTO
#else
#define WASM__DISPATCH_MODE WASM__DISPATCH_SWITCH
#endif
#endif

/* Whether handlers keep the last v128 result in a vector register. */
#define WASM__VEC_ACC (WASM__DISPATCH_MODE == WASM__DISPATCH_TAIL)

/* Runs an instruction for a WASM__C_OP: fp is slot 0 of the top frame of rt->exec, and pc is at the op. It may collect
 * and move the stacks. */
typedef wasm_error_t (*wasm__c_op_t)(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);

/* Pushes a frame for func whose slots start at rt->exec->sp, delta slots above its caller's, where its arguments
 * are; it returns to ret. */
WASM_PRIVATE wasm_error_t wasm__run_push_frame(wasm_runtime_t* rt, wasm_func_t* func, uint32_t delta,
                                               const uint64_t* ret);

/* Calls import on the arguments at rt->exec->sp, leaving its results there. If it yields and the call can be
 * resumed, returns WASM_YIELD, and rt->resume_pc must be set. */
WASM_PRIVATE wasm_error_t wasm__run_host_func(wasm_runtime_t* rt, const wasm_func_t* import);

/* Returns the handler word of op, one of ops.h's. */
WASM_PRIVATE uint64_t wasm__op_word(uint32_t op);

WASM_PRIVATE wasm_error_t wasm__interp(wasm_module_t* mod, uint32_t func_idx,
                                 wasm_value_t* args, uint32_t num_args,
                                 wasm_value_t* results);

/* Continues rt's suspended call; host_results must match the yielding import's result types. */
WASM_PRIVATE wasm_error_t wasm__interp_resume(wasm_runtime_t* rt,
                                        const wasm_value_t* host_results, uint32_t num_host_results,
                                        wasm_value_t* results, uint32_t num_results);

WASM_PRIVATE void wasm__interp_cancel(wasm_runtime_t* rt);

/* Cancels rt's suspended call if any of its frames belongs to mod, and drops the stacks of
 * continuations that run code of mod. */
WASM_PRIVATE void wasm__interp_cancel_using(wasm_runtime_t* rt, const wasm_module_t* mod);

#endif /* WASM_SRC_EXEC_RUN_H */
