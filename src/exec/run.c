#include "run.h"
#include "../internal/config.h"
#include "atomic.h"
#include "bulk.h"
#include "calls.h"
#include "cont.h"
#include "exceptions.h"
#include "frames.h"
#include "gc.h"
#include "lower.h"
#include "ops.h"
#include "slots.h"
#include "stack.h"
#include "state.h"
#include "../atomics.h"
#include "../internal/gc_types.h"
#include "../link.h"
#include "../memory_internal.h"
#include "../module.h"
#include "../portable.h"
#include "../runtime.h"
#include "../simd/vector.h"
#include "../support.h"
#include "../types/canonical.h"
#include "../types/references.h"
#include "../validate/function.h"
#include "../values.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_MSC_VER) && defined(_M_X64)
#include <intrin.h>
#endif


/* WASM__OPAQUE(p) makes the compiler treat the variable p as one it knows nothing about. */
#if defined(__GNUC__) || defined(__clang__)
#define WASM__UNLIKELY(x) __builtin_expect(!!(x), 0)
#define WASM__OPAQUE(p) __asm__ volatile("" : "+r"(p))
#define WASM__UNREACHABLE() __builtin_unreachable()
#else
#define WASM__UNLIKELY(x) (x)
#define WASM__OPAQUE(p) ((void)0)
#if defined(_MSC_VER)
#define WASM__UNREACHABLE() __assume(0)
#else
#define WASM__UNREACHABLE() return 0
#endif
#endif

/* Return x if it is a NaN, else y if it is one, made quiet, else the positive canonical NaN: the NaN an operation on x
 * and y gives. */
static WASM__COLD float wasm__f32_nan(float x, float y) {
    float n = x != x ? x : y;
    uint32_t bits = 0x7FC00000u;

    if (n != n) {
        memcpy(&bits, &n, sizeof(bits));
        bits |= 0x00400000u;
    }
    memcpy(&n, &bits, sizeof(n));
    return n;
}

static WASM__COLD double wasm__f64_nan(double x, double y) {
    double n = x != x ? x : y;
    uint64_t bits = UINT64_C(0x7FF8000000000000);

    if (n != n) {
        memcpy(&bits, &n, sizeof(bits));
        bits |= UINT64_C(0x0008000000000000);
    }
    memcpy(&n, &bits, sizeof(n));
    return n;
}

/* Return r, computed from x and y, with the bits of a NaN set as above. */
WASM_INLINE float wasm__f32_checked(float r, float x, float y) {
    return WASM__UNLIKELY(r != r) ? wasm__f32_nan(x, y) : r;
}

WASM_INLINE double wasm__f64_checked(double r, double x, double y) {
    return WASM__UNLIKELY(r != r) ? wasm__f64_nan(x, y) : r;
}

/* The 16 bytes at dst and src may overlap. */
WASM_INLINE void wasm__op_copy16(void* dst, const void* src) {
    uint64_t words[2];

    memcpy(words, src, sizeof(words));
    memcpy(dst, words, sizeof(words));
}

/* As wasm__memory_byte_size. */
WASM_INLINE uint64_t wasm__op_memory_size(const wasm_memory_t* memory) {
    if (WASM__UNLIKELY(memory->is_shared)) return wasm__memory_byte_size(memory);
    return memory->pages * (memory->page_size ? memory->page_size : WASM_PAGE_SIZE);
}

/* Sets *lo and *hi to the product of x and y, which are signed if is_signed. */
WASM_INLINE void wasm__op_mul_wide(uint64_t x, uint64_t y, int is_signed, uint64_t* lo, uint64_t* hi) {
#if defined(__SIZEOF_INT128__)
    __extension__ typedef unsigned __int128 wide;
    wide product = (wide)x * y;

    *lo = (uint64_t)product;
    *hi = (uint64_t)(product >> 64);
#elif defined(_MSC_VER) && defined(_M_X64)
    *lo = _umul128(x, y, hi);
#else
    uint64_t low = (x & 0xFFFFFFFFu) * (y & 0xFFFFFFFFu);
    uint64_t cross = (x >> 32) * (y & 0xFFFFFFFFu) + (low >> 32);
    uint64_t middle = (x & 0xFFFFFFFFu) * (y >> 32) + (cross & 0xFFFFFFFFu);

    *lo = (middle << 32) | (low & 0xFFFFFFFFu);
    *hi = (x >> 32) * (y >> 32) + (cross >> 32) + (middle >> 32);
#endif
    if (is_signed) *hi -= ((x >> 63) ? y : 0u) + ((y >> 63) ? x : 0u);
}

WASM_INLINE int wasm__run_interrupted(const wasm_runtime_t* rt) {
#if defined(__GNUC__) || defined(__clang__)
    return __atomic_load_n(&rt->interrupt_requested, __ATOMIC_RELAXED) != 0u;
#else
    return *(const volatile size_t*)&rt->interrupt_requested != 0u;
#endif
}

static WASM__COLD wasm_error_t wasm__run_unaligned_atomic(wasm_runtime_t* rt) {
    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "unaligned atomic");
    return WASM_ERR_TRAP;
}

static WASM__COLD void wasm__run_null_function(wasm_runtime_t* rt) {
    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null function reference");
}

static WASM__COLD void wasm__run_null_reference(wasm_runtime_t* rt) {
    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null reference");
}

static WASM__COLD void wasm__run_null_descriptor(wasm_runtime_t* rt) {
    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null descriptor reference");
}

static WASM__COLD void wasm__run_cast_failure(wasm_runtime_t* rt) {
    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "cast failure");
}

static WASM__COLD void wasm__run_descriptor_failure(wasm_runtime_t* rt) {
    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "descriptor cast failure");
}

#ifndef NDEBUG
static WASM__COLD void wasm__run_bad_object(const wasm_gc_header_t* object) {
    fprintf(stderr, "operand %p of a GC instruction is not an object of its type\n", (const void*)object);
    abort();
}
#endif

/* Makes mod the module whose memory 0 the running handlers use. */
static void wasm__run_set_module(wasm_runtime_t* rt, const wasm_module_t* mod) {
    rt->memory0 = mod->num_memories > 0 ? wasm__memory_at(mod, 0) : NULL;
}

/* Must run after anything that can move rt's stack arrays or run code of another module, before handlers do.
 * rt->exec must hold a frame. */
static void wasm__run_sync(wasm_runtime_t* rt) {
    wasm__exec_stack_t* exec = rt->exec;

    rt->slots_end = exec->stack + exec->cap_stack;
    rt->last_frame = exec->call_frames + exec->cap_call_frames - 1u;
    wasm__run_set_module(rt, exec->call_frames[exec->call_frame_sp - 1u].func->module);
}

WASM_PRIVATE wasm_error_t wasm__run_push_frame(wasm_runtime_t* rt, wasm_func_t* func, uint32_t delta,
                                               const uint64_t* ret) {
    wasm__exec_stack_t* exec = rt->exec;
    wasm__call_frame_t* cf;
    wasm_error_t err;

    if (exec->call_frame_sp >= exec->max_call_frames) {
        WASM__SET_ERR(rt, WASM_ERR_CALL_STACK_EXHAUSTED, "call frame depth exceeded limit %u",
                      (unsigned)exec->max_call_frames);
        return WASM_ERR_CALL_STACK_EXHAUSTED;
    }
    if (func->is_import) return WASM_ERR_MALFORMED;
    if (!func->ops) {
        err = wasm__prepare_function(func->module, (uint32_t)(func - func->module->funcs));
        if (err != WASM_OK) return err;
    }
    if (func->num_slots > exec->max_stack - exec->sp) {
        WASM__SET_ERR(rt, WASM_ERR_STACK_OVERFLOW, "operand stack limit %u exceeded", (unsigned)exec->max_stack);
        return WASM_ERR_STACK_OVERFLOW;
    }
    if (func->max_label_depth > rt->max_labels) {
        WASM__SET_ERR(rt, WASM_ERR_CALL_STACK_EXHAUSTED, "function label depth %u exceeds limit %u",
                      (unsigned)func->max_label_depth, (unsigned)rt->max_labels);
        return WASM_ERR_CALL_STACK_EXHAUSTED;
    }
    err = wasm__exec_stack_reserve(rt, exec, func->num_slots);
    if (err == WASM_OK) err = wasm__exec_stack_reserve_frame(rt, exec);
    if (err != WASM_OK) return err;
    if (func->shifted_params > 0) {
        wasm__slot_t* shifted = &exec->stack[exec->sp + func->param_slots - func->shifted_params];

        memmove(shifted + WASM__WIDE_SCRATCH, shifted, func->shifted_params * sizeof(*shifted));
    }

    cf = &exec->call_frames[exec->call_frame_sp++];
    cf->pc = func->ops;
    cf->ret = ret;
    cf->func = func;
    cf->base = exec->sp;
    cf->delta = delta;
    if (func->zero_end > func->zero_start)
        memset(&exec->stack[cf->base + func->zero_start], 0,
               (func->zero_end - func->zero_start) * sizeof(*exec->stack));
    return WASM_OK;
}

