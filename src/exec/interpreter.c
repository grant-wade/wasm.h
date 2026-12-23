#include "interpreter.h"
#include <stdio.h>
#include "bulk.h"
#include "calls.h"
#include "cont.h"
#include "translate.h"
#include "exceptions.h"
#include "frames.h"
#include "gc.h"
#include "simd.h"
#include "slots.h"
#include "stack.h"
#include "atomic.h"
#include "../atomics.h"
#include "../instructions.h"
#include "../internal/alloc.h"
#include "../internal/field.h"
#include "../internal/gc_types.h"
#include "../link.h"
#include "../memory_internal.h"
#include "../module.h"
#include "../portable.h"
#include "../reader.h"
#include "../runtime.h"
#include "../support.h"
#include "../types/canonical.h"
#include "../types/references.h"
#include "../values.h"
#include <string.h>

WASM_INLINE void wasm__drop_labels(wasm_runtime_t* rt, wasm__label_t* labels, uint32_t lsp, uint32_t count) {
    while (count-- > 0) {
        if (labels[lsp - 1].caught) wasm__clear_label(rt, &labels[lsp - 1]);
        lsp--;
    }
}

WASM_INLINE int wasm__interrupt_pending(wasm_runtime_t* rt) {
#if defined(__GNUC__) || defined(__clang__)
    if (__atomic_load_n(&rt->interrupt_requested, __ATOMIC_RELAXED) == 0u) return 0;
#else
    if (*(const volatile size_t*)&rt->interrupt_requested == 0u) return 0;
#endif
    return wasm__runtime_take_interrupt(rt);
}

/* Returns whether the reference in slot matches cast target with type index type_idx of mod. */
WASM_INLINE int wasm__cast_matches(const wasm_runtime_t* rt, const wasm_module_t* mod, uint32_t target,
                                   uint32_t type_idx, const wasm__slot_t* slot) {
    uintptr_t bits = wasm__slot_ref(slot);
    const wasm_gc_header_t* object = (const wasm_gc_header_t*)bits;
    const wasm_comptype_t* actual;
    const wasm_comptype_t* expected;
    int in_heap;

    if (wasm__slot_u64(slot) == 0) return (target & WASM__CAST_NULLABLE) != 0;
    in_heap = (bits & WASM__GC_I31_TAG) == 0 && bits - (uintptr_t)rt->gc_heap < (uintptr_t)rt->gc_heap_size;
    switch (WASM__CAST_KIND(target)) {
        case WASM__CAST_SUBTYPE:
        case WASM__CAST_EXACT_TYPE:
            if (!in_heap) return 0;
            if (!object->module || object->type_index >= object->module->num_types) break;
            actual = &object->module->types[object->type_index];
            expected = &mod->types[type_idx];
            if (!actual->display || !expected->display) break;
            if (WASM__CAST_KIND(target) == WASM__CAST_EXACT_TYPE) return actual->canonical_id == expected->canonical_id;
            return actual->depth >= expected->depth && actual->display[expected->depth] == expected->canonical_id;
        case WASM__CAST_STRUCT:
            return in_heap && object->kind != WASM_GC_OBJ_ARRAY;
        case WASM__CAST_ARRAY:
            return in_heap && object->kind == WASM_GC_OBJ_ARRAY;
        case WASM__CAST_EQ:
            return in_heap || (bits & WASM__GC_I31_TAG) != 0;
        case WASM__CAST_I31:
            return (bits & WASM__GC_I31_TAG) != 0;
        case WASM__CAST_TOP:
            return 1;
        case WASM__CAST_BOTTOM:
            return 0;
        default:
            break;
    }
    return wasm__exec_cast_matches(mod, target, type_idx, slot);
}

/* Calls a host import of type ft, whose type indices belong to mod. Results start as typed
 * defaults, so a host may set only the payload, and must match ft when it returns. */
static wasm_error_t wasm__invoke_host_func(wasm_module_t* mod,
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

        if (!wasm__runtime_value_matches_type(mod, &results[i], ft->results[i], reftype)) {
            WASM__SET_ERR(mod->rt, WASM_ERR_TYPE_MISMATCH,
                          "host function result %u does not match its declared type", (unsigned)i);
            return WASM_ERR_TYPE_MISMATCH;
        }
    }
    return WASM_OK;
}

/* Returns the address of width bytes at base + offset, or NULL if out of bounds. */
static uint8_t* wasm__memory_access_slow(wasm_module_t* mod,
                                         uint32_t memory_index,
                                         const wasm__slot_t* base,
                                         uint64_t offset,
                                         uint32_t width,
                                         uint8_t** mem0_data,
                                         uint64_t* mem0_size) {
    wasm_memory_t* memory = wasm__memory_at(mod, memory_index);
    uint64_t addr;

    if (!memory) return NULL;
    if (memory_index == 0) {
        *mem0_data = memory->data;
        *mem0_size = wasm__memory_byte_size(memory);
    }
    if (!wasm__memory_effective_addr(memory, wasm__slot_index(base, memory->is_64), offset, &addr)) return NULL;
    if (!wasm__memory_access_in_bounds(addr, width, wasm__memory_byte_size(memory))) return NULL;
    return memory->data + addr;
}

/* Each scalar load: its opcode, the bytes it reads, and the kind and value of the slot it reads from p. */
#define WASM__LOADS(X)                                   \
    X(0x28, 4u, u32, wasm__load_le32(p))                 \
    X(0x29, 8u, u64, wasm__load_le64(p))                 \
    X(0x2A, 4u, f32_bits, wasm__load_le32(p))            \
    X(0x2B, 8u, f64_bits, wasm__load_le64(p))            \
    X(0x2C, 1u, i32, (int8_t)*p)                         \
    X(0x2D, 1u, u32, *p)                                 \
    X(0x2E, 2u, i32, (int16_t)wasm__load_le16(p))        \
    X(0x2F, 2u, u32, wasm__load_le16(p))                 \
    X(0x30, 1u, i64, (int8_t)*p)                         \
    X(0x31, 1u, u64, *p)                                 \
    X(0x32, 2u, i64, (int16_t)wasm__load_le16(p))        \
    X(0x33, 2u, u64, wasm__load_le16(p))                 \
    X(0x34, 4u, i64, (int32_t)wasm__load_le32(p))        \
    X(0x35, 4u, u64, wasm__load_le32(p))

/* Each scalar store: its opcode, the bytes it writes, and the write of the top slot to p. */
#define WASM__STORES(X)                                                    \
    X(0x36, 4u, wasm__store_le32(p, wasm__slot_u32(sp - 1)))               \
    X(0x37, 8u, wasm__store_le64(p, wasm__slot_u64(sp - 1)))               \
    X(0x38, 4u, wasm__store_le32(p, wasm__slot_f32_bits(sp - 1)))          \
    X(0x39, 8u, wasm__store_le64(p, wasm__slot_f64_bits(sp - 1)))          \
    X(0x3A, 1u, *p = (uint8_t)wasm__slot_u32(sp - 1))                      \
    X(0x3B, 2u, wasm__store_le16(p, (uint16_t)wasm__slot_u32(sp - 1)))     \
    X(0x3C, 1u, *p = (uint8_t)wasm__slot_u64(sp - 1))                      \
    X(0x3D, 2u, wasm__store_le16(p, (uint16_t)wasm__slot_u64(sp - 1)))     \
    X(0x3E, 4u, wasm__store_le32(p, (uint32_t)wasm__slot_u64(sp - 1)))

static uint32_t wasm__memory_width(uint32_t op) {
#define WASM__LOAD_WIDTH(code, width, kind, value) width,
#define WASM__STORE_WIDTH(code, width, store) width,
    static const uint8_t widths[] = { WASM__LOADS(WASM__LOAD_WIDTH) WASM__STORES(WASM__STORE_WIDTH) };
#undef WASM__LOAD_WIDTH
#undef WASM__STORE_WIDTH

    return widths[op - 0x28];
}

/* op is a load or store opcode (0x28 to 0x3E) and p the address it accesses. */
static void wasm__memory_transfer(uint32_t op, uint8_t* p, wasm__slot_t* sp) {
    switch (op) {
#define WASM__LOAD_TRANSFER(code, width, kind, value) \
    case code:                                        \
        wasm__slot_set_##kind(sp - 1, value);         \
        break;
#define WASM__STORE_TRANSFER(code, width, store) \
    case code:                                   \
        store;                                   \
        break;
        WASM__LOADS(WASM__LOAD_TRANSFER)
        WASM__STORES(WASM__STORE_TRANSFER)
#undef WASM__LOAD_TRANSFER
#undef WASM__STORE_TRANSFER
        default:
            break;
    }
}

/* Runs memory.copy within memory 0 on the operands below sp; returns 0 without effect if it is out of bounds. */
static int wasm__memory0_copy(wasm_module_t* mod, const wasm__slot_t* sp) {
    wasm_memory_t* memory = wasm__memory_at(mod, 0);
    uint64_t size;
    uint64_t dst;
    uint64_t src;
    uint64_t len;

    if (!memory) return 0;
    size = wasm__memory_byte_size(memory);
    dst = wasm__slot_index(sp - 3, memory->is_64);
    src = wasm__slot_index(sp - 2, memory->is_64);
    len = wasm__slot_index(sp - 1, memory->is_64);
    if (!wasm__range_in_bounds_u64(src, len, size) || !wasm__range_in_bounds_u64(dst, len, size)) return 0;
    if (len > 0) memmove(memory->data + dst, memory->data + src, (size_t)len);
    return 1;
}

/* Runs memory.fill of memory 0 on the operands below sp; returns 0 without effect if it is out of bounds. */
static int wasm__memory0_fill(wasm_module_t* mod, const wasm__slot_t* sp) {
    wasm_memory_t* memory = wasm__memory_at(mod, 0);
    uint64_t dst;
    uint64_t len;

    if (!memory) return 0;
    dst = wasm__slot_index(sp - 3, memory->is_64);
    len = wasm__slot_index(sp - 1, memory->is_64);
    if (!wasm__range_in_bounds_u64(dst, len, wasm__memory_byte_size(memory))) return 0;
    if (len > 0) memset(memory->data + dst, (int)(wasm__slot_u32(sp - 2) & 0xFFu), (size_t)len);
    return 1;
}

/* What the fuel meter needs to know about a fused op. */
typedef struct wasm__fused_info_t {
    uint16_t first; /* opcode of its first instruction */
    uint8_t units; /* instructions it runs */
    uint8_t last;  /* word offset of its last instruction */
} wasm__fused_info_t;

static const wasm__fused_info_t wasm__fused_info[] = {
#define WASM__FUSED_INFO(name, first, units, last) { first, units, last },
    WASM__FUSED_OPS(WASM__FUSED_INFO)
#undef WASM__FUSED_INFO
};

/* Bit i of each i32 or i64 comparison's mask is its result when i is
 * (a == b) | (a <s b) << 1 | (a <u b) << 2. */
static const uint8_t wasm__i32_compare_masks[10] = { 0x02, 0x55, 0x44, 0x50, 0x11, 0x05, 0x46, 0x52, 0x13, 0x07 };

/* op is an i32 comparison opcode (0x46 to 0x4F). */
WASM_INLINE uint32_t wasm__i32_compare(uint32_t op, uint32_t a, uint32_t b) {
    uint32_t index = (uint32_t)(a == b) | ((uint32_t)((int32_t)a < (int32_t)b) << 1) | ((uint32_t)(a < b) << 2);

    return (wasm__i32_compare_masks[op - 0x46] >> index) & 1u;
}

/* op is an i32 binary or comparison opcode that cannot trap. */
WASM_INLINE uint32_t wasm__i32_binop(uint32_t op, uint32_t a, uint32_t b) {
    switch (op) {
        case 0x6A:
            return a + b;
        case 0x6B:
            return a - b;
        case 0x6C:
            return a * b;
        case 0x71:
            return a & b;
        case 0x72:
            return a | b;
        case 0x73:
            return a ^ b;
        case 0x74:
            return a << (b & 31u);
        case 0x75:
            return wasm__shr_s32_bits(a, b);
        case 0x76:
            return a >> (b & 31u);
        case 0x77:
            return (a << (b & 31u)) | (a >> ((32u - (b & 31u)) & 31u));
        case 0x78:
            return (a >> (b & 31u)) | (a << ((32u - (b & 31u)) & 31u));
        default:
            return wasm__i32_compare(op, a, b);
    }
}

/* op is an i64 comparison opcode (0x51 to 0x5A). */
WASM_INLINE uint32_t wasm__i64_compare(uint32_t op, uint64_t a, uint64_t b) {
    uint32_t index = (uint32_t)(a == b) | ((uint32_t)((int64_t)a < (int64_t)b) << 1) | ((uint32_t)(a < b) << 2);

    return (wasm__i32_compare_masks[op - 0x51] >> index) & 1u;
}

/* op is an i64 binary or comparison opcode that cannot trap. */
WASM_INLINE uint64_t wasm__i64_binop(uint32_t op, uint64_t a, uint64_t b) {
    switch (op) {
        case 0x7C:
            return a + b;
        case 0x7D:
            return a - b;
        case 0x7E:
            return a * b;
        case 0x83:
            return a & b;
        case 0x84:
            return a | b;
        case 0x85:
            return a ^ b;
        case 0x86:
            return a << (b & 63u);
        case 0x87:
            return wasm__shr_s64_bits(a, (uint32_t)b);
        case 0x88:
            return a >> (b & 63u);
        case 0x89:
            return (a << (b & 63u)) | (a >> ((64u - (b & 63u)) & 63u));
        case 0x8A:
            return (a >> (b & 63u)) | (a << ((64u - (b & 63u)) & 63u));
        default:
            return wasm__i64_compare(op, a, b);
    }
}

/* Returns the bits of r, an f32 result computed from operands with bits a and b; a NaN result is a if a is a
 * NaN, else b if b is one, made quiet, else the positive canonical NaN. */
WASM_INLINE uint32_t wasm__f32_result_bits(float r, uint32_t a, uint32_t b) {
    uint32_t bits;

    if (r != r) {
        if ((a & 0x7FFFFFFFu) > 0x7F800000u) return a | 0x00400000u;
        if ((b & 0x7FFFFFFFu) > 0x7F800000u) return b | 0x00400000u;
        return 0x7FC00000u;
    }
    memcpy(&bits, &r, sizeof(bits));
    return bits;
}

/* Returns the bits of r, an f64 result computed from operands with bits a and b; a NaN result is a if a is a
 * NaN, else b if b is one, made quiet, else the positive canonical NaN. */
WASM_INLINE uint64_t wasm__f64_result_bits(double r, uint64_t a, uint64_t b) {
    uint64_t bits;

    if (r != r) {
        if ((a & UINT64_C(0x7FFFFFFFFFFFFFFF)) > UINT64_C(0x7FF0000000000000))
            return a | UINT64_C(0x0008000000000000);
        if ((b & UINT64_C(0x7FFFFFFFFFFFFFFF)) > UINT64_C(0x7FF0000000000000))
            return b | UINT64_C(0x0008000000000000);
        return UINT64_C(0x7FF8000000000000);
    }
    memcpy(&bits, &r, sizeof(bits));
    return bits;
}

/* op is f64.add, f64.sub, f64.mul, or f64.div; returns the bits of a op b. */
WASM_INLINE uint64_t wasm__f64_binop(uint32_t op, const wasm__slot_t* a, const wasm__slot_t* b) {
    double x = wasm__slot_f64(a);
    double y = wasm__slot_f64(b);
    double r;

    switch (op) {
        case 0xA0:
            r = x + y;
            break;
        case 0xA1:
            r = x - y;
            break;
        case 0xA2:
            r = x * y;
            break;
        default:
            r = x / y;
            break;
    }
    return wasm__f64_result_bits(r, wasm__slot_f64_bits(a), wasm__slot_f64_bits(b));
}

#if defined(__GNUC__) || defined(__clang__)
#define WASM__UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define WASM__UNLIKELY(x) (x)
#endif

