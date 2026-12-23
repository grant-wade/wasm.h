#include "lower_exceptions.h"
#include "lower_control.h"
#include "../internal/alloc.h"
#include "../module.h"
#include "../types/canonical.h"

#if WASM_REGISTER_VM

static uint32_t wasm__lower_held_slot(const wasm__lower_t* t, uint32_t depth) {
    return wasm__lower_position(t, t->num_local_slots - t->info->num_held + depth);
}

/* Returns the end of the range of catch depths that the innermost block has open and rethrows may name. */
static uint32_t wasm__lower_held_end(const wasm__lower_t* t) {
    const wasm__block_t* block = &t->blocks[t->num_blocks - 1u];
    uint32_t depth = block->catch_depth + block->in_catch;

    return depth < t->info->num_held ? depth : t->info->num_held;
}

WASM_PRIVATE int wasm__lower_leaves_held(const wasm__lower_t* t, const wasm__block_t* block) {
    return block->catch_depth < wasm__lower_held_end(t);
}

WASM_PRIVATE void wasm__lower_drop_held(wasm__lower_t* t, const wasm__block_t* block) {
    if (!wasm__lower_leaves_held(t, block)) return;
    wasm__lower_op(t, WASM__R_exn_drop, (uint64_t)(wasm__lower_held_end(t) - block->catch_depth) |
                                            ((uint64_t)wasm__lower_held_slot(t, block->catch_depth) << 32));
}

/* Adds a clause for the ops from word start up to end, before both of which t->last.kind must have been set to
 * WASM__LAST_NONE; the clauses of inner blocks come first. A clause with a tag passes on its payload. */
static wasm__catch_t* wasm__lower_add_catch(wasm__lower_t* t, uint32_t start, uint32_t end, uint32_t kind,
                                            uint32_t tag) {
    void* catches = t->catches;
    wasm__catch_t* clause;

    if (!wasm__lower_reserve(t, &catches, &t->catches_cap, t->num_catches + 1u, sizeof(*t->catches))) return NULL;
    t->catches = (wasm__catch_t*)catches;
    clause = &t->catches[t->num_catches++];
    clause->start = start;
    clause->end = end;
    clause->kind = kind;
    clause->tag = tag;
    clause->slot = 0;
    clause->target = 0;
    clause->next = 0;
    return clause;
}

/* Makes the delegates to block go on with the clause added next. */
static void wasm__lower_resolve_delegates(wasm__lower_t* t, wasm__block_t* block) {
    uint32_t i = block->delegates;

    block->delegates = 0;
    while (i != 0) {
        uint32_t* target = &t->catches[i - 1u].target;

        i = *target;
        *target = t->num_catches;
    }
}

/* Adds the clauses of block, the innermost one. */
static void wasm__lower_add_clauses(wasm__lower_t* t, const wasm__block_t* block) {
    wasm__reader_t r = t->r;
    uint32_t count;
    uint32_t i;

    r.ptr = block->clauses;
    count = wasm__read_leb128_u32(&r);
    for (i = 0; i < count && !t->failed; i++) {
        wasm__try_table_clause_t read;
        wasm__block_t* label;
        wasm__catch_t* clause;

        if (wasm__read_try_table_clause(&r, &read) != WASM_OK) {
            t->r.malformed = 1;
            return;
        }
        label = &t->blocks[t->num_blocks - 2u - read.label_depth];
        clause = wasm__lower_add_catch(t, block->start, t->len,
                                       read.kind | (label->catch_depth << WASM__CATCH_HELD_SHIFT), read.tag_index);
        if (!clause) return;
        clause->slot = wasm__lower_position(t, wasm__lower_label_home(t, label));
        if (label->opcode == 0x03) {
            clause->target = label->start;
        } else {
            clause->target = label->landings;
            label->landings = t->num_catches;
        }
    }
}

WASM_PRIVATE void wasm__lower_end_covered(wasm__lower_t* t, wasm__block_t* block) {
    wasm__lower_resolve_delegates(t, block);
    if (block->opcode == 0x06 || block->opcode == 0x1F) t->last.kind = WASM__LAST_NONE;
    if (block->opcode == 0x1F) wasm__lower_add_clauses(t, block);
    if (block->delegate_to != 0) {
        wasm__block_t* target = &t->blocks[block->delegate_to - 1u];
        wasm__catch_t* clause = wasm__lower_add_catch(t, block->start, t->len, WASM__CATCH_DELEGATE, 0);

        if (!clause) return;
        clause->target = target->delegates;
        target->delegates = t->num_catches;
    }
}

/* Sorts catches by end, keeping the order of equal ones, with their positions before that in next. Returns 0 if they
 * were in order. */
static int wasm__lower_sort_catches(wasm__lower_t* t) {
    wasm__catch_t* from = t->catches;
    wasm__catch_t* to;
    uint32_t count = t->num_catches;
    uint32_t width;
    uint32_t i;

    for (i = 1; i < count && from[i - 1u].end <= from[i].end; i++) {
    }
    if (i >= count) return 0;
    to = (wasm__catch_t*)wasm__malloc_array(t->allocator, t->catches_cap, sizeof(*to));
    if (!to) {
        t->failed = 1;
        return 0;
    }
    for (i = 0; i < count; i++) from[i].next = i;
    for (width = 1; width < count; width *= 2u) {
        wasm__catch_t* sorted = to;

        for (i = 0; i < count; i += width * 2u) {
            uint32_t mid = count - i < width ? count : i + width;
            uint32_t end = count - i < width * 2u ? count : i + width * 2u;
            uint32_t x = i;
            uint32_t y = mid;
            uint32_t k;

            for (k = i; k < end; k++) to[k] = y >= end || (x < mid && from[x].end <= from[y].end) ? from[x++] : from[y++];
        }
        to = from;
        from = sorted;
    }
    wasm__free(t->allocator, to);
    t->catches = from;
    return 1;
}

