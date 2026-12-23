#include "lower_locals.h"
#include "../internal/alloc.h"
#include "../internal/slot.h"
#include <string.h>


/* Sets and gets wasm__lower_forward looks at for one local. */
#define WASM__MAX_EVENTS_SEEN 32u
/* Locals that may wait for the same one to be set. */
#define WASM__MAX_COPIES 8u
/* Block depths wasm__arm_t.exits has a bit for. */
#define WASM__EXIT_BITS 63u
#define WASM__ANY_EXIT UINT64_MAX

/* The state of a scan of a body. */
typedef struct wasm__local_scan_t {
    wasm__lower_t* t;
    uint32_t* open;   /* indices of the open arms, the innermost at depth */
    uint32_t* loops;  /* those of loops */
    uint32_t* starts; /* offsets of the loops */
    uint32_t depth;
    uint32_t num_open_loops;
    int has_try; /* a block that catches exceptions was opened */
    int is_dead;
    uint32_t step;    /* instructions of a get, a small constant, and an addition just read */
    uint32_t step_of; /* the slot of the get */
    uint32_t counter; /* slot + 1 of a local stepped just before a comparison being read, or 0 */
} wasm__local_scan_t;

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

/* Appends an event at offset at to the list that *first and *last delimit. */
static int wasm__scan_event(wasm__local_scan_t* s, uint32_t at, uint32_t reach, uint32_t* first, uint32_t* last) {
    wasm__lower_t* t = s->t;
    void* events = t->local_events;

    if (!wasm__lower_reserve(t, &events, &t->local_events_cap, t->num_local_events + 1u, sizeof(*t->local_events)))
        return 0;
    t->local_events = (wasm__local_event_t*)events;
    t->local_events[t->num_local_events].at = at;
    t->local_events[t->num_local_events].next = 0;
    t->local_events[t->num_local_events].arm = s->open[s->depth];
    t->local_events[t->num_local_events].reach = reach;
    t->local_events[t->num_local_events].step_of = s->step == 3u ? s->step_of : WASM__NO_SLOT;
    t->num_local_events++;
    if (*last != 0)
        t->local_events[*last - 1u].next = t->num_local_events;
    else
        *first = t->num_local_events;
    *last = t->num_local_events;
    return 1;
}

/* Returns the index + 1 of the outermost open loop that starts after offset at, or 0. */
static uint32_t wasm__scan_outermost_loop(const wasm__local_scan_t* s, uint32_t at) {
    uint32_t lo = 0;
    uint32_t hi = s->num_open_loops;

    if (hi == 0 || s->starts[hi - 1u] < at) return 0;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;

        if (s->starts[mid] > at)
            hi = mid;
        else
            lo = mid + 1u;
    }
    return s->loops[lo] + 1u;
}

/* Returns the outermost open arm whose rest is known to run after this point only. */
static uint32_t wasm__scan_reach(const wasm__local_scan_t* s) {
    uint32_t depth = s->depth;
    uint32_t steps;

    for (steps = 0; steps < WASM__MAX_EVENTS_SEEN && depth > 0; steps++) {
        const wasm__arm_t* arm = &s->t->arms[s->open[depth]];

        if (!arm->is_block || arm->exits != 0) break;
        depth--;
    }
    return s->open[depth];
}

static void wasm__scan_local(wasm__local_scan_t* s, uint8_t op, uint32_t index, uint32_t at, const uint8_t* next) {
    wasm__lower_t* t = s->t;
    uint32_t slot = t->local_slots ? t->local_slots[index] : index;
    wasm__local_use_t* use = &t->local_uses[slot];
    const wasm__arm_t* arm;

    if (op != 0x20) {
        uint32_t reach = wasm__scan_reach(s);

        s->counter = s->step == 3u && s->step_of == slot ? slot + 1u : 0u;
        if (use->num_sets++ == 0) use->arm = reach;
        if (!wasm__scan_event(s, at, reach, &use->first_set, &use->last_set)) return;
    }
    s->step = op == 0x20;
    s->step_of = slot;
    if (op == 0x21) return;
    use->num_gets++;
    if (!wasm__is_address_get(next)) use->has_value_get = 1;
    if (use->is_early) return;
    arm = &t->arms[use->arm];
    if (use->num_sets == 0 || arm->depth > s->depth || s->open[arm->depth] != use->arm) {
        use->is_early = 1;
        return;
    }
    if (use->num_sets != 1 || !wasm__scan_event(s, at, 0, &use->first_get, &use->last_get)) return;
    use->loop = wasm__scan_outermost_loop(s, t->local_events[use->first_set - 1u].at);
}