/* Keeps the first slot at result, where a call left count results, for the accumulators. */
static void wasm__run_keep_result(wasm_runtime_t* rt, const wasm__slot_t* result, uint32_t count) {
    rt->call_result.u64 = count > 0 ? result->u64 : 0u;
}

/* Records that import, a host function of type type, yielded; returns WASM_ERR_TRAP if its call cannot be resumed. */
static WASM__COLD wasm_error_t wasm__run_host_yield(wasm_runtime_t* rt, const wasm_func_t* import,
                                                    const wasm_functype_t* type) {
    if (rt->nonresumable_depth > 0) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "host function yielded outside a resumable call");
        return WASM_ERR_TRAP;
    }
    rt->yield_module = import->module;
    rt->yield_type = type;
    WASM__SET_ERR(rt, WASM_YIELD, "%s", "host function yielded");
    return WASM_YIELD;
}

WASM_PRIVATE wasm_error_t wasm__run_host_func(wasm_runtime_t* rt, const wasm_func_t* import) {
    wasm__exec_stack_t* exec = rt->exec;
    const wasm_functype_t* type = wasm__module_functype(import->module, import->type_idx);
    uint32_t base = exec->sp;
    wasm_error_t err = wasm__call_host_from_stack(import->module, type, import, &exec->stack[base]);

    wasm__run_sync(rt);
    if (err == WASM_YIELD) return wasm__run_host_yield(rt, import, type);
    if (err == WASM_OK) {
        exec->sp = base;
        wasm__run_keep_result(rt, &exec->stack[base], type->num_results);
    }
    return err;
}

WASM_INLINE int wasm__is_32_bit(wasm_valtype_t type) {
    return type == WASM_TYPE_I32 || type == WASM_TYPE_F32;
}

/* Calls callee, whose is_scalar_host is set, from frame cf on the arguments delta slots into it, where it leaves the
 * results. The slots may have moved. */
static WASM__NOINLINE wasm_error_t wasm__run_call_scalar_host(wasm_runtime_t* rt, wasm__call_frame_t* cf,
                                                              const wasm_func_t* callee, uint32_t delta,
                                                              const uint64_t* next) {
    wasm__exec_stack_t* exec = rt->exec;
    const wasm_functype_t* type = &callee->module->types[callee->type_idx].of.func;
    const uint32_t num_params = type->num_params;
    const uint32_t num_results = type->num_results;
    const uint32_t base = cf->base + delta;
    wasm__slot_t* s = &exec->stack[base];
    wasm_value_t args[WASM__SCALAR_HOST_VALUES];
    wasm_value_t results[WASM__SCALAR_HOST_VALUES];
    wasm_error_t err;
    uint32_t i;

    cf->pc = next;
    exec->call_frame_sp = (uint32_t)(cf - exec->call_frames) + 1u;
    exec->sp = base;
    for (i = 0; i < num_params; i++) {
        args[i].type = type->params[i];
        args[i].of.i64 = 0;
        if (wasm__is_32_bit(type->params[i]))
            args[i].of.i32 = wasm__slot_i32(&s[i]);
        else
            args[i].of.i64 = wasm__slot_i64(&s[i]);
    }
    for (i = 0; i < num_results; i++) {
        results[i].type = type->results[i];
        results[i].of.i64 = 0;
    }
    rt->nonresumable_depth++;
    err = callee->host_func(callee->module, args, num_params, results, num_results, callee->host_userdata);
    rt->nonresumable_depth--;
    wasm__run_sync(rt);
    if (WASM__UNLIKELY(err != WASM_OK)) {
        if (err == WASM_YIELD) err = wasm__run_host_yield(rt, callee, type);
        if (err == WASM_YIELD) rt->resume_pc = next;
        return err;
    }
    s = &exec->stack[base];
    for (i = 0; i < num_results; i++) {
        if (WASM__UNLIKELY(results[i].type != type->results[i])) return wasm__host_result_mismatch(rt, i);
        if (wasm__is_32_bit(type->results[i]))
            wasm__slot_set_i32(&s[i], results[i].of.i32);
        else
            wasm__slot_set_i64(&s[i], results[i].of.i64);
    }
    wasm__run_keep_result(rt, s, num_results);
    return WASM_OK;
}

/* Replaces callee, if it is an import of a Wasm function, with that function; returns 0 if it is a host function. */
static int wasm__run_resolve(wasm_func_t** callee) {
    wasm_module_t* mod = (*callee)->module;
    uint32_t func_idx = (uint32_t)(*callee - mod->funcs);

    if (!wasm__linked_func_resolve(&mod, &func_idx)) return 0;
    *callee = &mod->funcs[func_idx];
    return 1;
}

/* Calls callee from frame cf on the arguments delta slots into it. Returns WASM_OK after a host function
 * returns, or WASM__ERR_CALL_FRAME with a frame for a Wasm function on top. Both arrays may have moved. */
static WASM__NOINLINE wasm_error_t wasm__run_call(wasm_runtime_t* rt, wasm__call_frame_t* cf, wasm_func_t* callee,
                                                  uint32_t delta, const uint64_t* next) {
    wasm__exec_stack_t* exec = rt->exec;
    const wasm_module_t* mod = cf->func->module;
    wasm_error_t err;

    cf->pc = next;
    exec->call_frame_sp = (uint32_t)(cf - exec->call_frames) + 1u;
    exec->sp = cf->base + delta;
    if (callee->is_import && !wasm__run_resolve(&callee)) {
        err = wasm__run_host_func(rt, callee);
        if (err == WASM_YIELD) rt->resume_pc = next;
        return err;
    }
    err = wasm__run_push_frame(rt, callee, delta, callee->module == mod ? next : rt->ret_reload);
    wasm__run_sync(rt);
    return err == WASM_OK ? WASM__ERR_CALL_FRAME : err;
}

/* As wasm__run_call, in place of frame cf on slots argument slots from slot src, with a host function's results at
 * the frame's base. Returns WASM__ERR_RETURN_FRAME with rt->run_error set if cf is gone but its callee failed. */
static WASM__NOINLINE wasm_error_t wasm__run_tail_call(wasm_runtime_t* rt, wasm__call_frame_t* cf,
                                                       wasm_func_t* callee, uint32_t src, uint32_t slots,
                                                       const uint64_t* next) {
    wasm__exec_stack_t* exec = rt->exec;
    const wasm_module_t* mod = cf->func->module;
    const uint64_t* ret = cf->ret;
    uint32_t base = cf->base;
    uint32_t delta = cf->delta;

    cf->pc = next;
    exec->call_frame_sp = (uint32_t)(cf - exec->call_frames) + 1u;
    if (callee->is_import && !wasm__run_resolve(&callee)) {
        const wasm_functype_t* type = wasm__module_functype(callee->module, callee->type_idx);
        wasm_error_t err;

        exec->sp = base + src;
        err = wasm__run_host_func(rt, callee);
        if (err == WASM_OK)
            memmove(&exec->stack[base], &exec->stack[base + src],
                    wasm__valtypes_slots(type->results, type->num_results) * sizeof(*exec->stack));
        if (err == WASM_YIELD) {
            exec->sp = base;
            rt->resume_pc = rt->ret_yielded;
        }
        if (err == WASM__ERR_EXCEPTION) {
            exec->sp = base;
            exec->call_frame_sp--;
            rt->run_error = err;
            return WASM__ERR_RETURN_FRAME;
        }
        return err;
    }
    if (slots > 0) memmove(&exec->stack[base], &exec->stack[base + src], slots * sizeof(*exec->stack));
    if (callee->module != mod && ret != rt->ret_exit && ret != rt->ret_cont) ret = rt->ret_reload;
    exec->sp = base;
    exec->call_frame_sp--;
    rt->run_error = wasm__run_push_frame(rt, callee, delta, ret);
    if (rt->run_error != WASM_OK) return WASM__ERR_RETURN_FRAME;
    wasm__run_sync(rt);
    return WASM__ERR_CALL_FRAME;
}