/* args holds the slots of ft's parameters just above rt->exec->sp. */
static WASM__NOINLINE wasm_error_t wasm__call_host_from_stack(wasm_module_t* mod,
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

static WASM__NOINLINE void wasm__set_global_from_slot(wasm_runtime_t* rt, wasm_global_t* global, const wasm__slot_t* s) {
    wasm__global_set_value(global, wasm__value_from_slot(rt, global->type, &global->ref_type, s));
}

static WASM__NOINLINE void wasm__store_table_elem(wasm_table_t* table, uint64_t index, const wasm_value_t* value) {
    table->elems[index] = *value;
}

/* Copies callee's parameter slots from args into locals and zeroes its other locals. */
static WASM__NOINLINE void wasm__init_locals(wasm__slot_t* locals, const wasm__slot_t* args, const wasm_func_t* callee) {
    uint32_t i;

    for (i = 0; i < callee->param_slots; i++) locals[i] = args[i];
    if (i < callee->num_local_slots) memset(locals + i, 0, (callee->num_local_slots - i) * sizeof(*locals));
}
/* Returns the type index of the continuation a switch to continuation type ct of mod passes last, or
 * UINT32_MAX. */
static uint32_t wasm__switch_cont_type(wasm_module_t* mod, uint32_t ct) {
    const wasm_functype_t* ft = wasm__module_functype(mod, mod->types[ct].of.cont.func_type);

    if (!ft || ft->num_params == 0 || !ft->param_reftypes || !ft->param_reftypes[ft->num_params - 1u].has_type_index)
        return UINT32_MAX;
    return ft->param_reftypes[ft->num_params - 1u].type_index;
}

/* Hands rt's pending exception to the nearest handler on the running stacks down to rt->loop_stack's frame
 * floor, releasing the continuation stacks it leaves. */
static WASM__NOINLINE wasm_error_t wasm__throw_across_stacks(wasm_runtime_t* rt) {
    for (;;) {
        wasm__exec_stack_t* exec = rt->exec;
        wasm_error_t err = wasm__handle_exception_frames(rt, exec->frame_floor - 1u);

        if (err != WASM__ERR_EXCEPTION || exec == rt->loop_stack || !exec->parent) return err;
        rt->exec = exec->parent;
        wasm__cont_stack_release(rt, exec);
    }
}

/* Runs op, a stack switching instruction whose frame's state is saved. Returns WASM__ERR_CALL_FRAME when
 * host function *out_func_idx of *out_mod must run on the top *out_slots slots of rt->exec, and
 * WASM__ERR_EXCEPTION when an exception it raises leaves the frames above rt->loop_stack's frame floor. */
static WASM__NOINLINE wasm_error_t wasm__exec_stack_switching(wasm_runtime_t* rt, uint32_t op, wasm_module_t** out_mod,
                                                              uint32_t* out_func_idx, uint32_t* out_slots) {
    wasm__exec_stack_t* exec = rt->exec;
    wasm__call_frame_t* cf = &exec->call_frames[exec->call_frame_sp - 1u];
    wasm_module_t* mod = cf->module;
    const uint32_t* imm = cf->pc;
    wasm__slot_t* top = &exec->stack[exec->sp];
    wasm__cont_object_t* k;
    wasm_error_t err;

    switch (op) {
        case 0xE0: {
            uint32_t ref_id = wasm__slot_funcref(top - 1);

            if (wasm__slot_u64(top - 1) == 0) {
                WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null function reference");
                return WASM_ERR_TRAP;
            }
            if (ref_id >= rt->num_func_refs || !rt->func_refs[ref_id].module) return WASM_ERR_MALFORMED;
            err = wasm__cont_new_func(rt, mod, imm[0], rt->func_refs[ref_id].module, rt->func_refs[ref_id].func_idx,
                                      &k);
            if (err != WASM_OK) return err;
            wasm__slot_set_ref(top - 1, wasm__cont_ref(rt, k));
            cf->pc = imm + 1;
            return WASM_OK;
        }
        case 0xE1: {
            wasm__cont_object_t* bound;

            wasm__gc_collect_handles_before_cont(rt);
            k = wasm__cont_check(rt, wasm__slot_ref(top - 1), &err);
            if (!k) return err;
            err = wasm__cont_bind(rt, k, mod, imm[1], top - 1 - imm[2], imm[2], &bound);
            if (err != WASM_OK) return err;
            exec->sp -= imm[2];
            wasm__slot_set_ref(&exec->stack[exec->sp - 1u], wasm__cont_ref(rt, bound));
            cf->pc = imm + 3;
            return WASM_OK;
        }
        case 0xE2: {
            const uint32_t* handler;
            wasm__exec_stack_t* outer;

            wasm__gc_collect_handles_before_cont(rt);
            outer = wasm__cont_find_handler(rt, rt->loop_stack, mod->tags[imm[0]].identity, 0, &handler);
            if (!outer) return WASM_ERR_TRAP;
            cf->pc = imm + 3;
            err = wasm__cont_suspend(rt, outer, handler, imm[1]);
            if (err != WASM_OK) {
                cf->pc = imm;
                return err;
            }
            return wasm__branch_frame(&rt->exec->call_frames[rt->exec->call_frame_sp - 1u], handler + 3);
        }
        case 0xE4:
        case 0xE5: {
            const uint32_t* handlers = op == 0xE4 ? imm + 3 : imm + 1;
            uint32_t slots = op == 0xE4 ? imm[2] : 1u;

            wasm__gc_collect_handles_if_needed(rt);
            if (op == 0xE5) {
                if (!wasm__exn_live(rt, wasm__slot_ref(top - 2))) {
                    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null exception reference");
                    return WASM_ERR_TRAP;
                }
                k = wasm__cont_check(rt, wasm__slot_ref(top - 1), &err);
                if (!k) return err;
                (void)wasm__exn_throw_ref(rt, wasm__slot_ref(top - 2));
            } else {
                uint32_t payload_slots = 0;

                k = wasm__cont_check(rt, wasm__slot_ref(top - 1), &err);
                if (!k) return err;
                err = wasm__exn_throw_slots(rt, mod, imm[1], top - 1, &payload_slots);
                if (err != WASM_OK) return err;
            }
            exec->sp -= 1u + slots;
            cf->pc = handlers + 1 + handlers[0] * WASM__HANDLER_WORDS;
            if (!k->top || k->top->call_frame_sp == 0) {
                wasm__cont_drop_stacks(rt, k);
                return wasm__throw_across_stacks(rt);
            }
            err = wasm__cont_resume(rt, k, NULL, 0, handlers);
            if (err != WASM_OK) {
                wasm__exn_clear_pending(rt);
                exec->sp += 1u + slots;
                cf->pc = imm;
                return err;
            }
            return wasm__throw_across_stacks(rt);
        }
        case 0xE6: {
            const uint32_t* handler;
            wasm__exec_stack_t* outer;

            wasm__gc_collect_handles_before_cont(rt);
            k = wasm__cont_check(rt, wasm__slot_ref(top - 1), &err);
            if (!k) return err;
            outer = wasm__cont_find_handler(rt, rt->loop_stack, mod->tags[imm[1]].identity, 1, &handler);
            if (!outer) return WASM_ERR_TRAP;
            if (!k->top && !k->start_module->funcs[k->start_func].is_import) {
                err = wasm__cont_start(rt, k);
                if (err != WASM_OK) return err;
            }
            cf->pc = imm + 3;
            err = wasm__cont_switch(rt, k, outer, mod, wasm__switch_cont_type(mod, imm[0]), imm[2], out_mod,
                                    out_func_idx, out_slots);
            if (err != WASM_OK && err != WASM__ERR_CALL_FRAME) cf->pc = imm;
            return err;
        }
        default: {
            const uint32_t* handlers = imm + 2;
            uint32_t slots = imm[1];

            k = wasm__cont_check(rt, wasm__slot_ref(top - 1), &err);
            if (!k) return err;
            top -= 1u + slots;
            if (!k->top && k->start_module->funcs[k->start_func].is_import) {
                uint32_t bound = k->num_args;

                if (bound > exec->max_stack - exec->sp + 1u) {
                    WASM__SET_ERR(rt, WASM_ERR_STACK_OVERFLOW, "operand stack limit %u exceeded",
                                  (unsigned)exec->max_stack);
                    return WASM_ERR_STACK_OVERFLOW;
                }
                if (bound > 1u) {
                    err = wasm__exec_stack_reserve(rt, exec, bound - 1u);
                    if (err != WASM_OK) return err;
                    top = &exec->stack[exec->sp - 1u - slots];
                }
                memmove(top + bound, top, slots * sizeof(*top));
                if (bound > 0) memcpy(top, k->args, bound * sizeof(*top));
                *out_mod = k->start_module;
                *out_func_idx = k->start_func;
                *out_slots = bound + slots;
                exec->sp = exec->sp - 1u + bound;
                cf->pc = handlers + 1 + handlers[0] * WASM__HANDLER_WORDS;
                wasm__cont_drop_stacks(rt, k);
                return WASM__ERR_CALL_FRAME;
            }
            if (!k->top) {
                err = wasm__cont_start(rt, k);
                if (err != WASM_OK) return err;
            }
            exec->sp -= 1u + slots;
            cf->pc = handlers + 1 + handlers[0] * WASM__HANDLER_WORDS;
            err = wasm__cont_resume(rt, k, top, slots, handlers);
            if (err != WASM_OK) {
                exec->sp += 1u + slots;
                cf->pc = imm;
            }
            return err;
        }
    }
}
#undef WASM__NOINLINE

/* Hands an exception raised by a host import to the nearest Wasm handler. A tail call has
   already given up its frame, so that frame's handlers are skipped. Returns
   WASM__ERR_RESUME_FRAME once a handler is found. */
static wasm_error_t wasm__unwind_host_exception(wasm_runtime_t* rt, wasm__call_frame_t* cf, int is_tail_call) {
    wasm_error_t err;

    if (is_tail_call) wasm__clear_call_frame(rt, cf);
    err = wasm__throw_across_stacks(rt);
    return err == WASM_OK ? WASM__ERR_RESUME_FRAME : err;
}

/* Must run before anything outside the loop reads the frame or rt->exec->sp. */
#define WASM__SAVE_STATE()                     \
    do {                                       \
        cf->pc = pc;                           \
        cf->op_at = op_at;                     \
        rt->exec->sp = (uint32_t)(sp - stack); \
        cf->lsp = lsp;                         \
    } while (0)
#define WASM__LOAD_STATE()                   \
    do {                                     \
        pc = cf->pc;                         \
        sp = stack + rt->exec->sp;           \
        lsp = cf->lsp;                       \
        WASM__LOAD_FUEL();                   \
    } while (0)
/* Points stack at the slots of the stack rt is running on. */
#define WASM__LOAD_STACK()                   \
    do {                                     \
        stack = rt->exec->stack;             \
    } while (0)
#define WASM__ENTER_FRAME()                                             \
    do {                                                                \
        WASM__LOAD_STACK();                                             \
        cf = &rt->exec->call_frames[rt->exec->call_frame_sp - 1];       \
        mod = cf->module;                                               \
        func = cf->func;                                                \
        ops = func->ops;                                                \
        labels = cf->labels;                                            \
        locals = cf->locals;                                            \
        sp_base = cf->sp_base;                                          \
        op_at = cf->op_at;                                              \
        mem0_size = 0;                                                  \
        WASM__LOAD_STATE();                                             \
    } while (0)
/* Points cf->r at the immediates at bytecode offset offset. */
#define WASM__SET_READER(offset)                          \
    do {                                                  \
        cf->r.ptr = func->code + (offset);                \
        cf->r.end = func->code + func->code_len;          \
        cf->r.malformed = 0;                              \
    } while (0)
#define WASM__IS_TAIL_CALL(op) ((op) == 0x12 || (op) == 0x13 || (op) == 0x15)
/* Handlers that decode their own immediates must set cf->r to them first. A fuel or interrupt stop from
 * expr must leave the instruction's operands below their original stack height untouched. */
#define WASM__CALL_OUT(expr)                                                    \
    do {                                                                        \
        wasm__slot_t* call_sp_ = sp;                                            \
        WASM__SAVE_STATE();                                                     \
        err = (expr);                                                           \
        WASM__LOAD_STATE();                                                     \
        mem0_size = 0;                                                          \
        if (err != WASM_OK) {                                                   \
            if (err != WASM_ERR_OUT_OF_FUEL && err != WASM_ERR_INTERRUPTED)     \
                goto cleanup;                                                   \
            sp = call_sp_;                                                      \
            pc = op_at;                                                         \
            goto suspend;                                                       \
        }                                                                       \
    } while (0)
/* Only for 32-bit memory 0 with an offset below 2^32; a zero mem0_size forces a refresh. */
#define WASM__MEMORY_PTR(p, base, width)                                                         \
    do {                                                                                         \
        uint64_t addr_ = (uint64_t)wasm__slot_u32(base) + *pc++;                                 \
        if (addr_ + (width) <= mem0_size) {                                                      \
            (p) = mem0_data + addr_;                                                             \
        } else {                                                                                 \
            (p) = wasm__memory_access_slow(mod, 0, (base), pc[-1], (width), &mem0_data, &mem0_size); \
            if (!(p)) WASM__TRAP(WASM_ERR_OUT_OF_BOUNDS);                                        \
        }                                                                                        \
    } while (0)
/* WASM__MEMORY_PTR for 64-bit memory 0. */
#define WASM__M64_PTR(p, base, width)                                                            \
    do {                                                                                         \
        uint64_t addr_ = wasm__slot_u64(base);                                                   \
        uint64_t end_ = (uint64_t)*pc++ + (width);                                               \
        if (end_ <= mem0_size && addr_ <= mem0_size - end_) {                                    \
            (p) = mem0_data + addr_ + (end_ - (width));                                          \
        } else {                                                                                 \
            (p) = wasm__memory_access_slow(mod, 0, (base), pc[-1], (width), &mem0_data, &mem0_size); \
            if (!(p)) WASM__TRAP(WASM_ERR_OUT_OF_BOUNDS);                                        \
        }                                                                                        \
    } while (0)
/* Runs memory.copy or memory.fill, whose immediates' bytecode offset is at pc; run does so uncharged. */
#define WASM__MEMORY0_BULK(run)                        \
    do {                                               \
        if (!rt->fuel_enabled && run(mod, sp)) {       \
            sp -= 3;                                   \
            pc++;                                      \
        } else {                                       \
            WASM__SET_READER(*pc++);                   \
            WASM__CALL_OUT(wasm__exec_bulk(mod, cf));  \
        }                                              \
    } while (0)
/* Replaces the top slot, read as get into a of type, with expr stored by set. */
#define WASM__UNARY(type, get, set, expr)        \
    do {                                         \
        type a = wasm__slot_##get(sp - 1);       \
        wasm__slot_set_##set(sp - 1, expr);      \
    } while (0)
/* Replaces the top two f32 slots, a below b, with expr, whose NaN results follow wasm__f32_result_bits. */
#define WASM__F32_BINARY(expr)                                                              \
    do {                                                                                    \
        float b = wasm__slot_f32(sp - 1);                                                   \
        float a = wasm__slot_f32(sp - 2);                                                   \
        uint32_t bits_ = wasm__f32_result_bits(expr, wasm__slot_f32_bits(sp - 2),           \
                                               wasm__slot_f32_bits(sp - 1));                \
        sp--;                                                                               \
        wasm__slot_set_f32_bits(sp - 1, bits_);                                             \
    } while (0)
/* Replaces the top two f64 slots, a below b, with expr, whose NaN results follow wasm__f64_result_bits. */
#define WASM__F64_BINARY(expr)                                                              \
    do {                                                                                    \
        double b = wasm__slot_f64(sp - 1);                                                  \
        double a = wasm__slot_f64(sp - 2);                                                  \
        uint64_t bits_ = wasm__f64_result_bits(expr, wasm__slot_f64_bits(sp - 2),           \
                                               wasm__slot_f64_bits(sp - 1));                \
        sp--;                                                                               \
        wasm__slot_set_f64_bits(sp - 1, bits_);                                             \
    } while (0)
/* Replaces the top two slots, a below b, with expr. */
#define WASM__BINARY(type, get, set, expr)       \
    do {                                         \
        type b = wasm__slot_##get(sp - 1);       \
        type a = wasm__slot_##get(sp - 2);       \
        sp--;                                    \
        wasm__slot_set_##set(sp - 1, expr);      \
    } while (0)

#ifndef NDEBUG
#define WASM__CHECK_GC_OPERAND(type_idx, slot) wasm__gc_check_operand(mod, (type_idx), (slot))
#else
#define WASM__CHECK_GC_OPERAND(type_idx, slot) ((void)0)
#endif

#if defined(__GNUC__) || defined(__clang__)
#define WASM__THREADED_DISPATCH 1
#define WASM__CASE(op) wasm__op_##op
#define WASM__DEFAULT wasm__op_default
/* fuel_prev holds the instruction an out-of-fuel trap reports. */
#define WASM__NEXT()        \
    do {                    \
        op_at = pc;         \
        op = *pc++;         \
        goto* dispatch[op]; \
    } while (0)
#define WASM__LOAD_FUEL()                                                         \
    do {                                                                          \
        dispatch = rt->fuel_enabled ? wasm__fuel_dispatch : wasm__dispatch;       \
        fuel_prev = op_at;                                                        \
    } while (0)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#else
#define WASM__THREADED_DISPATCH 0
#define WASM__CASE(op) case op
#define WASM__DEFAULT default
#define WASM__NEXT() continue
#define WASM__LOAD_FUEL()                 \
    do {                                  \
        fuel_on = rt->fuel_enabled;       \
        fuel_prev = op_at;                \
    } while (0)
#endif

/* Returns WASM__ERR_RETURN_FRAME with results on the stack once the frame at rt->loop_stack's frame floor
 * returns. If resumable, fuel, interrupt, and yield stops leave the frames in place with rt->suspended set. */
static wasm_error_t wasm__interp_loop(wasm_runtime_t* rt, int resumable) {
    wasm__slot_t* stack;
    wasm__call_frame_t* cf;
    wasm_module_t* mod;
    wasm_func_t* func;
    wasm__label_t* labels;
    wasm__slot_t* locals;
    wasm__slot_t* sp;
    const uint32_t* ops;
    const uint32_t* pc;
    const uint32_t* op_at;
    const uint32_t* desc;
    wasm_module_t* call_mod;
    wasm_func_t* callee;
    wasm_value_t* call_results_dst;
    wasm_functype_t* call_type = NULL;
    uint32_t call_idx;
    uint32_t call_slots;
    uint8_t* mem0_data = NULL;
    uint64_t mem0_size = 0;
    uint32_t lsp;
    uint32_t sp_base;
    uint32_t op;
    uint32_t i;
    wasm_error_t err = WASM_OK;
    const uint32_t* fuel_prev;
#if WASM__THREADED_DISPATCH
    const void* const* dispatch;
    static const void* const wasm__dispatch[WASM__OP_COUNT] = {
        [0x00] = &&wasm__op_0x00, [0x01] = &&wasm__op_0x01, [0x02] = &&wasm__op_default,
        [0x03] = &&wasm__op_default, [0x04] = &&wasm__op_0x04, [0x05] = &&wasm__op_default,
        [0x06] = &&wasm__op_default, [0x07] = &&wasm__op_default, [0x08] = &&wasm__op_0x08,
        [0x09] = &&wasm__op_0x09, [0x0A] = &&wasm__op_0x0A, [0x0B] = &&wasm__op_default,
        [0x0C] = &&wasm__op_default, [0x0D] = &&wasm__op_default, [0x0E] = &&wasm__op_default,
        [0x0F] = &&wasm__op_0x0F, [0x10] = &&wasm__op_0x10, [0x11] = &&wasm__op_0x11, [0x12] = &&wasm__op_0x12,
        [0x13] = &&wasm__op_0x13, [0x14] = &&wasm__op_0x14, [0x15] = &&wasm__op_0x15, [0x16] = &&wasm__op_default,
        [0x17] = &&wasm__op_default, [0x18] = &&wasm__op_default, [0x19] = &&wasm__op_default,
        [0x1A] = &&wasm__op_0x1A, [0x1B] = &&wasm__op_0x1B, [0x1C] = &&wasm__op_default,
        [0x1D] = &&wasm__op_default, [0x1E] = &&wasm__op_default, [0x1F] = &&wasm__op_default,
        [0x20] = &&wasm__op_0x20, [0x21] = &&wasm__op_0x21, [0x22] = &&wasm__op_0x22, [0x23] = &&wasm__op_0x23,
        [0x24] = &&wasm__op_0x24, [0x25] = &&wasm__op_0x25, [0x26] = &&wasm__op_0x26, [0x27] = &&wasm__op_default,
        [0x28] = &&wasm__op_0x28, [0x29] = &&wasm__op_0x29, [0x2A] = &&wasm__op_0x2A, [0x2B] = &&wasm__op_0x2B,
        [0x2C] = &&wasm__op_0x2C, [0x2D] = &&wasm__op_0x2D, [0x2E] = &&wasm__op_0x2E, [0x2F] = &&wasm__op_0x2F,
        [0x30] = &&wasm__op_0x30, [0x31] = &&wasm__op_0x31, [0x32] = &&wasm__op_0x32, [0x33] = &&wasm__op_0x33,
        [0x34] = &&wasm__op_0x34, [0x35] = &&wasm__op_0x35, [0x36] = &&wasm__op_0x36, [0x37] = &&wasm__op_0x37,
        [0x38] = &&wasm__op_0x38, [0x39] = &&wasm__op_0x39, [0x3A] = &&wasm__op_0x3A, [0x3B] = &&wasm__op_0x3B,
        [0x3C] = &&wasm__op_0x3C, [0x3D] = &&wasm__op_0x3D, [0x3E] = &&wasm__op_0x3E, [0x3F] = &&wasm__op_0x3F,
        [0x40] = &&wasm__op_0x40, [0x41] = &&wasm__op_0x41, [0x42] = &&wasm__op_0x42, [0x43] = &&wasm__op_0x43,
        [0x44] = &&wasm__op_0x44, [0x45] = &&wasm__op_0x45, [0x46] = &&wasm__op_0x46, [0x47] = &&wasm__op_0x47,
        [0x48] = &&wasm__op_0x48, [0x49] = &&wasm__op_0x49, [0x4A] = &&wasm__op_0x4A, [0x4B] = &&wasm__op_0x4B,
        [0x4C] = &&wasm__op_0x4C, [0x4D] = &&wasm__op_0x4D, [0x4E] = &&wasm__op_0x4E, [0x4F] = &&wasm__op_0x4F,
        [0x50] = &&wasm__op_0x50, [0x51] = &&wasm__op_0x51, [0x52] = &&wasm__op_0x52, [0x53] = &&wasm__op_0x53,
        [0x54] = &&wasm__op_0x54, [0x55] = &&wasm__op_0x55, [0x56] = &&wasm__op_0x56, [0x57] = &&wasm__op_0x57,
        [0x58] = &&wasm__op_0x58, [0x59] = &&wasm__op_0x59, [0x5A] = &&wasm__op_0x5A, [0x5B] = &&wasm__op_0x5B,
        [0x5C] = &&wasm__op_0x5C, [0x5D] = &&wasm__op_0x5D, [0x5E] = &&wasm__op_0x5E, [0x5F] = &&wasm__op_0x5F,
        [0x60] = &&wasm__op_0x60, [0x61] = &&wasm__op_0x61, [0x62] = &&wasm__op_0x62, [0x63] = &&wasm__op_0x63,
        [0x64] = &&wasm__op_0x64, [0x65] = &&wasm__op_0x65, [0x66] = &&wasm__op_0x66, [0x67] = &&wasm__op_0x67,
        [0x68] = &&wasm__op_0x68, [0x69] = &&wasm__op_0x69, [0x6A] = &&wasm__op_0x6A, [0x6B] = &&wasm__op_0x6B,
        [0x6C] = &&wasm__op_0x6C, [0x6D] = &&wasm__op_0x6D, [0x6E] = &&wasm__op_0x6E, [0x6F] = &&wasm__op_0x6F,
        [0x70] = &&wasm__op_0x70, [0x71] = &&wasm__op_0x71, [0x72] = &&wasm__op_0x72, [0x73] = &&wasm__op_0x73,
        [0x74] = &&wasm__op_0x74, [0x75] = &&wasm__op_0x75, [0x76] = &&wasm__op_0x76, [0x77] = &&wasm__op_0x77,
        [0x78] = &&wasm__op_0x78, [0x79] = &&wasm__op_0x79, [0x7A] = &&wasm__op_0x7A, [0x7B] = &&wasm__op_0x7B,
        [0x7C] = &&wasm__op_0x7C, [0x7D] = &&wasm__op_0x7D, [0x7E] = &&wasm__op_0x7E, [0x7F] = &&wasm__op_0x7F,
        [0x80] = &&wasm__op_0x80, [0x81] = &&wasm__op_0x81, [0x82] = &&wasm__op_0x82, [0x83] = &&wasm__op_0x83,
        [0x84] = &&wasm__op_0x84, [0x85] = &&wasm__op_0x85, [0x86] = &&wasm__op_0x86, [0x87] = &&wasm__op_0x87,
        [0x88] = &&wasm__op_0x88, [0x89] = &&wasm__op_0x89, [0x8A] = &&wasm__op_0x8A, [0x8B] = &&wasm__op_0x8B,
        [0x8C] = &&wasm__op_0x8C, [0x8D] = &&wasm__op_0x8D, [0x8E] = &&wasm__op_0x8E, [0x8F] = &&wasm__op_0x8F,
        [0x90] = &&wasm__op_0x90, [0x91] = &&wasm__op_0x91, [0x92] = &&wasm__op_0x92, [0x93] = &&wasm__op_0x93,
        [0x94] = &&wasm__op_0x94, [0x95] = &&wasm__op_0x95, [0x96] = &&wasm__op_0x96, [0x97] = &&wasm__op_0x97,
        [0x98] = &&wasm__op_0x98, [0x99] = &&wasm__op_0x99, [0x9A] = &&wasm__op_0x9A, [0x9B] = &&wasm__op_0x9B,
        [0x9C] = &&wasm__op_0x9C, [0x9D] = &&wasm__op_0x9D, [0x9E] = &&wasm__op_0x9E, [0x9F] = &&wasm__op_0x9F,
        [0xA0] = &&wasm__op_0xA0, [0xA1] = &&wasm__op_0xA1, [0xA2] = &&wasm__op_0xA2, [0xA3] = &&wasm__op_0xA3,
        [0xA4] = &&wasm__op_0xA4, [0xA5] = &&wasm__op_0xA5, [0xA6] = &&wasm__op_0xA6, [0xA7] = &&wasm__op_0xA7,
        [0xA8] = &&wasm__op_0xA8, [0xA9] = &&wasm__op_0xA9, [0xAA] = &&wasm__op_0xAA, [0xAB] = &&wasm__op_0xAB,
        [0xAC] = &&wasm__op_0xAC, [0xAD] = &&wasm__op_0xAD, [0xAE] = &&wasm__op_0xAE, [0xAF] = &&wasm__op_0xAF,
        [0xB0] = &&wasm__op_0xB0, [0xB1] = &&wasm__op_0xB1, [0xB2] = &&wasm__op_0xB2, [0xB3] = &&wasm__op_0xB3,
        [0xB4] = &&wasm__op_0xB4, [0xB5] = &&wasm__op_0xB5, [0xB6] = &&wasm__op_0xB6, [0xB7] = &&wasm__op_0xB7,
        [0xB8] = &&wasm__op_0xB8, [0xB9] = &&wasm__op_0xB9, [0xBA] = &&wasm__op_0xBA, [0xBB] = &&wasm__op_0xBB,
        [0xBC] = &&wasm__op_default, [0xBD] = &&wasm__op_default, [0xBE] = &&wasm__op_default, [0xBF] = &&wasm__op_default,
        [0xC0] = &&wasm__op_0xC0, [0xC1] = &&wasm__op_0xC1, [0xC2] = &&wasm__op_0xC2, [0xC3] = &&wasm__op_0xC3,
        [0xC4] = &&wasm__op_0xC4, [0xC5] = &&wasm__op_default, [0xC6] = &&wasm__op_default,
        [0xC7] = &&wasm__op_default, [0xC8] = &&wasm__op_default, [0xC9] = &&wasm__op_default,
        [0xCA] = &&wasm__op_default, [0xCB] = &&wasm__op_default, [0xCC] = &&wasm__op_default,
        [0xCD] = &&wasm__op_default, [0xCE] = &&wasm__op_default, [0xCF] = &&wasm__op_default,
        [0xD0] = &&wasm__op_default, [0xD1] = &&wasm__op_0xD1, [0xD2] = &&wasm__op_0xD2, [0xD3] = &&wasm__op_0xD3,
        [0xD4] = &&wasm__op_0xD4, [0xD5] = &&wasm__op_0xD5, [0xD6] = &&wasm__op_0xD6, [0xD7] = &&wasm__op_default,
        [0xD8] = &&wasm__op_default, [0xD9] = &&wasm__op_default, [0xDA] = &&wasm__op_default,
        [0xDB] = &&wasm__op_default, [0xDC] = &&wasm__op_default, [0xDD] = &&wasm__op_default,
        [0xDE] = &&wasm__op_default, [0xDF] = &&wasm__op_default, [0xE0] = &&wasm__op_0xE0,
        [0xE1] = &&wasm__op_0xE1, [0xE2] = &&wasm__op_0xE2, [0xE3] = &&wasm__op_0xE3,
        [0xE4] = &&wasm__op_0xE4, [0xE5] = &&wasm__op_0xE5, [0xE6] = &&wasm__op_0xE6,
        [0xE7] = &&wasm__op_default, [0xE8] = &&wasm__op_default, [0xE9] = &&wasm__op_default,
        [0xEA] = &&wasm__op_default, [0xEB] = &&wasm__op_default, [0xEC] = &&wasm__op_default,
        [0xED] = &&wasm__op_default, [0xEE] = &&wasm__op_default, [0xEF] = &&wasm__op_default,
        [0xF0] = &&wasm__op_default, [0xF1] = &&wasm__op_default, [0xF2] = &&wasm__op_default,
        [0xF3] = &&wasm__op_default, [0xF4] = &&wasm__op_default, [0xF5] = &&wasm__op_default,
        [0xF6] = &&wasm__op_default, [0xF7] = &&wasm__op_default, [0xF8] = &&wasm__op_default,
        [0xF9] = &&wasm__op_default, [0xFA] = &&wasm__op_default, [0xFB] = &&wasm__op_0xFB,
        [0xFC] = &&wasm__op_0xFC, [0xFD] = &&wasm__op_default, [0xFE] = &&wasm__op_0xFE, [0xFF] = &&wasm__op_default,
        [WASM__OP_BR] = &&wasm__op_WASM__OP_BR, [WASM__OP_BR_LOOP] = &&wasm__op_WASM__OP_BR_LOOP,
        [WASM__OP_BR_X] = &&wasm__op_WASM__OP_BR_X, [WASM__OP_BR_IF] = &&wasm__op_WASM__OP_BR_IF,
        [WASM__OP_BR_IF_LOOP] = &&wasm__op_WASM__OP_BR_IF_LOOP, [WASM__OP_BR_IF_X] = &&wasm__op_WASM__OP_BR_IF_X,
        [WASM__OP_BR_TABLE] = &&wasm__op_WASM__OP_BR_TABLE,
        [WASM__OP_LOCAL_GET_V128] = &&wasm__op_WASM__OP_LOCAL_GET_V128,
        [WASM__OP_LOCAL_SET_V128] = &&wasm__op_WASM__OP_LOCAL_SET_V128,
        [WASM__OP_LOCAL_TEE_V128] = &&wasm__op_WASM__OP_LOCAL_TEE_V128,
        [WASM__OP_DROP_V128] = &&wasm__op_WASM__OP_DROP_V128, [WASM__OP_SELECT_V128] = &&wasm__op_WASM__OP_SELECT_V128,
        [WASM__OP_MEMORY_X] = &&wasm__op_WASM__OP_MEMORY_X, [WASM__OP_TRY] = &&wasm__op_WASM__OP_TRY,
        [WASM__OP_TRY_TABLE] = &&wasm__op_WASM__OP_TRY_TABLE, [WASM__OP_TRY_LEAVE] = &&wasm__op_WASM__OP_TRY_LEAVE,
        [WASM__OP_BR_ON_CAST] = &&wasm__op_WASM__OP_BR_ON_CAST, [WASM__OP_REF_TEST] = &&wasm__op_WASM__OP_REF_TEST,
        [WASM__OP_REF_CAST] = &&wasm__op_WASM__OP_REF_CAST,
        [WASM__OP_REF_CAST_DESC] = &&wasm__op_WASM__OP_REF_CAST_DESC,
        [WASM__OP_BR_ON_CAST_DESC] = &&wasm__op_WASM__OP_BR_ON_CAST_DESC,
        [WASM__OP_STRUCT_GET] = &&wasm__op_WASM__OP_STRUCT_GET, [WASM__OP_STRUCT_SET] = &&wasm__op_WASM__OP_STRUCT_SET,
        [WASM__OP_ARRAY_GET] = &&wasm__op_WASM__OP_ARRAY_GET, [WASM__OP_ARRAY_SET] = &&wasm__op_WASM__OP_ARRAY_SET,
        [WASM__OP_ARRAY_LEN] = &&wasm__op_WASM__OP_ARRAY_LEN, [WASM__OP_REF_I31] = &&wasm__op_WASM__OP_REF_I31,
        [WASM__OP_I31_GET_S] = &&wasm__op_WASM__OP_I31_GET_S, [WASM__OP_I31_GET_U] = &&wasm__op_WASM__OP_I31_GET_U,
        [WASM__OP_TRUNC_SAT] = &&wasm__op_WASM__OP_TRUNC_SAT, [WASM__OP_GC_NEW] = &&wasm__op_WASM__OP_GC_NEW,
        [WASM__OP_V128_CONST] = &&wasm__op_WASM__OP_V128_CONST, [WASM__OP_SIMD_UNARY] = &&wasm__op_WASM__OP_SIMD_UNARY,
        [WASM__OP_SIMD_BINARY] = &&wasm__op_WASM__OP_SIMD_BINARY,
        [WASM__OP_SIMD_TERNARY] = &&wasm__op_WASM__OP_SIMD_TERNARY,
        [WASM__OP_SIMD_SHIFT] = &&wasm__op_WASM__OP_SIMD_SHIFT, [WASM__OP_SIMD_TEST] = &&wasm__op_WASM__OP_SIMD_TEST,
        [WASM__OP_SIMD_SPLAT] = &&wasm__op_WASM__OP_SIMD_SPLAT,
        [WASM__OP_SIMD_EXTRACT_LANE] = &&wasm__op_WASM__OP_SIMD_EXTRACT_LANE,
        [WASM__OP_SIMD_REPLACE_LANE] = &&wasm__op_WASM__OP_SIMD_REPLACE_LANE,
        [WASM__OP_I8X16_SHUFFLE] = &&wasm__op_WASM__OP_I8X16_SHUFFLE,
        [WASM__OP_V128_LOAD] = &&wasm__op_WASM__OP_V128_LOAD, [WASM__OP_V128_STORE] = &&wasm__op_WASM__OP_V128_STORE,
        [WASM__OP_SIMD_MEMORY] = &&wasm__op_WASM__OP_SIMD_MEMORY,
        [WASM__OP_SIMD_MEMORY_X] = &&wasm__op_WASM__OP_SIMD_MEMORY_X,
#define WASM__M64_LABEL(code) [WASM__OP_M64_##code] = &&wasm__op_WASM__OP_M64_##code,
        WASM__MEMORY_OPS(WASM__M64_LABEL)
#undef WASM__M64_LABEL
        [WASM__OP_M64_V128_LOAD] = &&wasm__op_WASM__OP_M64_V128_LOAD,
        [WASM__OP_M64_V128_STORE] = &&wasm__op_WASM__OP_M64_V128_STORE,
        [WASM__OP_MEMORY_COPY0] = &&wasm__op_WASM__OP_MEMORY_COPY0,
        [WASM__OP_MEMORY_FILL0] = &&wasm__op_WASM__OP_MEMORY_FILL0,
        [WASM__OP_TRY_END] = &&wasm__op_WASM__OP_TRY_END,
        [WASM__OP_END] = &&wasm__op_WASM__OP_END,
#define WASM__FUSED_LABEL(name, first, units, last) [WASM__OP_##name] = &&wasm__op_WASM__OP_##name,
        WASM__FUSED_OPS(WASM__FUSED_LABEL)
#undef WASM__FUSED_LABEL
    };
    static const void* const wasm__fuel_dispatch[WASM__OP_COUNT] = {
        [0 ... WASM__OP_FREE - 1] = &&wasm__op_fuel,
        [WASM__OP_TRY_END] = &&wasm__op_WASM__OP_TRY_END, [WASM__OP_END] = &&wasm__op_WASM__OP_END,
        [WASM__OP_FUSED ... WASM__OP_COUNT - 1] = &&wasm__op_fuel_fused
    };
#else
    int fuel_on;
#endif

    WASM__ENTER_FRAME();

    for (;;) {
#if WASM__THREADED_DISPATCH
        WASM__NEXT();
    wasm__op_fuel:
        if (rt->fuel == 0) {
            pc = op_at;
            op_at = fuel_prev;
            err = WASM_ERR_OUT_OF_FUEL;
            goto suspend;
        }
        rt->fuel--;
        fuel_prev = op_at;
        goto* wasm__dispatch[op];
    wasm__op_fuel_fused:
        if (rt->fuel < wasm__fused_info[op - WASM__OP_FUSED].units) {
            if (rt->fuel == 0) {
                pc = op_at;
                op_at = fuel_prev;
                err = WASM_ERR_OUT_OF_FUEL;
                goto suspend;
            }
            rt->fuel--;
            fuel_prev = op_at;
            op = wasm__fused_info[op - WASM__OP_FUSED].first;
            goto* wasm__dispatch[op];
        }
        rt->fuel -= wasm__fused_info[op - WASM__OP_FUSED].units;
        fuel_prev = op_at + wasm__fused_info[op - WASM__OP_FUSED].last;
        goto* wasm__dispatch[op];
        do {
#else
        op_at = pc;
        op = *pc++;
        if (fuel_on && (op < WASM__OP_FREE || op >= WASM__OP_FUSED)) {
            if (rt->fuel == 0) {
                pc = op_at;
                op_at = fuel_prev;
                err = WASM_ERR_OUT_OF_FUEL;
                goto suspend;
            }
            if (op < WASM__OP_FUSED) {
                rt->fuel--;
                fuel_prev = op_at;
            } else if (rt->fuel < wasm__fused_info[op - WASM__OP_FUSED].units) {
                rt->fuel--;
                fuel_prev = op_at;
                op = wasm__fused_info[op - WASM__OP_FUSED].first;
            } else {
                rt->fuel -= wasm__fused_info[op - WASM__OP_FUSED].units;
                fuel_prev = op_at + wasm__fused_info[op - WASM__OP_FUSED].last;
            }
        }
        switch (op) {
#endif
            WASM__CASE(0x00):
                WASM__TRAP(WASM_ERR_UNREACHABLE);
            WASM__CASE(0x01): /* nop */
                WASM__NEXT();
            WASM__CASE(0x04): /* if */
                if (wasm__slot_u32(--sp))
                    pc++;
                else
                    pc = ops + *pc;
                WASM__NEXT();
            WASM__CASE(0x08): { /* throw */
                uint32_t tag_index = *pc++;
                uint32_t payload_slots = 0;

                if (tag_index >= mod->num_tags) WASM__TRAP(WASM_ERR_MALFORMED);
                err = wasm__exn_throw_slots(rt, mod, tag_index, sp, &payload_slots);
                if (err != WASM_OK) goto cleanup;
                sp -= payload_slots;
                goto throw_pending;
            }
            WASM__CASE(0x09): /* rethrow */
                err = wasm__exn_rethrow(rt, labels[lsp - 1u - *pc++].caught);
                if (err != WASM_OK) goto cleanup;
                goto throw_pending;
            WASM__CASE(0x0A): /* throw_ref */
                if (!wasm__exn_throw_ref(rt, wasm__slot_ref(--sp))) WASM__TRAP(WASM_ERR_TRAP);
                goto throw_pending;
            WASM__CASE(WASM__OP_TRY): {
                wasm__label_t* label = &labels[lsp++];

                label->handler = ops + pc[0];
                label->caught = NULL;
                label->sp_base = sp_base + pc[1];
                label->opcode = 0x06;
                label->active_catch = 0;
                pc += 2;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_TRY_TABLE): {
                wasm__label_t* label = &labels[lsp++];

                label->handler = pc + 1;
                label->caught = NULL;
                label->sp_base = sp_base + pc[0];
                label->opcode = 0x1F;
                label->active_catch = 0;
                pc += 2u + pc[1] * 6u;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_TRY_LEAVE):
                wasm__drop_labels(rt, labels, lsp, 1);
                lsp--;
                pc = ops + *pc;
                WASM__NEXT();
            WASM__CASE(WASM__OP_TRY_END):
                wasm__drop_labels(rt, labels, lsp, 1);
                lsp--;
                WASM__NEXT();

            WASM__CASE(WASM__OP_BR):
                pc = ops + *pc;
                WASM__NEXT();
            WASM__CASE(WASM__OP_BR_LOOP):
                pc = ops + *pc;
                if (wasm__interrupt_pending(rt)) goto interrupted;
                WASM__NEXT();
            WASM__CASE(WASM__OP_BR_X):
                desc = pc;
                goto do_branch;
            WASM__CASE(WASM__OP_BR_IF):
                if (wasm__slot_u32(--sp))
                    pc = ops + *pc;
                else
                    pc++;
                WASM__NEXT();
            WASM__CASE(WASM__OP_BR_IF_LOOP):
                if (wasm__slot_u32(--sp)) {
                    pc = ops + *pc;
                    if (wasm__interrupt_pending(rt)) goto interrupted;
                } else {
                    pc++;
                }
                WASM__NEXT();
            WASM__CASE(WASM__OP_BR_IF_X):
                if (wasm__slot_u32(--sp)) {
                    desc = pc;
                    goto do_branch;
                }
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_BR_TABLE): {
                uint32_t selected = wasm__slot_u32(--sp);

                if (selected > pc[0]) selected = pc[0];
                desc = pc + 1u + selected * 4u;
                goto do_branch;
            }
            WASM__CASE(0x0F): /* return */
            WASM__CASE(WASM__OP_END):
                goto return_frame;

            WASM__CASE(0x10): /* call */
                call_idx = pc[0];
                call_slots = pc[1];
                pc += 2;
                call_mod = mod;
                callee = &mod->funcs[call_idx];
                if (callee->is_import) goto do_host_call;
                goto do_call;
            WASM__CASE(0x12): /* return_call */
                call_idx = pc[0];
                call_slots = pc[1];
                pc += 2;
                call_mod = mod;
                callee = &mod->funcs[call_idx];
                if (callee->is_import) goto do_host_call;
                goto do_tail_call;
            WASM__CASE(0x11):   /* call_indirect */
            WASM__CASE(0x13): { /* return_call_indirect */
                uint32_t type_idx = pc[0];
                wasm_table_t* table = &mod->tables[pc[1]];
                uint64_t elem_index;
                uint32_t ref_id;

                call_slots = pc[2];
                pc += 3;
                sp--;
                if (table->is_import) table = wasm__table_actual(table);
                elem_index = wasm__slot_index(sp, table->is_64);
                if (elem_index >= table->size || !table->elems) WASM__TRAP(WASM_ERR_UNDEFINED_ELEMENT);
                ref_id = table->elems[elem_index].of.funcref;
                if (ref_id == UINT32_MAX) WASM__TRAP(WASM_ERR_UNINITIALIZED_TABLE);
                if (ref_id >= rt->num_func_refs || !rt->func_refs[ref_id].module) WASM__TRAP(WASM_ERR_MALFORMED);
                call_mod = rt->func_refs[ref_id].module;
                call_idx = rt->func_refs[ref_id].func_idx;
                callee = &call_mod->funcs[call_idx];
                if ((call_mod != mod || callee->type_idx != type_idx) &&
                    !wasm__indirect_callee_matches(mod, type_idx, call_mod, callee))
                    WASM__TRAP(WASM_ERR_INDIRECT_CALL_TYPE_MISMATCH);
                if (callee->is_import) goto do_host_call;
                if (op == 0x13) goto do_tail_call;
                goto do_call;
            }
            WASM__CASE(0x14):   /* call_ref */
            WASM__CASE(0x15): { /* return_call_ref */
                uint32_t type_idx = pc[0];
                uint32_t ref_id;

                call_slots = pc[1];
                pc += 2;
                ref_id = wasm__slot_funcref(--sp);
                if (wasm__slot_u64(sp) == 0) {
                    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null function reference");
                    WASM__TRAP(WASM_ERR_TRAP);
                }
                if (ref_id >= rt->num_func_refs || !rt->func_refs[ref_id].module) WASM__TRAP(WASM_ERR_MALFORMED);
                call_mod = rt->func_refs[ref_id].module;
                call_idx = rt->func_refs[ref_id].func_idx;
                callee = &call_mod->funcs[call_idx];
                if ((call_mod != mod || callee->type_idx != type_idx) &&
                    !wasm__indirect_callee_matches(mod, type_idx, call_mod, callee))
                    WASM__TRAP(WASM_ERR_INDIRECT_CALL_TYPE_MISMATCH);
                if (callee->is_import) goto do_host_call;
                if (op == 0x15) goto do_tail_call;
                goto do_call;
            }
            WASM__CASE(0xE0):
            WASM__CASE(0xE1):
            WASM__CASE(0xE2):
            WASM__CASE(0xE3):
            WASM__CASE(0xE4):
            WASM__CASE(0xE5):
            WASM__CASE(0xE6):
                WASM__SAVE_STATE();
                err = wasm__exec_stack_switching(rt, op, &call_mod, &call_idx, &call_slots);
                if (err == WASM_OK) goto resume_frame;
                goto stack_switching_stopped;
            WASM__CASE(0xFB):
                WASM__SET_READER(*pc++);
                WASM__CALL_OUT(wasm__exec_gc(mod, cf));
                WASM__NEXT();
            WASM__CASE(0xFC):
                WASM__SET_READER(*pc++);
                WASM__CALL_OUT(wasm__exec_bulk(mod, cf));
                WASM__NEXT();
            WASM__CASE(0xFE):
                WASM__SET_READER(*pc++);
                WASM__CALL_OUT(wasm__exec_atomic(mod, cf));
                WASM__NEXT();
            WASM__CASE(WASM__OP_GC_NEW): {
                const uint32_t* imm = pc;

                pc += 3;
                WASM__CALL_OUT(wasm__exec_gc_new(mod, imm[0], imm[1], imm[2]));
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_STRUCT_GET): {
                uint8_t* object = (uint8_t*)wasm__slot_ref(sp - 1);

                if (WASM__UNLIKELY(!object)) WASM__TRAP(WASM_ERR_TRAP);
                WASM__CHECK_GC_OPERAND(pc[2], sp - 1);
                sp += wasm__field_load(object + pc[0], pc[1], sp - 1) - 1u;
                pc += 3;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_STRUCT_SET): {
                uint32_t slots = wasm__field_slots(pc[1]);
                uint8_t* object = (uint8_t*)wasm__slot_ref(sp - 1 - slots);

                if (WASM__UNLIKELY(!object)) WASM__TRAP(WASM_ERR_TRAP);
                WASM__CHECK_GC_OPERAND(pc[2], sp - 1 - slots);
                wasm__field_store(object + pc[0], pc[1], sp - slots);
                sp -= slots + 1u;
                pc += 3;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_ARRAY_GET): {
                uint32_t index = wasm__slot_u32(sp - 1);
                wasm_gc_array_t* array = (wasm_gc_array_t*)wasm__slot_ref(sp - 2);

                if (WASM__UNLIKELY(!array || index >= array->length || (int32_t)index < 0))
                    WASM__TRAP(array || (int32_t)index < 0 ? WASM_ERR_OUT_OF_BOUNDS : WASM_ERR_TRAP);
                WASM__CHECK_GC_OPERAND(pc[3], sp - 2);
                sp--;
                sp += wasm__field_load((uint8_t*)array + pc[0] + (size_t)index * pc[1], pc[2], sp - 1) - 1u;
                pc += 4;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_ARRAY_SET): {
                uint32_t slots = wasm__field_slots(pc[2]);
                uint32_t index = wasm__slot_u32(sp - 1 - slots);
                wasm_gc_array_t* array = (wasm_gc_array_t*)wasm__slot_ref(sp - 2 - slots);

                if (WASM__UNLIKELY(!array || index >= array->length || (int32_t)index < 0))
                    WASM__TRAP(array || (int32_t)index < 0 ? WASM_ERR_OUT_OF_BOUNDS : WASM_ERR_TRAP);
                WASM__CHECK_GC_OPERAND(pc[3], sp - 2 - slots);
                wasm__field_store((uint8_t*)array + pc[0] + (size_t)index * pc[1], pc[2], sp - slots);
                sp -= slots + 2u;
                pc += 4;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_ARRAY_LEN): {
                const wasm_gc_array_t* array = (const wasm_gc_array_t*)wasm__slot_ref(sp - 1);

                if (WASM__UNLIKELY(!array)) WASM__TRAP(WASM_ERR_TRAP);
                wasm__slot_set_u32(sp - 1, array->length);
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_REF_I31):
                wasm__slot_set_ref(sp - 1, wasm__gc_i31_encode(wasm__slot_i32(sp - 1)));
                WASM__NEXT();
            WASM__CASE(WASM__OP_I31_GET_S):
                if (WASM__UNLIKELY((wasm__slot_ref(sp - 1) & WASM__GC_I31_TAG) == 0)) WASM__TRAP(WASM_ERR_TRAP);
                wasm__slot_set_i32(sp - 1, wasm__gc_i31_get_s(wasm__slot_ref(sp - 1)));
                WASM__NEXT();
            WASM__CASE(WASM__OP_I31_GET_U):
                if (WASM__UNLIKELY((wasm__slot_ref(sp - 1) & WASM__GC_I31_TAG) == 0)) WASM__TRAP(WASM_ERR_TRAP);
                wasm__slot_set_u32(sp - 1, wasm__gc_i31_get_u(wasm__slot_ref(sp - 1)));
                WASM__NEXT();
            WASM__CASE(WASM__OP_TRUNC_SAT):
                switch (*pc++) {
                    case 0x00:
                        wasm__slot_set_i32(sp - 1, wasm__trunc_sat_i32_s((double)wasm__slot_f32(sp - 1)));
                        break;
                    case 0x01:
                        wasm__slot_set_u32(sp - 1, wasm__trunc_sat_i32_u((double)wasm__slot_f32(sp - 1)));
                        break;
                    case 0x02:
                        wasm__slot_set_i32(sp - 1, wasm__trunc_sat_i32_s(wasm__slot_f64(sp - 1)));
                        break;
                    case 0x03:
                        wasm__slot_set_u32(sp - 1, wasm__trunc_sat_i32_u(wasm__slot_f64(sp - 1)));
                        break;
                    case 0x04:
                        wasm__slot_set_i64(sp - 1, wasm__trunc_sat_i64_s((double)wasm__slot_f32(sp - 1)));
                        break;
                    case 0x05:
                        wasm__slot_set_u64(sp - 1, wasm__trunc_sat_i64_u((double)wasm__slot_f32(sp - 1)));
                        break;
                    case 0x06:
                        wasm__slot_set_i64(sp - 1, wasm__trunc_sat_i64_s(wasm__slot_f64(sp - 1)));
                        break;
                    default:
                        wasm__slot_set_u64(sp - 1, wasm__trunc_sat_i64_u(wasm__slot_f64(sp - 1)));
                        break;
                }
                WASM__NEXT();
            WASM__CASE(WASM__OP_REF_TEST):
            WASM__CASE(WASM__OP_REF_CAST):
            WASM__CASE(WASM__OP_BR_ON_CAST): {
                int matches = wasm__cast_matches(rt, mod, pc[0], pc[1], sp - 1);

                if (op == WASM__OP_BR_ON_CAST) {
                    if (matches != ((pc[0] & WASM__CAST_ON_FAIL) != 0)) {
                        desc = pc + 2;
                        goto do_branch;
                    }
                    pc += 6;
                    WASM__NEXT();
                }
                if (op == WASM__OP_REF_TEST) {
                    wasm__slot_set_i32(sp - 1, matches);
                } else if (WASM__UNLIKELY(!matches)) {
                    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "cast failure");
                    WASM__TRAP(WASM_ERR_TRAP);
                }
                pc += 2;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_REF_CAST_DESC):
            WASM__CASE(WASM__OP_BR_ON_CAST_DESC): {
                const wasm_gc_header_t* descriptor = (const wasm_gc_header_t*)wasm__slot_ref(--sp);
                int matches;

                if (WASM__UNLIKELY(!descriptor)) {
                    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null descriptor reference");
                    WASM__TRAP(WASM_ERR_TRAP);
                }
                if (wasm__slot_u64(sp - 1) == 0 && (pc[0] & WASM__CAST_NULLABLE))
                    matches = 1;
                else
                    matches = wasm__gc_slot_descriptor(rt, sp - 1) == descriptor;
                if (op == WASM__OP_REF_CAST_DESC) {
                    if (WASM__UNLIKELY(!matches)) {
                        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "descriptor cast failure");
                        WASM__TRAP(WASM_ERR_TRAP);
                    }
                    pc += 2;
                    WASM__NEXT();
                }
                if (matches != ((pc[0] & WASM__CAST_ON_FAIL) != 0)) {
                    desc = pc + 2;
                    goto do_branch;
                }
                pc += 6;
                WASM__NEXT();
            }

            /* Parametric */
            WASM__CASE(0x1A):
                sp--;
                WASM__NEXT();
            WASM__CASE(0x1B):
                sp -= 2;
                if (!wasm__slot_u32(sp + 1)) sp[-1] = sp[0];
                WASM__NEXT();
            WASM__CASE(WASM__OP_DROP_V128):
                sp -= WASM__V128_SLOTS;
                WASM__NEXT();
            WASM__CASE(WASM__OP_SELECT_V128):
                sp -= WASM__V128_SLOTS + 1u;
                if (!wasm__slot_u32(sp + WASM__V128_SLOTS)) memcpy(sp - WASM__V128_SLOTS, sp, 16);
                WASM__NEXT();

            /* Variables */
            WASM__CASE(0x20):
                *sp++ = locals[*pc++];
                WASM__NEXT();
            WASM__CASE(0x21):
                locals[*pc++] = *--sp;
                WASM__NEXT();
            WASM__CASE(0x22):
                locals[*pc++] = sp[-1];
                WASM__NEXT();
            WASM__CASE(WASM__OP_LOCAL_GET_V128):
                memcpy(sp, locals + *pc++, 16);
                sp += WASM__V128_SLOTS;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LOCAL_SET_V128):
                sp -= WASM__V128_SLOTS;
                memcpy(locals + *pc++, sp, 16);
                WASM__NEXT();
            WASM__CASE(WASM__OP_LOCAL_TEE_V128):
                memcpy(locals + *pc++, sp - WASM__V128_SLOTS, 16);
                WASM__NEXT();
            WASM__CASE(0x23): {
                const wasm_global_t* global = &mod->globals[*pc++];
                const wasm_value_t* cell = global->is_import ? global->import_value : &global->value;

                if (global->type == WASM_TYPE_I64) {
                    wasm__slot_set_i64(sp++, cell->of.i64);
                } else if (global->type == WASM_TYPE_I32) {
                    wasm__slot_set_i32(sp++, cell->of.i32);
                } else {
                    wasm_value_t value = wasm__global_get_value(global);

                    sp += wasm__slot_from_value(sp, &value);
                }
                WASM__NEXT();
            }
            WASM__CASE(0x24): {
                uint32_t x = *pc++;
                wasm_global_t* global = &mod->globals[x];

                if (!global->is_mutable) {
                    WASM__SET_ERR(rt, WASM_ERR_TYPE_MISMATCH, "global %u is immutable", (unsigned)x);
                    err = WASM_ERR_TYPE_MISMATCH;
                    goto cleanup;
                }
                sp -= wasm__valtype_slots(global->type);
                if (global->type == WASM_TYPE_I64)
                    *(global->is_import ? global->import_value : &global->value) = wasm_i64(wasm__slot_i64(sp));
                else if (global->type == WASM_TYPE_I32)
                    *(global->is_import ? global->import_value : &global->value) = wasm_i32(wasm__slot_i32(sp));
                else
                    wasm__set_global_from_slot(rt, global, sp);
                WASM__NEXT();
            }
            WASM__CASE(0x25): {
                uint32_t table_idx = *pc++;
                wasm_table_t* table;
                uint64_t element_index;

                if (table_idx >= mod->num_tables) WASM__TRAP(WASM_ERR_MALFORMED);
                table = wasm__table_at(mod, table_idx);
                if (!table) WASM__TRAP(WASM_ERR_MALFORMED);
                element_index = wasm__slot_index(sp - 1, table->is_64);
                if (element_index >= table->size || !table->elems) WASM__TRAP(WASM_ERR_OUT_OF_BOUNDS);
                wasm__slot_from_value(sp - 1, &table->elems[element_index]);
                WASM__NEXT();
            }
            WASM__CASE(0x26): {
                uint32_t table_idx = *pc++;
                wasm_table_t* table;
                wasm_value_t value;
                uint64_t element_index;

                if (table_idx >= mod->num_tables) WASM__TRAP(WASM_ERR_MALFORMED);
                table = wasm__table_at(mod, table_idx);
                if (!table) WASM__TRAP(WASM_ERR_MALFORMED);
                value = wasm__value_from_slot(rt, table->reftype, &table->reftype_info, --sp);
                element_index = wasm__slot_index(--sp, table->is_64);
                if (element_index >= table->size || !table->elems) WASM__TRAP(WASM_ERR_OUT_OF_BOUNDS);
                wasm__store_table_elem(table, element_index, &value);
                WASM__NEXT();
            }

            /* Memory access */
#define WASM__LOAD_CASE(op, memory_ptr, width, kind, value) \
    WASM__CASE(op): {                                       \
        uint8_t* p;                                         \
                                                            \
        memory_ptr(p, sp - 1, width);                       \
        wasm__slot_set_##kind(sp - 1, value);               \
        WASM__NEXT();                                       \
    }
#define WASM__STORE_CASE(op, memory_ptr, width, store) \
    WASM__CASE(op): {                                  \
        uint8_t* p;                                    \
                                                       \
        memory_ptr(p, sp - 2, width);                  \
        store;                                         \
        sp -= 2;                                       \
        WASM__NEXT();                                  \
    }
#define WASM__LOAD_CASES(code, width, kind, value)                 \
    WASM__LOAD_CASE(code, WASM__MEMORY_PTR, width, kind, value)    \
    WASM__LOAD_CASE(WASM__OP_M64_##code, WASM__M64_PTR, width, kind, value)
#define WASM__STORE_CASES(code, width, store)              \
    WASM__STORE_CASE(code, WASM__MEMORY_PTR, width, store) \
    WASM__STORE_CASE(WASM__OP_M64_##code, WASM__M64_PTR, width, store)
            WASM__LOADS(WASM__LOAD_CASES)
            WASM__STORES(WASM__STORE_CASES)
#undef WASM__LOAD_CASES
#undef WASM__STORE_CASES
#undef WASM__LOAD_CASE
#undef WASM__STORE_CASE

            WASM__CASE(WASM__OP_MEMORY_X): {
                uint32_t memory_op = pc[0];
                const wasm__slot_t* base = memory_op >= 0x36 ? sp - 2 : sp - 1;
                uint8_t* p = wasm__memory_access_slow(mod, pc[1], base, (uint64_t)pc[2] | ((uint64_t)pc[3] << 32),
                                                      wasm__memory_width(memory_op), &mem0_data, &mem0_size);

                if (!p) WASM__TRAP(WASM_ERR_OUT_OF_BOUNDS);
                wasm__memory_transfer(memory_op, p, sp);
                if (memory_op >= 0x36) sp -= 2;
                pc += 4;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_MEMORY_COPY0):
                WASM__MEMORY0_BULK(wasm__memory0_copy);
                WASM__NEXT();
            WASM__CASE(WASM__OP_MEMORY_FILL0):
                WASM__MEMORY0_BULK(wasm__memory0_fill);
                WASM__NEXT();
            WASM__CASE(0x3F): {
                uint32_t mem_idx = *pc++;
                wasm_memory_t* memory = wasm__memory_at(mod, mem_idx);

                if (!memory) WASM__TRAP(WASM_ERR_MALFORMED);
                wasm__slot_set_index(sp++, wasm__memory_pages(memory), memory->is_64);
                WASM__NEXT();
            }
            WASM__CASE(0x40): {
                int64_t res;
                uint32_t mem_idx = *pc++;
                wasm_memory_t* memory;
                uint64_t pages;
                uint64_t units = 0;

                memory = wasm__memory_at(mod, mem_idx);
                if (!memory) WASM__TRAP(WASM_ERR_MALFORMED);
                pages = wasm__slot_index(sp - 1, memory->is_64);
                if (rt->fuel_enabled && pages <= memory->max_pages - wasm__memory_pages(memory)) {
                    uint64_t page_size = memory->page_size ? memory->page_size : WASM_PAGE_SIZE;

                    units = pages > UINT64_MAX / page_size ? UINT64_MAX : pages * page_size / WASM__FUEL_BYTES_PER_UNIT;
                    if (rt->fuel < units) {
                        rt->fuel = 0;
                        pc = op_at;
                        err = WASM_ERR_OUT_OF_FUEL;
                        goto suspend;
                    }
                }
                res = wasm_memory_grow(mod, mem_idx, pages);
                if (res >= 0) rt->fuel -= units;
                mem0_size = 0;
                wasm__slot_set_index(sp - 1, (uint64_t)res, memory->is_64);
                WASM__NEXT();
            }

            /* Reference instructions */
            WASM__CASE(0xD1):
                wasm__slot_set_i32(sp - 1, wasm__slot_u64(sp - 1) == 0);
                WASM__NEXT();
            WASM__CASE(0xD2): {
                uint32_t func_index = *pc++;
                wasm_value_t funcref;

                if (func_index >= mod->num_funcs) WASM__TRAP(WASM_ERR_MALFORMED);
                if (mod->funcs[func_index].funcref_id != UINT32_MAX) {
                    wasm__slot_set_funcref(sp++, mod->funcs[func_index].funcref_id);
                    WASM__NEXT();
                }
                WASM__CALL_OUT(wasm__make_funcref(mod, func_index, &funcref));
                sp += wasm__slot_from_value(sp, &funcref);
                WASM__NEXT();
            }
            WASM__CASE(0xD3):
                WASM__BINARY(uint64_t, u64, i32, a == b);
                WASM__NEXT();
            WASM__CASE(0xD4):
                if (wasm__slot_u64(sp - 1) == 0) {
                    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null reference");
                    err = WASM_ERR_TRAP;
                    goto cleanup;
                }
                WASM__NEXT();
            WASM__CASE(0xD5):
            WASM__CASE(0xD6):
                desc = pc;
                pc += 4;
                if (wasm__slot_u64(sp - 1) == 0) {
                    sp--;
                    if (op == 0xD5) goto do_branch;
                    WASM__NEXT();
                }
                if (op == 0xD6) goto do_branch;
                WASM__NEXT();

            /* Constants */
            WASM__CASE(0x41):
                wasm__slot_set_u32(sp++, *pc++);
                WASM__NEXT();
            WASM__CASE(0x43):
                wasm__slot_set_f32_bits(sp++, *pc++);
                WASM__NEXT();
            WASM__CASE(0x42):
                wasm__slot_set_u64(sp++, (uint64_t)pc[0] | ((uint64_t)pc[1] << 32));
                pc += 2;
                WASM__NEXT();
            WASM__CASE(0x44):
                wasm__slot_set_f64_bits(sp++, (uint64_t)pc[0] | ((uint64_t)pc[1] << 32));
                pc += 2;
                WASM__NEXT();

            WASM__CASE(0x45):
                WASM__UNARY(uint32_t, u32, i32, a == 0);
                WASM__NEXT();
            WASM__CASE(0x46):
                WASM__BINARY(uint32_t, u32, i32, a == b);
                WASM__NEXT();
            WASM__CASE(0x47):
                WASM__BINARY(uint32_t, u32, i32, a != b);
                WASM__NEXT();
            WASM__CASE(0x48):
                WASM__BINARY(int32_t, i32, i32, a < b);
                WASM__NEXT();
            WASM__CASE(0x49):
                WASM__BINARY(uint32_t, u32, i32, a < b);
                WASM__NEXT();
            WASM__CASE(0x4A):
                WASM__BINARY(int32_t, i32, i32, a > b);
                WASM__NEXT();
            WASM__CASE(0x4B):
                WASM__BINARY(uint32_t, u32, i32, a > b);
                WASM__NEXT();
            WASM__CASE(0x4C):
                WASM__BINARY(int32_t, i32, i32, a <= b);
                WASM__NEXT();
            WASM__CASE(0x4D):
                WASM__BINARY(uint32_t, u32, i32, a <= b);
                WASM__NEXT();
            WASM__CASE(0x4E):
                WASM__BINARY(int32_t, i32, i32, a >= b);
                WASM__NEXT();
            WASM__CASE(0x4F):
                WASM__BINARY(uint32_t, u32, i32, a >= b);
                WASM__NEXT();

            /* i64 comparison */
            WASM__CASE(0x50):
                WASM__UNARY(uint64_t, u64, i32, a == 0);
                WASM__NEXT();
            WASM__CASE(0x51):
                WASM__BINARY(uint64_t, u64, i32, a == b);
                WASM__NEXT();
            WASM__CASE(0x52):
                WASM__BINARY(uint64_t, u64, i32, a != b);
                WASM__NEXT();
            WASM__CASE(0x53):
                WASM__BINARY(int64_t, i64, i32, a < b);
                WASM__NEXT();
            WASM__CASE(0x54):
                WASM__BINARY(uint64_t, u64, i32, a < b);
                WASM__NEXT();
            WASM__CASE(0x55):
                WASM__BINARY(int64_t, i64, i32, a > b);
                WASM__NEXT();
            WASM__CASE(0x56):
                WASM__BINARY(uint64_t, u64, i32, a > b);
                WASM__NEXT();
            WASM__CASE(0x57):
                WASM__BINARY(int64_t, i64, i32, a <= b);
                WASM__NEXT();
            WASM__CASE(0x58):
                WASM__BINARY(uint64_t, u64, i32, a <= b);
                WASM__NEXT();
            WASM__CASE(0x59):
                WASM__BINARY(int64_t, i64, i32, a >= b);
                WASM__NEXT();
            WASM__CASE(0x5A):
                WASM__BINARY(uint64_t, u64, i32, a >= b);
                WASM__NEXT();

            /* f32/f64 comparison */
            WASM__CASE(0x5B):
                WASM__BINARY(float, f32, i32, a == b);
                WASM__NEXT();
            WASM__CASE(0x5C):
                WASM__BINARY(float, f32, i32, a != b);
                WASM__NEXT();
            WASM__CASE(0x5D):
                WASM__BINARY(float, f32, i32, a < b);
                WASM__NEXT();
            WASM__CASE(0x5E):
                WASM__BINARY(float, f32, i32, a > b);
                WASM__NEXT();
            WASM__CASE(0x5F):
                WASM__BINARY(float, f32, i32, a <= b);
                WASM__NEXT();
            WASM__CASE(0x60):
                WASM__BINARY(float, f32, i32, a >= b);
                WASM__NEXT();
            WASM__CASE(0x61):
                WASM__BINARY(double, f64, i32, a == b);
                WASM__NEXT();
            WASM__CASE(0x62):
                WASM__BINARY(double, f64, i32, a != b);
                WASM__NEXT();
            WASM__CASE(0x63):
                WASM__BINARY(double, f64, i32, a < b);
                WASM__NEXT();
            WASM__CASE(0x64):
                WASM__BINARY(double, f64, i32, a > b);
                WASM__NEXT();
            WASM__CASE(0x65):
                WASM__BINARY(double, f64, i32, a <= b);
                WASM__NEXT();
            WASM__CASE(0x66):
                WASM__BINARY(double, f64, i32, a >= b);
                WASM__NEXT();

            /* i32 arithmetic */
            WASM__CASE(0x67):
                WASM__UNARY(uint32_t, u32, u32, wasm__clz32(a));
                WASM__NEXT();
            WASM__CASE(0x68):
                WASM__UNARY(uint32_t, u32, u32, wasm__ctz32(a));
                WASM__NEXT();
            WASM__CASE(0x69):
                WASM__UNARY(uint32_t, u32, u32, wasm__popcnt32(a));
                WASM__NEXT();
            WASM__CASE(0x6A):
                WASM__BINARY(uint32_t, u32, u32, a + b);
                WASM__NEXT();
            WASM__CASE(0x6B):
                WASM__BINARY(uint32_t, u32, u32, a - b);
                WASM__NEXT();
            WASM__CASE(0x6C):
                WASM__BINARY(uint32_t, u32, u32, a * b);
                WASM__NEXT();
            WASM__CASE(0x6D): {
                int32_t b = wasm__slot_i32(sp - 1), a = wasm__slot_i32(sp - 2);

                if (b == 0) WASM__TRAP(WASM_ERR_DIV_BY_ZERO);
                if (a == INT32_MIN && b == -1) WASM__TRAP(WASM_ERR_INT_OVERFLOW);
                wasm__slot_set_i32(--sp - 1, a / b);
                WASM__NEXT();
            }
            WASM__CASE(0x6E): {
                uint32_t b = wasm__slot_u32(sp - 1), a = wasm__slot_u32(sp - 2);

                if (b == 0) WASM__TRAP(WASM_ERR_DIV_BY_ZERO);
                wasm__slot_set_u32(--sp - 1, a / b);
                WASM__NEXT();
            }
            WASM__CASE(0x6F): {
                int32_t b = wasm__slot_i32(sp - 1), a = wasm__slot_i32(sp - 2);

                if (b == 0) WASM__TRAP(WASM_ERR_DIV_BY_ZERO);
                wasm__slot_set_i32(--sp - 1, (a == INT32_MIN && b == -1) ? 0 : a % b);
                WASM__NEXT();
            }
            WASM__CASE(0x70): {
                uint32_t b = wasm__slot_u32(sp - 1), a = wasm__slot_u32(sp - 2);

                if (b == 0) WASM__TRAP(WASM_ERR_DIV_BY_ZERO);
                wasm__slot_set_u32(--sp - 1, a % b);
                WASM__NEXT();
            }
            WASM__CASE(0x71):
                WASM__BINARY(uint32_t, u32, u32, a & b);
                WASM__NEXT();
            WASM__CASE(0x72):
                WASM__BINARY(uint32_t, u32, u32, a | b);
                WASM__NEXT();
            WASM__CASE(0x73):
                WASM__BINARY(uint32_t, u32, u32, a ^ b);
                WASM__NEXT();
            WASM__CASE(0x74):
                WASM__BINARY(uint32_t, u32, u32, a << (b & 31u));
                WASM__NEXT();
            WASM__CASE(0x75):
                WASM__BINARY(uint32_t, u32, u32, wasm__shr_s32_bits(a, b));
                WASM__NEXT();
            WASM__CASE(0x76):
                WASM__BINARY(uint32_t, u32, u32, a >> (b & 31u));
                WASM__NEXT();
            WASM__CASE(0x77):
                WASM__BINARY(uint32_t, u32, u32, (a << (b & 31u)) | (a >> ((32u - (b & 31u)) & 31u)));
                WASM__NEXT();
            WASM__CASE(0x78):
                WASM__BINARY(uint32_t, u32, u32, (a >> (b & 31u)) | (a << ((32u - (b & 31u)) & 31u)));
                WASM__NEXT();

            /* i64 arithmetic */
            WASM__CASE(0x79):
                WASM__UNARY(uint64_t, u64, u64, wasm__clz64(a));
                WASM__NEXT();
            WASM__CASE(0x7A):
                WASM__UNARY(uint64_t, u64, u64, wasm__ctz64(a));
                WASM__NEXT();
            WASM__CASE(0x7B):
                WASM__UNARY(uint64_t, u64, u64, wasm__popcnt64(a));
                WASM__NEXT();
            WASM__CASE(0x7C):
                WASM__BINARY(uint64_t, u64, u64, a + b);
                WASM__NEXT();
            WASM__CASE(0x7D):
                WASM__BINARY(uint64_t, u64, u64, a - b);
                WASM__NEXT();
            WASM__CASE(0x7E):
                WASM__BINARY(uint64_t, u64, u64, a * b);
                WASM__NEXT();
            WASM__CASE(0x7F): {
                int64_t b = wasm__slot_i64(sp - 1), a = wasm__slot_i64(sp - 2);

                if (b == 0) WASM__TRAP(WASM_ERR_DIV_BY_ZERO);
                if (a == INT64_MIN && b == -1) WASM__TRAP(WASM_ERR_INT_OVERFLOW);
                wasm__slot_set_i64(--sp - 1, a / b);
                WASM__NEXT();
            }
            WASM__CASE(0x80): {
                uint64_t b = wasm__slot_u64(sp - 1), a = wasm__slot_u64(sp - 2);

                if (b == 0) WASM__TRAP(WASM_ERR_DIV_BY_ZERO);
                wasm__slot_set_u64(--sp - 1, a / b);
                WASM__NEXT();
            }
            WASM__CASE(0x81): {
                int64_t b = wasm__slot_i64(sp - 1), a = wasm__slot_i64(sp - 2);

                if (b == 0) WASM__TRAP(WASM_ERR_DIV_BY_ZERO);
                wasm__slot_set_i64(--sp - 1, (a == INT64_MIN && b == -1) ? 0 : a % b);
                WASM__NEXT();
            }
            WASM__CASE(0x82): {
                uint64_t b = wasm__slot_u64(sp - 1), a = wasm__slot_u64(sp - 2);

                if (b == 0) WASM__TRAP(WASM_ERR_DIV_BY_ZERO);
                wasm__slot_set_u64(--sp - 1, a % b);
                WASM__NEXT();
            }
            WASM__CASE(0x83):
                WASM__BINARY(uint64_t, u64, u64, a & b);
                WASM__NEXT();
            WASM__CASE(0x84):
                WASM__BINARY(uint64_t, u64, u64, a | b);
                WASM__NEXT();
            WASM__CASE(0x85):
                WASM__BINARY(uint64_t, u64, u64, a ^ b);
                WASM__NEXT();
            WASM__CASE(0x86):
                WASM__BINARY(uint64_t, u64, u64, a << (b & 63u));
                WASM__NEXT();
            WASM__CASE(0x87):
                WASM__BINARY(uint64_t, u64, u64, wasm__shr_s64_bits(a, (uint32_t)b));
                WASM__NEXT();
            WASM__CASE(0x88):
                WASM__BINARY(uint64_t, u64, u64, a >> (b & 63u));
                WASM__NEXT();
            WASM__CASE(0x89):
                WASM__BINARY(uint64_t, u64, u64, (a << (b & 63u)) | (a >> ((64u - (b & 63u)) & 63u)));
                WASM__NEXT();
            WASM__CASE(0x8A):
                WASM__BINARY(uint64_t, u64, u64, (a >> (b & 63u)) | (a << ((64u - (b & 63u)) & 63u)));
                WASM__NEXT();

            /* f32 arithmetic */
            WASM__CASE(0x8B):
                WASM__UNARY(uint32_t, f32_bits, f32_bits, a & 0x7FFFFFFFu);
                WASM__NEXT();
            WASM__CASE(0x8C):
                WASM__UNARY(uint32_t, f32_bits, f32_bits, a ^ 0x80000000u);
                WASM__NEXT();
            WASM__CASE(0x8D):
                WASM__UNARY(float, f32, f32, wasm__ceil_f32(a));
                WASM__NEXT();
            WASM__CASE(0x8E):
                WASM__UNARY(float, f32, f32, wasm__floor_f32(a));
                WASM__NEXT();
            WASM__CASE(0x8F):
                WASM__UNARY(float, f32, f32, wasm__trunc_f32(a));
                WASM__NEXT();
            WASM__CASE(0x90):
                WASM__UNARY(float, f32, f32, wasm__nearest_f32(a));
                WASM__NEXT();
            WASM__CASE(0x91):
                WASM__UNARY(float, f32, f32, wasm__sqrt_f32(a));
                WASM__NEXT();
            WASM__CASE(0x92):
                WASM__F32_BINARY(a + b);
                WASM__NEXT();
            WASM__CASE(0x93):
                WASM__F32_BINARY(a - b);
                WASM__NEXT();
            WASM__CASE(0x94):
                WASM__F32_BINARY(a * b);
                WASM__NEXT();
            WASM__CASE(0x95):
                WASM__F32_BINARY(a / b);
                WASM__NEXT();
            WASM__CASE(0x96):
                WASM__BINARY(float, f32, f32, wasm__f32_min(a, b));
                WASM__NEXT();
            WASM__CASE(0x97):
                WASM__BINARY(float, f32, f32, wasm__f32_max(a, b));
                WASM__NEXT();
            WASM__CASE(0x98):
                WASM__BINARY(uint32_t, f32_bits, f32_bits, (a & 0x7FFFFFFFu) | (b & 0x80000000u));
                WASM__NEXT();

            /* f64 arithmetic */
            WASM__CASE(0x99):
                WASM__UNARY(uint64_t, f64_bits, f64_bits, a & UINT64_C(0x7FFFFFFFFFFFFFFF));
                WASM__NEXT();
            WASM__CASE(0x9A):
                WASM__UNARY(uint64_t, f64_bits, f64_bits, a ^ UINT64_C(0x8000000000000000));
                WASM__NEXT();
            WASM__CASE(0x9B):
                WASM__UNARY(double, f64, f64, wasm__ceil_f64(a));
                WASM__NEXT();
            WASM__CASE(0x9C):
                WASM__UNARY(double, f64, f64, wasm__floor_f64(a));
                WASM__NEXT();
            WASM__CASE(0x9D):
                WASM__UNARY(double, f64, f64, wasm__trunc_f64(a));
                WASM__NEXT();
            WASM__CASE(0x9E):
                WASM__UNARY(double, f64, f64, wasm__nearest_f64(a));
                WASM__NEXT();
            WASM__CASE(0x9F):
                WASM__UNARY(double, f64, f64, wasm__sqrt_f64(a));
                WASM__NEXT();
            WASM__CASE(0xA0):
                WASM__F64_BINARY(a + b);
                WASM__NEXT();
            WASM__CASE(0xA1):
                WASM__F64_BINARY(a - b);
                WASM__NEXT();
            WASM__CASE(0xA2):
                WASM__F64_BINARY(a * b);
                WASM__NEXT();
            WASM__CASE(0xA3):
                WASM__F64_BINARY(a / b);
                WASM__NEXT();
            WASM__CASE(0xA4):
                WASM__BINARY(double, f64, f64, wasm__f64_min(a, b));
                WASM__NEXT();
            WASM__CASE(0xA5):
                WASM__BINARY(double, f64, f64, wasm__f64_max(a, b));
                WASM__NEXT();
            WASM__CASE(0xA6):
                WASM__BINARY(uint64_t, f64_bits, f64_bits, (a & UINT64_C(0x7FFFFFFFFFFFFFFF)) | (b & UINT64_C(0x8000000000000000)));
                WASM__NEXT();

            /* Conversions */
            WASM__CASE(0xA7):
                WASM__UNARY(uint64_t, u64, u32, (uint32_t)a);
                WASM__NEXT();
            WASM__CASE(0xA8): {
                int32_t value;

                err = wasm__trunc_i32_s((double)wasm__slot_f32(sp - 1), &value);
                if (err != WASM_OK) goto cleanup;
                wasm__slot_set_i32(sp - 1, value);
                WASM__NEXT();
            }
            WASM__CASE(0xA9): {
                uint32_t value;

                err = wasm__trunc_i32_u((double)wasm__slot_f32(sp - 1), &value);
                if (err != WASM_OK) goto cleanup;
                wasm__slot_set_u32(sp - 1, value);
                WASM__NEXT();
            }
            WASM__CASE(0xAA): {
                int32_t value;

                err = wasm__trunc_i32_s(wasm__slot_f64(sp - 1), &value);
                if (err != WASM_OK) goto cleanup;
                wasm__slot_set_i32(sp - 1, value);
                WASM__NEXT();
            }
            WASM__CASE(0xAB): {
                uint32_t value;

                err = wasm__trunc_i32_u(wasm__slot_f64(sp - 1), &value);
                if (err != WASM_OK) goto cleanup;
                wasm__slot_set_u32(sp - 1, value);
                WASM__NEXT();
            }
            WASM__CASE(0xAC):
                WASM__UNARY(int32_t, i32, i64, a);
                WASM__NEXT();
            WASM__CASE(0xAD):
                WASM__UNARY(uint32_t, u32, u64, a);
                WASM__NEXT();
            WASM__CASE(0xAE): {
                int64_t value;

                err = wasm__trunc_i64_s((double)wasm__slot_f32(sp - 1), &value);
                if (err != WASM_OK) goto cleanup;
                wasm__slot_set_i64(sp - 1, value);
                WASM__NEXT();
            }
            WASM__CASE(0xAF): {
                uint64_t value;

                err = wasm__trunc_i64_u((double)wasm__slot_f32(sp - 1), &value);
                if (err != WASM_OK) goto cleanup;
                wasm__slot_set_u64(sp - 1, value);
                WASM__NEXT();
            }
            WASM__CASE(0xB0): {
                int64_t value;

                err = wasm__trunc_i64_s(wasm__slot_f64(sp - 1), &value);
                if (err != WASM_OK) goto cleanup;
                wasm__slot_set_i64(sp - 1, value);
                WASM__NEXT();
            }
            WASM__CASE(0xB1): {
                uint64_t value;

                err = wasm__trunc_i64_u(wasm__slot_f64(sp - 1), &value);
                if (err != WASM_OK) goto cleanup;
                wasm__slot_set_u64(sp - 1, value);
                WASM__NEXT();
            }
            WASM__CASE(0xB2):
                WASM__UNARY(int32_t, i32, f32, (float)a);
                WASM__NEXT();
            WASM__CASE(0xB3):
                WASM__UNARY(uint32_t, u32, f32, (float)a);
                WASM__NEXT();
            WASM__CASE(0xB4):
                WASM__UNARY(int64_t, i64, f32, (float)a);
                WASM__NEXT();
            WASM__CASE(0xB5):
                WASM__UNARY(uint64_t, u64, f32, (float)a);
                WASM__NEXT();
            WASM__CASE(0xB6):
                WASM__UNARY(uint64_t, f64_bits, f32_bits, wasm__f32_demote_bits(a));
                WASM__NEXT();
            WASM__CASE(0xB7):
                WASM__UNARY(int32_t, i32, f64, (double)a);
                WASM__NEXT();
            WASM__CASE(0xB8):
                WASM__UNARY(uint32_t, u32, f64, (double)a);
                WASM__NEXT();
            WASM__CASE(0xB9):
                WASM__UNARY(int64_t, i64, f64, (double)a);
                WASM__NEXT();
            WASM__CASE(0xBA):
                WASM__UNARY(uint64_t, u64, f64, (double)a);
                WASM__NEXT();
            WASM__CASE(0xBB):
                WASM__UNARY(uint32_t, f32_bits, f64_bits, wasm__f64_promote_bits(a));
                WASM__NEXT();

            /* Sign extension */
            WASM__CASE(0xC0):
                WASM__UNARY(uint32_t, u32, u32, (a & 0x80u) ? (a | 0xFFFFFF00u) : (a & 0xFFu));
                WASM__NEXT();
            WASM__CASE(0xC1):
                WASM__UNARY(uint32_t, u32, u32, (a & 0x8000u) ? (a | 0xFFFF0000u) : (a & 0xFFFFu));
                WASM__NEXT();
            WASM__CASE(0xC2):
                WASM__UNARY(uint64_t, u64, u64, (a & 0x80u) ? (a | UINT64_C(0xFFFFFFFFFFFFFF00)) : (a & 0xFFu));
                WASM__NEXT();
            WASM__CASE(0xC3):
                WASM__UNARY(uint64_t, u64, u64, (a & 0x8000u) ? (a | UINT64_C(0xFFFFFFFFFFFF0000)) : (a & 0xFFFFu));
                WASM__NEXT();
            WASM__CASE(0xC4):
                WASM__UNARY(uint64_t, u64, u64, (a & 0x80000000u) ? (a | UINT64_C(0xFFFFFFFF00000000)) : (a & 0xFFFFFFFFu));
                WASM__NEXT();

            WASM__CASE(WASM__OP_V128_CONST):
                memcpy(sp, pc, 16);
                sp += WASM__V128_SLOTS;
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_SIMD_UNARY):
                wasm__exec_simd_unary(*pc++, sp - WASM__V128_SLOTS);
                WASM__NEXT();
            WASM__CASE(WASM__OP_SIMD_BINARY):
                sp -= WASM__V128_SLOTS;
                wasm__exec_simd_binary(*pc++, sp - WASM__V128_SLOTS, sp);
                WASM__NEXT();
            WASM__CASE(WASM__OP_SIMD_TERNARY):
                sp -= 2u * WASM__V128_SLOTS;
                wasm__exec_simd_ternary(*pc++, sp - WASM__V128_SLOTS);
                WASM__NEXT();
            WASM__CASE(WASM__OP_SIMD_SHIFT):
                sp--;
                wasm__exec_simd_shift(*pc++, sp - WASM__V128_SLOTS, wasm__slot_u32(sp));
                WASM__NEXT();
            WASM__CASE(WASM__OP_SIMD_TEST):
                sp--;
                wasm__slot_set_u32(sp - 1, wasm__exec_simd_test(*pc++, sp - 1));
                WASM__NEXT();
            WASM__CASE(WASM__OP_SIMD_SPLAT):
                wasm__exec_simd_splat(*pc++, sp - 1);
                sp++;
                WASM__NEXT();
            WASM__CASE(WASM__OP_SIMD_EXTRACT_LANE):
                sp--;
                wasm__exec_simd_extract_lane(pc[0], pc[1], sp - 1);
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_SIMD_REPLACE_LANE):
                sp--;
                wasm__exec_simd_replace_lane(pc[0], pc[1], sp - WASM__V128_SLOTS, sp);
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_I8X16_SHUFFLE):
                sp -= WASM__V128_SLOTS;
                wasm__exec_simd_shuffle(sp - WASM__V128_SLOTS, sp, pc);
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_V128_LOAD): {
                uint8_t* p;

                WASM__MEMORY_PTR(p, sp - 1, 16u);
                memcpy(sp - 1, p, 16);
                sp++;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_V128_STORE): {
                uint8_t* p;

                WASM__MEMORY_PTR(p, sp - 1 - WASM__V128_SLOTS, 16u);
                memcpy(p, sp - WASM__V128_SLOTS, 16);
                sp -= 1u + WASM__V128_SLOTS;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_M64_V128_LOAD): {
                uint8_t* p;

                WASM__M64_PTR(p, sp - 1, 16u);
                memcpy(sp - 1, p, 16);
                sp++;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_M64_V128_STORE): {
                uint8_t* p;

                WASM__M64_PTR(p, sp - 1 - WASM__V128_SLOTS, 16u);
                memcpy(p, sp - WASM__V128_SLOTS, 16);
                sp -= 1u + WASM__V128_SLOTS;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_SIMD_MEMORY): {
                uint8_t* p;
                uint32_t subop = pc[0];
                uint32_t access = pc[1];

                pc += 2;
                WASM__MEMORY_PTR(p, sp - WASM__SIMD_ACCESS_DEPTH(access), WASM__SIMD_ACCESS_WIDTH(access));
                sp = wasm__exec_simd_memory(subop, WASM__SIMD_ACCESS_LANE(access), sp, p);
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_SIMD_MEMORY_X): {
                uint32_t access = pc[1];
                uint8_t* p = wasm__memory_access_slow(mod, pc[2], sp - WASM__SIMD_ACCESS_DEPTH(access),
                                                      (uint64_t)pc[3] | ((uint64_t)pc[4] << 32),
                                                      WASM__SIMD_ACCESS_WIDTH(access), &mem0_data, &mem0_size);

                if (!p) WASM__TRAP(WASM_ERR_OUT_OF_BOUNDS);
                sp = wasm__exec_simd_memory(pc[0], WASM__SIMD_ACCESS_LANE(access), sp, p);
                pc += 5;
                WASM__NEXT();
            }

            /* Fused instructions; pc[k] is word k + 1 of the run. */
            WASM__CASE(WASM__OP_LC_ADD):
                wasm__slot_set_u32(sp++, wasm__slot_u32(locals + pc[0]) + pc[2]);
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_AND):
                wasm__slot_set_u32(sp++, wasm__slot_u32(locals + pc[0]) & pc[2]);
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_XOR):
                wasm__slot_set_u32(sp++, wasm__slot_u32(locals + pc[0]) ^ pc[2]);
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_SHL):
                wasm__slot_set_u32(sp++, wasm__slot_u32(locals + pc[0]) << (pc[2] & 31u));
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_SHR_U):
                wasm__slot_set_u32(sp++, wasm__slot_u32(locals + pc[0]) >> (pc[2] & 31u));
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_ROTL): {
                uint32_t a = wasm__slot_u32(locals + pc[0]);

                wasm__slot_set_u32(sp++, (a << (pc[2] & 31u)) | (a >> ((32u - (pc[2] & 31u)) & 31u)));
                pc += 4;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_LC_BIN):
                wasm__slot_set_u32(sp++, wasm__i32_binop(pc[3], wasm__slot_u32(locals + pc[0]), pc[2]));
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LL_ADD):
                wasm__slot_set_u32(sp++, wasm__slot_u32(locals + pc[0]) + wasm__slot_u32(locals + pc[2]));
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LL_BIN):
                wasm__slot_set_u32(sp++, wasm__i32_binop(pc[3], wasm__slot_u32(locals + pc[0]),
                                                         wasm__slot_u32(locals + pc[2])));
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_C_ADD):
                wasm__slot_set_u32(sp - 1, wasm__slot_u32(sp - 1) + pc[0]);
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_C_AND):
                wasm__slot_set_u32(sp - 1, wasm__slot_u32(sp - 1) & pc[0]);
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_C_XOR):
                wasm__slot_set_u32(sp - 1, wasm__slot_u32(sp - 1) ^ pc[0]);
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_C_SHL):
                wasm__slot_set_u32(sp - 1, wasm__slot_u32(sp - 1) << (pc[0] & 31u));
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_C_SHR_U):
                wasm__slot_set_u32(sp - 1, wasm__slot_u32(sp - 1) >> (pc[0] & 31u));
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_C_ROTL): {
                uint32_t a = wasm__slot_u32(sp - 1);

                wasm__slot_set_u32(sp - 1, (a << (pc[0] & 31u)) | (a >> ((32u - (pc[0] & 31u)) & 31u)));
                pc += 2;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_C_BIN):
                wasm__slot_set_u32(sp - 1, wasm__i32_binop(pc[1], wasm__slot_u32(sp - 1), pc[0]));
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_ADD):
                wasm__slot_set_u32(sp - 1, wasm__slot_u32(sp - 1) + wasm__slot_u32(locals + pc[0]));
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_BIN):
                wasm__slot_set_u32(sp - 1, wasm__i32_binop(pc[1], wasm__slot_u32(sp - 1),
                                                           wasm__slot_u32(locals + pc[0])));
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_ADD_S):
                wasm__slot_set_u32(locals + pc[5], wasm__slot_u32(locals + pc[0]) + pc[2]);
                pc += 6;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_ADD_T):
                wasm__slot_set_u32(sp, wasm__slot_u32(locals + pc[0]) + pc[2]);
                locals[pc[5]] = *sp++;
                pc += 6;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_ADD_T_S):
                wasm__slot_set_u32(locals + pc[5], wasm__slot_u32(locals + pc[0]) + pc[2]);
                locals[pc[7]] = locals[pc[5]];
                pc += 8;
                WASM__NEXT();
            WASM__CASE(WASM__OP_S_LC_ADD_T):
                locals[pc[0]] = sp[-1];
                wasm__slot_set_u32(sp - 1, wasm__slot_u32(locals + pc[2]) + pc[4]);
                locals[pc[7]] = sp[-1];
                pc += 8;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_BIN_S):
                wasm__slot_set_u32(locals + pc[5], wasm__i32_binop(pc[3], wasm__slot_u32(locals + pc[0]), pc[2]));
                pc += 6;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LL_BIN_S):
                wasm__slot_set_u32(locals + pc[5], wasm__i32_binop(pc[3], wasm__slot_u32(locals + pc[0]),
                                                                   wasm__slot_u32(locals + pc[2])));
                pc += 6;
                WASM__NEXT();
            WASM__CASE(WASM__OP_ADD_S):
                sp -= 2;
                wasm__slot_set_u32(locals + pc[1], wasm__slot_u32(sp) + wasm__slot_u32(sp + 1));
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_ADD_T):
                sp--;
                wasm__slot_set_u32(sp - 1, wasm__slot_u32(sp - 1) + wasm__slot_u32(sp));
                locals[pc[1]] = sp[-1];
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_S_L):
                locals[pc[0]] = sp[-1];
                sp[-1] = locals[pc[2]];
                pc += 3;
                WASM__NEXT();
            WASM__CASE(WASM__OP_T_L):
                locals[pc[0]] = sp[-1];
                *sp++ = locals[pc[2]];
                pc += 3;
                WASM__NEXT();
            WASM__CASE(WASM__OP_T_BRIF_LOOP):
                locals[pc[0]] = *--sp;
                if (wasm__slot_u32(sp)) {
                    pc = ops + pc[2];
                    if (wasm__interrupt_pending(rt)) goto interrupted;
                } else {
                    pc += 3;
                }
                WASM__NEXT();
            WASM__CASE(WASM__OP_C_CMP_IF):
                if (wasm__i32_compare(pc[1], wasm__slot_u32(--sp), pc[0]))
                    pc += 4;
                else
                    pc = ops + pc[3];
                WASM__NEXT();
            WASM__CASE(WASM__OP_C_CMP_BRIF):
                if (wasm__i32_compare(pc[1], wasm__slot_u32(--sp), pc[0]))
                    pc = ops + pc[3];
                else
                    pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_C_CMP_BRIF_LOOP):
                if (wasm__i32_compare(pc[1], wasm__slot_u32(--sp), pc[0])) {
                    pc = ops + pc[3];
                    if (wasm__interrupt_pending(rt)) goto interrupted;
                } else {
                    pc += 4;
                }
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_CMP_BRIF):
                if (wasm__i32_compare(pc[1], wasm__slot_u32(--sp), wasm__slot_u32(locals + pc[0])))
                    pc = ops + pc[3];
                else
                    pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_CMP_BRIF_LOOP):
                if (wasm__i32_compare(pc[1], wasm__slot_u32(--sp), wasm__slot_u32(locals + pc[0]))) {
                    pc = ops + pc[3];
                    if (wasm__interrupt_pending(rt)) goto interrupted;
                } else {
                    pc += 4;
                }
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_CMP_BRIF):
                if (wasm__i32_compare(pc[3], wasm__slot_u32(locals + pc[0]), pc[2]))
                    pc = ops + pc[5];
                else
                    pc += 6;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_CMP_BRIF_LOOP):
                if (wasm__i32_compare(pc[3], wasm__slot_u32(locals + pc[0]), pc[2])) {
                    pc = ops + pc[5];
                    if (wasm__interrupt_pending(rt)) goto interrupted;
                } else {
                    pc += 6;
                }
                WASM__NEXT();
            WASM__CASE(WASM__OP_LC_CMP_IF):
                if (wasm__i32_compare(pc[3], wasm__slot_u32(locals + pc[0]), pc[2]))
                    pc += 6;
                else
                    pc = ops + pc[5];
                WASM__NEXT();
            WASM__CASE(WASM__OP_LL_CMP_BRIF):
                if (wasm__i32_compare(pc[3], wasm__slot_u32(locals + pc[0]), wasm__slot_u32(locals + pc[2])))
                    pc = ops + pc[5];
                else
                    pc += 6;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LL_CMP_BRIF_LOOP):
                if (wasm__i32_compare(pc[3], wasm__slot_u32(locals + pc[0]), wasm__slot_u32(locals + pc[2]))) {
                    pc = ops + pc[5];
                    if (wasm__interrupt_pending(rt)) goto interrupted;
                } else {
                    pc += 6;
                }
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_LOAD32): {
                uint8_t* p;
                const wasm__slot_t* base = locals + pc[0];

                op_at += 2;
                pc += 2;
                WASM__MEMORY_PTR(p, base, 4u);
                wasm__slot_set_u32(sp++, wasm__load_le32(p));
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_L_LOAD64): {
                uint8_t* p;
                const wasm__slot_t* base = locals + pc[0];

                op_at += 2;
                pc += 2;
                WASM__MEMORY_PTR(p, base, 8u);
                wasm__slot_set_u64(sp++, wasm__load_le64(p));
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_L_LOAD8U): {
                uint8_t* p;
                const wasm__slot_t* base = locals + pc[0];

                op_at += 2;
                pc += 2;
                WASM__MEMORY_PTR(p, base, 1u);
                wasm__slot_set_u32(sp++, *p);
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_LC_LOAD32): {
                uint8_t* p;

                wasm__slot_set_u32(sp, wasm__slot_u32(locals + pc[0]) + pc[2]);
                op_at += 5;
                pc += 5;
                WASM__MEMORY_PTR(p, sp, 4u);
                wasm__slot_set_u32(sp++, wasm__load_le32(p));
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_LC_LOAD64): {
                uint8_t* p;

                wasm__slot_set_u32(sp, wasm__slot_u32(locals + pc[0]) + pc[2]);
                op_at += 5;
                pc += 5;
                WASM__MEMORY_PTR(p, sp, 8u);
                wasm__slot_set_u64(sp++, wasm__load_le64(p));
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_LC_LOAD8U): {
                uint8_t* p;

                wasm__slot_set_u32(sp, wasm__slot_u32(locals + pc[0]) + pc[2]);
                op_at += 5;
                pc += 5;
                WASM__MEMORY_PTR(p, sp, 1u);
                wasm__slot_set_u32(sp++, *p);
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_L_STORE32): {
                uint8_t* p;
                const wasm__slot_t* value = locals + pc[0];

                op_at += 2;
                pc += 2;
                WASM__MEMORY_PTR(p, sp - 1, 4u);
                wasm__store_le32(p, wasm__slot_u32(value));
                sp--;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_L_STORE64): {
                uint8_t* p;
                const wasm__slot_t* value = locals + pc[0];

                op_at += 2;
                pc += 2;
                WASM__MEMORY_PTR(p, sp - 1, 8u);
                wasm__store_le64(p, wasm__slot_u64(value));
                sp--;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_L_F64BIN):
                wasm__slot_set_f64_bits(sp - 1, wasm__f64_binop(pc[1], sp - 1, locals + pc[0]));
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LL_F64BIN):
                wasm__slot_set_f64_bits(sp++, wasm__f64_binop(pc[3], locals + pc[0], locals + pc[2]));
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_D_F64BIN): {
                wasm__slot_t k;

                wasm__slot_set_f64_bits(&k, (uint64_t)pc[0] | ((uint64_t)pc[1] << 32));
                wasm__slot_set_f64_bits(sp - 1, wasm__f64_binop(pc[2], sp - 1, &k));
                pc += 3;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_J_ADD):
                wasm__slot_set_u64(sp - 1, wasm__slot_u64(sp - 1) + ((uint64_t)pc[0] | ((uint64_t)pc[1] << 32)));
                pc += 3;
                WASM__NEXT();
            WASM__CASE(WASM__OP_J_MUL):
                wasm__slot_set_u64(sp - 1, wasm__slot_u64(sp - 1) * ((uint64_t)pc[0] | ((uint64_t)pc[1] << 32)));
                pc += 3;
                WASM__NEXT();
            WASM__CASE(WASM__OP_J_I64BIN):
                wasm__slot_set_u64(sp - 1, wasm__i64_binop(pc[2], wasm__slot_u64(sp - 1),
                                                           (uint64_t)pc[0] | ((uint64_t)pc[1] << 32)));
                pc += 3;
                WASM__NEXT();
            WASM__CASE(WASM__OP_J_MEMORY_COPY):
                wasm__slot_set_u64(sp++, ((uint64_t)pc[0] | ((uint64_t)pc[1] << 32)));
                op_at += 3;
                pc += 3;
                WASM__MEMORY0_BULK(wasm__memory0_copy);
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_I64ADD):
                wasm__slot_set_u64(sp - 1, wasm__slot_u64(sp - 1) + wasm__slot_u64(locals + pc[0]));
                pc += 2;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LL_I64ADD):
                wasm__slot_set_u64(sp++, wasm__slot_u64(locals + pc[0]) + wasm__slot_u64(locals + pc[2]));
                pc += 4;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LL_I64CMP_IF):
                if (wasm__i64_compare(pc[3], wasm__slot_u64(locals + pc[0]), wasm__slot_u64(locals + pc[2])))
                    pc += 6;
                else
                    pc = ops + pc[5];
                WASM__NEXT();
            WASM__CASE(WASM__OP_LJ_ADD):
                wasm__slot_set_u64(sp++, wasm__slot_u64(locals + pc[0]) + ((uint64_t)pc[2] | ((uint64_t)pc[3] << 32)));
                pc += 5;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LJ_ADD_S):
                wasm__slot_set_u64(locals + pc[6], wasm__slot_u64(locals + pc[0]) + ((uint64_t)pc[2] | ((uint64_t)pc[3] << 32)));
                pc += 7;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LJ_MUL_I64ADD):
                wasm__slot_set_u64(sp - 1, wasm__slot_u64(sp - 1) + wasm__slot_u64(locals + pc[0]) *
                                                                        ((uint64_t)pc[2] | ((uint64_t)pc[3] << 32)));
                pc += 6;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LJ_I64CMP_IF):
                if (wasm__i64_compare(pc[4], wasm__slot_u64(locals + pc[0]), ((uint64_t)pc[2] | ((uint64_t)pc[3] << 32))))
                    pc += 7;
                else
                    pc = ops + pc[6];
                WASM__NEXT();
            WASM__CASE(WASM__OP_EXT_J_MUL_I64ADD):
                sp--;
                wasm__slot_set_u64(sp - 1, wasm__slot_u64(sp - 1) + (uint64_t)wasm__slot_u32(sp) *
                                                                        ((uint64_t)pc[1] | ((uint64_t)pc[2] << 32)));
                pc += 5;
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_M64_LOAD32): {
                uint8_t* p;
                const wasm__slot_t* base = locals + pc[0];

                op_at += 2;
                pc += 2;
                WASM__M64_PTR(p, base, 4u);
                wasm__slot_set_u32(sp++, wasm__load_le32(p));
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_L_M64_LOAD64): {
                uint8_t* p;
                const wasm__slot_t* base = locals + pc[0];

                op_at += 2;
                pc += 2;
                WASM__M64_PTR(p, base, 8u);
                wasm__slot_set_u64(sp++, wasm__load_le64(p));
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_L_M64_LOAD8U): {
                uint8_t* p;
                const wasm__slot_t* base = locals + pc[0];

                op_at += 2;
                pc += 2;
                WASM__M64_PTR(p, base, 1u);
                wasm__slot_set_u32(sp++, *p);
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_L_M64_STORE64): {
                uint8_t* p;
                const wasm__slot_t* value = locals + pc[0];

                op_at += 2;
                pc += 2;
                WASM__M64_PTR(p, sp - 1, 8u);
                wasm__store_le64(p, wasm__slot_u64(value));
                sp--;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_LJ_AND):
                wasm__slot_set_u64(sp++, wasm__slot_u64(locals + pc[0]) & ((uint64_t)pc[2] | ((uint64_t)pc[3] << 32)));
                pc += 5;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LJ_MUL):
                wasm__slot_set_u64(sp++, wasm__slot_u64(locals + pc[0]) * ((uint64_t)pc[2] | ((uint64_t)pc[3] << 32)));
                pc += 5;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LJ_SHR_U):
                wasm__slot_set_u64(sp++, wasm__slot_u64(locals + pc[0]) >> (pc[2] & 63u));
                pc += 5;
                WASM__NEXT();
            WASM__CASE(WASM__OP_LJ_I64BIN):
                wasm__slot_set_u64(sp++, wasm__i64_binop(pc[4], wasm__slot_u64(locals + pc[0]),
                                                         (uint64_t)pc[2] | ((uint64_t)pc[3] << 32)));
                pc += 5;
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_S):
                locals[pc[2]] = locals[pc[0]];
                pc += 3;
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_S_L_S):
                locals[pc[2]] = locals[pc[0]];
                locals[pc[6]] = locals[pc[4]];
                pc += 7;
                WASM__NEXT();
            WASM__CASE(WASM__OP_C_S):
                wasm__slot_set_u32(locals + pc[2], pc[0]);
                pc += 3;
                WASM__NEXT();
            WASM__CASE(WASM__OP_T_S):
                locals[pc[0]] = sp[-1];
                locals[pc[2]] = *--sp;
                pc += 3;
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_T):
                locals[pc[2]] = locals[pc[0]];
                *sp++ = locals[pc[0]];
                pc += 3;
                WASM__NEXT();
            WASM__CASE(WASM__OP_L_STRUCT_GET): {
                const wasm__slot_t* ref = locals + pc[0];
                uint8_t* object = (uint8_t*)wasm__slot_ref(ref);

                op_at += 2;
                pc += 2;
                if (WASM__UNLIKELY(!object)) WASM__TRAP(WASM_ERR_TRAP);
                WASM__CHECK_GC_OPERAND(pc[2], ref);
                sp += wasm__field_load(object + pc[0], pc[1], sp);
                pc += 3;
                WASM__NEXT();
            }
            WASM__CASE(WASM__OP_V_SIMD_BIN):
                wasm__exec_simd_binary(pc[5], sp - WASM__V128_SLOTS, pc);
                pc += 6;
                WASM__NEXT();

            WASM__DEFAULT:
                WASM__SET_ERR(rt, WASM_ERR_MALFORMED, "unknown opcode 0x%02X", op);
                WASM__TRAP(WASM_ERR_MALFORMED);
