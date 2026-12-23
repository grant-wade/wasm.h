/*
 * regvm: a register-based executor for modules loaded by wasm.h.
 *
 * Include it after wasm.h with WASM_IMPL defined, then call regvm_call in place of wasm_call. It runs scalar code,
 * memory 0, tables, globals, calls, and host imports; functions that use anything else trap when called.
 *
 *   RV_TAIL     1 for one tail-calling function per op, 0 for computed goto
 *   RV_ACC      1 to read operands from the accumulators
 *   RV_FUSE     1 to fuse comparisons with branches and constant offsets with accesses
 *   RV_INLINE_COPY  1 to run small constant-size copies and fills in their handlers
 *   RV_PROFILE  1 to count op pairs, printed by regvm_print_profile
 */
#ifndef REGVM_H
#define REGVM_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "regvm_ops.h"

#ifndef RV_TAIL
#define RV_TAIL 1
#endif
#ifndef RV_ACC
#define RV_ACC 1
#endif
#ifndef RV_FUSE
#define RV_FUSE 1
#endif
#ifndef RV_INLINE_COPY
#define RV_INLINE_COPY 1
#endif
#ifndef RV_PROFILE
#define RV_PROFILE 0
#endif

#define RV_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define RV_COLD __attribute__((noinline, cold))
#define RV_NONE UINT32_MAX
#define RV_ERR_UNSUPPORTED ((wasm_error_t)1000)

typedef struct rv_func_t {
    const uint64_t* code;
    uint32_t frame_slots;
    uint32_t ret_slot;   /* frame slot that holds the return address */
    uint32_t zero_start; /* locals a call zeroes, rounded up to an even count */
    uint32_t zero_end;
    uint32_t num_words;
} rv_func_t;

typedef struct rv_vm_t {
    const size_t* interrupt;
    wasm__slot_t* stack_end;
    uint8_t* mem_data;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm_module_t* mod;
    wasm_memory_t* memory;
    rv_func_t* funcs;
    wasm__slot_t* stack;
    wasm_error_t err;
    const uint64_t* trap_pc;
    uint32_t num_unsupported;
    uint32_t num_funcs;
    uint64_t identity; /* of mod */
} rv_vm_t;

enum {
#define RV_NAME_X(n) RV_##n,
    RV_ALL_OPS
#undef RV_NAME_X
    RV_OP_COUNT
};

static void rv_load_memory(rv_vm_t* vm) {
    vm->mem_data = vm->memory ? vm->memory->data : NULL;
    vm->mem_size = vm->memory ? wasm__memory_byte_size(vm->memory) : 0;
}

static float rv_f32_of(uint32_t bits) {
    float v;
    memcpy(&v, &bits, 4);
    return v;
}

static double rv_f64_of(uint64_t bits) {
    double v;
    memcpy(&v, &bits, 8);
    return v;
}

static inline double rv_nan64(double r, double x, double y) {
    uint64_t a, b;
    if (!RV_UNLIKELY(r != r)) return r;
    memcpy(&a, &x, 8);
    memcpy(&b, &y, 8);
    return rv_f64_of(wasm__f64_result_bits(r, a, b));
}

static inline float rv_nan32(float r, float x, float y) {
    uint32_t a, b;
    if (!RV_UNLIKELY(r != r)) return r;
    memcpy(&a, &x, 4);
    memcpy(&b, &y, 4);
    return rv_f32_of(wasm__f32_result_bits(r, a, b));
}

static float rv_demote(double x) {
    uint64_t bits;
    memcpy(&bits, &x, 8);
    return rv_f32_of(wasm__f32_demote_bits(bits));
}

static double rv_promote(float x) {
    uint32_t bits;
    memcpy(&bits, &x, 4);
    return rv_f64_of(wasm__f64_promote_bits(bits));
}

