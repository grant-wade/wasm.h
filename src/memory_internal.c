#include "memory_internal.h"
#include "types/references.h"
#include "values.h"
#include "validate/module.h"
#include "module.h"
#include "runtime.h"
#include "internal/config.h"
#include "internal/alloc.h"
#include "atomics.h"
#include "platform/threads.h"
#include <string.h>

WASM_PRIVATE wasm_memory_t* wasm__memory_actual(wasm_memory_t* memory) {
    while (memory && memory->is_import && memory->import_memory && memory->import_memory != memory)
        memory = memory->import_memory;
    return memory;
}

WASM_PRIVATE const wasm_memory_t* wasm__memory_actual_const(const wasm_memory_t* memory) {
    while (memory && memory->is_import && memory->import_memory && memory->import_memory != memory)
        memory = memory->import_memory;
    return memory;
}

static size_t wasm__table_elems_bytes(const wasm_table_t* table) {
    return (size_t)table->size * sizeof(wasm_value_t);
}

WASM_PRIVATE void wasm__free_table(wasm_table_t* table) {
    if (!table->is_import)
        wasm__free_sized(&table->allocator, table->elems, wasm__table_elems_bytes(table), WASM__ALIGNOF(wasm_value_t));
    memset(table, 0, sizeof(*table));
}

WASM_PRIVATE void wasm__free_memory(wasm_memory_t* memory) {
    if (!memory->is_import) {
        if (memory->is_shared || memory->is_reserved)
            wasm__platform_shared_release(memory->data, memory->reserved_bytes);
        else
            wasm__free_sized(&memory->allocator, memory->data, (size_t)wasm__memory_byte_size(memory), WASM__BLOCK_ALIGN);
    }
    memset(memory, 0, sizeof(*memory));
}