static WASM__NOINLINE void wasm__run_set_global(wasm_runtime_t* rt, wasm_global_t* global, const wasm__slot_t* s) {
    wasm__global_set_value(global, wasm__value_from_slot(rt, global->type, &global->ref_type, s));
}

static WASM__NOINLINE void wasm__run_set_elem(wasm_runtime_t* rt, const wasm_table_t* table, uint64_t index,
                                              const wasm__slot_t* s) {
    table->elems[index] = wasm__value_from_slot(rt, table->reftype, &table->reftype_info, s);
}

static wasm_error_t wasm__run_ref_func(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_module_t* mod = rt->exec->call_frames[rt->exec->call_frame_sp - 1u].func->module;
    uint32_t func_idx = (uint32_t)(pc[1] >> 32);
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    wasm_value_t value;
    wasm_error_t err;

    if (mod->funcs[func_idx].funcref_id != UINT32_MAX) {
        wasm__slot_set_funcref(s, mod->funcs[func_idx].funcref_id);
        return WASM_OK;
    }
    err = wasm__make_funcref(mod, func_idx, &value);
    if (err == WASM_OK) wasm__slot_from_value(s, &value);
    return err;
}

/* memmove, for sizes that are often small. */
WASM_INLINE void wasm__run_move(uint8_t* dst, const uint8_t* src, uint64_t n) {
    if (n > 16u) {
        memmove(dst, src, (size_t)n);
    } else if (n >= 8u) {
        uint64_t first = wasm__load_le64(src);
        uint64_t last = wasm__load_le64(src + n - 8u);

        wasm__store_le64(dst, first);
        wasm__store_le64(dst + n - 8u, last);
    } else if (n >= 4u) {
        uint32_t first = wasm__load_le32(src);
        uint32_t last = wasm__load_le32(src + n - 4u);

        wasm__store_le32(dst, first);
        wasm__store_le32(dst + n - 4u, last);
    } else if (n > 0) {
        uint8_t first = src[0];
        uint8_t middle = src[n / 2u];
        uint8_t last = src[n - 1u];

        dst[0] = first;
        dst[n / 2u] = middle;
        dst[n - 1u] = last;
    }
}

static wasm_error_t wasm__run_copy(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_memory_t* memory = rt->memory0;
    uint64_t size = wasm__memory_byte_size(memory);
    uint64_t dst = wasm__slot_index(&fp[(uint16_t)pc[1]], memory->is_64);
    uint64_t src = wasm__slot_index(&fp[(uint16_t)(pc[1] >> 16)], memory->is_64);
    uint64_t len = wasm__slot_index(&fp[(uint16_t)(pc[1] >> 32)], memory->is_64);
    wasm_error_t err;

    if (!wasm__range_in_bounds_u64(src, len, size) || !wasm__range_in_bounds_u64(dst, len, size))
        return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, len / WASM__FUEL_BYTES_PER_UNIT);
    if (err == WASM_OK && len > 0) memmove(memory->data + dst, memory->data + src, (size_t)len);
    return err;
}

static wasm_error_t wasm__run_copy_n(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_memory_t* to = (const wasm_memory_t*)(uintptr_t)pc[2];
    const wasm_memory_t* from = (const wasm_memory_t*)(uintptr_t)pc[3];
    uint64_t dst = wasm__slot_index(&fp[(uint16_t)pc[1]], to->is_64);
    uint64_t src = wasm__slot_index(&fp[(uint16_t)(pc[1] >> 16)], from->is_64);
    uint64_t len = wasm__slot_index(&fp[(uint16_t)(pc[1] >> 32)], to->is_64 && from->is_64);
    wasm_error_t err;

    if (!wasm__range_in_bounds_u64(src, len, wasm__memory_byte_size(from)) ||
        !wasm__range_in_bounds_u64(dst, len, wasm__memory_byte_size(to)))
        return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, len / WASM__FUEL_BYTES_PER_UNIT);
    if (err == WASM_OK && len > 0) memmove(to->data + dst, from->data + src, (size_t)len);
    return err;
}

static wasm_error_t wasm__run_fill_memory(wasm_runtime_t* rt, const wasm__slot_t* fp, const uint64_t* pc,
                                          const wasm_memory_t* memory) {
    uint64_t dst = wasm__slot_index(&fp[(uint16_t)pc[1]], memory->is_64);
    uint32_t value = wasm__slot_u32(&fp[(uint16_t)(pc[1] >> 16)]);
    uint64_t len = wasm__slot_index(&fp[(uint16_t)(pc[1] >> 32)], memory->is_64);
    wasm_error_t err;

    if (!wasm__range_in_bounds_u64(dst, len, wasm__memory_byte_size(memory))) return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, len / WASM__FUEL_BYTES_PER_UNIT);
    if (err == WASM_OK && len > 0) memset(memory->data + dst, (int)(value & 0xFFu), (size_t)len);
    return err;
}

static wasm_error_t wasm__run_fill(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    return wasm__run_fill_memory(rt, fp, pc, rt->memory0);
}

static wasm_error_t wasm__run_fill_n(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    return wasm__run_fill_memory(rt, fp, pc, (const wasm_memory_t*)(uintptr_t)pc[2]);
}

/* index is memory's in the running module. */
static wasm_error_t wasm__run_grow_memory(wasm_runtime_t* rt, wasm__slot_t* s, const wasm_memory_t* memory,
                                          uint32_t index) {
    uint64_t pages = wasm__slot_index(s, memory->is_64);
    uint64_t units = wasm__grow_units(memory, pages);
    wasm_error_t err = wasm__charge_fuel(rt, units);
    int64_t old;

    if (err != WASM_OK) return err;
    old = wasm_memory_grow(rt->exec->call_frames[rt->exec->call_frame_sp - 1u].func->module, index, pages);
    if (old < 0) wasm__refund_fuel(rt, units);
    wasm__slot_set_index(s, (uint64_t)old, memory->is_64);
    return WASM_OK;
}

static wasm_error_t wasm__run_grow(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    return wasm__run_grow_memory(rt, &fp[(uint32_t)pc[1]], rt->memory0, 0);
}

static wasm_error_t wasm__run_grow_n(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    return wasm__run_grow_memory(rt, &fp[(uint32_t)pc[1]], (const wasm_memory_t*)(uintptr_t)pc[2],
                                 (uint32_t)(pc[1] >> 32));
}

/* Handlers share pc, fp (slot 0 of the frame), cf (its record), mem and msize (memory 0), and the accumulators a
 * (i32, i64, and references), fa (f64), sa (f32), and with WASM__VEC_ACC va (v128). */
#if WASM__VEC_ACC
#define WASM__CLEAR_VEC() va = WASM__VEC_SPLAT8(0)
#else
#define WASM__CLEAR_VEC() ((void)0)
#endif
#define WASM__W0 ((uint16_t)w)
#define WASM__W1 ((uint16_t)(w >> 16))
#define WASM__W2 ((uint16_t)(w >> 32))
#define WASM__W3 ((uint16_t)(w >> 48))
#define WASM__WU ((uint32_t)(w >> 32))
#define WASM__WI ((int64_t)w >> 32)
#define WASM__U(i) (fp[i].u64)