#if WASM__THREADED_DISPATCH
        } while (0);
#else
        }
#endif
        continue;

    do_branch: {
        uint32_t arity = desc[1];
        uint32_t pops = desc[3] >> WASM__BRANCH_POPS_SHIFT;
        wasm__slot_t* dst = stack + sp_base + desc[2];

        if (desc[3] & WASM__BRANCH_RETURN) goto return_frame;
        if (arity > 0 && sp - arity != dst) memmove(dst, sp - arity, arity * sizeof(wasm__slot_t));
        sp = dst + arity;
        if (pops > 0) {
            wasm__drop_labels(rt, labels, lsp, pops);
            lsp -= pops;
        }
        pc = ops + desc[0];
        if ((desc[3] & WASM__BRANCH_LOOP) && wasm__interrupt_pending(rt)) goto interrupted;
        WASM__NEXT();
    }

    do_host_call:
        if (wasm__linked_func_resolve(&call_mod, &call_idx)) {
            callee = &call_mod->funcs[call_idx];
            if (WASM__IS_TAIL_CALL(op)) goto do_tail_call;
            goto do_call;
        }
        call_type = wasm__module_functype(call_mod, callee->type_idx);
        sp -= call_slots;
        WASM__SAVE_STATE();
        err = wasm__call_host_from_stack(call_mod, call_type, callee, sp);
        WASM__LOAD_STACK();
        cf = &rt->exec->call_frames[rt->exec->call_frame_sp - 1u];
        sp = stack + rt->exec->sp;
        mem0_size = 0;
        WASM__LOAD_FUEL();
        if (WASM__IS_TAIL_CALL(op)) {
            if (err == WASM_OK) goto return_frame;
            if (err == WASM_YIELD) {
                pc = NULL;
                goto yielded;
            }
        } else {
            if (err == WASM_OK) WASM__NEXT();
            if (err == WASM_YIELD) goto yielded;
        }
        if (err != WASM__ERR_EXCEPTION) goto cleanup;
        err = wasm__unwind_host_exception(rt, cf, WASM__IS_TAIL_CALL(op));
        if (err == WASM_ERR_INTERRUPTED) goto interrupted_in_handler;
        if (err != WASM__ERR_RESUME_FRAME) return err;
        goto resume_frame;

    do_call:
        sp -= call_slots;
        call_results_dst = NULL;
        cf->pc = pc;
        cf->op_at = op_at;
        cf->lsp = lsp;
    push_frame: {
        wasm__exec_stack_t* exec = rt->exec;
        wasm__arena_chunk_t* chunk = exec->frame_arena;
        wasm__call_frame_t* next;

        if (WASM__UNLIKELY(WASM__STACK_STRESS || !callee->ops || exec->call_frame_sp >= exec->cap_call_frames ||
                           callee->max_stack > exec->cap_stack - (uint32_t)(sp - stack) || !chunk ||
                           callee->frame_bytes > chunk->size - chunk->used)) {
            exec->sp = (uint32_t)(sp - stack);
            err = wasm__push_call_frame(call_mod, call_idx, 1, call_results_dst);
            if (err != WASM_OK) {
                if (WASM__IS_TAIL_CALL(op)) return err;
                WASM__LOAD_STACK();
                sp = stack + exec->sp;
                goto cleanup;
            }
            WASM__ENTER_FRAME();
            if (wasm__interrupt_pending(rt)) goto interrupted;
            WASM__NEXT();
        }
        next = &exec->call_frames[exec->call_frame_sp++];
        next->module = call_mod;
        next->func_idx = call_idx;
        next->sp_base = (uint32_t)(sp - stack);
        next->locals = locals = (wasm__slot_t*)((uint8_t*)chunk + WASM__ARENA_HEADER + chunk->used);
        next->labels = labels = (wasm__label_t*)(locals + callee->num_local_slots);
        next->lsp = 0;
        next->pc = callee->ops;
        next->op_at = callee->ops;
        next->func = callee;
        next->results_dst = call_results_dst;
        next->arena_saved.chunk = chunk;
        next->arena_saved.used = chunk->used;
        chunk->used += callee->frame_bytes;
        wasm__init_locals(locals, sp, callee);
        cf = next;
        if (call_mod != mod) {
            mod = call_mod;
            mem0_size = 0;
        }
        func = callee;
        ops = pc = op_at = fuel_prev = callee->ops;
        sp_base = next->sp_base;
        lsp = 0;
        if (wasm__interrupt_pending(rt)) goto interrupted;
        WASM__NEXT();
    }

    do_tail_call:
        call_results_dst = cf->results_dst;
        if (call_slots > 0 && sp - call_slots != stack + sp_base)
            memmove(stack + sp_base, sp - call_slots, call_slots * sizeof(wasm__slot_t));
        sp = stack + sp_base;
        wasm__drop_labels(rt, labels, lsp, lsp);
        lsp = 0;
        WASM__SAVE_STATE();
        wasm__arena_reset(rt, rt->exec, cf->arena_saved);
        rt->exec->call_frame_sp--;
        goto push_frame;

    throw_pending:
        WASM__SAVE_STATE();
        err = wasm__throw_across_stacks(rt);
        if (err == WASM_ERR_INTERRUPTED) goto interrupted_in_handler;
        if (err != WASM_OK) return err;
    resume_frame:
        WASM__ENTER_FRAME();
        if (!pc) goto return_frame;
        WASM__NEXT();

    return_frame:
        if (WASM__UNLIKELY(rt->exec->call_frame_sp == rt->exec->frame_floor)) {
            if (rt->exec != rt->loop_stack) goto cont_return;
            err = WASM__ERR_RETURN_FRAME;
            goto cleanup;
        }
        {
            wasm__exec_stack_t* exec = rt->exec;
            wasm__slot_t* dst = stack + sp_base;
            wasm__slot_t* src = sp - func->result_slots;

            for (i = 0; i < func->result_slots; i++) dst[i] = src[i];
            sp = dst + func->result_slots;
            if (lsp > 0) wasm__drop_labels(rt, labels, lsp, lsp);
            wasm__arena_reset(rt, exec, cf->arena_saved);
            exec->call_frame_sp--;
            cf--;
            if (cf->module != mod) {
                mod = cf->module;
                mem0_size = 0;
            }
            func = cf->func;
            ops = func->ops;
            labels = cf->labels;
            locals = cf->locals;
            sp_base = cf->sp_base;
            pc = cf->pc;
            op_at = fuel_prev = cf->op_at;
            lsp = cf->lsp;
            WASM__NEXT();
        }
    cont_return: {
        wasm__exec_stack_t* exec = rt->exec;
        wasm__exec_stack_t* parent = exec->parent;
        uint32_t n = func->result_slots;

        if (lsp > 0) wasm__drop_labels(rt, labels, lsp, lsp);
        cf->lsp = lsp = 0;
        err = wasm__exec_stack_reserve(rt, parent, n);
        if (err != WASM_OK) goto cleanup;
        if (n > 0) memcpy(&parent->stack[parent->sp], sp - n, n * sizeof(*sp));
        parent->sp += n;
        wasm__cont_stack_release(rt, exec);
        rt->exec = parent;
        WASM__ENTER_FRAME();
        WASM__NEXT();
    }
    }

    stack_switching_stopped:
        if (err != WASM__ERR_CALL_FRAME && err != WASM_ERR_INTERRUPTED) return err;
        WASM__ENTER_FRAME();
        if (err == WASM_ERR_INTERRUPTED) goto interrupted;
        callee = &call_mod->funcs[call_idx];
        goto do_host_call;

    interrupted_in_handler:
        WASM__ENTER_FRAME();
    interrupted:
        err = WASM_ERR_INTERRUPTED;
        goto suspend;

    yielded:
        if (!resumable) {
            WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "host function yielded outside a resumable call");
            err = WASM_ERR_TRAP;
            goto cleanup;
        }
        rt->yield_module = call_mod;
        rt->yield_type = call_type;
        WASM__SET_ERR(rt, WASM_YIELD, "%s", "host function yielded");

    suspend:
        if (!resumable) goto cleanup;
        WASM__SAVE_STATE();
        rt->exec->parked = 1;
        rt->suspended = err;
        return err;

