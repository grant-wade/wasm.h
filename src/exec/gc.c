#include "gc.h"
#include "../module.h"
#include "state.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "exceptions.h"
#include "slots.h"
#include "translate.h"
#include "../internal/field.h"
#include "../internal/gc_types.h"
#include "../memory_internal.h"
#include "../portable.h"
#include "../reader.h"
#include "../runtime.h"
#include "../types/canonical.h"
#include "../types/references.h"
#include "../values.h"

static wasm_error_t wasm__exec_gc_trap(wasm_runtime_t* rt, const char* message) {
    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", message);
    return WASM_ERR_TRAP;
}

/* Copies count elements of elem_size bytes from little-endian data at src into array elements at dst. */
static void wasm__gc_copy_data_elems(uint8_t* dst, const uint8_t* src, size_t elem_size, uint32_t count) {
#if WASM__BIG_ENDIAN
    size_t i;
    size_t b;

    if (count == 0) return;
    if (elem_size == 1u || elem_size == 16u) {
        memcpy(dst, src, elem_size * (size_t)count);
        return;
    }
    for (i = 0; i < (size_t)count; i++) {
        for (b = 0; b < elem_size; b++) dst[i * elem_size + b] = src[i * elem_size + elem_size - 1u - b];
    }
#else
    if (count > 0) memcpy(dst, src, elem_size * (size_t)count);
#endif
}

/* Stores count values of an element segment at src into array elements at dst. */
static void wasm__gc_copy_elem_values(uint8_t* dst, const wasm_arraytype_t* at, const wasm_value_t* src,
                                      uint32_t count) {
    uint32_t code = wasm__field_code(&at->field);
    uint32_t i;

    for (i = 0; i < count; i++) wasm__field_store_value(dst + (size_t)i * at->elem_size, code, src[i]);
}

WASM_PRIVATE wasm_gc_header_t* wasm__gc_slot_descriptor(const wasm_runtime_t* rt, const wasm__slot_t* slot) {
    uintptr_t bits = wasm__slot_ref(slot);
    wasm_gc_header_t* object = (wasm_gc_header_t*)bits;
    wasm_gc_header_t** descriptor;

    if ((bits & WASM__GC_I31_TAG) != 0 || !wasm__gc_ptr_in_heap(rt, object) || object->kind != WASM_GC_OBJ_STRUCT)
        return NULL;
    descriptor = wasm__gc_descriptor_slot(object);
    return descriptor ? *descriptor : NULL;
}

WASM_PRIVATE int wasm__exec_cast_matches(const wasm_module_t* mod, uint32_t target, uint32_t type_idx,
                                         const wasm__slot_t* slot) {
    wasm_reftype_t ref;
    wasm_value_t value;

    memset(&ref, 0, sizeof(ref));
    ref.type = WASM__CAST_HEAP(target);
    ref.type_index = type_idx;
    ref.has_type_index = (target & WASM__CAST_INDEXED) != 0;
    ref.nullable = (target & WASM__CAST_NULLABLE) != 0;
    ref.exact = (target & WASM__CAST_EXACT) != 0;
    value = wasm__value_from_slot(mod->rt, wasm__ref_top_type(ref.type), NULL, slot);
    return wasm__runtime_value_matches_type(mod, &value, ref.type, &ref);
}
WASM_PRIVATE int wasm__read_cast_target(const wasm_module_t* mod, wasm__reader_t* r, int nullable, uint32_t* out_target,
                                        uint32_t* out_type_idx) {
    wasm_reftype_t ref;
    uint32_t kind;
    uint32_t flags = nullable ? WASM__CAST_NULLABLE : 0u;

    memset(&ref, 0, sizeof(ref));
    if (wasm__read_heaptype(NULL, r, &ref) != WASM_OK || r->malformed) return 0;
    if (ref.has_type_index) {
        if (ref.type_index >= mod->num_types) return 0;
        switch (mod->types[ref.type_index].kind) {
            case WASM_COMP_FUNC:
                ref.type = WASM_TYPE_FUNCREF;
                break;
            case WASM_COMP_STRUCT:
                ref.type = WASM_TYPE_STRUCTREF;
                break;
            case WASM_COMP_ARRAY:
                ref.type = WASM_TYPE_ARRAYREF;
                break;
            case WASM_COMP_CONT:
                ref.type = WASM_TYPE_CONTREF;
                break;
            default:
                return 0;
        }
        if (ref.type == WASM_TYPE_STRUCTREF || ref.type == WASM_TYPE_ARRAYREF)
            kind = ref.exact ? WASM__CAST_EXACT_TYPE : WASM__CAST_SUBTYPE;
        else
            kind = WASM__CAST_GENERAL;
        flags |= WASM__CAST_INDEXED | (ref.exact ? WASM__CAST_EXACT : 0u);
    } else {
        switch (ref.type) {
            case WASM_TYPE_ANYREF:
            case WASM_TYPE_FUNCREF:
            case WASM_TYPE_EXTERNREF:
            case WASM_TYPE_EXNREF:
                kind = WASM__CAST_TOP;
                break;
            case WASM_TYPE_NONE:
            case WASM_TYPE_NOFUNC:
            case WASM_TYPE_NOEXTERN:
            case WASM_TYPE_NOEXN:
            case WASM_TYPE_NOCONT:
                kind = WASM__CAST_BOTTOM;
                break;
            case WASM_TYPE_EQREF:
                kind = WASM__CAST_EQ;
                break;
            case WASM_TYPE_I31REF:
                kind = WASM__CAST_I31;
                break;
            case WASM_TYPE_STRUCTREF:
                kind = WASM__CAST_STRUCT;
                break;
            case WASM_TYPE_ARRAYREF:
                kind = WASM__CAST_ARRAY;
                break;
            default:
                kind = WASM__CAST_GENERAL;
                break;
        }
    }
    *out_target = ((uint32_t)ref.type & 0xFFu) | (kind << WASM__CAST_KIND_SHIFT) | flags;
    *out_type_idx = ref.has_type_index ? ref.type_index : 0u;
    return 1;
}