static void wasm__scan_open_arm(wasm__local_scan_t* s, uint32_t at, int is_block) {
    wasm__lower_t* t = s->t;
    void* arms = t->arms;

    s->is_dead = 0;
    if (!wasm__lower_reserve(t, &arms, &t->arms_cap, t->num_arms + 1u, sizeof(*t->arms))) return;
    t->arms = (wasm__arm_t*)arms;
    t->arms[t->num_arms].exits = s->has_try || s->depth >= WASM__EXIT_BITS ? WASM__ANY_EXIT : 0u;
    t->arms[t->num_arms].depth = s->depth;
    t->arms[t->num_arms].is_block = is_block;
    t->arms[t->num_arms].start = at;
    t->arms[t->num_arms].end = 0;
    t->arms[t->num_arms].counter = 0;
    s->open[s->depth] = t->num_arms++;
}

static void wasm__scan_close_arm(wasm__local_scan_t* s, uint32_t at) {
    wasm__arm_t* arm = &s->t->arms[s->open[s->depth]];

    arm->end = at;
    if (!s->is_dead && s->depth < WASM__EXIT_BITS) arm->exits |= UINT64_C(1) << s->depth;
    if (s->depth > 0 && s->depth < WASM__EXIT_BITS)
        s->t->arms[s->open[s->depth - 1u]].exits |= arm->exits & ((UINT64_C(1) << s->depth) - 1u);
}

/* Records a branch to label number label. */
static void wasm__scan_branch(wasm__local_scan_t* s, uint32_t label) {
    uint32_t to = s->depth - label;

    s->t->arms[s->open[s->depth]].exits |= to < WASM__EXIT_BITS ? UINT64_C(1) << to : WASM__ANY_EXIT;
}

/* Reads the immediates of op, a control instruction at offset at. */
static void wasm__scan_control(wasm__local_scan_t* s, uint8_t op, uint32_t at, wasm__reader_t* r) {
    wasm__lower_t* t = s->t;
    uint32_t i;

    switch (op) {
        case 0x02:
        case 0x03:
        case 0x04:
        case 0x06:
        case 0x1F:
            if (op == 0x06 || op == 0x1F) s->has_try = 1;
            s->depth++;
            if (op == 0x03) {
                s->loops[s->num_open_loops] = t->num_arms;
                s->starts[s->num_open_loops++] = at;
            }
            wasm__scan_open_arm(s, at, op == 0x02);
            break;
        case 0x05:
        case 0x07:
        case 0x19:
            wasm__scan_close_arm(s, at);
            wasm__scan_open_arm(s, at, 0);
            break;
        case 0x0B:
        case 0x18:
            wasm__scan_close_arm(s, at);
            if (s->num_open_loops > 0 && s->loops[s->num_open_loops - 1u] == s->open[s->depth]) s->num_open_loops--;
            if (s->depth > 0) s->depth--;
            s->is_dead = 0;
            break;
        case 0x0C:
        case 0x0D:
            i = wasm__read_leb128_u32(r);
            wasm__scan_branch(s, i);
            if (op == 0x0D && s->counter != 0) t->arms[s->open[s->depth - i]].counter = s->counter;
            s->is_dead |= op == 0x0C;
            return;
        case 0x0E:
            for (i = wasm__read_leb128_u32(r) + 1u; i > 0; i--) wasm__scan_branch(s, wasm__read_leb128_u32(r));
            s->is_dead = 1;
            return;
        case 0x00:
        case 0x08:
        case 0x09:
        case 0x0A:
        case 0x0F:
        case 0x12:
        case 0x13:
        case 0x15:
            s->is_dead = 1;
            break;
        case 0xD5:
        case 0xD6:
        case 0xE3:
        case 0xE4:
        case 0xE5:
        case 0xFB:
            t->arms[s->open[s->depth]].exits = WASM__ANY_EXIT;
            break;
        default:
            break;
    }
    wasm__skip_immediates(op, r);
}