cleanup:
    WASM__SAVE_STATE();
    wasm__clear_call_frame(rt, cf);

    return err;
}

#undef WASM__BINARY
#undef WASM__F64_BINARY
#undef WASM__F32_BINARY
#undef WASM__UNARY
#undef WASM__CALL_OUT
#undef WASM__CHECK_GC_OPERAND
#undef WASM__SET_READER
#undef WASM__UNLIKELY
#undef WASM__IS_TAIL_CALL
#undef WASM__MEMORY0_BULK
#undef WASM__M64_PTR
#undef WASM__MEMORY_PTR
#undef WASM__STORES
#undef WASM__LOADS
#undef WASM__ENTER_FRAME
#undef WASM__LOAD_STACK
#undef WASM__DEFAULT
#undef WASM__CASE
#undef WASM__NEXT
#undef WASM__LOAD_FUEL
#if WASM__THREADED_DISPATCH
#pragma GCC diagnostic pop
#endif
#undef WASM__THREADED_DISPATCH
#undef WASM__LOAD_STATE
#undef WASM__SAVE_STATE

static void wasm__drop_call_frames(wasm_runtime_t* rt, uint32_t base_frame_sp) {
    wasm__exec_stack_t* exec = rt->exec;

    while (exec->call_frame_sp > base_frame_sp) {
        wasm__call_frame_t* cf = &exec->call_frames[exec->call_frame_sp - 1];

        wasm__clear_call_frame(rt, cf);
        wasm__arena_reset(rt, exec, cf->arena_saved);
        exec->sp = cf->sp_base;
        memset(cf, 0, sizeof(*cf));
        exec->call_frame_sp--;
    }
}

