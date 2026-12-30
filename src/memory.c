#include "wasm.h"
#include "memory_internal.h"
#include "reader.h"
#include "module.h"
#include "types/canonical.h"
#include "types/references.h"
#include "runtime.h"
#include "values.h"
#include "internal/alloc.h"
#include "atomics.h"
#include "platform/threads.h"
#include <string.h>
#include <stdio.h>

/* Compiled modules have declared memories but no storage. */
static wasm_memory_t* wasm__instance_memory_at(const wasm_module_t* mod, uint32_t memory_index) {
    return mod && !mod->is_compiled ? wasm__memory_at(mod, memory_index) : NULL;
}

uint32_t wasm_memory_count(const wasm_module_t* mod) {
    return mod ? mod->num_memories : 0;
}

wasm_error_t wasm_memory_read(const wasm_module_t* mod, uint32_t memory_index,
                              uint64_t offset, void* dst, size_t len) {
    wasm_memory_t* memory;
    uint64_t mem_size;

    if (!mod || (len > 0 && !dst)) {
        if (mod && mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "%s", "invalid memory read arguments");
        return WASM_ERR_MALFORMED;
    }

    memory = wasm__instance_memory_at(mod, memory_index);
    if (!memory) {
        if (mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED,
                          "unknown memory %u", (unsigned)memory_index);
        return WASM_ERR_MALFORMED;
    }

    mem_size = wasm__memory_byte_size(memory);
    if (!wasm__range_in_bounds_u64(offset, (uint64_t)len, mem_size)) {
        if (mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_OUT_OF_BOUNDS,
                          "memory %u read out of bounds: offset=%llu len=%zu size=%llu",
                          (unsigned)memory_index, (unsigned long long)offset, len,
                          (unsigned long long)mem_size);
        return WASM_ERR_OUT_OF_BOUNDS;
    }

    if (len > 0) memcpy(dst, memory->data + offset, len);
    return WASM_OK;
}

wasm_error_t wasm_memory_write(wasm_module_t* mod, uint32_t memory_index,
                               uint64_t offset, const void* src, size_t len) {
    wasm_memory_t* memory;
    uint64_t mem_size;

    if (!mod || (len > 0 && !src)) {
        if (mod && mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "%s", "invalid memory write arguments");
        return WASM_ERR_MALFORMED;
    }

    memory = wasm__instance_memory_at(mod, memory_index);
    if (!memory) {
        if (mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED,
                          "unknown memory %u", (unsigned)memory_index);
        return WASM_ERR_MALFORMED;
    }

    mem_size = wasm__memory_byte_size(memory);
    if (!wasm__range_in_bounds_u64(offset, (uint64_t)len, mem_size)) {
        if (mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_OUT_OF_BOUNDS,
                          "memory %u write out of bounds: offset=%llu len=%zu size=%llu",
                          (unsigned)memory_index, (unsigned long long)offset, len,
                          (unsigned long long)mem_size);
        return WASM_ERR_OUT_OF_BOUNDS;
    }

    if (len > 0) memcpy(memory->data + offset, src, len);
    return WASM_OK;
}

wasm_error_t wasm_memory_get_string(const wasm_module_t* mod, uint32_t memory_index,
                                    uint64_t offset, char* dst, size_t max_len) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    uint64_t available_u64;
    size_t max_copy;
    size_t actual_len = 0;
    const uint8_t* src;

    if (!mod || !dst || max_len == 0) {
        if (mod && mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "%s", "invalid string extraction arguments");
        return WASM_ERR_MALFORMED;
    }

    memory = wasm__instance_memory_at(mod, memory_index);
    if (!memory) {
        if (mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED,
                          "unknown memory %u", (unsigned)memory_index);
        return WASM_ERR_MALFORMED;
    }

    mem_size = wasm__memory_byte_size(memory);
    if (offset > mem_size) {
        if (mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_OUT_OF_BOUNDS,
                          "memory %u string offset out of bounds: offset=%llu size=%llu",
                          (unsigned)memory_index, (unsigned long long)offset,
                          (unsigned long long)mem_size);
        return WASM_ERR_OUT_OF_BOUNDS;
    }

    available_u64 = mem_size - offset;
    max_copy = max_len - 1u;
    if ((uint64_t)max_copy > available_u64) max_copy = (size_t)available_u64;

    src = memory->data ? memory->data + offset : NULL;
    if (src) {
        while (actual_len < max_copy && src[actual_len] != 0) actual_len++;
        if (actual_len > 0) memcpy(dst, src, actual_len);
    }

    dst[actual_len] = '\0';
    return WASM_OK;
}