static __attribute__((noinline)) wasm_error_t rv_host_call(rv_vm_t* vm, const wasm_func_t* func, wasm__slot_t* args) {
    const wasm_functype_t* ft = wasm__module_functype(vm->mod, func->type_idx);
    wasm_value_t values[16];
    wasm_value_t results[8];
    wasm_error_t err;

    if (ft->num_params > 16 || ft->num_results > 8) return RV_ERR_UNSUPPORTED;
    wasm__values_from_slots(vm->rt, ft->params, ft->param_reftypes, ft->num_params, args, values);
    err = wasm__invoke_host_func(vm->mod, ft, func->host_func, values, results, func->host_userdata);
    if (err == WASM_OK) wasm__slots_from_values(args, results, ft->num_results);
    rv_load_memory(vm);
    return err;
}

static __attribute__((noinline)) int64_t rv_grow(rv_vm_t* vm, uint64_t pages) {
    int64_t res = wasm_memory_grow(vm->mod, 0, pages);
    rv_load_memory(vm);
    return res;
}

static __attribute__((noinline)) int rv_copy(rv_vm_t* vm, uint64_t dst, uint64_t src, uint64_t len) {
    if (!vm->memory->is_64) {
        dst = (uint32_t)dst;
        src = (uint32_t)src;
        len = (uint32_t)len;
    }
    if (!wasm__range_in_bounds_u64(src, len, vm->mem_size) || !wasm__range_in_bounds_u64(dst, len, vm->mem_size))
        return 0;
    if (len) memmove(vm->mem_data + dst, vm->mem_data + src, (size_t)len);
    return 1;
}

static __attribute__((noinline)) int rv_fill(rv_vm_t* vm, uint64_t dst, uint64_t value, uint64_t len) {
    if (!vm->memory->is_64) {
        dst = (uint32_t)dst;
        len = (uint32_t)len;
    }
    if (!wasm__range_in_bounds_u64(dst, len, vm->mem_size)) return 0;
    if (len) memset(vm->mem_data + dst, (int)(value & 0xFFu), (size_t)len);
    return 1;
}

#if RV_PROFILE
static uint64_t rv_pairs[RV_OP_COUNT][RV_OP_COUNT];
static uint32_t rv_prev;
#define RV_COUNT(i) (rv_pairs[rv_prev][i]++, rv_prev = (uint32_t)(i))
#endif

#if RV_TAIL
#define RV_CC __attribute__((preserve_none))
#define RV_PARAMS                                                                                         \
    const uint64_t *pc, wasm__slot_t *fp, uint8_t *mem, uint64_t msize, rv_vm_t *vm, uint64_t a, double fa, \
        float sa
#define RV_ARGS pc, fp, mem, msize, vm, a, fa, sa
typedef RV_CC void (*rv_handler_t)(RV_PARAMS);
#if RV_PROFILE
static const rv_handler_t rv_handlers[RV_OP_COUNT];
#define RV_HANDLER() (RV_COUNT(pc[0]), rv_handlers[pc[0]])
#else
#define RV_HANDLER() ((rv_handler_t)(uintptr_t)pc[0])
#endif
#define RV_DISPATCH() __attribute__((musttail)) return RV_HANDLER()(RV_ARGS)
#define RV_NEXT(n)     \
    do {               \
        pc += (n);     \
        RV_DISPATCH(); \
    } while (0)
#define RV_TRAP(code)                                       \
    do {                                                    \
        a = (uint64_t)(int64_t)(code);                      \
        __attribute__((musttail)) return rv_trap(RV_ARGS);  \
    } while (0)
#define RV_EXIT() return
#define OP(name) static RV_CC void rv_op_##name(RV_PARAMS)

static RV_COLD RV_CC void rv_trap(RV_PARAMS) {
    (void)fp, (void)mem, (void)msize, (void)fa, (void)sa;
    vm->err = (wasm_error_t)(int64_t)a;
    vm->trap_pc = pc;
}

#include "regvm_handlers.inc"

