#include "bulk.h"
#include "../module.h"
#include "slots.h"
#include "state.h"
#include <stdio.h>
#include "../internal/alloc.h"
#include "../memory_internal.h"
#include "../reader.h"
#include "../runtime.h"
#include "../types/references.h"
#include "../values.h"
#include <string.h>


static wasm_module_t* wasm__bulk_module(const wasm_runtime_t* rt) {
    return rt->exec->call_frames[rt->exec->call_frame_sp - 1u].func->module;
}

WASM_PRIVATE wasm_error_t wasm__run_table_grow(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_table_t* table = (wasm_table_t*)(uintptr_t)pc[2];
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    wasm_value_t value = wasm__value_from_slot(rt, table->reftype, &table->reftype_info, &s[0]);
    uint64_t delta = wasm__slot_index(&s[1], table->is_64);
    uint64_t units = 0;
    uint64_t old_size;
    wasm_error_t err;

    if (table->max_size == UINT64_MAX || delta <= table->max_size - table->size) units = delta / WASM__FUEL_ELEMS_PER_UNIT;
    err = wasm__charge_fuel(rt, units);
    if (err != WASM_OK) return err;
    old_size = wasm__table_grow(rt, table, delta, value);
    if (old_size == UINT64_MAX) wasm__refund_fuel(rt, units);
    wasm__slot_set_index(s, old_size, table->is_64);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_table_fill(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_table_t* table = (const wasm_table_t*)(uintptr_t)pc[2];
    const wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    uint64_t dst = wasm__slot_index(&s[0], table->is_64);
    uint64_t len = wasm__slot_index(&s[2], table->is_64);
    wasm_value_t value;
    wasm_error_t err;
    uint64_t i;

    if (!wasm__range_in_bounds_u64(dst, len, table->size)) return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, len / WASM__FUEL_ELEMS_PER_UNIT);
    if (err != WASM_OK) return err;
    value = wasm__value_from_slot(rt, table->reftype, &table->reftype_info, &s[1]);
    for (i = 0; i < len; i++) table->elems[dst + i] = value;
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_table_copy(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_table_t* dst_table = (const wasm_table_t*)(uintptr_t)pc[2];
    const wasm_table_t* src_table = (const wasm_table_t*)(uintptr_t)pc[3];
    const wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    uint64_t dst = wasm__slot_index(&s[0], dst_table->is_64);
    uint64_t src = wasm__slot_index(&s[1], src_table->is_64);
    uint64_t len = wasm__slot_index(&s[2], dst_table->is_64 && src_table->is_64);
    wasm_error_t err;

    if (!wasm__range_in_bounds_u64(src, len, src_table->size) || !wasm__range_in_bounds_u64(dst, len, dst_table->size))
        return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, len / WASM__FUEL_ELEMS_PER_UNIT);
    if (err == WASM_OK && len > 0)
        memmove(dst_table->elems + dst, src_table->elems + src, (size_t)len * sizeof(wasm_value_t));
    return err;
}

WASM_PRIVATE wasm_error_t wasm__run_table_init(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_elem_segment_t* segment = &wasm__bulk_module(rt)->elem_segments[(uint32_t)(pc[1] >> 32)];
    const wasm_table_t* table = (const wasm_table_t*)(uintptr_t)pc[2];
    const wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    uint64_t dst = wasm__slot_index(&s[0], table->is_64);
    uint32_t src = wasm__slot_u32(&s[1]);
    uint32_t len = wasm__slot_u32(&s[2]);
    wasm_error_t err;

    if (segment->is_declarative) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "out of bounds table access");
        return WASM_ERR_TRAP;
    }
    if (!wasm__range_in_bounds_u64(src, len, segment->num_elems) || !wasm__range_in_bounds_u64(dst, len, table->size))
        return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, len / WASM__FUEL_ELEMS_PER_UNIT);
    if (err == WASM_OK && len > 0)
        memcpy(table->elems + dst, segment->elems + src, (size_t)len * sizeof(wasm_value_t));
    return err;
}

WASM_PRIVATE wasm_error_t wasm__run_elem_drop(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_elem_segment_t* segment = &wasm__bulk_module(rt)->elem_segments[(uint32_t)(pc[1] >> 32)];

    (void)fp;
    if (segment->is_passive) {
        segment->is_dropped = 1;
        segment->num_elems = 0;
    }
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_memory_init(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_module_t* mod = wasm__bulk_module(rt);
    const wasm_data_segment_t* segment = &mod->data_segments[(uint32_t)(pc[1] >> 32)];
    wasm_memory_t* memory = wasm__memory_at(mod, (uint32_t)pc[2]);
    const wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    uint64_t dst = wasm__slot_index(&s[0], memory->is_64);
    uint32_t src = wasm__slot_u32(&s[1]);
    uint32_t len = wasm__slot_u32(&s[2]);
    wasm_error_t err;

    if (!wasm__range_in_bounds_u64(src, len, segment->size) ||
        !wasm__range_in_bounds_u64(dst, len, wasm__memory_byte_size(memory)))
        return WASM_ERR_OUT_OF_BOUNDS;
    err = wasm__charge_fuel(rt, len / WASM__FUEL_BYTES_PER_UNIT);
    if (err == WASM_OK && len > 0) memcpy(memory->data + dst, segment->bytes + src, len);
    return err;
}

WASM_PRIVATE wasm_error_t wasm__run_data_drop(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_data_segment_t* segment = &wasm__bulk_module(rt)->data_segments[(uint32_t)(pc[1] >> 32)];

    (void)fp;
    if (segment->is_passive) {
        segment->is_dropped = 1;
        segment->size = 0;
    }
    return WASM_OK;
}