uint8_t* wasm_memory_data(wasm_module_t* mod, uint32_t memory_index) {
    wasm_memory_t* memory = wasm__instance_memory_at(mod, memory_index);
    return memory ? memory->data : NULL;
}

int wasm_memory_is_64(const wasm_module_t* mod, uint32_t memory_index) {
    return mod && memory_index < mod->num_memories && mod->memories[memory_index].is_64;
}

int wasm_memory_max_pages(const wasm_module_t* mod, uint32_t memory_index, uint64_t* out) {
    const wasm_memory_t* memory = wasm__memory_at(mod, memory_index);
    if (!memory || !memory->has_max || !out) return 0;
    *out = memory->max_pages;
    return 1;
}

uint64_t wasm_memory_size(const wasm_module_t* mod, uint32_t memory_index) {
    wasm_memory_t* memory = wasm__memory_at(mod, memory_index);
    return memory ? wasm__memory_byte_size(memory) : 0;
}

/* Shared memories grow in place within their reservation, so threads holding data pointers stay valid. */
static int64_t wasm__shared_memory_grow(wasm_memory_t* memory, uint64_t delta_pages) {
    uint64_t page_size = wasm__memory_page_size(memory);
    uint64_t old;
    uint64_t np;
    int64_t result = -1;

    wasm__platform_shared_grow_lock();
    old = memory->pages;
    np = old + delta_pages;
    if (delta_pages <= UINT64_MAX - old && np <= memory->max_pages && np <= memory->reserved_bytes / page_size &&
        wasm__platform_shared_commit(memory->data, np * page_size)) {
        memory->pages = np;
        wasm__atomic_store_size(&memory->shared_size, (size_t)(np * page_size));
        result = (int64_t)old;
    }
    wasm__platform_shared_grow_unlock();
    return result;
}

static int64_t wasm__grow_memory(const wasm_runtime_t* rt, wasm_memory_t* memory, uint64_t delta_pages) {
    uint64_t old, np, page_size;

    if (!memory) return -1;
    old = wasm__memory_pages(memory);
    page_size = wasm__memory_page_size(memory);
    if (delta_pages > UINT64_MAX - old) return -1;
    np = old + delta_pages;
    if (np > memory->max_pages || np > (uint64_t)PTRDIFF_MAX / page_size) return -1;
    if (rt && rt->max_memory_bytes != 0 && np > rt->max_memory_bytes / page_size) return -1;
    if (rt && rt->max_total_memory_bytes != 0) {
        uint64_t total = wasm__runtime_memory_bytes(rt);
        uint64_t limit = rt->max_total_memory_bytes;

        if (total > limit || delta_pages > (limit - total) / page_size) return -1;
    }
    if (memory->is_shared) return wasm__shared_memory_grow(memory, delta_pages);
    if (delta_pages != 0) {
        size_t old_size = (size_t)(old * page_size);
        size_t new_size = (size_t)(np * page_size);

        if (wasm__memory_uses_reservation(memory)) {
            if (!wasm__reserved_memory_fit(memory, old_size, new_size)) return -1;
        } else {
            uint8_t* data = (uint8_t*)wasm__resize_sized(&memory->allocator, memory->data, old_size, new_size,
                                                         WASM__BLOCK_ALIGN);
            if (!data) return -1;
            memset(data + old_size, 0, new_size - old_size);
            memory->data = data;
        }
        memory->pages = np;
    }
    memory->generation++;
    return (int64_t)old;
}

int64_t wasm_memory_grow(wasm_module_t* mod, uint32_t memory_index, uint64_t delta_pages) {
    return wasm__grow_memory(mod ? mod->rt : NULL, wasm__instance_memory_at(mod, memory_index), delta_pages);
}

int64_t wasm_host_memory_grow(wasm_memory_t* memory, uint64_t delta_pages) {
    return wasm__grow_memory(NULL, memory, delta_pages);
}