static const rv_handler_t rv_handlers[RV_OP_COUNT] = {
#define RV_NAME_X(n) rv_op_##n,
    RV_ALL_OPS
#undef RV_NAME_X
};

static uint64_t rv_word(uint32_t op) {
    return RV_PROFILE ? op : (uint64_t)(uintptr_t)rv_handlers[op];
}

static __attribute__((noinline)) void rv_run(rv_vm_t* vm, const uint64_t* pc, wasm__slot_t* fp) {
    RV_HANDLER()(pc, fp, vm->mem_data, vm->mem_size, vm, 0, 0, 0);
}
#undef OP
#else
static const void* const* rv_labels;

#if RV_PROFILE
#define RV_DISPATCH()                \
    do {                             \
        RV_COUNT(pc[0]);             \
        goto* rv_labels[pc[0]];      \
    } while (0)
#else
#define RV_DISPATCH() goto*(const void*)(uintptr_t)pc[0]
#endif
#define RV_NEXT(n)     \
    do {               \
        pc += (n);     \
        RV_DISPATCH(); \
    } while (0)
#define RV_TRAP(code)                  \
    do {                               \
        a = (uint64_t)(int64_t)(code); \
        goto trap;                     \
    } while (0)
#define RV_EXIT() return
#define OP(name) rv_op_##name:

static __attribute__((noinline)) void rv_run(rv_vm_t* vm, const uint64_t* pc, wasm__slot_t* fp) {
    static const void* const labels[RV_OP_COUNT] = {
#define RV_NAME_X(n) &&rv_op_##n,
        RV_ALL_OPS
#undef RV_NAME_X
    };
    uint8_t* mem;
    uint64_t msize;
    uint64_t a = 0;
    double fa = 0;
    float sa = 0;

    if (!vm) {
        rv_labels = labels;
        return;
    }
    mem = vm->mem_data;
    msize = vm->mem_size;
    RV_DISPATCH();
#include "regvm_handlers.inc"
trap:
    vm->err = (wasm_error_t)(int64_t)a;
    vm->trap_pc = pc;
}

static uint64_t rv_word(uint32_t op) {
    if (!rv_labels) rv_run(NULL, NULL, NULL);
    return RV_PROFILE ? op : (uint64_t)(uintptr_t)rv_labels[op];
}
#undef OP
#endif

#include "regvm_translate.h"

#if RV_PROFILE
static const char* const rv_names[RV_OP_COUNT] = {
#define RV_NAME_X(n) #n,
    RV_ALL_OPS
#undef RV_NAME_X
};

static void rv_print_top(uint64_t total, int pairs, int count) {
    static uint64_t singles[RV_OP_COUNT];
    uint64_t limit = UINT64_MAX;
    uint32_t i, j;

    memset(singles, 0, sizeof(singles));
    for (i = 0; i < RV_OP_COUNT; i++)
        for (j = 0; j < RV_OP_COUNT; j++) singles[j] += rv_pairs[i][j];
    while (count-- > 0) {
        uint64_t best = 0;
        uint32_t bi = 0, bj = 0;
        for (i = 0; i < (pairs ? RV_OP_COUNT : 1); i++)
            for (j = 0; j < RV_OP_COUNT; j++) {
                uint64_t n = pairs ? rv_pairs[i][j] : singles[j];
                if (n > best && n < limit) best = n, bi = i, bj = j;
            }
        if (!best) break;
        limit = best;
        fprintf(stderr, "%6.2f%% %14llu  %s%s%s\n", 100.0 * (double)best / (double)total, (unsigned long long)best,
                pairs ? rv_names[bi] : "", pairs ? " + " : "", rv_names[bj]);
    }
}

static void regvm_print_profile(int count) {
    uint64_t total = 0;
    uint32_t i, j;

    for (i = 0; i < RV_OP_COUNT; i++)
        for (j = 0; j < RV_OP_COUNT; j++) total += rv_pairs[i][j];
    fprintf(stderr, "dispatches: %llu\n", (unsigned long long)total);
    if (!total) return;
    rv_print_top(total, 0, count);
    rv_print_top(total, 1, count);
}
#endif

