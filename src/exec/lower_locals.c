#include "lower_locals.h"
#include "../internal/alloc.h"
#include "../internal/slot.h"
#include <string.h>


/* An open block, or arm of one. */
typedef struct wasm__open_arm_t {
    uint32_t number;
    uint32_t loop; /* index + 1 in loop_ends if it is a loop, else 0 */
} wasm__open_arm_t;

static const uint8_t* wasm__skip_leb(const uint8_t* p) {
    while (*p++ & 0x80u) {
    }
    return p;
}

/* Returns whether what follows a local.get, at p, takes its value as the base of an address. */
static int wasm__is_address_get(const uint8_t* p) {
    if (*p == 0x41 || *p == 0x42) {
        p = wasm__skip_leb(p + 1);
        return (*p >= 0x36 && *p <= 0x3E) || *p == 0x6A || *p == 0x7C;
    }
    if (*p == 0x20) {
        p = wasm__skip_leb(p + 1);
        return *p >= 0x36 && *p <= 0x3E;
    }
    return *p >= 0x28 && *p <= 0x35;
}

static int wasm__lower_add_set(wasm__lower_t* t, wasm__local_use_t* use, uint32_t at) {
    void* sets = t->local_sets;

    if (!wasm__lower_reserve(t, &sets, &t->local_sets_cap, t->num_local_sets + 1u, sizeof(*t->local_sets))) return 0;
    t->local_sets = (wasm__local_set_t*)sets;
    t->local_sets[t->num_local_sets].at = at;
    t->local_sets[t->num_local_sets].next = 0;
    t->num_local_sets++;
    if (use->last_set != 0)
        t->local_sets[use->last_set - 1u].next = t->num_local_sets;
    else
        use->first_set = t->num_local_sets;
    use->last_set = t->num_local_sets;
    return 1;
}

/* Returns index + 1 in loop_ends of the outermost of the count open loops that starts after offset at, or 0. */
static uint32_t wasm__outermost_loop(const uint32_t* loops, const uint32_t* starts, uint32_t count, uint32_t at) {
    uint32_t lo = 0;

    if (count == 0 || starts[count - 1u] < at) return 0;
    while (lo < count) {
        uint32_t mid = lo + (count - lo) / 2u;

        if (starts[mid] > at)
            count = mid;
        else
            lo = mid + 1u;
    }
    return loops[lo];
}