/* Returns from rt->exec's top frame, whose host tail call finished with its results on the stack. */
static wasm_error_t wasm__return_after_yield(wasm_runtime_t* rt) {
    wasm__exec_stack_t* exec = rt->exec;
    wasm__exec_stack_t* parent = exec->parent;
    wasm__call_frame_t* cf = &exec->call_frames[exec->call_frame_sp - 1u];
    uint32_t n = cf->func->result_slots;
    wasm_error_t err;

    wasm__clear_call_frame(rt, cf);
    if (!parent || exec->call_frame_sp > exec->frame_floor) return wasm__finish_call_frame(rt, 0);
    err = wasm__exec_stack_reserve(rt, parent, n);
    if (err != WASM_OK) {
        if (err == WASM_ERR_STACK_OVERFLOW)
            WASM__SET_ERR(rt, WASM_ERR_STACK_OVERFLOW, "operand stack limit %u exceeded", (unsigned)parent->max_stack);
        return err;
    }
    if (n > 0) memcpy(&parent->stack[parent->sp], &exec->stack[exec->sp - n], n * sizeof(wasm__slot_t));
    parent->sp += n;
    wasm__cont_stack_release(rt, exec);
    rt->exec = parent;
    return WASM_OK;
}

/* Runs the frames above base_frame_sp of base_stack and the continuation stacks running on them. */
static wasm_error_t wasm__interp_run(wasm_runtime_t* rt, wasm__exec_stack_t* base_stack, uint32_t base_frame_sp,
                                     int resumable) {
    wasm__exec_stack_t* outer_stack = rt->loop_stack;
    uint32_t outer_floor = base_stack->frame_floor;
    wasm_error_t err;

    base_stack->frame_floor = base_frame_sp + 1u;
    rt->loop_stack = base_stack;
    err = wasm__interp_loop(rt, resumable);
    base_stack->frame_floor = outer_floor;
    rt->loop_stack = outer_stack;
    if (rt->suspended != WASM_OK) return err;
    if (err == WASM__ERR_RETURN_FRAME) err = wasm__finish_call_frame(rt, base_frame_sp);
    if (err != WASM_OK && (rt->exec != base_stack || rt->exec->call_frame_sp > base_frame_sp))
        wasm__capture_backtrace(rt, base_stack, base_frame_sp);
    wasm__cont_unwind(rt, base_stack);
    wasm__drop_call_frames(rt, base_frame_sp);
    return err;
}