/* Read and write the v128 in slot i and the next one. */
#define WASM__VL(i) wasm__vec_load((const uint8_t*)&fp[i])
#if WASM__VEC_ACC
#define WASM__VS(i, v) wasm__vec_store((uint8_t*)&fp[i], va = (v))
#else
#define WASM__VS(i, v) wasm__vec_store((uint8_t*)&fp[i], v)
#endif
/* Copy the v128 at p to slot i and the next one, and back. wasm__run_loop must use these, not wasm__vec_t: 32-bit MSVC
 * without optimization overwrites the frame register of a function with 16-byte aligned locals. */
#if WASM__VEC_ACC
#define WASM__GET_V128(i, p) WASM__VS(i, wasm__vec_load((const uint8_t*)(p)))
#else
#define WASM__GET_V128(i, p) wasm__op_copy16(&fp[i], p)
#endif
#define WASM__PUT_V128(p, i) wasm__op_copy16(p, &fp[i])

#define WASM__SET_i(i, v) WASM__U(i) = a = (v)
#define WASM__SET_f32(i, v) (sa = (v), wasm__slot_set_f32(&fp[i], sa))
#define WASM__SET_f64(i, v) (fp[i].f64 = fa = (v))
#define WASM__SET_b32(i, v)            \
    do {                               \
        uint32_t bits_ = (v);          \
        WASM__U(i) = bits_;            \
        memcpy(&sa, &bits_, 4);        \
    } while (0)
#define WASM__SET_b64(i, v)            \
    do {                               \
        uint64_t bits_ = (v);          \
        WASM__U(i) = bits_;            \
        memcpy(&fa, &bits_, 8);        \
    } while (0)

#define WASM__DIV0(y) \
    if (WASM__UNLIKELY((y) == 0)) WASM__TRAP_OP(WASM_ERR_DIV_BY_ZERO)
#define WASM__TRUNC(fn, T)                   \
    T v_;                                    \
    wasm_error_t err_ = fn((double)x, &v_);  \
    if (WASM__UNLIKELY(err_ != WASM_OK)) WASM__TRAP_OP(err_)

#define WASM__NEXT(n)     \
    do {                  \
        pc += (n);        \
        WASM__DISPATCH(); \
    } while (0)
/* Whether handlers of the same kind share the code they end with. */
#define WASM__SHARES_CODE (WASM__DISPATCH_MODE == WASM__DISPATCH_SWITCH)
#if WASM__SHARES_CODE
/* Makes name the same op as the one after it, which reads from its slot the operand that name reads from an accumulator. */
#define WASM__SAME_OP(name) WASM__OP(name)
/* Defines the ops that are the same as others with WASM__SHARES_CODE. */
#define WASM__OWN_CODE(ops)
#define WASM__JUMP(poll) \
    do {                 \
        (void)w;         \
        goto jump;       \
    } while (0)
#define WASM__SHARED_CALL(label, body, slots, ret) \
    do {                                           \
        call_func = callee;                        \
        call_up = (slots);                         \
        call_next = (ret);                         \
        goto label;                                \
    } while (0)
#define WASM__SHARED_C_OP(label, body, fn, len) \
    do {                                        \
        c_fn = (fn);                            \
        c_len = (uint32_t)(len);                \
        goto label;                             \
    } while (0)
#else
#define WASM__SAME_OP(name)
#define WASM__OWN_CODE(ops) ops
#define WASM__JUMP(poll)                 \
    do {                                 \
        pc += WASM__WI;                  \
        if (poll) WASM__POLL();          \
        WASM__DISPATCH();                \
    } while (0)
#define WASM__SHARED_CALL(label, body, slots, ret) \
    do {                                           \
        const uint32_t up = (slots);               \
        const uint64_t* const next = (ret);        \
        body                                       \
    } while (0)
#define WASM__SHARED_C_OP(label, body, fn, len) \
    do {                                        \
        const wasm__c_op_t c_fn = (fn);         \
        const uint32_t c_len = (uint32_t)(len); \
        body                                    \
    } while (0)
#endif
/* Stops before the op at pc, the first of a loop or function, if the host asked for it. */
#define WASM__POLL() \
    if (WASM__UNLIKELY(wasm__run_interrupted(rt))) WASM__INTERRUPTED()
#define WASM__TRAP_OP(code)            \
    do {                               \
        rt->run_error = (code);        \
        WASM__STOP();                  \
    } while (0)
#define WASM__LOAD_MEMORY()                                                  \
    do {                                                                     \
        mem = rt->memory0 ? rt->memory0->data : NULL;                        \
        msize = rt->memory0 ? wasm__op_memory_size(rt->memory0) : 0u;        \
    } while (0)
#define WASM__TOP_FRAME() (&rt->exec->call_frames[rt->exec->call_frame_sp - 1u])
/* Loads the registers from cf, the top frame. */
#define WASM__LOAD_FRAME()                       \
    do {                                         \
        fp = rt->exec->stack + cf->base;         \
        pc = cf->pc;                             \
        WASM__LOAD_MEMORY();                     \
    } while (0)
#define WASM__LOAD_RESULT()                      \
    do {                                         \
        uint32_t low_;                           \
        a = rt->call_result.u64;                 \
        low_ = (uint32_t)a;                      \
        memcpy(&fa, &a, 8);                      \
        memcpy(&sa, &low_, 4);                   \
        WASM__CLEAR_VEC();                       \
    } while (0)
/* Runs enter32 or enter64 at pc: W0 = the global, W1 = W0 + WI, which becomes the global's value or, if below the last
 * word, traps. */
#define WASM__ENTER_FRAME(T)                                         \
    do {                                                             \
        const uint64_t w = pc[1];                                    \
        T* const cell = (T*)(uintptr_t)pc[2];                        \
        const T old = *cell;                                         \
        const T sum = (T)(old + (T)(uint64_t)WASM__WI);              \
        WASM__U(WASM__W0) = old;                                     \
        WASM__U(WASM__W1) = a = sum;                                 \
        if (WASM__UNLIKELY(sum < (T)pc[3])) WASM__TRAP_OP(WASM_ERR_UNREACHABLE); \
        *cell = sum;                                                 \
        WASM__NEXT(4);                                               \
    } while (0)
/* Starts callee, whose frame cf and fp are at, with run at its first op. */
#define WASM__START(run)                                            \
    do {                                                            \
        wasm__slot_t* zero_ = fp + callee->zero_start;              \
        wasm__slot_t* const zero_end_ = fp + callee->zero_end;      \
        while (zero_ < zero_end_) {                                 \
            zero_[0].u64 = 0;                                       \
            zero_[1].u64 = 0;                                       \
            zero_ += 2;                                             \
            WASM__OPAQUE(zero_);                                 \
        }                                                           \
        pc = callee->ops;                                           \
        WASM__POLL();                                               \
        run;                                                        \
    } while (0)
/* Starts the function of cf, a frame wasm__run_push_frame made. */
#define WASM__START_FRAME()    \
    do {                       \
        WASM__LOAD_FRAME();    \
        fa = 0;                \
        sa = 0;                \
        WASM__CLEAR_VEC();     \
        WASM__POLL();          \
        WASM__DISPATCH();      \
    } while (0)
#define WASM__RETURN()       \
    do {                     \
        pc = cf->ret;        \
        fp -= cf->delta;     \
        cf--;                \
        WASM__DISPATCH();    \
    } while (0)

/* Handles name, an op of len words, by calling fn, a wasm__c_op_t. On WASM_ERR_OUT_OF_FUEL and WASM_ERR_INTERRUPTED,
 * which fn must return before it has an effect unless it sets rt->resume_pc, the call stops, and resuming it runs the
 * op again or goes on at rt->resume_pc. */
#define WASM__C_OP(name, fn, len) \
    WASM__OP(name) { WASM__SHARED_C_OP(c_op, WASM__C_OP_BODY, fn, len); }
