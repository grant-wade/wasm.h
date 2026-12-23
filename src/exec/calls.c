#include "calls.h"
#include "../module.h"
#include <stdio.h>
#include "exceptions.h"
#include "frames.h"
#include "slots.h"
#include "stack.h"
#include "../internal/alloc.h"
#include "../link.h"
#include "../runtime.h"
#include "../types/canonical.h"
#include "../types/cross_module.h"
#include "../types/references.h"
#include "../validate/function.h"
#include "../values.h"
#include <string.h>


/* callee is a function of call_mod. */
static WASM__COLD int wasm__callee_type_matches(const wasm_module_t* mod, uint32_t type_idx,
                                               const wasm_module_t* call_mod, const wasm_func_t* callee) {
    const wasm_module_t* type_mod = call_mod;
    uint32_t callee_type = callee->type_idx;

    if (callee->is_import)
        (void)wasm__func_dynamic_type(call_mod, (uint32_t)(callee - call_mod->funcs), &type_mod, &callee_type);
    return wasm__type_is_subtype_across_modules(type_mod, callee_type, mod, type_idx);
}

WASM_PRIVATE int wasm__indirect_callee_matches(const wasm_module_t* mod, uint32_t type_idx,
                                              const wasm_module_t* call_mod, wasm_func_t* callee) {
    if (callee->matched_module == mod->identity && callee->matched_type == type_idx) return 1;
    if (!wasm__callee_type_matches(mod, type_idx, call_mod, callee)) return 0;
    callee->matched_module = mod->identity;
    callee->matched_type = type_idx;
    return 1;
}

WASM_PRIVATE WASM__COLD wasm_error_t wasm__host_result_mismatch(wasm_runtime_t* rt, uint32_t index) {
    WASM__SET_ERR(rt, WASM_ERR_TYPE_MISMATCH, "host function result %u does not match its declared type",
                  (unsigned)index);
    return WASM_ERR_TYPE_MISMATCH;
}

WASM_PRIVATE wasm_error_t wasm__invoke_host_func(wasm_module_t* mod,
                                                 const wasm_functype_t* ft,
                                                 wasm_host_func_t host_func,
                                                 const wasm_value_t* args,
                                                 wasm_value_t* results,
                                                 void* userdata) {
    wasm_error_t err;
    uint32_t i;

    if (!mod || !mod->rt || !ft || !host_func) return WASM_ERR_MALFORMED;
    for (i = 0; i < ft->num_results; i++) {
        const wasm_reftype_t* reftype = ft->result_reftypes ? &ft->result_reftypes[i] : NULL;

        results[i] = wasm__is_ref_type(ft->results[i]) ? wasm__typed_ref_null(ft->results[i], reftype)
                                                             : wasm__default_value(ft->results[i]);
    }
    mod->rt->nonresumable_depth++;
    err = host_func(mod, args, ft->num_params, results, ft->num_results, userdata);
    mod->rt->nonresumable_depth--;
    if (err != WASM_OK) return err;
    for (i = 0; i < ft->num_results; i++) {
        const wasm_reftype_t* reftype = ft->result_reftypes ? &ft->result_reftypes[i] : NULL;

        if (!wasm__runtime_value_matches_type(mod, &results[i], ft->results[i], reftype))
            return wasm__host_result_mismatch(mod->rt, i);
    }
    return WASM_OK;
}

WASM_PRIVATE WASM__NOINLINE wasm_error_t wasm__call_host_from_stack(wasm_module_t* mod,
                                               const wasm_functype_t* ft,
                                               const wasm_func_t* func,
                                               const wasm__slot_t* args) {
    wasm_runtime_t* rt = mod->rt;
    wasm__exec_stack_t* exec = rt->exec;
    wasm_value_t args_buf[16];
    wasm_value_t results_buf[8];
    wasm_value_t* call_args = args_buf;
    wasm_value_t* call_results = results_buf;
    uint32_t num_params = ft->num_params;
    wasm__gc_root_t root;
    wasm_error_t err = WASM_ERR_OOM;

    if (num_params > 8) call_args = (wasm_value_t*)wasm__malloc_array(&mod->rt->allocator, num_params, 2u * sizeof(wasm_value_t));
    if (ft->num_results > 8) call_results = (wasm_value_t*)wasm__malloc_array(&mod->rt->allocator, ft->num_results, sizeof(wasm_value_t));
    if (call_args && call_results) {
        wasm_value_t* host_args = call_args;

        wasm__values_from_slots(rt, ft->params, ft->param_reftypes, num_params, args, call_args);
        if (func->traces_params) {
            host_args = call_args + num_params;
            wasm__values_to_host(rt, call_args, host_args, num_params);
            wasm__gc_push_root(rt, &root, &call_args, &num_params);
            root.mirror = host_args;
        }
        err = wasm__invoke_host_func(mod, ft, func->host_func, host_args, call_results, func->host_userdata);
        if (func->traces_params) wasm__gc_pop_root(rt, &root);
        if (err == WASM_OK) err = wasm__values_from_host(rt, call_results, ft->num_results);
        if (err == WASM_OK) err = wasm__exec_stack_reserve(rt, exec, wasm__valtypes_slots(ft->results, ft->num_results));
        if (err == WASM_OK) exec->sp += wasm__slots_from_values(&exec->stack[exec->sp], call_results, ft->num_results);
    }
    if (call_args != args_buf) wasm__free(&mod->rt->allocator, call_args);
    if (call_results != results_buf) wasm__free(&mod->rt->allocator, call_results);
    return err;
}