WASM_PRIVATE void wasm__lower_order_catches(wasm__lower_t* t) {
    uint32_t count = t->num_catches;
    uint32_t* before = NULL; /* position of each clause before sorting, if that moved any */
    uint32_t i;

    if (count > 1u && wasm__lower_sort_catches(t)) {
        before = (uint32_t*)wasm__malloc_array(t->allocator, count, sizeof(*before));
        if (!before) t->failed = 1;
    }
    if (t->failed) return;
    for (i = count; i-- > 0;) {
        wasm__catch_t* clause = &t->catches[i];
        uint32_t next = i + 1u;

        if (before) before[i] = clause->next;
        while (next < count && (t->catches[next].start > clause->start || t->catches[next].end < clause->end))
            next = t->catches[next].next;
        clause->next = next;
        if (before && clause->kind == WASM__CATCH_DELEGATE) {
            while (next < count && before[next] < clause->target) next = t->catches[next].next;
            clause->target = next;
        }
    }
    wasm__free(t->allocator, before);
}

WASM_PRIVATE void wasm__lower_land(wasm__lower_t* t, wasm__block_t* block) {
    uint32_t i = block->landings;

    if (i == 0) return;
    block->landings = 0;
    while (i != 0) {
        uint32_t* target = &t->catches[i - 1u].target;

        i = *target;
        *target = t->len;
    }
    wasm__lower_forget(t);
    wasm__lower_end_charge(t);
}

/* Translates try or try_table. */
static void wasm__lower_try(wasm__lower_t* t, uint8_t op) {
    const uint8_t* clauses;
    wasm__blocktype_t type;

    if (wasm__read_blocktype(t->mod, &t->r, &type) != WASM_OK) {
        t->r.malformed = 1;
        return;
    }
    wasm__lower_settle_all(t);
    wasm__lower_settle_top(t, type.param_arity);
    t->last.kind = WASM__LAST_NONE;
    wasm__lower_open(t, op, &type);
    clauses = t->r.ptr;
    if (op == 0x1F) {
        uint32_t count = wasm__read_leb128_u32(&t->r);

        t->blocks[t->num_blocks - 1u].clauses = clauses;
        for (; count > 0 && !t->r.malformed; count--) {
            wasm__try_table_clause_t clause;

            if (wasm__read_try_table_clause(&t->r, &clause) != WASM_OK) t->r.malformed = 1;
        }
    }
}

/* Translates catch, or catch_all if type is NULL. */
static void wasm__lower_catch(wasm__lower_t* t, uint32_t tag, const wasm_functype_t* type) {
    wasm__block_t* block = &t->blocks[t->num_blocks - 1u];
    wasm__catch_t* clause;

    if (!t->is_dead) {
        wasm__lower_settle_top(t, block->num_results);
        wasm__lower_drop_held(t, block);
        wasm__lower_goto(t, block);
    }
    if (!block->in_catch) {
        wasm__lower_resolve_delegates(t, block);
        block->body_end = t->len;
        block->in_catch = 1;
    }
    t->is_dead = 0;
    wasm__lower_forget(t);
    wasm__lower_end_charge(t);
    wasm__lower_restart(t, block);
    clause = wasm__lower_add_catch(t, block->start, block->body_end,
                                   (type ? WASM__CATCH_TAG : WASM__CATCH_ALL) |
                                       (block->catch_depth << WASM__CATCH_HELD_SHIFT),
                                   tag);
    if (!clause) return;
    clause->slot = wasm__lower_position(t, wasm__lower_next_home(t));
    clause->target = t->len;
    block->clause = t->num_catches;
    if (type) wasm__lower_push_types(t, type->params, type->num_params);
    t->settled = t->sp;
}

WASM_PRIVATE void wasm__lower_exceptions(wasm__lower_t* t, uint8_t op) {
    uint32_t index = op == 0x07 || op == 0x08 || op == 0x09 || op == 0x18 ? wasm__read_leb128_u32(&t->r) : 0u;
    const wasm_functype_t* type =
        op == 0x07 || op == 0x08 ? wasm__module_functype(t->mod, t->mod->tags[index].type_idx) : NULL;

    switch (op) {
        case 0x07:
        case 0x19:
            wasm__lower_catch(t, index, type);
            return;
        case 0x08:
            wasm__lower_c_op(t, WASM__R_throw, type->num_params, index);
            wasm__lower_word(t, wasm__valtypes_slots(type->params, type->num_params));
            break;
        case 0x09: {
            const wasm__block_t* block = &t->blocks[t->num_blocks - 1u - index];

            if (!t->failed) t->catches[block->clause - 1u].kind |= WASM__CATCH_HOLDS;
            wasm__lower_c_op(t, WASM__R_rethrow, 0, wasm__lower_held_slot(t, block->catch_depth));
            break;
        }
        case 0x0A:
            wasm__lower_c_op(t, WASM__R_throw_ref, 1, 0);
            break;
        case 0x18:
            t->blocks[t->num_blocks - 1u].delegate_to = t->num_blocks - 1u - index;
            wasm__lower_end_block(t);
            return;
        default:
            wasm__lower_try(t, op);
            return;
    }
    wasm__lower_forget(t);
    t->is_dead = 1;
}
#endif /* WASM_REGISTER_VM */