wasm_memory_t* wasm_module_memory(wasm_module_t* mod, uint32_t memory_index) {
    return wasm__memory_at(mod, memory_index);
}

uint32_t wasm_table_count(const wasm_module_t* mod) {
    return mod ? mod->num_tables : 0;
}

wasm_table_t* wasm_module_table(wasm_module_t* mod, uint32_t table_idx) {
    return mod && !mod->is_compiled ? wasm__table_at(mod, table_idx) : NULL;
}

int wasm_table_is_64(const wasm_module_t* mod, uint32_t table_idx) {
    return mod && table_idx < mod->num_tables && mod->tables[table_idx].is_64;
}

wasm_valtype_t wasm_table_type(const wasm_module_t* mod, uint32_t table_idx) {
    return mod && table_idx < mod->num_tables ? mod->tables[table_idx].reftype : WASM_TYPE_VOID;
}

const wasm_reftype_t* wasm_table_reftype(const wasm_module_t* mod, uint32_t table_idx) {
    return mod && table_idx < mod->num_tables ? &mod->tables[table_idx].reftype_info : NULL;
}

static wasm_table_t* wasm__api_table(const wasm_module_t* mod, uint32_t table_idx) {
    wasm_table_t* table = (mod && !mod->is_compiled) ? wasm__table_at(mod, table_idx) : NULL;

    if (!table && mod && mod->rt) WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "table %u not found", (unsigned)table_idx);
    return table;
}

uint64_t wasm_table_size(const wasm_module_t* mod, uint32_t table_idx) {
    wasm_table_t* table = (mod && !mod->is_compiled) ? wasm__table_at(mod, table_idx) : NULL;

    return table ? table->size : 0;
}

wasm_error_t wasm_table_get(const wasm_module_t* mod, uint32_t table_idx, uint64_t index, wasm_value_t* out_val) {
    wasm_table_t* table = wasm__api_table(mod, table_idx);

    if (!table || !out_val) return WASM_ERR_MALFORMED;
    if (index >= table->size) {
        WASM__SET_ERR(mod->rt, WASM_ERR_OUT_OF_BOUNDS, "table index %llu out of bounds", (unsigned long long)index);
        return WASM_ERR_OUT_OF_BOUNDS;
    }
    *out_val = wasm__anyref_to_host(mod->rt, table->elems[index]);
    return WASM_OK;
}

wasm_error_t wasm_table_set(wasm_module_t* mod, uint32_t table_idx, uint64_t index, wasm_value_t val) {
    wasm_table_t* table = wasm__api_table(mod, table_idx);

    if (!table) return WASM_ERR_MALFORMED;
    if (index >= table->size) {
        WASM__SET_ERR(mod->rt, WASM_ERR_OUT_OF_BOUNDS, "table index %llu out of bounds", (unsigned long long)index);
        return WASM_ERR_OUT_OF_BOUNDS;
    }
    if (!wasm__runtime_value_matches_type(mod, &val, wasm_table_type(mod, table_idx),
                                          wasm_table_reftype(mod, table_idx))) {
        WASM__SET_ERR(mod->rt, WASM_ERR_TYPE_MISMATCH, "%s", "value does not match the table's element type");
        return WASM_ERR_TYPE_MISMATCH;
    }
    if (wasm__anyref_from_host(mod->rt, &val) != WASM_OK) return WASM_ERR_OOM;
    table->elems[index] = val;
    return WASM_OK;
}

int64_t wasm_table_grow(wasm_module_t* mod, uint32_t table_idx, uint64_t delta, wasm_value_t init) {
    wasm_table_t* table = wasm__api_table(mod, table_idx);
    uint64_t old_size;

    if (!table || !wasm__runtime_value_matches_type(mod, &init, wasm_table_type(mod, table_idx),
                                                    wasm_table_reftype(mod, table_idx)))
        return -1;
    if (wasm__anyref_from_host(mod->rt, &init) != WASM_OK) return -1;
    old_size = wasm__table_grow(mod->rt, table, delta, init);
    return old_size == UINT64_MAX ? -1 : (int64_t)old_size;
}

uint32_t wasm_global_count(const wasm_module_t* mod) {
    return mod ? mod->num_globals : 0;
}