WASM_PRIVATE int wasm__lower_scan_locals(wasm__lower_t* t, uint32_t num_params) {
    const wasm_allocator_t* a = t->allocator;
    uint32_t max_open = t->info->max_blocks + 1u;
    wasm__local_scan_t s;
    wasm__reader_t r;
    uint32_t i;

    if (t->gap != WASM__NO_SLOT || wasm__lower_plainly(t) || t->func->num_locals == 0) return 1;
    memset(&s, 0, sizeof(s));
    s.t = t;
    t->local_uses = (wasm__local_use_t*)wasm__calloc(a, t->num_local_slots, sizeof(*t->local_uses));
    s.open = (uint32_t*)wasm__malloc_array(a, max_open, 3u * sizeof(uint32_t));
    if (!t->local_uses || !s.open) {
        wasm__free(a, s.open);
        return 0;
    }
    s.loops = s.open + max_open;
    s.starts = s.loops + max_open;
    for (i = 0; i < num_params; i++) t->local_uses[t->local_slots ? t->local_slots[i] : i].is_early = 1;
    wasm__scan_open_arm(&s, 0, 0);
    t->arm_cursor = 1;
    r.ptr = t->func->code;
    r.end = r.ptr + t->func->code_len;
    r.malformed = 0;
    while (r.ptr < r.end && !t->failed) {
        uint32_t at = (uint32_t)(r.ptr - t->func->code);
        uint8_t op = *r.ptr++;

        if (op >= 0x20 && op <= 0x22) {
            uint32_t index = *r.ptr < 0x80u ? *r.ptr++ : wasm__read_leb128_u32(&r);

            wasm__scan_local(&s, op, index, at, r.ptr);
        } else if (op >= 0x45 && op <= 0xC4) {
            s.step = s.step == 2u && (op == 0x6A || op == 0x6B || op == 0x7C || op == 0x7D) ? 3u : 0u;
            if (op > 0x5A) s.counter = 0;
        } else if (op == 0x41 || op == 0x42) {
            const uint8_t* operand = r.ptr;

            r.ptr = wasm__skip_leb(operand);
            s.step = s.step == 1u && r.ptr - operand <= 2 ? 2u : 0u;
            if (r.ptr - operand > 2) s.counter = 0;
        } else if (op >= 0x28 && op <= 0x3E && r.ptr[0] < 0x40u && r.ptr[1] < 0x80u) {
            r.ptr += 2;
            s.step = 0;
            s.counter = 0;
        } else if (op < 0x20 || op >= 0xD5) {
            s.step = 0;
            wasm__scan_control(&s, op, at, &r);
            s.counter = 0;
        } else {
            s.step = 0;
            s.counter = 0;
            wasm__skip_immediates(op, &r);
        }
    }
    wasm__free(a, s.open);
    return !t->failed;
}

/* Returns whether the local use describes is read after offset from, up to end, or may be. */
static int wasm__lower_is_read(const wasm__lower_t* t, const wasm__local_use_t* use, uint32_t from, uint32_t end) {
    uint32_t i = use->first_get;
    uint32_t seen;

    for (seen = 0; i != 0 && t->local_events[i - 1u].at <= from; seen++) {
        if (seen == WASM__MAX_EVENTS_SEEN) return 1;
        i = t->local_events[i - 1u].next;
    }
    return i != 0 && t->local_events[i - 1u].at <= end;
}

/* Returns whether gets of the local at set_slot, which the instruction being translated sets, find in slot what it holds
 * here, up to a step of slot by that local if *until receives one. */
static int wasm__lower_is_kept(wasm__lower_t* t, uint32_t set_slot, uint32_t slot, uint32_t* until) {
    const wasm__local_use_t* use = &t->local_uses[set_slot];
    const wasm__local_event_t* events = t->local_events;
    wasm__local_use_t* source = &t->local_uses[slot];
    uint32_t end = use->loop != 0 ? t->arms[use->loop - 1u].end : events[use->last_get - 1u].at;
    uint32_t depth = t->arms[use->arm].depth;
    uint32_t seen = 0;
    uint32_t i;

    while (source->first_set != 0 && events[source->first_set - 1u].at <= t->at)
        source->first_set = events[source->first_set - 1u].next;
    for (i = source->first_set; i != 0 && events[i - 1u].at <= end; i = events[i - 1u].next) {
        const wasm__local_event_t* set = &events[i - 1u];
        const wasm__arm_t* arm = &t->arms[set->arm];

        if (++seen > WASM__MAX_EVENTS_SEEN || depth + 1u >= WASM__EXIT_BITS) return 0;
        if (set->arm != use->arm && (arm->exits >> (depth + 1u)) == 0 && !wasm__lower_is_read(t, use, set->at, arm->end))
            continue;
        if (set->step_of != set_slot || use->loop != 0 || end > t->arms[set->reach].end ||
            source->num_copies >= WASM__MAX_COPIES)
            return 0;
        *until = i;
        break;
    }
    return 1;
}

