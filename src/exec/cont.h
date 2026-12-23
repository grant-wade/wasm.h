#ifndef WASM_SRC_EXEC_CONT_H
#define WASM_SRC_EXEC_CONT_H

#include "../internal/config.h"
#include "../internal/slot.h"
#include "stack.h"

/* Gives rt the tag its continuation and exception references hold if it has none; returns 0 if none is left. */
WASM_PRIVATE int wasm__cont_claim_tag(wasm_runtime_t* rt);

/* Returns the reference that names k while it is in use. */
WASM_PRIVATE uintptr_t wasm__cont_ref(const wasm_runtime_t* rt, const wasm__cont_object_t* k);

/* Returns the continuation ref names, or NULL with rt's error set if ref is null, not a continuation
 * reference of rt, already consumed, or stale. */
WASM_PRIVATE wasm__cont_object_t* wasm__cont_check(wasm_runtime_t* rt, uintptr_t ref, wasm_error_t* out_err);

/* Returns the continuation ref names if it is in use, else NULL. */
WASM_PRIVATE const wasm__cont_object_t* wasm__cont_live(const wasm_runtime_t* rt, uintptr_t ref);

/* Returns nonzero if ref names a consumed continuation of rt that the host may still pass back. */
WASM_PRIVATE int wasm__cont_consumed(const wasm_runtime_t* rt, uintptr_t ref);

#ifndef NDEBUG
/* Returns nonzero if rt handed out ref. */
WASM_PRIVATE int wasm__cont_issued(const wasm_runtime_t* rt, uintptr_t ref);
#endif

/* Marks the continuation ref names and returns it, or returns NULL if it is consumed or already marked. */
WASM_PRIVATE wasm__cont_object_t* wasm__cont_mark(wasm_runtime_t* rt, uintptr_t ref);

WASM_PRIVATE void wasm__cont_clear_marks(wasm_runtime_t* rt);

/* Every live reference must be marked. */
WASM_PRIVATE void wasm__cont_sweep(wasm_runtime_t* rt);

/* Returns nonzero when entries retired since the last collection call for one, or, if creating is nonzero,
 * when the table is full. */
WASM_PRIVATE int wasm__cont_collection_due(const wasm_runtime_t* rt, int creating);

/* Returns in *out a continuation of type type_index of mod calling function func_idx of func_mod.
 * Every live reference must be reachable from rt's roots. */
WASM_PRIVATE wasm_error_t wasm__cont_new_func(wasm_runtime_t* rt, wasm_module_t* mod, uint32_t type_index,
                                              wasm_module_t* func_mod, uint32_t func_idx,
                                              wasm__cont_object_t** out);

/* Returns the type of the function k calls when it first runs, or NULL once it has stacks. */
WASM_PRIVATE const wasm_functype_t* wasm__cont_start_type(const wasm__cont_object_t* k);

/* Gives k, which has not run, a stack holding its bound arguments. Every live reference must be reachable
 * from rt's roots. */
WASM_PRIVATE wasm_error_t wasm__cont_start(wasm_runtime_t* rt, wasm__cont_object_t* k);

/* Consumes k, binds the slots of args after its earlier arguments, and returns in *out a continuation of
 * type type_index of mod over its stacks or function. */
WASM_PRIVATE wasm_error_t wasm__cont_bind(wasm_runtime_t* rt, wasm__cont_object_t* k, wasm_module_t* mod,
                                          uint32_t type_index, const wasm__slot_t* args, uint32_t slots,
                                          wasm__cont_object_t** out);

/* The stack switching instructions, each a wasm__c_op_t. */
WASM_PRIVATE wasm_error_t wasm__cont_run_new(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__cont_run_bind(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__cont_run_suspend(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__cont_run_switch(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__cont_run_resume(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__cont_run_resume_throw(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__cont_run_resume_throw_ref(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);

/* Passes the slots of the results of rt->exec's first frame, which has returned, from its base to the resume that ran
 * it, and makes the resumer's stack current. */
WASM_PRIVATE void wasm__cont_finish(wasm_runtime_t* rt, uint32_t slots);

WASM_PRIVATE void wasm__cont_stack_release(wasm_runtime_t* rt, wasm__exec_stack_t* s);

/* Releases the running stacks above base and makes base current. */
WASM_PRIVATE void wasm__cont_unwind(wasm_runtime_t* rt, wasm__exec_stack_t* base);

/* Consumes k, releasing its stacks or bound arguments and its entry. */
WASM_PRIVATE void wasm__cont_drop_stacks(wasm_runtime_t* rt, wasm__cont_object_t* k);

/* Drops the stacks of continuations that run code of mod. */
WASM_PRIVATE void wasm__cont_invalidate_using(wasm_runtime_t* rt, const wasm_module_t* mod);

WASM_PRIVATE void wasm__cont_free_all(wasm_runtime_t* rt);

#endif /* WASM_SRC_EXEC_CONT_H */