/* As WASM__C_OP, for an op after which another frame goes on, or this one at another op. */
#define WASM__FRAME_OP(name, fn) \
    WASM__OP(name) { WASM__SHARED_C_OP(frame_op, WASM__FRAME_OP_BODY, fn, 0); }

/* Calls c_fn for the op at pc. */
#define WASM__RUN_C_FN()                                                         \
    do {                                                                         \
        cf->pc = pc + 1;                                                         \
        rt->exec->call_frame_sp = (uint32_t)(cf - rt->exec->call_frames) + 1u;   \
        rt->exec->sp = cf->base + cf->func->num_slots;                           \
        rt->run_error = c_fn(rt, fp, pc);                                        \
    } while (0)
#define WASM__C_OP_BODY                                                          \
    WASM__RUN_C_FN();                                                            \
    cf = WASM__TOP_FRAME();                                                      \
    if (WASM__UNLIKELY(rt->run_error != WASM_OK)) WASM__C_OP_STOPPED();          \
    fp = rt->exec->stack + cf->base;                                             \
    WASM__LOAD_MEMORY();                                                         \
    a = 0;                                                                       \
    fa = 0;                                                                      \
    sa = 0;                                                                      \
    WASM__CLEAR_VEC();                                                           \
    WASM__NEXT(c_len);
#define WASM__FRAME_OP_BODY                                                      \
    (void)c_len;                                                                 \
    WASM__RUN_C_FN();                                                            \
    cf = WASM__TOP_FRAME();                                                      \
    if (WASM__UNLIKELY(rt->run_error != WASM__ERR_RESUME_FRAME)) WASM__C_OP_STOPPED(); \
    wasm__run_sync(rt);                                                          \
    WASM__LOAD_FRAME();                                                          \
    WASM__DISPATCH();
#define WASM__NEW_SLOW_BODY                                                      \
    WASM__RUN_C_FN();                                                            \
    if (WASM__UNLIKELY(rt->run_error != WASM_OK)) WASM__C_OP_STOPPED();          \
    a = WASM__U((uint16_t)pc[1]);                                                \
    fa = 0;                                                                      \
    sa = 0;                                                                      \
    WASM__CLEAR_VEC();                                                           \
    WASM__NEXT(c_len);
/* Bodies of the calls of callee, whose frame is up slots above fp, to return to next: of any function, and of one of
 * the running module whose frame there is room for. */
#define WASM__CALL_OUT_BODY                                                      \
    {                                                                            \
        const wasm_error_t err_ = callee->is_scalar_host                         \
                                      ? wasm__run_call_scalar_host(rt, cf, callee, up, next) \
                                      : wasm__run_call(rt, cf, callee, up, next); \
        cf = WASM__TOP_FRAME();                                                  \
        if (err_ == WASM__ERR_CALL_FRAME) WASM__START_FRAME();                   \
        if (WASM__UNLIKELY(err_ != WASM_OK)) WASM__TRAP_OP(err_);                \
        WASM__LOAD_FRAME();                                                      \
        WASM__LOAD_RESULT();                                                     \
        WASM__DISPATCH();                                                        \
    }
#define WASM__BODY_enter WASM__PUSH_AND(WASM__DISPATCH())
#define WASM__BODY_enter_framed WASM__PUSH_AND(WASM__ENTER_FRAME(uint64_t))
#define WASM__PUSH_AND(run)                                                      \
    cf->pc = next;                                                               \
    cf[1].ret = next;                                                            \
    cf[1].func = callee;                                                         \
    cf[1].base = cf->base + up;                                                  \
    cf[1].delta = up;                                                            \
    cf++;                                                                        \
    fp += up;                                                                    \
    WASM__START(run);

/* Bodies of the handlers that end or retry an op. */
#define WASM__STOP_BODY                                                          \
    cf->pc = pc + 1;                                                             \
    rt->exec->call_frame_sp = (uint32_t)(cf - rt->exec->call_frames) + 1u;       \
    WASM__LEAVE();
#define WASM__INTERRUPTED_BODY                                                   \
    rt->resume_pc = pc;                                                          \
    (void)wasm__runtime_take_interrupt(rt);                                      \
    WASM__TRAP_OP(WASM_ERR_INTERRUPTED);
#define WASM__C_OP_STOPPED_BODY                                                  \
    if (rt->run_error == WASM__ERR_CALL_FRAME) {                                 \
        wasm__run_sync(rt);                                                      \
        WASM__START_FRAME();                                                     \
    }                                                                            \
    if (rt->run_error == WASM__ERR_RESUME_FRAME) {                               \
        wasm__run_sync(rt);                                                      \
        WASM__LOAD_FRAME();                                                      \
        WASM__LOAD_RESULT();                                                     \
        WASM__DISPATCH();                                                        \
    }                                                                            \
    if (!rt->resume_pc && (rt->run_error == WASM_ERR_OUT_OF_FUEL || rt->run_error == WASM_ERR_INTERRUPTED))  \
        rt->resume_pc = pc;                                                      \
    WASM__LEAVE();
/* As WASM__OUT_OF_BOUNDS_BODY, for an access marked at the word after the op's first. */
#define WASM__OUT_OF_BOUNDS_NEXT_BODY                                            \
    if (mem != rt->memory0->data || msize != wasm__memory_byte_size(rt->memory0)) { \
        WASM__LOAD_MEMORY();                                                     \
        WASM__DISPATCH();                                                        \
    }                                                                            \
    pc++;                                                                        \
    WASM__TRAP_OP(WASM_ERR_OUT_OF_BOUNDS);
#define WASM__OUT_OF_BOUNDS_BODY                                                 \
    if (mem != rt->memory0->data || msize != wasm__memory_byte_size(rt->memory0)) { \
        WASM__LOAD_MEMORY();                                                     \
        WASM__DISPATCH();                                                        \
    }                                                                            \
    WASM__TRAP_OP(WASM_ERR_OUT_OF_BOUNDS);

#if WASM__DISPATCH_MODE == WASM__DISPATCH_TAIL
#if __has_attribute(preserve_none)
#define WASM__RUN_CC __attribute__((preserve_none))
#else
#define WASM__RUN_CC
#endif
#define WASM__RUN_PARAMS                                                                                      \
    const uint64_t *pc, wasm__slot_t *fp, wasm__call_frame_t *cf, uint8_t *mem, uint64_t msize,               \
        wasm_runtime_t *rt, uint64_t a, double fa, float sa, wasm__vec_t va
#define WASM__RUN_ARGS pc, fp, cf, mem, msize, rt, a, fa, sa, va
#define WASM__UNUSED_ARGS() ((void)pc, (void)fp, (void)cf, (void)mem, (void)msize, (void)rt, (void)a, (void)fa, (void)sa, (void)va)
typedef WASM__RUN_CC void (*wasm__handler_t)(WASM__RUN_PARAMS);
#define WASM__DISPATCH() __attribute__((musttail)) return ((wasm__handler_t)(uintptr_t)pc[0])(WASM__RUN_ARGS)
#define WASM__STOP() __attribute__((musttail)) return wasm__run_stop(WASM__RUN_ARGS)
#define WASM__INTERRUPTED() __attribute__((musttail)) return wasm__run_stop_interrupted(WASM__RUN_ARGS)
#define WASM__OUT_OF_BOUNDS() __attribute__((musttail)) return wasm__run_out_of_bounds(WASM__RUN_ARGS)
#define WASM__OUT_OF_BOUNDS_NEXT() __attribute__((musttail)) return wasm__run_out_of_bounds_next(WASM__RUN_ARGS)
#define WASM__C_OP_STOPPED() __attribute__((musttail)) return wasm__run_c_op_stopped(WASM__RUN_ARGS)
/* Runs the op at pc with the handler of name, which must come before in the source. */
#define WASM__HAND_TO(name) __attribute__((musttail)) return wasm__op_##name(WASM__RUN_ARGS)
#define WASM__LEAVE()        \
    do {                     \
        WASM__UNUSED_ARGS(); \
        return;              \
    } while (0)
#define WASM__OP(name) static WASM__RUN_CC void wasm__op_##name(WASM__RUN_PARAMS)

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#if !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmaybe-musttail-local-addr"
#endif