WASM_PRIVATE int wasm__lower_is_set_once(const wasm__lower_t* t, uint32_t slot) {
    return t->local_uses && t->local_uses[slot].num_sets == 1 && !t->local_uses[slot].is_early;
}

WASM_PRIVATE int wasm__lower_forward(wasm__lower_t* t, uint32_t slot, const wasm__operand_t* v) {
    wasm__local_use_t* use;
    uint32_t until = 0;

    if (!wasm__lower_is_set_once(t, slot)) return 0;
    use = &t->local_uses[slot];
    use->value.bits = v->kind > WASM__E_CONST ? 0u : v->bits;
    if (v->kind == WASM__E_TEMP && use->num_gets == 1 && t->local_events[use->first_get - 1u].at <= (uint32_t)(t->r.ptr - t->func->code)) {
        use->value = *v;
        use->is_forwarded = 1;
        return 1;
    }
    if (v->kind == WASM__E_TEMP || (v->dirty && use->num_gets > 1)) return 0;
    if (v->kind > WASM__E_CONST) {
        int is_moved = use->num_gets == 1 && use->loop == 0;

        if (v->kind != WASM__E_OFFSET || !wasm__lower_fits16((int64_t)v->imm) || use->has_value_get) {
            if (!is_moved) return 0;
        }
        if (v->kind != WASM__E_SCALED && v->slot >= t->num_local_slots) return 0;
        if (v->kind != WASM__E_OFFSET && v->index >= t->num_local_slots) return 0;
    }
    if (use->num_gets > 0) {
        if (v->kind != WASM__E_CONST && v->kind != WASM__E_SCALED && !wasm__lower_is_kept(t, slot, v->slot, &until))
            return 0;
        if (v->kind > WASM__E_OFFSET && (until != 0 || !wasm__lower_is_kept(t, slot, v->index, &until) || until != 0))
            return 0;
    }
    if (until != 0) {
        wasm__local_use_t* source = &t->local_uses[v->slot];

        use->next_copy = source->copies;
        source->copies = slot + 1u;
        source->num_copies++;
    }
    use->until = until;
    use->value = *v;
    use->is_forwarded = 1;
    return 1;
}

WASM_PRIVATE int wasm__lower_end_copies(wasm__lower_t* t, uint32_t slot, const wasm__operand_t* v) {
    wasm__local_use_t* source = t->local_uses ? &t->local_uses[slot] : NULL;
    uint32_t* link = source ? &source->copies : NULL;
    uint32_t stepped = WASM__NO_SLOT;

    while (link && *link != 0) {
        uint32_t copy = *link - 1u;
        wasm__local_use_t* use = &t->local_uses[copy];

        if (t->local_events[use->until - 1u].at > t->at) {
            link = &use->next_copy;
            continue;
        }
        *link = use->next_copy;
        source->num_copies--;
        use->is_forwarded = 0;
        if (stepped == WASM__NO_SLOT && use->value.kind == WASM__E_LOCAL && v->kind == WASM__E_OFFSET && v->slot == slot)
            stepped = copy;
        else
            wasm__lower_put(t, &use->value, copy);
    }
    if (stepped == WASM__NO_SLOT) return 0;
    wasm__lower_op(t, v->is_64 ? WASM__OP_step64 : WASM__OP_step32, wasm__lower_pack(stepped, slot, (uint32_t)v->imm));
    wasm__lower_def(t, stepped, WASM__ACC_INT);
    wasm__lower_def(t, slot, WASM__ACC_INT);
    t->last.kind = WASM__LAST_NONE;
    return 1;
}

#undef WASM__MAX_COPIES
#undef WASM__MAX_EVENTS_SEEN
#undef WASM__EXIT_BITS
#undef WASM__ANY_EXIT
