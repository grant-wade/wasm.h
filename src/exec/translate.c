#include "translate.h"
#include "lower.h"
#include "lower_control.h"
#include "lower_exceptions.h"
#include "lower_scalar.h"
#include "ops.h"
#include "run.h"
#include "../internal/alloc.h"
#include "../internal/slot.h"
#include "../memory_internal.h"
#include "../module.h"
#include "../runtime.h"
#include "../types/canonical.h"
#include <string.h>

WASM_PRIVATE uint64_t wasm__reloc_value(const wasm_module_t* mod, uint32_t kind, uint32_t index) {
    const void* p = NULL;

    switch (kind) {
        case WASM__RELOC_FUNC:
            p = &mod->funcs[index];
            break;
        case WASM__RELOC_TABLE:
            p = wasm__table_at(mod, index);
            break;
        case WASM__RELOC_MEMORY:
            p = wasm__memory_at(mod, index);
            break;
        case WASM__RELOC_GLOBAL:
            p = &mod->globals[index];
            break;
        case WASM__RELOC_TYPE:
            p = &mod->types[index];
            break;
        case WASM__RELOC_TYPE_ID:
            return mod->types[index].canonical_id;
        default: {
            const wasm_global_t* global = &mod->globals[index];
            const wasm_value_t* cell = global->is_import ? global->import_value : &global->value;

            if (cell) p = &cell->of;
            break;
        }
    }
    return (uint64_t)(uintptr_t)p;
}

static void wasm__lower_free(wasm__lower_t* t) {
    wasm__free(t->allocator, t->code);
    wasm__free(t->allocator, t->offsets);
    wasm__free(t->allocator, t->relocs);
    wasm__free(t->allocator, t->stack);
    wasm__free(t->allocator, t->blocks);
    wasm__free(t->allocator, t->fixups);
    wasm__free(t->allocator, t->branches);
    wasm__free(t->allocator, t->catches);
    wasm__free(t->allocator, t->local_slots);
    wasm__free(t->allocator, t->local_uses);
    wasm__free(t->allocator, t->local_events);
    wasm__free(t->allocator, t->arms);
    wasm__free(t->allocator, t->init);
    wasm__free(t->allocator, t->init_log);
}

/* Returns a copy of the bytes at src, or NULL if there are none or, with *failed set, if out of memory. */
static void* wasm__copy_items(const wasm_allocator_t* a, const void* src, size_t count, size_t size, int* failed) {
    void* copy;

    if (count == 0) return NULL;
    copy = wasm__malloc_array(a, count, size);
    if (!copy)
        *failed = 1;
    else
        memcpy(copy, src, count * size);
    return copy;
}

/* Sets func's frame layout from t. */
static void wasm__set_layout(const wasm__lower_t* t, wasm_func_t* func, uint32_t param_slots) {
    uint32_t start = t->zero_start;
    uint32_t end = t->zero_end;
    uint32_t i;

    func->operand_base = wasm__lower_position(t, t->num_local_slots);
    func->num_slots = func->operand_base + t->info->max_height;
    if (t->gap != WASM__NO_SLOT) {
        start = param_slots <= t->gap ? param_slots : param_slots + WASM__WIDE_SCRATCH;
        end = func->operand_base;
        for (i = 0; t->local_slots && i < func->num_locals; i++)
            t->local_slots[i] = wasm__lower_position(t, t->local_slots[i]);
    }
    if (start >= end) start = end = 0;
    end += (end - start) & 1u;
    if (func->num_slots < end) func->num_slots = end;
    if (func->num_slots == 0) func->num_slots = 1;
    func->zero_start = start;
    func->zero_end = end;
    func->shifted_params = param_slots > t->gap ? param_slots - t->gap : 0u;
    func->num_held = t->info->num_held;
    func->held_base = wasm__lower_position(t, t->num_local_slots - t->info->num_held);
}

/* Returns func's frame_slots in rt, where max_blocks is the deepest nesting of its blocks. Calls that take its first op
 * for enter64 rely on UINT32_MAX if it is not. */
static uint32_t wasm__checked_slots(const wasm_func_t* func, uint32_t max_blocks, const wasm_runtime_t* rt) {
    wasm__frame_entry_t entry;

    if (max_blocks > rt->max_labels || func->shifted_params > 0) return UINT32_MAX;
    if (wasm__lower_read_entry(func->module, func, &entry) && entry.is_64 && func->ops[0] != wasm__op_word(WASM__OP_enter64))
        return UINT32_MAX;
    return func->num_slots;
}