WASM_PRIVATE int wasm__lower_scan_locals(wasm__lower_t* t, uint32_t num_params) {
    const wasm_allocator_t* a = t->allocator;
    uint32_t max_open = t->info->max_blocks + 1u;
    uint32_t num_arms = 0;
    uint32_t depth = 0;
    uint32_t num_open_loops = 0;
    wasm__open_arm_t* open;
    uint32_t* loops;
    uint32_t* starts;
    wasm__reader_t r;
    uint32_t i;

    if (t->gap != WASM__NO_SLOT || wasm__lower_plainly(t) || t->func->num_locals == 0) return 1;
    t->local_uses = (wasm__local_use_t*)wasm__calloc(a, t->num_local_slots, sizeof(*t->local_uses));
    open = (wasm__open_arm_t*)wasm__malloc_array(a, max_open, sizeof(*open) + 2u * sizeof(uint32_t));
    if (!t->local_uses || !open) {
        wasm__free(a, open);
        return 0;
    }
    loops = (uint32_t*)(open + max_open);
    starts = loops + max_open;
    for (i = 0; i < num_params; i++) t->local_uses[t->local_slots ? t->local_slots[i] : i].is_early = 1;
    open[0].number = 0;
    open[0].loop = 0;
    r.ptr = t->func->code;
    r.end = r.ptr + t->func->code_len;
    r.malformed = 0;
    while (r.ptr < r.end && !t->failed) {
        uint32_t at = (uint32_t)(r.ptr - t->func->code);
        uint8_t op = *r.ptr++;

        if (op >= 0x20 && op <= 0x22) {
            uint32_t index = wasm__read_leb128_u32(&r);
            wasm__local_use_t* use = &t->local_uses[t->local_slots ? t->local_slots[index] : index];

            if (op != 0x20) {
                if (use->num_sets++ == 0) {
                    use->arm = open[depth].number;
                    use->depth = depth;
                }
                if (!wasm__lower_add_set(t, use, at)) break;
            }
            if (op != 0x21) {
                use->num_gets++;
                use->last_get = at;
                if (use->num_sets == 0 || use->depth > depth || open[use->depth].number != use->arm)
                    use->is_early = 1;
                else if (!use->is_early)
                    use->loop = wasm__outermost_loop(loops, starts, num_open_loops, t->local_sets[use->first_set - 1u].at);
                if (!wasm__is_address_get(r.ptr)) use->has_value_get = 1;
            }
            continue;
        }
        if (op >= 0x41) {
            wasm__skip_immediates(op, &r);
            continue;
        }
        if (op == 0x02 || op == 0x03 || op == 0x04 || op == 0x06 || op == 0x1F) {
            open[++depth].number = ++num_arms;
            open[depth].loop = 0;
            if (op == 0x03) {
                void* ends = t->loop_ends;

                if (!wasm__lower_reserve(t, &ends, &t->loop_ends_cap, t->num_loops + 1u, sizeof(*t->loop_ends))) break;
                t->loop_ends = (uint32_t*)ends;
                open[depth].loop = ++t->num_loops;
                loops[num_open_loops] = t->num_loops;
                starts[num_open_loops++] = at;
            }
        } else if (op == 0x05 || op == 0x07 || op == 0x19) {
            open[depth].number = ++num_arms;
        } else if (op == 0x0B || op == 0x18) {
            if (open[depth].loop != 0) {
                t->loop_ends[open[depth].loop - 1u] = at;
                num_open_loops--;
            }
            if (depth > 0) depth--;
        }
        wasm__skip_immediates(op, &r);
    }
    wasm__free(a, open);
    return !t->failed;
}

/* Returns whether the local at slot is set after the instruction being translated, up to offset end. */
static int wasm__lower_is_set_until(wasm__lower_t* t, uint32_t slot, uint32_t end) {
    wasm__local_use_t* use = &t->local_uses[slot];

    while (use->first_set != 0 && t->local_sets[use->first_set - 1u].at <= t->at)
        use->first_set = t->local_sets[use->first_set - 1u].next;
    return use->first_set != 0 && t->local_sets[use->first_set - 1u].at <= end;
}

WASM_PRIVATE int wasm__lower_forward(wasm__lower_t* t, uint32_t slot, const wasm__operand_t* v) {
    wasm__local_use_t* use;
    uint32_t end;

    if (!t->local_uses) return 0;
    use = &t->local_uses[slot];
    if (use->num_sets != 1 || use->is_early) return 0;
    use->value.bits = v->kind > WASM__E_CONST ? 0u : v->bits;
    if (v->kind == WASM__E_TEMP || (v->dirty && use->num_gets > 1)) return 0;
    if (v->kind > WASM__E_CONST) {
        int is_moved = use->num_gets == 1 && use->loop == 0;

        if (v->kind != WASM__E_OFFSET || !wasm__lower_fits16((int64_t)v->imm) || use->has_value_get) {
            if (!is_moved) return 0;
        }
        if (v->kind != WASM__E_SCALED && v->slot >= t->num_local_slots) return 0;
        if (v->kind != WASM__E_OFFSET && v->index >= t->num_local_slots) return 0;
    }
    end = use->loop != 0 ? t->loop_ends[use->loop - 1u] : use->last_get;
    if (v->kind != WASM__E_CONST && v->kind != WASM__E_SCALED && wasm__lower_is_set_until(t, v->slot, end)) return 0;
    if (v->kind > WASM__E_OFFSET && wasm__lower_is_set_until(t, v->index, end)) return 0;
    use->value = *v;
    use->is_forwarded = 1;
    return 1;
}