static WASM__COLD WASM__RUN_CC void wasm__run_stop(WASM__RUN_PARAMS) {
    WASM__STOP_BODY
}

static WASM__COLD WASM__RUN_CC void wasm__run_stop_interrupted(WASM__RUN_PARAMS) {
    WASM__INTERRUPTED_BODY
}

static WASM__COLD WASM__RUN_CC void wasm__run_out_of_bounds(WASM__RUN_PARAMS) {
    WASM__OUT_OF_BOUNDS_BODY
}

static WASM__COLD WASM__RUN_CC void wasm__run_out_of_bounds_next(WASM__RUN_PARAMS) {
    WASM__OUT_OF_BOUNDS_NEXT_BODY
}

static WASM__COLD WASM__RUN_CC void wasm__run_c_op_stopped(WASM__RUN_PARAMS) {
    WASM__C_OP_STOPPED_BODY
}

#else /* one function holds every handler, or with WASM__DISPATCH_SWITCH each of a few holds some */
#define WASM__STOP() goto stop
#define WASM__INTERRUPTED() goto interrupted
#define WASM__OUT_OF_BOUNDS() goto out_of_bounds
#define WASM__OUT_OF_BOUNDS_NEXT() goto out_of_bounds_next
#define WASM__C_OP_STOPPED() goto c_op_stopped
#define WASM__LEAVE() return 0
#if WASM__DISPATCH_MODE == WASM__DISPATCH_GOTO
/* Without the empty statement clang takes minutes to compile wasm__run_loop. */
#define WASM__DISPATCH()                      \
    do {                                      \
        __asm__ volatile("");                 \
        goto*(const void*)(uintptr_t)pc[0];   \
    } while (0)
#define WASM__OP(name) wasm__op_##name:
#define WASM__HAND_TO(name) goto wasm__op_##name
#else
#define WASM__DISPATCH() goto dispatch
#define WASM__OP(name) case WASM__OP_##name:
#define WASM__HAND_TO(name)   \
    do {                      \
        op = WASM__OP_##name; \
        goto run_op;          \
    } while (0)
#endif
#if defined(__GNUC__) || defined(__clang__)
/* With -Wuninitialized on, clang takes minutes to analyze wasm__run_loop. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wuninitialized"
#pragma GCC diagnostic ignored "-Wunused-label"
#elif defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4102) /* the vector handlers need only some of the labels */
#pragma optimize("t", on)
#endif

#if WASM__DISPATCH_MODE == WASM__DISPATCH_GOTO
/* Runs from pc in frame cf, rt->call_result in the accumulators, until the frames above the host's caller are gone or
 * one stops. If rt is NULL, returns the addresses of the handlers instead, where dispatch uses them. */
#if defined(__GNUC__) && !defined(__clang__)
/* GCC takes twice as long to compile wasm__run_loop with these passes, for code that is no faster. */
__attribute__((optimize("no-tree-fre", "no-schedule-insns", "no-schedule-insns2")))
#endif
static WASM__NOINLINE const void* const* wasm__run_loop(wasm_runtime_t* rt, wasm__call_frame_t* cf,
                                                        const uint64_t* pc) {
    static const void* const labels[WASM__OP_COUNT] = {
#define WASM__OP_NAME(n) &&wasm__op_##n,
        WASM__ALL_OPS
#undef WASM__OP_NAME
    };
    wasm__slot_t* fp;
    uint8_t* mem;
    uint64_t msize;
    uint64_t a;
    double fa;
    float sa;

    if (!rt) return labels;
    fp = rt->exec->stack + cf->base;
    WASM__LOAD_MEMORY();
    WASM__LOAD_RESULT();
    WASM__DISPATCH();
#else
/* What handlers share, while the loop that ran them does not. */
typedef struct wasm__run_regs_t {
    const uint64_t* pc;
    wasm__slot_t* fp;
    wasm__call_frame_t* cf;
    uint8_t* mem;
    uint64_t msize;
    uint64_t a;
    double fa;
    float sa;
} wasm__run_regs_t;

#define WASM__SAVE_REGS(r)                                                                   \
    ((r)->pc = pc, (r)->fp = fp, (r)->cf = cf, (r)->mem = mem, (r)->msize = msize, (r)->a = a, \
     (r)->fa = fa, (r)->sa = sa)
#define WASM__LOAD_REGS(r)                                                                   \
    (pc = (r)->pc, fp = (r)->fp, cf = (r)->cf, mem = (r)->mem, msize = (r)->msize, a = (r)->a, \
     fa = (r)->fa, sa = (r)->sa)

/* Starts the switch whose cases are the handlers that follow. */
#define WASM__BEGIN_SWITCH     \
    uint32_t op;               \
    wasm_func_t* call_func;    \
    uint32_t call_up;          \
    const uint64_t* call_next; \
    wasm__c_op_t c_fn;         \
    uint32_t c_len;            \
dispatch:                      \
    op = (uint32_t)pc[0];      \
run_op:                        \
    switch (op) {
#define WASM__WITH_CALL(body)                   \
    {                                           \
        wasm_func_t* const callee = call_func;  \
        const uint32_t up = call_up;            \
        const uint64_t* const next = call_next; \
        body                                    \
    }
/* Ends it, with the code its cases share. */
#define WASM__END_SWITCH                                \
    }                                                   \
jump: {                                                 \
    const int64_t distance_ = (int64_t)pc[1] >> 32;     \
    pc += distance_;                                    \
    if (distance_ <= 0) WASM__POLL();                   \
    WASM__DISPATCH();                                   \
}                                                       \
call_out: WASM__WITH_CALL(WASM__CALL_OUT_BODY)          \
enter: WASM__WITH_CALL(WASM__BODY_enter)                \
c_op:                                                   \
    WASM__C_OP_BODY                                     \
frame_op:                                               \
    WASM__FRAME_OP_BODY                                 \
new_slow:                                               \
    WASM__NEW_SLOW_BODY                                 \
stop:                                                   \
    WASM__STOP_BODY                                     \
interrupted:                                            \
    WASM__INTERRUPTED_BODY                              \
out_of_bounds:                                          \
    WASM__OUT_OF_BOUNDS_BODY                            \
out_of_bounds_next:                                     \
    WASM__OUT_OF_BOUNDS_NEXT_BODY                       \
c_op_stopped:                                           \
    WASM__C_OP_STOPPED_BODY

/* Runs the ops of the vector handlers from regs up to one it lacks, or returns 0 if one stopped. */
static WASM__NOINLINE int wasm__run_vector_loop(wasm_runtime_t* rt, wasm__run_regs_t* regs);

#if defined(_MSC_VER) && !defined(__clang__) && defined(_M_ARM64)
/* MSVC takes over ten minutes to optimize wasm__run_loop for ARM64. */
#pragma optimize("", off)
#endif
/* Runs from pc in frame cf, rt->call_result in the accumulators, until the frames above the host's caller are gone or
 * one stops. */
static WASM__NOINLINE int wasm__run_loop(wasm_runtime_t* rt, wasm__call_frame_t* cf, const uint64_t* pc) {
    wasm__run_regs_t regs;
    wasm__slot_t* fp = rt->exec->stack + cf->base;
    uint8_t* mem;
    uint64_t msize;
    uint64_t a;
    double fa;
    float sa;

    WASM__LOAD_MEMORY();
    WASM__LOAD_RESULT();
    {
        WASM__BEGIN_SWITCH
#endif
#endif

#include "run_scalar.inc"
#include "run_control.inc"
#include "run_memory.inc"
#include "run_gc.inc"
#include "run_bulk.inc"
#include "run_exceptions.inc"
#include "run_cont.inc"
#include "run_memories.inc"
#if WASM__DISPATCH_MODE == WASM__DISPATCH_SWITCH
/* Together with those above, the vector and atomic handlers are more than MSVC optimizes in one function. */
#define WASM__OP_NAME(n) case WASM__OP_##n:
        WASM__SIMD_OPS(WASM__OP_NAME)
        WASM__ATOMIC_OPS(WASM__OP_NAME)
#undef WASM__OP_NAME
            WASM__SAVE_REGS(&regs);
            if (!wasm__run_vector_loop(rt, &regs)) return 0;
            WASM__LOAD_REGS(&regs);
            goto dispatch;
        default:
            WASM__UNREACHABLE();
        WASM__END_SWITCH
    }
}
#if defined(_MSC_VER) && !defined(__clang__) && defined(_M_ARM64)
#pragma optimize("", on)
#endif

static WASM__NOINLINE int wasm__run_vector_loop(wasm_runtime_t* rt, wasm__run_regs_t* regs) {
    const uint64_t* pc;
    wasm__slot_t* fp;
    wasm__call_frame_t* cf;
    uint8_t* mem;
    uint64_t msize;
    uint64_t a;
    double fa;
    float sa;

    WASM__LOAD_REGS(regs);
    {
        WASM__BEGIN_SWITCH
#endif
#include "run_simd.inc"
#include "run_atomic.inc"
#if WASM__DISPATCH_MODE == WASM__DISPATCH_SWITCH
        default:
            WASM__SAVE_REGS(regs);
            return 1;
        WASM__END_SWITCH
    }
}
#undef WASM__END_SWITCH
#undef WASM__WITH_CALL
#undef WASM__BEGIN_SWITCH
#undef WASM__LOAD_REGS
#undef WASM__SAVE_REGS
#endif

#if WASM__DISPATCH_MODE == WASM__DISPATCH_TAIL
#pragma GCC diagnostic pop

static const wasm__handler_t wasm__handlers[WASM__OP_COUNT] = {
#define WASM__OP_NAME(n) wasm__op_##n,
    WASM__ALL_OPS
#undef WASM__OP_NAME
};

WASM_PRIVATE uint64_t wasm__op_word(uint32_t op) {
    return (uint64_t)(uintptr_t)wasm__handlers[op];
}

static WASM__NOINLINE void wasm__run_loop(wasm_runtime_t* rt, wasm__call_frame_t* cf, const uint64_t* pc) {
    uint8_t* mem;
    uint64_t msize;
    uint64_t a;
    double fa;
    float sa;
    wasm__vec_t va;

    WASM__LOAD_MEMORY();
    WASM__LOAD_RESULT();
    ((wasm__handler_t)(uintptr_t)pc[0])(pc, rt->exec->stack + cf->base, cf, mem, msize, rt, a, fa, sa, va);
}
#undef WASM__RUN_CC
#undef WASM__RUN_PARAMS
#undef WASM__RUN_ARGS
#undef WASM__UNUSED_ARGS
#else
#if WASM__DISPATCH_MODE == WASM__DISPATCH_GOTO
stop:
    WASM__STOP_BODY
interrupted:
    WASM__INTERRUPTED_BODY
out_of_bounds:
    WASM__OUT_OF_BOUNDS_BODY
out_of_bounds_next:
    WASM__OUT_OF_BOUNDS_NEXT_BODY
c_op_stopped:
    WASM__C_OP_STOPPED_BODY
}
#endif