static wasm_module_t* wasm__run_module(const wasm_runtime_t* rt) {
    return rt->exec->call_frames[rt->exec->call_frame_sp - 1u].func->module;
}

/* Stores the count elements of type at whose slots start at src in the elements at data. */
static void wasm__store_elems(uint8_t* data, const wasm_arraytype_t* at, const wasm__slot_t* src, uint32_t count) {
    uint32_t code = wasm__field_code(&at->field);
    uint32_t i;

    for (i = 0; i < count; i++, src += wasm__field_slots(code)) wasm__field_store(data + (size_t)i * at->elem_size, code, src);
}

static void wasm__store_fields(wasm_gc_struct_t* object, const wasm_structtype_t* st, const wasm__slot_t* src) {
    uint32_t i;

    for (i = 0; i < st->num_fields; i++) {
        uint32_t code = wasm__field_code(&st->fields[i]);

        wasm__field_store((uint8_t*)object + st->field_offsets[i], code, src);
        src += wasm__field_slots(code);
    }
}

/* Allocates an array of count elements of type type_idx, charging for them first, all value unless it is NULL. */
static wasm_error_t wasm__new_array(wasm_runtime_t* rt, const wasm_module_t* mod, uint32_t type_idx,
                                    const wasm__slot_t* value, uint32_t count, wasm__slot_t* out) {
    const wasm_arraytype_t* at = wasm__module_const_arraytype(mod, type_idx);
    wasm_gc_array_t* object;
    wasm_error_t err;

    if ((int32_t)count < 0) return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, count / WASM__FUEL_ELEMS_PER_UNIT);
    if (err != WASM_OK) return err;
    object = wasm__gc_alloc_array_object(rt, mod, type_idx, at, count);
    if (!object) return WASM_ERR_OOM;
    if (value && count > 0) {
        uint8_t* data = (uint8_t*)object + at->data_offset;

        wasm__field_store(data, wasm__field_code(&at->field), value);
        wasm__field_fill(data, at->elem_size, count);
    }
    wasm__slot_set_ref(out, (uintptr_t)object);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_struct_new(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_module_t* mod = wasm__run_module(rt);
    uint32_t type_idx = (uint32_t)(pc[1] >> 32);
    const wasm_structtype_t* st = wasm__module_const_structtype(mod, type_idx);
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    wasm_gc_struct_t* object = wasm__gc_alloc_struct_object(rt, mod, type_idx, st);

    if (!object) return WASM_ERR_OOM;
    if (pc[2] != 0) wasm__store_fields(object, st, s);
    wasm__slot_set_ref(s, (uintptr_t)object);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_struct_new_desc(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_module_t* mod = wasm__run_module(rt);
    uint32_t type_idx = (uint32_t)(pc[1] >> 32);
    const wasm_structtype_t* st = wasm__module_const_structtype(mod, type_idx);
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    const wasm__slot_t* descriptor = &s[pc[2] >> 1];
    wasm_gc_struct_t* object;

    if (wasm__slot_u64(descriptor) == 0) return wasm__exec_gc_trap(rt, "null descriptor reference");
    object = wasm__gc_alloc_struct_object(rt, mod, type_idx, st);
    if (!object) return WASM_ERR_OOM;
    *wasm__gc_descriptor_slot(&object->header) = (wasm_gc_header_t*)wasm__slot_ref(descriptor);
    if ((pc[2] & 1u) != 0) wasm__store_fields(object, st, s);
    wasm__slot_set_ref(s, (uintptr_t)object);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_array_new(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];

    return wasm__new_array(rt, wasm__run_module(rt), (uint32_t)(pc[1] >> 32), pc[2] != 0 ? s : NULL,
                           wasm__slot_u32(&s[pc[2]]), s);
}

WASM_PRIVATE wasm_error_t wasm__run_array_new_fixed(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_module_t* mod = wasm__run_module(rt);
    uint32_t type_idx = (uint32_t)(pc[1] >> 32);
    const wasm_arraytype_t* at = wasm__module_const_arraytype(mod, type_idx);
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    uint32_t count = (uint32_t)pc[2];
    wasm_gc_array_t* object = wasm__gc_alloc_array_object(rt, mod, type_idx, at, count);

    if (!object) return WASM_ERR_OOM;
    wasm__store_elems((uint8_t*)object + at->data_offset, at, s, count);
    wasm__slot_set_ref(s, (uintptr_t)object);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_new_slow(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_comptype_t* type = (const wasm_comptype_t*)(uintptr_t)pc[2];
    uint32_t type_idx = (uint32_t)pc[3];
    wasm__slot_t* home = &fp[(uint16_t)(pc[1] >> 16)];
    uint32_t count = (uint32_t)(pc[1] >> 48);
    uintptr_t object;
    uint32_t i;

    for (i = 0; i < count; i++) home[i] = fp[(uint16_t)(pc[4u + i / 2u] >> ((i % 2u) * 32u))];
    if (type->kind == WASM_COMP_ARRAY) {
        wasm_gc_array_t* array =
            wasm__gc_alloc_array_object(rt, type->module, type_idx, &type->of.array, (uint32_t)(pc[3] >> 32));

        if (!array) return WASM_ERR_OOM;
        wasm__store_elems((uint8_t*)array + type->of.array.data_offset, &type->of.array, home, array->length);
        object = (uintptr_t)array;
    } else {
        wasm_gc_struct_t* fields = wasm__gc_alloc_struct_object(rt, type->module, type_idx, &type->of.struct_);

        if (!fields) return WASM_ERR_OOM;
        if (count > 0) wasm__store_fields(fields, &type->of.struct_, home);
        object = (uintptr_t)fields;
    }
    wasm__slot_set_ref(&fp[(uint16_t)pc[1]], object);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_array_new_slow(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm__slot_t* home = &fp[pc[1] >> 48];
    uint32_t count = wasm__slot_u32(&fp[(uint16_t)(pc[1] >> 32)]);

    *home = fp[(uint16_t)(pc[1] >> 16)];
    return wasm__new_array(rt, ((const wasm_comptype_t*)(uintptr_t)pc[2])->module, (uint32_t)pc[3], home, count,
                           &fp[(uint16_t)pc[1]]);
}

WASM_PRIVATE wasm_error_t wasm__run_array_new0_slow(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    return wasm__new_array(rt, ((const wasm_comptype_t*)(uintptr_t)pc[2])->module, (uint32_t)pc[3], NULL,
                           wasm__slot_u32(&fp[(uint16_t)(pc[1] >> 32)]), &fp[(uint16_t)pc[1]]);
}

/* Sets *out_src to where count elements of elem_size bytes start at offset offset of data segment data_idx. */
static wasm_error_t wasm__data_elems(const wasm_module_t* mod, uint32_t data_idx, const wasm_arraytype_t* at,
                                     uint32_t offset, uint32_t count, size_t* elem_size, const uint8_t** out_src) {
    const wasm_data_segment_t* segment = &mod->data_segments[data_idx];

    if (!wasm__gc_array_data_element_size(at, elem_size)) return WASM_ERR_TYPE_MISMATCH;
    if (!segment->is_passive) return WASM_ERR_TRAP;
    if (!wasm__range_in_bounds_u64(offset, (uint64_t)*elem_size * count, segment->size)) return WASM_ERR_OUT_OF_BOUNDS;
    *out_src = segment->bytes + offset;
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_array_new_data(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_module_t* mod = wasm__run_module(rt);
    uint32_t type_idx = (uint32_t)(pc[1] >> 32);
    const wasm_arraytype_t* at = wasm__module_const_arraytype(mod, type_idx);
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    uint32_t offset = wasm__slot_u32(&s[0]);
    uint32_t count = wasm__slot_u32(&s[1]);
    const uint8_t* src = NULL;
    wasm_gc_array_t* object;
    size_t elem_size = 0;
    wasm_error_t err;

    if ((int32_t)count < 0 || (int32_t)offset < 0) return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__data_elems(mod, (uint32_t)pc[2], at, offset, count, &elem_size, &src);
    if (err == WASM_OK) err = wasm__charge_fuel(rt, count / WASM__FUEL_ELEMS_PER_UNIT);
    if (err != WASM_OK) return err;
    object = wasm__gc_alloc_array_object(rt, mod, type_idx, at, count);
    if (!object) return WASM_ERR_OOM;
    wasm__gc_copy_data_elems((uint8_t*)object + at->data_offset, src, elem_size, count);
    wasm__slot_set_ref(s, (uintptr_t)object);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_array_new_elem(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_module_t* mod = wasm__run_module(rt);
    uint32_t type_idx = (uint32_t)(pc[1] >> 32);
    const wasm_arraytype_t* at = wasm__module_const_arraytype(mod, type_idx);
    const wasm_elem_segment_t* segment = &mod->elem_segments[(uint32_t)pc[2]];
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    uint32_t offset = wasm__slot_u32(&s[0]);
    uint32_t count = wasm__slot_u32(&s[1]);
    wasm_gc_array_t* object;
    wasm_error_t err;

    if ((int32_t)count < 0 || (int32_t)offset < 0) return WASM_ERR_OUT_OF_BOUNDS;
    if (!segment->is_passive) return WASM_ERR_TRAP;
    if (!wasm__range_in_bounds_u64(offset, count, segment->num_elems)) return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, count / WASM__FUEL_ELEMS_PER_UNIT);
    if (err != WASM_OK) return err;
    object = wasm__gc_alloc_array_object(rt, mod, type_idx, at, count);
    if (!object) return WASM_ERR_OOM;
    wasm__gc_copy_elem_values((uint8_t*)object + at->data_offset, at, segment->elems + offset, count);
    wasm__slot_set_ref(s, (uintptr_t)object);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_array_fill(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_arraytype_t* at = wasm__module_const_arraytype(wasm__run_module(rt), (uint32_t)(pc[1] >> 32));
    uint32_t code = wasm__field_code(&at->field);
    const wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    wasm_gc_array_t* object = (wasm_gc_array_t*)wasm__slot_ref(&s[0]);
    uint32_t start = wasm__slot_u32(&s[1]);
    uint32_t count = wasm__slot_u32(&s[2u + wasm__field_slots(code)]);
    wasm_error_t err;

    if ((int32_t)count < 0 || (int32_t)start < 0) return WASM_ERR_OUT_OF_BOUNDS;
    if (!object) return WASM_ERR_TRAP;
    if (!wasm__range_in_bounds_u64(start, count, object->length)) return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, count / WASM__FUEL_ELEMS_PER_UNIT);
    if (err == WASM_OK && count > 0) {
        uint8_t* dst = (uint8_t*)object + at->data_offset + (size_t)start * at->elem_size;

        wasm__field_store(dst, code, &s[2]);
        wasm__field_fill(dst, at->elem_size, count);
    }
    return err;
}

WASM_PRIVATE wasm_error_t wasm__run_array_copy(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_arraytype_t* at = wasm__module_const_arraytype(wasm__run_module(rt), (uint32_t)(pc[1] >> 32));
    const wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    wasm_gc_array_t* dst = (wasm_gc_array_t*)wasm__slot_ref(&s[0]);
    uint32_t dst_start = wasm__slot_u32(&s[1]);
    const wasm_gc_array_t* src = (const wasm_gc_array_t*)wasm__slot_ref(&s[2]);
    uint32_t src_start = wasm__slot_u32(&s[3]);
    uint32_t count = wasm__slot_u32(&s[4]);
    wasm_error_t err;

    if ((int32_t)count < 0 || (int32_t)src_start < 0 || (int32_t)dst_start < 0) return WASM_ERR_OUT_OF_BOUNDS;
    if (!dst || !src) return WASM_ERR_TRAP;
    if (!wasm__range_in_bounds_u64(src_start, count, src->length) ||
        !wasm__range_in_bounds_u64(dst_start, count, dst->length))
        return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, count / WASM__FUEL_ELEMS_PER_UNIT);
    if (err == WASM_OK && count > 0)
        memmove((uint8_t*)dst + at->data_offset + (size_t)dst_start * at->elem_size,
                (const uint8_t*)src + at->data_offset + (size_t)src_start * at->elem_size, (size_t)count * at->elem_size);
    return err;
}

WASM_PRIVATE wasm_error_t wasm__run_array_init_data(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_module_t* mod = wasm__run_module(rt);
    const wasm_arraytype_t* at = wasm__module_const_arraytype(mod, (uint32_t)(pc[1] >> 32));
    const wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    wasm_gc_array_t* object = (wasm_gc_array_t*)wasm__slot_ref(&s[0]);
    uint32_t start = wasm__slot_u32(&s[1]);
    uint32_t offset = wasm__slot_u32(&s[2]);
    uint32_t count = wasm__slot_u32(&s[3]);
    const uint8_t* src = NULL;
    size_t elem_size = 0;
    wasm_error_t err;

    if ((int32_t)count < 0 || (int32_t)offset < 0 || (int32_t)start < 0) return WASM_ERR_OUT_OF_BOUNDS;
    if (!object) return WASM_ERR_TRAP;
    err = wasm__data_elems(mod, (uint32_t)pc[2], at, offset, count, &elem_size, &src);
    if (err != WASM_OK) return err;
    if (!wasm__range_in_bounds_u64(start, count, object->length)) return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, count / WASM__FUEL_ELEMS_PER_UNIT);
    if (err == WASM_OK)
        wasm__gc_copy_data_elems((uint8_t*)object + at->data_offset + (size_t)start * elem_size, src, elem_size, count);
    return err;
}

WASM_PRIVATE wasm_error_t wasm__run_array_init_elem(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_module_t* mod = wasm__run_module(rt);
    const wasm_arraytype_t* at = wasm__module_const_arraytype(mod, (uint32_t)(pc[1] >> 32));
    const wasm_elem_segment_t* segment = &mod->elem_segments[(uint32_t)pc[2]];
    const wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    wasm_gc_array_t* object = (wasm_gc_array_t*)wasm__slot_ref(&s[0]);
    uint32_t start = wasm__slot_u32(&s[1]);
    uint32_t offset = wasm__slot_u32(&s[2]);
    uint32_t count = wasm__slot_u32(&s[3]);
    wasm_error_t err;

    if ((int32_t)count < 0 || (int32_t)offset < 0 || (int32_t)start < 0) return WASM_ERR_OUT_OF_BOUNDS;
    if (!object || !segment->is_passive) return WASM_ERR_TRAP;
    if (!wasm__range_in_bounds_u64(offset, count, segment->num_elems) ||
        !wasm__range_in_bounds_u64(start, count, object->length))
        return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, count / WASM__FUEL_ELEMS_PER_UNIT);
    if (err == WASM_OK)
        wasm__gc_copy_elem_values((uint8_t*)object + at->data_offset + (size_t)start * at->elem_size, at,
                                  segment->elems + offset, count);
    return err;
}

WASM_PRIVATE wasm_error_t wasm__run_any_convert(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    wasm_value_t value;
    wasm_error_t err;

    wasm__gc_collect_handles_if_needed(rt);
    err = wasm__anyref_from_externref_value(rt, wasm__value_from_slot(rt, WASM_TYPE_EXTERNREF, NULL, s), &value);
    if (err == WASM_OK) wasm__slot_from_value(s, &value);
    return err;
}

WASM_PRIVATE wasm_error_t wasm__run_extern_convert(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    wasm_value_t value;
    wasm_error_t err;

    wasm__gc_collect_handles_if_needed(rt);
    err = wasm__externref_from_anyref_value(rt, wasm__value_from_slot(rt, WASM_TYPE_ANYREF, NULL, s), &value);
    if (err == WASM_OK) wasm__slot_from_value(s, &value);
    return err;
}