WASM_PRIVATE wasm_error_t wasm__append_tables(wasm_module_t* mod, uint32_t count, uint32_t* base_out) {
    uint32_t base = mod->num_tables;
    wasm_table_t* tables;

    if (base_out) *base_out = base;
    if (count == 0) return WASM_OK;
    if (count > UINT32_MAX - base) return WASM_ERR_OOM;

    tables = (wasm_table_t*)wasm__realloc_array(&mod->rt->allocator, mod->tables, (size_t)base + count, sizeof(wasm_table_t));
    if (!tables) return WASM_ERR_OOM;

    mod->tables = tables;
    memset(mod->tables + base, 0, count * sizeof(wasm_table_t));
    mod->num_tables = base + count;
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__append_memories(wasm_module_t* mod, uint32_t count, uint32_t* base_out) {
    uint32_t base = mod->num_memories;
    wasm_memory_t* memories;

    if (base_out) *base_out = base;
    if (count == 0) return WASM_OK;
    if (count > UINT32_MAX - base) return WASM_ERR_OOM;

    memories = (wasm_memory_t*)wasm__realloc_array(&mod->rt->allocator, mod->memories, (size_t)base + count, sizeof(wasm_memory_t));
    if (!memories) return WASM_ERR_OOM;

    mod->memories = memories;
    memset(mod->memories + base, 0, count * sizeof(wasm_memory_t));
    mod->num_memories = base + count;
    return WASM_OK;
}

WASM_PRIVATE wasm_table_t* wasm__table_at(const wasm_module_t* mod, uint32_t table_index) {
    if (!mod || table_index >= mod->num_tables) return NULL;
    return wasm__table_actual(&mod->tables[table_index]);
}

WASM_PRIVATE wasm_memory_t* wasm__memory_at(const wasm_module_t* mod, uint32_t memory_index) {
    if (!mod || memory_index >= mod->num_memories) return NULL;
    return wasm__memory_actual(&mod->memories[memory_index]);
}

WASM_PRIVATE wasm_valtype_t wasm__memory_index_type(const wasm_memory_t* memory) {
    return (memory && memory->is_64) ? WASM_TYPE_I64 : WASM_TYPE_I32;
}

WASM_PRIVATE wasm_valtype_t wasm__table_index_type(const wasm_table_t* table) {
    return (table && table->is_64) ? WASM_TYPE_I64 : WASM_TYPE_I32;
}

WASM_PRIVATE wasm_valtype_t wasm__table_copy_size_type(const wasm_table_t* dst_table,
                                                 const wasm_table_t* src_table) {
    if ((dst_table && dst_table->is_64) && (src_table && src_table->is_64)) return WASM_TYPE_I64;
    return WASM_TYPE_I32;
}

WASM_PRIVATE uint64_t wasm__table_index_value(const wasm_table_t* table, const wasm_value_t* value) {
    if (table && table->is_64) return (uint64_t)value->of.i64;
    return (uint64_t)(uint32_t)value->of.i32;
}

WASM_PRIVATE uint32_t wasm__memory_page_size(const wasm_memory_t* memory) {
    return (memory && memory->page_size) ? memory->page_size : WASM_PAGE_SIZE;
}

/* The largest page count whose byte size fits the address space: 2^32 or 2^64 bytes, less one for byte pages. */
WASM_PRIVATE uint64_t wasm__memory_page_limit(const wasm_memory_t* memory) {
    if (wasm__memory_page_size(memory) == 1u) return (memory && memory->is_64) ? UINT64_MAX : UINT32_MAX;
    return (memory && memory->is_64) ? WASM_MEMORY64_MAX_PAGES : (uint64_t)WASM_MEMORY32_MAX_PAGES;
}

WASM_PRIVATE wasm_error_t wasm__validate_memory_limits(wasm_module_t* mod,
                                                 uint32_t memory_index,
                                                 const wasm_memory_t* memory) {
    if (!mod || !mod->rt || !memory) return WASM_ERR_MALFORMED;

    if (memory->pages > wasm__memory_page_limit(memory) || memory->max_pages > wasm__memory_page_limit(memory)) {
        return wasm__set_validation_error(mod->rt, UINT32_MAX, 0,
                                          "memory size must be at most %llu pages (memory %u)",
                                          (unsigned long long)wasm__memory_page_limit(memory),
                                          (unsigned)memory_index);
    }
    if (memory->pages > memory->max_pages) {
        return wasm__set_validation_error(mod->rt, UINT32_MAX, 0,
                                          "memory %u min %llu exceeds max %llu",
                                          (unsigned)memory_index,
                                          (unsigned long long)memory->pages,
                                          (unsigned long long)memory->max_pages);
    }
    return WASM_OK;
}

WASM_PRIVATE uint64_t wasm__memory_pages(const wasm_memory_t* memory) {
    if (!memory) return 0;
    if (!memory->is_shared) return memory->pages;
    return wasm__atomic_load_size(&memory->shared_size) / wasm__memory_page_size(memory);
}

WASM_PRIVATE uint64_t wasm__memory_byte_size(const wasm_memory_t* memory) {
    if (memory && memory->is_shared) return wasm__atomic_load_size(&memory->shared_size);
    return memory ? memory->pages * (uint64_t)wasm__memory_page_size(memory) : 0;
}

WASM_PRIVATE int wasm__memory_byte_size_fits_host(const wasm_memory_t* memory, size_t* out_size) {
    if (memory->pages > (uint64_t)PTRDIFF_MAX / wasm__memory_page_size(memory)) return 0;
    if (out_size) *out_size = (size_t)wasm__memory_byte_size(memory);
    return 1;
}

WASM_PRIVATE int wasm__memory_effective_addr(const wasm_memory_t* memory,
                                       uint64_t base_addr,
                                       uint64_t offset,
                                       uint64_t* out_addr) {
    if (!memory || !out_addr) return 0;
    if (offset > UINT64_MAX - base_addr) return 0;
    *out_addr = base_addr + offset;
    return 1;
}

WASM_PRIVATE uint64_t wasm__table_grow(const wasm_runtime_t* rt, wasm_table_t* table, uint64_t delta,
                                       wasm_value_t init) {
    uint64_t old_size;
    uint64_t new_size;
    wasm_value_t* elems;
    uint64_t i;

    table = wasm__table_actual(table);
    if (!table) return UINT64_MAX;
    old_size = table->size;
    if (delta == 0) return old_size;
    if ((table->max_size != UINT64_MAX && delta > table->max_size - old_size) || delta > UINT32_MAX - old_size)
        return UINT64_MAX;
    new_size = old_size + delta;
    if ((rt && rt->max_table_elements != 0 && new_size > rt->max_table_elements) ||
        new_size > (uint64_t)(SIZE_MAX / sizeof(wasm_value_t)))
        return UINT64_MAX;
    elems = (wasm_value_t*)wasm__resize_sized(&table->allocator, table->elems, wasm__table_elems_bytes(table),
                                              (size_t)new_size * sizeof(wasm_value_t), WASM__ALIGNOF(wasm_value_t));
    if (!elems) return UINT64_MAX;
    table->elems = elems;
    table->size = (uint32_t)new_size;
    for (i = old_size; i < new_size; i++) table->elems[i] = init;
    return old_size;
}

WASM_PRIVATE uint64_t wasm__runtime_memory_bytes(const wasm_runtime_t* rt) {
    const wasm_module_t* mod;
    uint64_t total = 0;
    uint32_t i;

    if (!rt) return 0;
    for (mod = rt->gc_modules; mod; mod = mod->gc_next) {
        if (mod->is_compiled) continue;
        for (i = 0; i < mod->num_memories; i++) {
            uint64_t bytes;

            if (mod->memories[i].is_import) continue;
            bytes = wasm__memory_byte_size(&mod->memories[i]);
            total = bytes > UINT64_MAX - total ? UINT64_MAX : total + bytes;
        }
    }
    return total;
}

/* The bytes a memory that uses a reservation reserves at least. */
#define WASM__MEMORY_RESERVATION (UINT64_C(1) << 30)

WASM_PRIVATE int wasm__memory_uses_reservation(const wasm_memory_t* memory) {
    return !memory->is_shared && wasm__platform_reserves_memory() &&
           memory->allocator.alloc == wasm_libc_allocator()->alloc;
}

WASM_PRIVATE int wasm__reserved_memory_fit(wasm_memory_t* memory, size_t old_size, size_t new_size) {
    uint64_t page_size = wasm__memory_page_size(memory);
    uint64_t max_bytes = memory->max_pages * page_size;
    uint64_t want;
    uint64_t reserved = 0;
    uint8_t* data;

    if (memory->is_reserved && new_size <= memory->reserved_bytes)
        return wasm__platform_shared_commit(memory->data, new_size);
    if (memory->max_pages != 0 && max_bytes / memory->max_pages != page_size) max_bytes = UINT64_MAX;
    want = memory->is_reserved ? memory->reserved_bytes * 2u : WASM__MEMORY_RESERVATION;
    if (want < new_size) want = new_size;
    if (want > max_bytes) want = max_bytes > new_size ? max_bytes : new_size;
    data = wasm__platform_shared_reserve(new_size, want, &reserved);
    if (!data) return 0;
    if (!wasm__platform_shared_commit(data, new_size)) {
        wasm__platform_shared_release(data, reserved);
        return 0;
    }
    if (old_size != 0) memcpy(data, memory->data, old_size);
    if (memory->is_reserved)
        wasm__platform_shared_release(memory->data, memory->reserved_bytes);
    else if (memory->data)
        wasm__free_sized(&memory->allocator, memory->data, old_size, WASM__BLOCK_ALIGN);
    memory->data = data;
    memory->reserved_bytes = reserved;
    memory->is_reserved = 1;
    return 1;
}

WASM_PRIVATE wasm_error_t wasm__init_memory_storage(wasm_memory_t* memory, uint64_t limit_bytes) {
    size_t byte_size;

    memory = wasm__memory_actual(memory);
    if (!memory) return WASM_ERR_MALFORMED;
    if (memory->data) return WASM_OK;
    if (memory->is_shared) {
        uint64_t max_bytes = memory->max_pages * (uint64_t)wasm__memory_page_size(memory);
        uint64_t min_bytes = memory->pages * (uint64_t)wasm__memory_page_size(memory);
        if (memory->max_pages != 0 && max_bytes / memory->max_pages != wasm__memory_page_size(memory))
            max_bytes = UINT64_MAX;
        if (limit_bytes != 0 && max_bytes > limit_bytes) max_bytes = limit_bytes > min_bytes ? limit_bytes : min_bytes;
        memory->data = wasm__platform_shared_reserve(min_bytes, max_bytes, &memory->reserved_bytes);
        if (!memory->data) return WASM_ERR_OOM;
        if (!wasm__platform_shared_commit(memory->data, min_bytes)) {
            wasm__platform_shared_release(memory->data, memory->reserved_bytes);
            memory->data = NULL;
            return WASM_ERR_OOM;
        }
        memory->shared_size = (size_t)min_bytes;
        return WASM_OK;
    }
    if (memory->pages == 0) return WASM_OK;
    if (!wasm__memory_byte_size_fits_host(memory, &byte_size)) return WASM_ERR_OOM;
    if (wasm__memory_uses_reservation(memory))
        return wasm__reserved_memory_fit(memory, 0, byte_size) ? WASM_OK : WASM_ERR_OOM;

    memory->data = (uint8_t*)wasm__alloc_zeroed_sized(&memory->allocator, byte_size, WASM__BLOCK_ALIGN);
    if (!memory->data) return WASM_ERR_OOM;
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__init_table_storage(wasm_table_t* table) {
    size_t elem_count;
    uint32_t i;

    table = wasm__table_actual(table);
    if (!table) return WASM_ERR_MALFORMED;
    if (table->min_size == 0) return WASM_OK;
    if (!wasm__is_ref_type(table->reftype)) return WASM_ERR_MALFORMED;
    if (table->elems) return WASM_OK;
    if (table->min_size > UINT32_MAX || table->min_size > SIZE_MAX / sizeof(wasm_value_t))
        return WASM_ERR_OOM;

    elem_count = (size_t)table->min_size;
    table->elems = (wasm_value_t*)wasm__alloc_sized(&table->allocator, elem_count * sizeof(wasm_value_t),
                                                   WASM__ALIGNOF(wasm_value_t));
    if (!table->elems) return WASM_ERR_OOM;
    table->size = (uint32_t)elem_count;
    for (i = 0; i < table->size; i++) table->elems[i] = table->default_value;
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__append_data_segments(wasm_module_t* mod, uint32_t count, uint32_t* base_out) {
    uint32_t base = mod->num_data_segments;
    wasm_data_segment_t* segments;

    if (base_out) *base_out = base;
    if (count == 0) return WASM_OK;
    if (count > UINT32_MAX - base) return WASM_ERR_OOM;

    segments = (wasm_data_segment_t*)wasm__realloc_array(&mod->rt->allocator, mod->data_segments, (size_t)base + count, sizeof(wasm_data_segment_t));
    if (!segments) return WASM_ERR_OOM;

    mod->data_segments = segments;
    memset(mod->data_segments + base, 0, count * sizeof(wasm_data_segment_t));
    mod->num_data_segments = base + count;
    return WASM_OK;
}

WASM_PRIVATE void wasm__free_custom_section(const wasm_allocator_t* a, wasm_custom_section_t* section) {
    wasm__free(a, section->name);
    memset(section, 0, sizeof(*section));
}

WASM_PRIVATE wasm_error_t wasm__append_custom_sections(wasm_module_t* mod, uint32_t count, uint32_t* base_out) {
    uint32_t base = mod->num_custom_sections;
    wasm_custom_section_t* sections;

    if (base_out) *base_out = base;
    if (count == 0) return WASM_OK;
    if (count > UINT32_MAX - base) return WASM_ERR_OOM;

    sections = (wasm_custom_section_t*)wasm__realloc_array(&mod->rt->allocator, mod->custom_sections, (size_t)base + count, sizeof(wasm_custom_section_t));
    if (!sections) return WASM_ERR_OOM;

    mod->custom_sections = sections;
    memset(mod->custom_sections + base, 0, count * sizeof(wasm_custom_section_t));
    mod->num_custom_sections = base + count;
    return WASM_OK;
}

WASM_PRIVATE void wasm__free_elem_segment(const wasm_allocator_t* a, wasm_elem_segment_t* segment) {
    wasm__free(a, segment->elems);
    memset(segment, 0, sizeof(*segment));
}

WASM_PRIVATE wasm_error_t wasm__append_elem_segments(wasm_module_t* mod, uint32_t count, uint32_t* base_out) {
    uint32_t base = mod->num_elem_segments;
    wasm_elem_segment_t* segments;

    if (base_out) *base_out = base;
    if (count == 0) return WASM_OK;
    if (count > UINT32_MAX - base) return WASM_ERR_OOM;

    segments = (wasm_elem_segment_t*)wasm__realloc_array(&mod->rt->allocator, mod->elem_segments, (size_t)base + count, sizeof(wasm_elem_segment_t));
    if (!segments) return WASM_ERR_OOM;

    mod->elem_segments = segments;
    memset(mod->elem_segments + base, 0, count * sizeof(wasm_elem_segment_t));
    mod->num_elem_segments = base + count;
    return WASM_OK;
}

WASM_PRIVATE int wasm__range_in_bounds_u64(uint64_t offset, uint64_t size, uint64_t limit) {
    return offset <= limit && size <= (limit - offset);
}

WASM_PRIVATE int wasm__memory_access_in_bounds(uint64_t addr, uint64_t width, uint64_t mem_size) {
    return wasm__range_in_bounds_u64(addr, width, mem_size);
}