static rv_vm_t* rv_open(wasm_module_t* mod) {
    rv_vm_t* vm = (rv_vm_t*)calloc(1, sizeof(*vm));
    uint32_t slots = mod->rt->main_stack.max_stack;
    uint32_t i;

    vm->rt = mod->rt;
    vm->mod = mod;
    vm->identity = mod->identity;
    vm->num_funcs = mod->num_funcs;
    vm->interrupt = &mod->rt->interrupt_requested;
    vm->memory = mod->num_memories > 0 ? wasm__memory_at(mod, 0) : NULL;
    vm->stack = (wasm__slot_t*)malloc((size_t)slots * sizeof(wasm__slot_t));
    vm->stack_end = vm->stack + slots;
    vm->funcs = (rv_func_t*)calloc(mod->num_funcs, sizeof(*vm->funcs));
    rv_load_memory(vm);
    for (i = 0; i < mod->num_funcs; i++)
        if (!mod->funcs[i].is_import) rv_translate(vm, i);
    return vm;
}

static void rv_close(rv_vm_t* vm) {
    uint32_t i;

    if (!vm) return;
    for (i = 0; i < vm->num_funcs; i++)
        if (vm->funcs[i].num_words) free((void*)(uintptr_t)vm->funcs[i].code);
    free(vm->funcs);
    free(vm->stack);
    free(vm);
}

/* As wasm_call_index, but does not check the types of args. */
static wasm_error_t regvm_call_index(wasm_module_t* mod, uint32_t index, const wasm_value_t* args, uint32_t num_args,
                                     wasm_value_t* results, uint32_t num_results) {
    static rv_vm_t* cached;
    static uint64_t stop[4];
    const wasm_functype_t* ft = wasm__module_functype(mod, mod->funcs[index].type_idx);
    const rv_func_t* f;
    uint64_t entry[3];
    rv_vm_t* vm;

    if (mod->funcs[index].is_import) return RV_ERR_UNSUPPORTED;
    if (num_args != ft->num_params || num_results < ft->num_results) return WASM_ERR_TYPE_MISMATCH;
    if (!cached || cached->mod != mod || cached->identity != mod->identity) {
        rv_close(cached);
        cached = rv_open(mod);
    }
    vm = cached;
    rv_load_memory(vm);
    wasm_runtime_clear_error(mod->rt);
    vm->err = WASM_OK;
    wasm__slots_from_values(vm->stack, args, num_args);
    stop[3] = rv_word(RV_halt);
    f = &vm->funcs[index];
    entry[0] = rv_word(RV_ret_call);
    entry[1] = (uint64_t)f->ret_slot << 16;
    entry[2] = (uint64_t)(uintptr_t)f;
    vm->stack[f->ret_slot].u64 = (uint64_t)(uintptr_t)(stop + 3);
    rv_run(vm, entry, vm->stack);
    if (vm->err != WASM_OK) {
        if (mod->rt->last_error != vm->err) WASM__SET_ERR(mod->rt, vm->err, "%s", wasm_error_string(vm->err));
        return vm->err;
    }
    wasm__values_from_slots(mod->rt, ft->results, ft->result_reftypes, ft->num_results, vm->stack, results);
    return WASM_OK;
}

/* As wasm_call. */
static wasm_error_t regvm_call(wasm_module_t* mod, const char* name, const wasm_value_t* args, uint32_t num_args,
                               wasm_value_t* results, uint32_t num_results) {
    wasm_export_kind_t kind;
    uint32_t index;

    if (!wasm_find_export(mod, name, &kind, &index) || kind != WASM_EXPORT_FUNC) return WASM_ERR_UNDEFINED_EXPORT;
    return regvm_call_index(mod, index, args, num_args, results, num_results);
}

#endif