wasm_valtype_t wasm_global_type(const wasm_module_t* mod, uint32_t global_idx) {
    if (!mod || global_idx >= mod->num_globals) return WASM_TYPE_VOID;
    return mod->globals[global_idx].type;
}

const wasm_reftype_t* wasm_global_reftype(const wasm_module_t* mod, uint32_t global_idx) {
    if (!mod || global_idx >= mod->num_globals) return NULL;
    return &mod->globals[global_idx].ref_type;
}

int wasm_global_is_mutable(const wasm_module_t* mod, uint32_t global_idx) {
    if (!mod || global_idx >= mod->num_globals) return 0;
    return mod->globals[global_idx].is_mutable;
}

wasm_value_t* wasm_module_global(wasm_module_t* mod, uint32_t global_idx) {
    wasm_global_t* global;

    if (!mod || mod->is_compiled || global_idx >= mod->num_globals) return NULL;
    global = &mod->globals[global_idx];
    return global->is_import ? global->import_value : &global->value;
}

static wasm_global_t* wasm__api_global(const wasm_module_t* mod, uint32_t global_idx) {
    if (!mod || mod->is_compiled || global_idx >= mod->num_globals) {
        if (mod && mod->rt) WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "global %u not found", (unsigned)global_idx);
        return NULL;
    }
    return &mod->globals[global_idx];
}

wasm_error_t wasm_global_get_index(const wasm_module_t* mod, uint32_t global_idx, wasm_value_t* out_val) {
    wasm_global_t* global = wasm__api_global(mod, global_idx);

    if (!global || !out_val) return WASM_ERR_MALFORMED;
    *out_val = wasm__anyref_to_host(mod->rt, wasm__global_get_value(global));
    return WASM_OK;
}

wasm_error_t wasm_global_set_index(wasm_module_t* mod, uint32_t global_idx, wasm_value_t val) {
    wasm_global_t* global = wasm__api_global(mod, global_idx);

    if (!global) return WASM_ERR_MALFORMED;
    if (!global->is_mutable) {
        WASM__SET_ERR(mod->rt, WASM_ERR_TYPE_MISMATCH, "global %u is immutable", (unsigned)global_idx);
        return WASM_ERR_TYPE_MISMATCH;
    }
    if (!wasm__runtime_value_matches_type(mod, &val, global->type, &global->ref_type)) {
        WASM__SET_ERR(mod->rt, WASM_ERR_TYPE_MISMATCH, "global %u type mismatch", (unsigned)global_idx);
        return WASM_ERR_TYPE_MISMATCH;
    }
    if (wasm__anyref_from_host(mod->rt, &val) != WASM_OK) return WASM_ERR_OOM;
    wasm__global_set_value(global, val);
    return WASM_OK;
}

wasm_error_t wasm_global_get(const wasm_module_t* mod, const char* name, wasm_value_t* out_val) {
    wasm_global_t* global;
    wasm_error_t err;

    if (!mod || !name || !out_val) {
        if (mod && mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "%s", "invalid global get arguments");
        return WASM_ERR_MALFORMED;
    }

    if (mod->is_compiled) {
        WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "%s", "module is compiled but not instantiated");
        return WASM_ERR_MALFORMED;
    }
    err = wasm__resolve_exported_global(mod, name, &global, NULL);
    if (err != WASM_OK) return err;

    *out_val = wasm__anyref_to_host(mod->rt, wasm__global_get_value(global));
    return WASM_OK;
}

wasm_error_t wasm_global_set(wasm_module_t* mod, const char* name, wasm_value_t val) {
    wasm_global_t* global;
    wasm_error_t err;

    if (!mod || !name) {
        if (mod && mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "%s", "invalid global set arguments");
        return WASM_ERR_MALFORMED;
    }

    if (mod->is_compiled) {
        WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "%s", "module is compiled but not instantiated");
        return WASM_ERR_MALFORMED;
    }
    err = wasm__resolve_exported_global(mod, name, &global, NULL);
    if (err != WASM_OK) return err;

    if (!global->is_mutable) {
        if (mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_TYPE_MISMATCH,
                          "global '%s' is immutable", name);
        return WASM_ERR_TYPE_MISMATCH;
    }
    if (!wasm__runtime_value_matches_type(mod, &val, global->type, &global->ref_type)) {
        if (mod->rt)
            WASM__SET_ERR(mod->rt, WASM_ERR_TYPE_MISMATCH,
                          "global '%s' type mismatch", name);
        return WASM_ERR_TYPE_MISMATCH;
    }
    if (wasm__anyref_from_host(mod->rt, &val) != WASM_OK) return WASM_ERR_OOM;
    wasm__global_set_value(global, val);
    return WASM_OK;
}