WASM_PRIVATE wasm_error_t wasm__interp(wasm_module_t* mod, uint32_t func_idx,
                                 wasm_value_t* args, uint32_t num_args,
                                 wasm_value_t* results) {
    wasm_runtime_t* rt = mod->rt;
    wasm_func_t* func;
    uint32_t base_frame_sp = rt->exec->call_frame_sp;
    wasm_error_t err;

    if (func_idx >= mod->num_funcs) return WASM_ERR_MALFORMED;

    func = &mod->funcs[func_idx];
    if (func->is_import) {
        err = wasm__invoke_host_func(mod, wasm__module_functype(mod, func->type_idx), func->host_func,
                                     args, results, func->host_userdata);
        if (err == WASM_YIELD) {
            WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "host function yielded outside a resumable call");
            err = WASM_ERR_TRAP;
        }
        return err;
    }

    if (wasm__runtime_take_interrupt(rt)) return WASM_ERR_INTERRUPTED;
    err = wasm__push_root_call_frame(mod, func_idx, args, num_args, results);
    if (err != WASM_OK) return err;
    return wasm__interp_run(rt, rt->exec, base_frame_sp, base_frame_sp == 0 && rt->nonresumable_depth == 0);
}

WASM_PRIVATE wasm_error_t wasm__interp_resume(wasm_runtime_t* rt,
                                        const wasm_value_t* host_results, uint32_t num_host_results,
                                        wasm_value_t* results, uint32_t num_results) {
    wasm__exec_stack_t* exec = rt->exec;
    wasm__exec_stack_t* root = &rt->main_stack;
    const wasm_functype_t* root_type;
    uint32_t expected = 0;
    uint32_t slots;
    uint32_t i;

    if (rt->suspended == WASM_OK || root->call_frame_sp == 0) {
        WASM__SET_ERR(rt, WASM_ERR_MALFORMED, "%s", "no call is suspended");
        return WASM_ERR_MALFORMED;
    }
    root_type = wasm__frame_functype(&root->call_frames[0]);
    if (num_results < root_type->num_results || (root_type->num_results > 0 && !results)) {
        WASM__SET_ERR(rt, WASM_ERR_TYPE_MISMATCH, "resume expects %u results, got %u",
                      (unsigned)root_type->num_results, (unsigned)num_results);
        return WASM_ERR_TYPE_MISMATCH;
    }
    if (rt->suspended == WASM_YIELD) expected = rt->yield_type->num_results;
    if (num_host_results != expected || (expected > 0 && !host_results)) {
        WASM__SET_ERR(rt, WASM_ERR_TYPE_MISMATCH, "resume expects %u host results, got %u",
                      (unsigned)expected, (unsigned)num_host_results);
        return WASM_ERR_TYPE_MISMATCH;
    }
    for (i = 0; i < expected; i++) {
        const wasm_functype_t* ft = rt->yield_type;

        if (!wasm__runtime_value_matches_type(rt->yield_module, &host_results[i], ft->results[i],
                                              ft->result_reftypes ? &ft->result_reftypes[i] : NULL)) {
            WASM__SET_ERR(rt, WASM_ERR_TYPE_MISMATCH,
                          "host function result %u does not match its declared type", (unsigned)i);
            return WASM_ERR_TYPE_MISMATCH;
        }
    }
    if (expected > 0) {
        wasm_error_t err = wasm__exec_stack_reserve(rt, exec, wasm__valtypes_slots(rt->yield_type->results, expected));

        if (err != WASM_OK) {
            wasm__interp_cancel(rt);
            if (err == WASM_ERR_STACK_OVERFLOW)
                WASM__SET_ERR(rt, WASM_ERR_STACK_OVERFLOW, "%s", "no stack space for the host function's results");
            return err;
        }
    }
    for (i = 0, slots = 0; i < expected; i++) {
        wasm_value_t value = host_results[i];
        wasm_error_t err = wasm__anyref_from_host(rt, &value);

        if (err != WASM_OK) return err;
        slots += wasm__slot_from_value(&exec->stack[exec->sp + slots], &value);
    }
    exec->sp += slots;
    root->call_frames[0].results_dst = results;
    exec->parked = 0;
    rt->suspended = WASM_OK;
    rt->yield_module = NULL;
    rt->yield_type = NULL;
    wasm__atomic_store_size(&rt->interrupt_requested, 0u);
    if (!exec->call_frames[exec->call_frame_sp - 1u].pc) {
        wasm_error_t err = wasm__return_after_yield(rt);

        if (err != WASM_OK) {
            wasm__cont_unwind(rt, root);
            wasm__drop_call_frames(rt, 0);
            return err;
        }
        if (root->call_frame_sp == 0) return WASM_OK;
    }
    return wasm__interp_run(rt, root, 0, 1);
}

WASM_PRIVATE void wasm__interp_cancel(wasm_runtime_t* rt) {
    if (!rt || rt->suspended == WASM_OK) return;
    wasm__cont_unwind(rt, &rt->main_stack);
    wasm__drop_call_frames(rt, 0);
    rt->exec->parked = 0;
    rt->suspended = WASM_OK;
    rt->yield_module = NULL;
    rt->yield_type = NULL;
}

WASM_PRIVATE void wasm__interp_cancel_using(wasm_runtime_t* rt, const wasm_module_t* mod) {
    const wasm__exec_stack_t* s;
    uint32_t i;

    if (!rt) return;
    wasm__cont_invalidate_using(rt, mod);
    if (rt->suspended == WASM_OK) return;
    if (rt->yield_module == mod) {
        wasm__interp_cancel(rt);
        return;
    }
    for (s = wasm__next_live_stack(rt, NULL); s; s = wasm__next_live_stack(rt, s)) {
        for (i = 0; i < s->call_frame_sp; i++) {
            if (s->call_frames[i].module == mod) {
                wasm__interp_cancel(rt);
                return;
            }
        }
    }
}