WASM_PRIVATE uint64_t wasm__op_word(uint32_t op) {
#if WASM__DISPATCH_MODE == WASM__DISPATCH_GOTO
    return (uint64_t)(uintptr_t)wasm__run_loop(NULL, NULL, NULL)[op];
#else
    return op;
#endif
}
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma optimize("", on)
#pragma warning(pop)
#endif
#endif

#undef WASM__OP
#undef WASM__HAND_TO
#undef WASM__LEAVE
#undef WASM__C_OP_STOPPED
#undef WASM__FRAME_OP
#undef WASM__BODY_enter
#undef WASM__BODY_enter_framed
#undef WASM__PUSH_AND
#undef WASM__CALL_OUT_BODY
#undef WASM__NEW_SLOW_BODY
#undef WASM__FRAME_OP_BODY
#undef WASM__C_OP_BODY
#undef WASM__RUN_C_FN
#undef WASM__C_OP
#undef WASM__OUT_OF_BOUNDS
#undef WASM__OUT_OF_BOUNDS_NEXT
#undef WASM__INTERRUPTED
#undef WASM__STOP
#undef WASM__DISPATCH
#undef WASM__C_OP_STOPPED_BODY
#undef WASM__OUT_OF_BOUNDS_BODY
#undef WASM__OUT_OF_BOUNDS_NEXT_BODY
#undef WASM__INTERRUPTED_BODY
#undef WASM__STOP_BODY
#undef WASM__RETURN
#undef WASM__START_FRAME
#undef WASM__START
#undef WASM__ENTER_FRAME
#undef WASM__LOAD_RESULT
#undef WASM__LOAD_FRAME
#undef WASM__TOP_FRAME
#undef WASM__LOAD_MEMORY
#undef WASM__TRAP_OP
#undef WASM__POLL
#undef WASM__SHARED_C_OP
#undef WASM__SHARED_CALL
#undef WASM__OWN_CODE
#undef WASM__SAME_OP
#undef WASM__SHARES_CODE
#undef WASM__JUMP
#undef WASM__NEXT
#undef WASM__TRUNC
#undef WASM__DIV0
#undef WASM__SET_i
#undef WASM__SET_f32
#undef WASM__SET_f64
#undef WASM__SET_b32
#undef WASM__SET_b64
#undef WASM__MOVE_V128
#undef WASM__GET_V128
#undef WASM__PUT_V128
#undef WASM__VS
#undef WASM__VL
#undef WASM__CLEAR_VEC
#undef WASM__U
#undef WASM__WI
#undef WASM__WU
#undef WASM__W3
#undef WASM__W2
#undef WASM__W1
#undef WASM__W0
#undef WASM__UNREACHABLE
#undef WASM__OPAQUE
#undef WASM__UNLIKELY

/* Stores args in the parameters of the frame on top of rt->exec. */
static wasm_error_t wasm__run_store_args(wasm_runtime_t* rt, const wasm_value_t* args, uint32_t count) {
    const wasm__call_frame_t* cf = &rt->exec->call_frames[rt->exec->call_frame_sp - 1u];
    uint32_t i;

    for (i = 0; i < count; i++) {
        wasm_value_t value = args[i];
        wasm_error_t err = wasm__anyref_from_host(rt, &value);

        if (err != WASM_OK) return err;
        wasm__slot_from_value(&rt->exec->stack[cf->base + wasm__func_local_slot(cf->func, i)], &value);
    }
    return WASM_OK;
}

static void wasm__run_load_results(wasm_runtime_t* rt, const wasm_functype_t* type, uint32_t base,
                                   wasm_value_t* results) {
    uint32_t i;

    for (i = 0; i < type->num_results; i++) {
        wasm_value_t value = wasm__value_from_slot(rt, type->results[i],
                                                   type->result_reftypes ? &type->result_reftypes[i] : NULL,
                                                   &rt->exec->stack[base]);

        base += wasm__valtype_slots(type->results[i]);
        results[i] = wasm__anyref_to_host(rt, value);
    }
}

/* Runs from pc in the top frame of rt->exec until the frames above base_frame_sp of base_stack are done, leaving their
 * results at slot base, or, with rt->suspended set and the frames in place, stop in a call that can be resumed. */