uint32_t wasm_export_count(const wasm_module_t* mod) {
    return mod ? mod->num_exports : 0;
}

uint32_t wasm_import_count(const wasm_module_t* mod) {
    return mod ? mod->num_imports : 0;
}

const wasm_import_info_t* wasm_import_info(const wasm_module_t* mod, uint32_t index) {
    if (!mod || index >= mod->num_imports) return NULL;
    return &mod->imports[index];
}

const char* wasm_export_name(const wasm_module_t* mod, uint32_t index) {
    if (!mod || index >= mod->num_exports) return NULL;
    return wasm__export_name_cstr(&mod->exports[index]);
}

const uint8_t* wasm_export_name_bytes(const wasm_module_t* mod, uint32_t index, size_t* out_len) {
    if (!mod || index >= mod->num_exports) {
        if (out_len) *out_len = 0u;
        return NULL;
    }
    if (out_len) *out_len = (size_t)mod->exports[index].name_len;
    return (const uint8_t*)mod->exports[index].name;
}

wasm_export_kind_t wasm_export_kind(const wasm_module_t* mod, uint32_t index) {
    if (!mod || index >= mod->num_exports) return (wasm_export_kind_t)0;
    return mod->exports[index].kind;
}

uint32_t wasm_export_index(const wasm_module_t* mod, uint32_t export_index) {
    if (!mod || export_index >= mod->num_exports) return 0;
    return mod->exports[export_index].index;
}

int wasm_find_export(const wasm_module_t* mod, const char* name,
                     wasm_export_kind_t* out_kind, uint32_t* out_index) {
    if (!name) return 0;
    return wasm_find_export_bytes(mod, (const uint8_t*)name, strlen(name), out_kind, out_index);
}

int wasm_find_export_bytes(const wasm_module_t* mod, const uint8_t* name, size_t name_len,
                           wasm_export_kind_t* out_kind, uint32_t* out_index) {
    uint32_t index;

    if (!mod || (!name && name_len != 0u)) return 0;

    for (index = 0; index < mod->num_exports; index++) {
        if (wasm__export_name_matches_bytes(&mod->exports[index], name, name_len)) {
            if (out_kind) *out_kind = mod->exports[index].kind;
            if (out_index) *out_index = mod->exports[index].index;
            return 1;
        }
    }

    return 0;
}

uint32_t wasm_custom_section_count(const wasm_module_t* mod) {
    return mod ? mod->num_custom_sections : 0;
}

const char* wasm_custom_section_name(const wasm_module_t* mod, uint32_t index) {
    if (!mod || index >= mod->num_custom_sections) return NULL;
    return mod->custom_sections[index].name;
}

const uint8_t* wasm_custom_section_name_bytes(const wasm_module_t* mod, uint32_t index, size_t* out_len) {
    if (out_len) *out_len = 0;
    if (!mod || index >= mod->num_custom_sections) return NULL;
    if (out_len) *out_len = mod->custom_sections[index].name_len;
    return (const uint8_t*)mod->custom_sections[index].name;
}

const uint8_t* wasm_custom_section_data(const wasm_module_t* mod, uint32_t index, size_t* out_len) {
    if (out_len) *out_len = 0;
    if (!mod || index >= mod->num_custom_sections) return NULL;
    if (out_len) *out_len = (size_t)mod->custom_sections[index].size;
    return mod->custom_sections[index].data;
}

const uint8_t* wasm_custom_section_find(const wasm_module_t* mod, const char* name, size_t* out_len) {
    uint32_t index;
    size_t len;

    if (out_len) *out_len = 0;
    if (!mod || !name) return NULL;

    len = strlen(name);
    for (index = 0; index < mod->num_custom_sections; index++) {
        const wasm_custom_section_t* section = &mod->custom_sections[index];
        if (wasm__bytes_equal(section->name, section->name_len, name, len)) {
            if (out_len) *out_len = (size_t)section->size;
            return section->data;
        }
    }

    return NULL;
}