WASM_PRIVATE wasm_error_t wasm__translate_function(wasm_module_t* mod, uint32_t func_idx, const wasm__body_info_t* info) {
    wasm_func_t* func = &mod->funcs[func_idx];
    const wasm_functype_t* type = wasm__module_functype(mod, func->type_idx);
    const wasm_memory_t* memory = mod->num_memories > 0 ? &mod->memories[0] : NULL;
    uint64_t* code;
    uint32_t* maps;
    uint32_t* map_refs;
    int failed = 0;
    wasm__lower_t t;
    wasm_error_t err;

    if (!type) return WASM_ERR_MALFORMED;
    memset(&t, 0, sizeof(t));
    t.allocator = &mod->rt->allocator;
    t.mod = mod;
    t.func = func;
    t.info = info;
    t.is_metered = mod->rt->meters_fuel;
    t.mem_64 = memory && memory->is_64;
    t.mem_bytes = memory ? memory->pages * (uint64_t)wasm__memory_page_size(memory) : 0u;
    err = wasm__lower_body(&t, type);
    if (err == WASM_OK) wasm__lower_order_catches(&t);
    if (err == WASM_OK) wasm__lower_thread_jumps(&t);
    maps = (uint32_t*)wasm__copy_items(t.allocator, info->maps, (size_t)info->num_maps * 2u, sizeof(uint32_t), &failed);
    map_refs = (uint32_t*)wasm__copy_items(t.allocator, info->map_refs, (size_t)info->num_map_refs * 2u, sizeof(uint32_t),
                                           &failed);
    if (err == WASM_OK && (failed || t.failed)) err = WASM_ERR_OOM;
    if (err != WASM_OK) {
        wasm__free(t.allocator, maps);
        wasm__free(t.allocator, map_refs);
        wasm__lower_free(&t);
        return err;
    }
    code = (uint64_t*)wasm__realloc_array(t.allocator, t.code, t.len, sizeof(*code));
    if (code) t.code = code;
    wasm__free_translation(t.allocator, func);
    func->param_slots = wasm__valtypes_slots(type->params, type->num_params);
    func->result_slots = wasm__valtypes_slots(type->results, type->num_results);
    wasm__set_layout(&t, func, func->param_slots);
    func->ops = t.code;
    func->num_ops = t.len;
    func->op_offsets = t.offsets;
    func->num_op_offsets = t.num_offsets;
    func->relocs = t.relocs;
    func->num_relocs = t.num_relocs;
    func->catches = t.catches;
    func->num_catches = t.num_catches;
    func->local_slots = t.local_slots;
    func->stack_maps = maps;
    func->num_stack_maps = info->num_maps;
    func->stack_map_refs = map_refs;
    func->num_stack_map_refs = info->num_map_refs;
    t.code = NULL;
    t.offsets = NULL;
    t.relocs = NULL;
    t.catches = NULL;
    t.local_slots = NULL;
    wasm__lower_free(&t);
    func->frame_slots = wasm__checked_slots(func, info->max_blocks, mod->rt);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__copy_translation(const wasm_allocator_t* a, wasm_func_t* dst, const wasm_func_t* src) {
    int failed = 0;
    uint64_t* ops;
    uint32_t* offsets;
    wasm__reloc_t* relocs;
    wasm__catch_t* catches;
    uint32_t* local_slots;
    uint32_t* maps;
    uint32_t* map_refs;
    uint32_t i;

    if (!src->ops) return WASM_OK;
    ops = (uint64_t*)wasm__copy_items(a, src->ops, src->num_ops, sizeof(*ops), &failed);
    offsets = (uint32_t*)wasm__copy_items(a, src->op_offsets, (size_t)src->num_op_offsets * 2u, sizeof(uint32_t),
                                          &failed);
    relocs = (wasm__reloc_t*)wasm__copy_items(a, src->relocs, src->num_relocs, sizeof(*relocs), &failed);
    catches = (wasm__catch_t*)wasm__copy_items(a, src->catches, src->num_catches, sizeof(*catches), &failed);
    local_slots = (uint32_t*)wasm__copy_items(a, src->local_slots, src->local_slots ? src->num_locals : 0u,
                                              sizeof(uint32_t), &failed);
    maps = (uint32_t*)wasm__copy_items(a, src->stack_maps, (size_t)src->num_stack_maps * 2u, sizeof(uint32_t), &failed);
    map_refs = (uint32_t*)wasm__copy_items(a, src->stack_map_refs, (size_t)src->num_stack_map_refs * 2u,
                                           sizeof(uint32_t), &failed);
    if (failed) {
        wasm__free(a, ops);
        wasm__free(a, offsets);
        wasm__free(a, relocs);
        wasm__free(a, catches);
        wasm__free(a, local_slots);
        wasm__free(a, maps);
        wasm__free(a, map_refs);
        return WASM_ERR_OOM;
    }
    for (i = 0; i < src->num_relocs; i++)
        ops[relocs[i].word] = wasm__reloc_value(dst->module, relocs[i].kind, relocs[i].index);
    wasm__free_translation(a, dst);
    dst->ops = ops;
    dst->num_ops = src->num_ops;
    dst->op_offsets = offsets;
    dst->num_op_offsets = src->num_op_offsets;
    dst->relocs = relocs;
    dst->num_relocs = src->num_relocs;
    dst->catches = catches;
    dst->num_catches = src->num_catches;
    dst->num_held = src->num_held;
    dst->held_base = src->held_base;
    dst->num_slots = src->num_slots;
    dst->shifted_params = src->shifted_params;
    dst->frame_slots = wasm__checked_slots(dst, src->max_label_depth, dst->module->rt);
    dst->operand_base = src->operand_base;
    dst->zero_start = src->zero_start;
    dst->zero_end = src->zero_end;
    dst->local_slots = local_slots;
    dst->param_slots = src->param_slots;
    dst->result_slots = src->result_slots;
    dst->stack_maps = maps;
    dst->num_stack_maps = src->num_stack_maps;
    dst->stack_map_refs = map_refs;
    dst->num_stack_map_refs = src->num_stack_map_refs;
    return WASM_OK;
}

WASM_PRIVATE void wasm__free_translation(const wasm_allocator_t* a, wasm_func_t* func) {
    wasm__free(a, func->ops);
    wasm__free(a, func->op_offsets);
    wasm__free(a, func->relocs);
    wasm__free(a, func->catches);
    wasm__free(a, func->local_slots);
    wasm__free(a, func->stack_maps);
    wasm__free(a, func->stack_map_refs);
    func->ops = NULL;
    func->op_offsets = NULL;
    func->relocs = NULL;
    func->catches = NULL;
    func->local_slots = NULL;
    func->stack_maps = NULL;
    func->stack_map_refs = NULL;
    func->num_ops = 0;
    func->num_op_offsets = 0;
    func->num_relocs = 0;
    func->num_catches = 0;
    func->num_held = 0;
    func->shifted_params = 0;
    func->num_slots = 0;
    func->frame_slots = UINT32_MAX;
    func->num_stack_maps = 0;
    func->num_stack_map_refs = 0;
}

WASM_PRIVATE uint32_t wasm__translated_offset(const wasm_func_t* func, const uint64_t* pc) {
    uint32_t index;
    uint32_t lo = 0;
    uint32_t hi;

    if (!func || !func->ops || func->num_op_offsets == 0) return 0;
    if (!pc || pc <= func->ops) return func->op_offsets[1];
    index = (uint32_t)(pc - func->ops) - 1u;
    hi = func->num_op_offsets;
    while (hi - lo > 1u) {
        uint32_t mid = lo + (hi - lo) / 2u;

        if (func->op_offsets[mid * 2u] <= index)
            lo = mid;
        else
            hi = mid;
    }
    return func->op_offsets[lo * 2u + 1u];
}

WASM_PRIVATE uint32_t wasm__find_catch(const wasm_func_t* func, const uint64_t* pc, uint32_t from) {
    uint32_t at = pc > func->ops ? (uint32_t)(pc - func->ops) - 1u : 0u;
    uint32_t hi = func->num_catches;
    uint32_t i = from;

    while (i < hi) {
        uint32_t mid = i + (hi - i) / 2u;

        if (func->catches[mid].end <= at)
            i = mid + 1u;
        else
            hi = mid;
    }
    while (i < func->num_catches) {
        const wasm__catch_t* clause = &func->catches[i];

        if (at < clause->start)
            i = clause->next;
        else if (clause->kind == WASM__CATCH_DELEGATE)
            i = clause->target;
        else
            break;
    }
    return i;
}
