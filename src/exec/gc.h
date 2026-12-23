#ifndef WASM_SRC_EXEC_GC_H
#define WASM_SRC_EXEC_GC_H

#include "../internal/config.h"
#include "../internal/gc_types.h"
#include "../internal/slot.h"
#include "../module.h"
#include "../reader.h"
#include "../runtime.h"
#include "run.h"

/* What decides whether a reference that is not null matches a cast target: a word with its heap type in bits 0-7,
 * one of these in bits 8-11, and WASM__CAST_* flags, then a type index, 0 for an abstract heap type. */
enum {
    WASM__CAST_SUBTYPE,     /* the display of its struct or array type holds the target type */
    WASM__CAST_EXACT_TYPE,  /* its struct or array type is the target type */
    WASM__CAST_STRUCT,      /* it is a struct */
    WASM__CAST_ARRAY,       /* it is an array */
    WASM__CAST_EQ,          /* it is an i31, a struct, or an array */
    WASM__CAST_I31,         /* it is an i31 */
    WASM__CAST_TOP,         /* every reference matches */
    WASM__CAST_BOTTOM,      /* no reference matches */
    WASM__CAST_GENERAL      /* wasm__exec_cast_matches decides */
};
#define WASM__CAST_KIND_SHIFT 8u
#define WASM__CAST_HEAP(word) ((wasm_valtype_t)((word) & 0xFFu))
#define WASM__CAST_KIND(word) (((word) >> WASM__CAST_KIND_SHIFT) & 0xFu)
#define WASM__CAST_NULLABLE 0x1000u
#define WASM__CAST_EXACT 0x2000u
#define WASM__CAST_INDEXED 0x4000u

/* Returns whether the reference in slot, which is not null, matches a cast target and type index as
 * wasm__cast_matches takes them. */
WASM_PRIVATE int wasm__exec_cast_matches(const wasm_module_t* mod, uint32_t target, uint32_t type_idx,
                                         const wasm__slot_t* slot);

/* Returns whether the reference in slot matches cast target, a WASM__CAST_* word, with type index type_idx of mod. */
WASM_INLINE int wasm__cast_matches(const wasm_module_t* mod, uint32_t target, uint32_t type_idx,
                                   const wasm__slot_t* slot) {
    uintptr_t bits = wasm__slot_ref(slot);
    const wasm_gc_header_t* object = (const wasm_gc_header_t*)bits;
    const wasm_comptype_t* actual;
    const wasm_comptype_t* expected;
    int in_heap;

    if (wasm__slot_u64(slot) == 0) return (target & WASM__CAST_NULLABLE) != 0;
    in_heap = (bits & WASM__GC_I31_TAG) == 0 &&
              bits - (uintptr_t)mod->rt->gc_heap < (uintptr_t)mod->rt->gc_heap_size;
    switch (WASM__CAST_KIND(target)) {
        case WASM__CAST_SUBTYPE:
        case WASM__CAST_EXACT_TYPE:
            if (!in_heap) return 0;
            actual = object->type;
            expected = &mod->types[type_idx];
            if (!actual || !actual->display || !expected->display) break;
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

/* Reads the heap type at r of a cast to a reference that may be null if nullable. Sets the target and type index
 * wasm__cast_matches takes; returns 0 if the heap type is malformed. */
WASM_PRIVATE int wasm__read_cast_target(const wasm_module_t* mod, wasm__reader_t* r, int nullable, uint32_t* out_target,
                                        uint32_t* out_type_idx);

/* Returns the descriptor of the struct slot holds, or NULL if it holds no struct with one. */
WASM_PRIVATE wasm_gc_header_t* wasm__gc_slot_descriptor(const wasm_runtime_t* rt, const wasm__slot_t* slot);

/* The instructions run.c calls out for; ops_gc.h describes the words they read. */
WASM_PRIVATE wasm_error_t wasm__run_struct_new(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_struct_new_desc(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_array_new(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_array_new_fixed(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_array_new_data(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_array_new_elem(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_array_fill(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_array_copy(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_array_init_data(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_array_init_elem(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_any_convert(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_extern_convert(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);

/* The allocations the handlers of new_2, new_4, new_n, new_fixed, array_new, and array_new0 leave to a collection. */
WASM_PRIVATE wasm_error_t wasm__run_new_slow(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_array_new_slow(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_array_new0_slow(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);

#endif /* WASM_SRC_EXEC_GC_H */
