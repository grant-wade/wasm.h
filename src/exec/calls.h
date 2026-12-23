#ifndef WASM_SRC_EXEC_CALLS_H
#define WASM_SRC_EXEC_CALLS_H

#include "../internal/config.h"
#include "../module.h"
#include "../types/canonical.h"
#include "state.h"

#if !WASM_REGISTER_VM
WASM_PRIVATE void wasm__clear_label(wasm_runtime_t* rt, wasm__label_t* label);

WASM_PRIVATE void wasm__clear_call_frame(wasm_runtime_t* rt, wasm__call_frame_t* cf);

WASM_INLINE const wasm_functype_t* wasm__frame_functype(const wasm__call_frame_t* cf) {
    return wasm__module_functype(cf->module, cf->func->type_idx);
}

/* If with_args is nonzero the parameters' slots start at rt->exec->sp; otherwise they start at their defaults. */
WASM_PRIVATE wasm_error_t wasm__push_call_frame(wasm_module_t* mod,
                                          uint32_t func_idx,
                                          int with_args,
                                          wasm_value_t* results_dst);

WASM_PRIVATE wasm_error_t wasm__push_root_call_frame(wasm_module_t* mod,
                                               uint32_t func_idx,
                                               const wasm_value_t* args,
                                               uint32_t num_args,
                                               wasm_value_t* results_dst);
#endif

/* Returns nonzero if callee, of call_mod, may be called through type type_idx of mod. */
WASM_PRIVATE int wasm__indirect_callee_matches(const wasm_module_t* mod, uint32_t type_idx,
                                              const wasm_module_t* call_mod, wasm_func_t* callee);

/* Reports that a host function left result index with another type than it declares. */
WASM_PRIVATE wasm_error_t wasm__host_result_mismatch(wasm_runtime_t* rt, uint32_t index);

/* Calls a host import of type ft, whose type indices belong to mod. Results start as typed
 * defaults, so a host may set only the payload, and must match ft when it returns. */
WASM_PRIVATE wasm_error_t wasm__invoke_host_func(wasm_module_t* mod, const wasm_functype_t* ft,
                                                 wasm_host_func_t host_func, const wasm_value_t* args,
                                                 wasm_value_t* results, void* userdata);

/* Calls func, a host import of mod of type ft, and pushes its results. args holds the slots of ft's parameters
 * just above rt->exec->sp. */
WASM_PRIVATE wasm_error_t wasm__call_host_from_stack(wasm_module_t* mod, const wasm_functype_t* ft,
                                                     const wasm_func_t* func, const wasm__slot_t* args);

#if !WASM_REGISTER_VM
WASM_PRIVATE wasm_error_t wasm__finish_call_frame(wasm_runtime_t* rt, uint32_t base_frame_sp);

WASM_PRIVATE wasm_error_t wasm__handle_exception_frames(wasm_runtime_t* rt, uint32_t base_frame_sp);
#endif

#endif /* WASM_SRC_EXEC_CALLS_H */