uint32_t wasm_type_count(const wasm_module_t* mod) {
    return mod ? mod->num_types : 0;
}

wasm_comptype_kind_t wasm_type_kind(const wasm_module_t* mod, uint32_t type_idx) {
    if (!mod || type_idx >= mod->num_types) return WASM_COMP_INVALID;
    return mod->types[type_idx].kind;
}

const wasm_functype_t* wasm_type_functype(const wasm_module_t* mod, uint32_t type_idx) {
    return wasm__module_const_functype(mod, type_idx);
}

uint32_t wasm_struct_type_field_count(const wasm_module_t* mod, uint32_t type_idx) {
    const wasm_structtype_t* st = wasm__module_const_structtype(mod, type_idx);
    return st ? st->num_fields : 0;
}

const wasm_fieldtype_t* wasm_struct_type_field(const wasm_module_t* mod, uint32_t type_idx,
                                               uint32_t field_idx) {
    const wasm_structtype_t* st = wasm__module_const_structtype(mod, type_idx);

    if (!st || field_idx >= st->num_fields) return NULL;
    return &st->fields[field_idx];
}

const wasm_fieldtype_t* wasm_array_type_field(const wasm_module_t* mod, uint32_t type_idx) {
    const wasm_arraytype_t* at = wasm__module_const_arraytype(mod, type_idx);

    if (!at) return NULL;
    return &at->field;
}

uint32_t wasm_cont_type_func(const wasm_module_t* mod, uint32_t type_idx) {
    if (!mod || type_idx >= mod->num_types || mod->types[type_idx].kind != WASM_COMP_CONT) return UINT32_MAX;
    return mod->types[type_idx].of.cont.func_type;
}

uint32_t wasm_type_descriptor(const wasm_module_t* mod, uint32_t type_idx) {
    if (!mod || type_idx >= mod->num_types) return UINT32_MAX;
    return mod->types[type_idx].descriptor;
}

uint32_t wasm_type_describes(const wasm_module_t* mod, uint32_t type_idx) {
    if (!mod || type_idx >= mod->num_types) return UINT32_MAX;
    return mod->types[type_idx].describes;
}

uint32_t wasm_func_count(const wasm_module_t* mod) {
    return mod ? mod->num_funcs : 0;
}

const wasm_functype_t* wasm_func_functype(const wasm_module_t* mod, uint32_t func_idx) {
    if (!mod || func_idx >= mod->num_funcs) return NULL;
    return wasm__module_const_functype(mod, mod->funcs[func_idx].type_idx);
}

uint32_t wasm_func_param_count(const wasm_module_t* mod, uint32_t func_idx) {
    wasm_functype_t* ft;

    if (!mod || func_idx >= mod->num_funcs) return 0;
    ft = wasm__module_functype(mod, mod->funcs[func_idx].type_idx);
    if (!ft) return 0;
    return ft->num_params;
}

uint32_t wasm_func_result_count(const wasm_module_t* mod, uint32_t func_idx) {
    wasm_functype_t* ft;

    if (!mod || func_idx >= mod->num_funcs) return 0;
    ft = wasm__module_functype(mod, mod->funcs[func_idx].type_idx);
    if (!ft) return 0;
    return ft->num_results;
}

wasm_valtype_t wasm_func_param_type(const wasm_module_t* mod, uint32_t func_idx,
                                    uint32_t param_idx) {
    wasm_functype_t* ft;

    if (!mod || func_idx >= mod->num_funcs) return WASM_TYPE_VOID;
    ft = wasm__module_functype(mod, mod->funcs[func_idx].type_idx);
    if (!ft) return WASM_TYPE_VOID;
    if (param_idx >= ft->num_params) return WASM_TYPE_VOID;
    return ft->params[param_idx];
}