static wasm_error_t wasm__run_frames(wasm_runtime_t* rt, wasm__exec_stack_t* base_stack, uint32_t base_frame_sp,
                                     uint32_t base, const uint64_t* pc) {
    wasm__exec_stack_t* outer_stack = rt->loop_stack;
    uint32_t outer_floor = base_stack->frame_floor;
    wasm_error_t err;

    base_stack->frame_floor = base_frame_sp + 1u;
    rt->loop_stack = base_stack;
    rt->resume_pc = NULL;
    for (;;) {
        wasm__run_sync(rt);
        (void)wasm__run_loop(rt, &rt->exec->call_frames[rt->exec->call_frame_sp - 1u], pc);
        err = rt->run_error;
        if (err == WASM__ERR_EXCEPTION) err = wasm__exn_unwind(rt);
        if (err != WASM__ERR_RESUME_FRAME) break;
        pc = rt->exec->call_frames[rt->exec->call_frame_sp - 1u].pc;
    }
    base_stack->frame_floor = outer_floor;
    rt->loop_stack = outer_stack;
    if (rt->resume_pc && rt->nonresumable_depth == 0) {
        const wasm__call_frame_t* top = &rt->exec->call_frames[rt->exec->call_frame_sp - 1u];

        if (err != WASM_YIELD) rt->exec->sp = top->base + top->func->num_slots;
        rt->suspended = err;
        return err;
    }
    rt->resume_pc = NULL;
    wasm__drop_fuel_debt(rt);
    if (err != WASM_OK && (rt->exec != base_stack || rt->exec->call_frame_sp > base_frame_sp))
        wasm__capture_backtrace(rt, base_stack, base_frame_sp);
    wasm__cont_unwind(rt, base_stack);
    if (err != WASM_OK) wasm__exn_drop_frames(rt, base_stack, base_frame_sp);
    base_stack->call_frame_sp = base_frame_sp;
    base_stack->sp = base;
    return err;
}

WASM_PRIVATE wasm_error_t wasm__interp(wasm_module_t* mod, uint32_t func_idx,
                                 wasm_value_t* args, uint32_t num_args,
                                 wasm_value_t* results) {
    wasm_runtime_t* rt = mod->rt;
    wasm__exec_stack_t* exec = rt->exec;
    uint32_t base_frame_sp = exec->call_frame_sp;
    uint32_t base = exec->sp;
    const wasm_functype_t* type;
    wasm_func_t* func;
    wasm_error_t err;

    if (func_idx >= mod->num_funcs) return WASM_ERR_MALFORMED;
    func = &mod->funcs[func_idx];
    type = wasm__module_functype(mod, func->type_idx);
    if (!type) return WASM_ERR_MALFORMED;
    if (func->is_import) {
        err = wasm__invoke_host_func(mod, type, func->host_func, args, results, func->host_userdata);
        if (err == WASM_YIELD) {
            WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "host function yielded outside a resumable call");
            err = WASM_ERR_TRAP;
        }
        return err;
    }

    if (wasm__runtime_take_interrupt(rt)) return WASM_ERR_INTERRUPTED;
    rt->ret_exit[0] = wasm__op_word(WASM__OP_exit);
    rt->ret_reload[0] = wasm__op_word(WASM__OP_reload);
    rt->ret_yielded[0] = wasm__op_word(WASM__OP_yielded);
    rt->ret_cont[0] = wasm__op_word(WASM__OP_cont_exit);
    err = wasm__run_push_frame(rt, func, 0, rt->ret_exit);
    if (err != WASM_OK) return err;
    memset(&exec->stack[base], 0,
           (func->param_slots + (func->shifted_params > 0 ? WASM__WIDE_SCRATCH : 0u)) * sizeof(*exec->stack));
    exec->sp = base + func->num_slots;
    err = wasm__run_store_args(rt, args, num_args < type->num_params ? num_args : type->num_params);
    if (err != WASM_OK) {
        exec->call_frame_sp = base_frame_sp;
        exec->sp = base;
        return err;
    }
    rt->call_result.u64 = 0;
    err = wasm__run_frames(rt, exec, base_frame_sp, base, func->ops);
    if (err == WASM_OK) wasm__run_load_results(rt, type, base, results);
    return err;
}

WASM_PRIVATE wasm_error_t wasm__interp_resume(wasm_runtime_t* rt,
                                        const wasm_value_t* host_results, uint32_t num_host_results,
                                        wasm_value_t* results, uint32_t num_results) {
    wasm__exec_stack_t* exec = rt->exec;
    wasm__exec_stack_t* root = &rt->main_stack;
    const wasm_functype_t* yield_type = rt->yield_type;
    const wasm_functype_t* root_type;
    const wasm_func_t* root_func;
    uint32_t expected;
    uint32_t slots;
    uint32_t i;
    wasm_error_t err;

    if (rt->suspended == WASM_OK || root->call_frame_sp == 0) {
        WASM__SET_ERR(rt, WASM_ERR_MALFORMED, "%s", "no call is suspended");
        return WASM_ERR_MALFORMED;
    }
    root_func = root->call_frames[0].func;
    root_type = wasm__module_functype(root_func->module, root_func->type_idx);
    if (num_results < root_type->num_results || (root_type->num_results > 0 && !results)) {
        WASM__SET_ERR(rt, WASM_ERR_TYPE_MISMATCH, "resume expects %u results, got %u",
                      (unsigned)root_type->num_results, (unsigned)num_results);
        return WASM_ERR_TYPE_MISMATCH;
    }
    expected = rt->suspended == WASM_YIELD ? yield_type->num_results : 0u;
    if (num_host_results != expected || (expected > 0 && !host_results)) {
        WASM__SET_ERR(rt, WASM_ERR_TYPE_MISMATCH, "resume expects %u host results, got %u",
                      (unsigned)expected, (unsigned)num_host_results);
        return WASM_ERR_TYPE_MISMATCH;
    }
    for (i = 0; i < expected; i++) {
        if (!wasm__runtime_value_matches_type(rt->yield_module, &host_results[i], yield_type->results[i],
                                              yield_type->result_reftypes ? &yield_type->result_reftypes[i] : NULL)) {
            WASM__SET_ERR(rt, WASM_ERR_TYPE_MISMATCH,
                          "host function result %u does not match its declared type", (unsigned)i);
            return WASM_ERR_TYPE_MISMATCH;
        }
    }
    if (wasm__pay_fuel_debt(rt) != WASM_OK) return WASM_ERR_OUT_OF_FUEL;
    if (expected > 0) {
        err = wasm__exec_stack_reserve(rt, exec, wasm__valtypes_slots(yield_type->results, expected));
        if (err != WASM_OK) {
            wasm__interp_cancel(rt);
            if (err == WASM_ERR_STACK_OVERFLOW)
                WASM__SET_ERR(rt, WASM_ERR_STACK_OVERFLOW, "%s", "no stack space for the host function's results");
            return err;
        }
    }
    for (i = 0, slots = 0; i < expected; i++) {
        wasm_value_t value = host_results[i];

        err = wasm__anyref_from_host(rt, &value);
        if (err != WASM_OK) return err;
        slots += wasm__slot_from_value(&exec->stack[exec->sp + slots], &value);
    }
    wasm__run_keep_result(rt, expected > 0 ? &exec->stack[exec->sp] : NULL, expected);
    rt->suspended = WASM_OK;
    rt->yield_module = NULL;
    rt->yield_type = NULL;
    wasm__atomic_store_size(&rt->interrupt_requested, 0u);
    err = wasm__run_frames(rt, root, 0, 0, rt->resume_pc);
    if (err == WASM_OK) wasm__run_load_results(rt, root_type, 0, results);
    return err;
}

WASM_PRIVATE void wasm__interp_cancel(wasm_runtime_t* rt) {
    if (!rt || rt->suspended == WASM_OK) return;
    wasm__cont_unwind(rt, &rt->main_stack);
    wasm__exn_drop_frames(rt, &rt->main_stack, 0);
    rt->main_stack.sp = 0;
    wasm__drop_fuel_debt(rt);
    rt->resume_pc = NULL;
    rt->suspended = WASM_OK;
    rt->yield_module = NULL;
    rt->yield_type = NULL;
}

WASM_PRIVATE void wasm__interp_cancel_using(wasm_runtime_t* rt, const wasm_module_t* mod) {
    const wasm__exec_stack_t* s;
    uint32_t i;
    int is_used;

    if (!rt) return;
    wasm__cont_invalidate_using(rt, mod);
    if (rt->suspended == WASM_OK) return;
    is_used = rt->yield_module == mod;
    for (s = wasm__next_live_stack(rt, NULL); s; s = wasm__next_live_stack(rt, s)) {
        for (i = 0; i < s->call_frame_sp; i++) is_used |= wasm__frame_module(&s->call_frames[i]) == mod;
    }
    if (is_used) wasm__interp_cancel(rt);
}