wasm_valtype_t wasm_func_result_type(const wasm_module_t* mod, uint32_t func_idx,
                                     uint32_t result_idx) {
    wasm_functype_t* ft;

    if (!mod || func_idx >= mod->num_funcs) return WASM_TYPE_VOID;
    ft = wasm__module_functype(mod, mod->funcs[func_idx].type_idx);
    if (!ft) return WASM_TYPE_VOID;
    if (result_idx >= ft->num_results) return WASM_TYPE_VOID;
    return ft->results[result_idx];
}

uint32_t wasm_tag_count(const wasm_module_t* mod) {
    return mod ? mod->num_tags : 0;
}

const wasm_functype_t* wasm_tag_functype(const wasm_module_t* mod, uint32_t tag_idx) {
    if (!mod || tag_idx >= mod->num_tags) return NULL;
    return wasm__module_const_functype(mod, mod->tags[tag_idx].type_idx);
}

static wasm_memory_t* wasm__memory_new(const wasm_allocator_t* allocator, uint64_t pages, uint64_t max_pages,
                                       int is_64, int is_shared) {
    wasm_memory_t* memory;

    if (!wasm__allocator_valid(allocator) || pages > max_pages) return NULL;
    memory = (wasm_memory_t*)wasm__alloc_zeroed_sized(allocator, sizeof(*memory), WASM__ALIGNOF(wasm_memory_t));
    if (!memory) return NULL;
    memory->allocator = *allocator;
    memory->is_shared = is_shared;
    memory->pages = pages;
    memory->max_pages = max_pages;
    memory->has_max = 1;
    memory->is_64 = is_64 != 0;
    if (max_pages > wasm__memory_page_limit(memory) || wasm__init_memory_storage(memory, 0) != WASM_OK) {
        wasm__free_sized(allocator, memory, sizeof(*memory), WASM__ALIGNOF(wasm_memory_t));
        return NULL;
    }
    return memory;
}

wasm_memory_t* wasm_memory_new(const wasm_allocator_t* allocator, uint64_t pages, uint64_t max_pages, int is_64) {
    return wasm__memory_new(allocator, pages, max_pages, is_64, 0);
}

wasm_memory_t* wasm_shared_memory_new(const wasm_allocator_t* allocator, uint64_t pages, uint64_t max_pages,
                                      int is_64) {
    return wasm__memory_new(allocator, pages, max_pages, is_64, 1);
}

void wasm_memory_free(wasm_memory_t* memory) {
    wasm_allocator_t allocator;

    if (!memory) return;
    allocator = memory->allocator;
    wasm__free_memory(memory);
    wasm__free_sized(&allocator, memory, sizeof(*memory), WASM__ALIGNOF(wasm_memory_t));
}

uint8_t* wasm_memory_base(wasm_memory_t* memory) {
    return memory ? memory->data : NULL;
}

uint64_t wasm_memory_length(const wasm_memory_t* memory) {
    return wasm__memory_byte_size(memory);
}

uint64_t wasm_memory_generation(const wasm_memory_t* memory) {
    return memory ? memory->generation : 0;
}

wasm_table_t* wasm_table_new(const wasm_allocator_t* allocator, wasm_valtype_t elem_type, uint32_t size,
                             uint32_t max_size) {
    wasm_table_t* table;

    if (!wasm__allocator_valid(allocator) || !wasm__is_ref_type(elem_type) || size > max_size) return NULL;
    table = (wasm_table_t*)wasm__alloc_zeroed_sized(allocator, sizeof(*table), WASM__ALIGNOF(wasm_table_t));
    if (!table) return NULL;
    table->allocator = *allocator;
    table->is_host = 1;
    table->reftype = elem_type;
    table->reftype_info.type = elem_type;
    table->reftype_info.nullable = 1;
    table->default_value = wasm_ref_null(elem_type);
    table->min_size = size;
    table->max_size = max_size;
    if (wasm__init_table_storage(table) != WASM_OK) {
        wasm__free_sized(allocator, table, sizeof(*table), WASM__ALIGNOF(wasm_table_t));
        return NULL;
    }
    return table;
}

void wasm_table_free(wasm_table_t* table) {
    wasm_allocator_t allocator;

    if (!table) return;
    allocator = table->allocator;
    wasm__free_table(table);
    wasm__free_sized(&allocator, table, sizeof(*table), WASM__ALIGNOF(wasm_table_t));
}
