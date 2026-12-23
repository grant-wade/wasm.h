#include "cont.h"
#include "calls.h"
#include "exceptions.h"
#include "ops_cont.h"
#include "run.h"
#include "state.h"
#include "translate.h"
#include "../atomics.h"
#include "../gc.h"
#include "../internal/alloc.h"
#include "../internal/gc_types.h"
#include "../link.h"
#include "../module.h"
#include "../platform/threads.h"
#include "../runtime.h"
#include <string.h>

/* Fewest released continuation stacks the runtime keeps for reuse. */
#define WASM__CONT_STACK_POOL_MIN 16u

/* Bytes of continuation stacks in use below which starting a continuation never collects first. */
#define WASM__CONT_GC_MIN_BYTES ((size_t)4u * 1024u * 1024u)

/* Entries retired since the last collection below which the table never asks for a collection. */
#define WASM__CONT_RETIRED_MIN 1024u

#define WASM__CONT_UNIQUE_TAGS (WASM__CONT_TAG_MAX - 1u)

/* Bit i is set while a runtime holds tag i + 1. */
static uint32_t wasm__cont_tag_bits[(WASM__CONT_UNIQUE_TAGS + 31u) / 32u];

/* Bit i is set while a runtime holds slice i of tag WASM__CONT_TAG_MAX. */
static uint32_t wasm__cont_slice_bits[(WASM__CONT_SLICES + 31u) / 32u];

static void wasm__cont_stack_clear(wasm_runtime_t* rt, wasm__exec_stack_t* s) {
#if WASM_REGISTER_VM
    wasm__exn_drop_frames(rt, s, 0);
#else
    while (s->call_frame_sp > 0) {
        wasm__call_frame_t* cf = &s->call_frames[--s->call_frame_sp];

        wasm__clear_call_frame(rt, cf);
        wasm__arena_reset(rt, s, cf->arena_saved);
    }
#endif
    s->sp = 0;
    s->parked = 0;
    s->parent = NULL;
    s->handlers = NULL;
    s->start_module = NULL;
    s->start_func = 0;
}

static void wasm__cont_stack_free(wasm_runtime_t* rt, wasm__exec_stack_t* s) {
    wasm__cont_stack_clear(rt, s);
    wasm__exec_stack_destroy(rt, s);
    wasm__free(&rt->allocator, s);
}

static wasm__exec_stack_t* wasm__cont_stack_new(wasm_runtime_t* rt) {
    wasm__exec_stack_t* s = rt->cont_stack_pool;

    if (rt->max_cont_stacks != 0 && rt->num_cont_stacks >= rt->max_cont_stacks) {
        WASM__SET_ERR(rt, WASM_ERR_OOM, "continuation stack limit %u reached", (unsigned)rt->max_cont_stacks);
        return NULL;
    }
    if (s) {
        rt->cont_stack_pool = s->next;
        rt->num_pooled_cont_stacks--;
    } else {
        s = (wasm__exec_stack_t*)wasm__calloc(&rt->allocator, 1u, sizeof(*s));
        if (!s || wasm__exec_stack_init(rt, s, rt->cont_initial_stack_values, rt->cont_stack_values,
                                        rt->cont_initial_call_depth, rt->cont_call_depth,
                                        rt->cont_frame_arena_size) != WASM_OK) {
            wasm__free(&rt->allocator, s);
            WASM__SET_ERR(rt, WASM_ERR_OOM, "%s", "out of memory for a continuation stack");
            return NULL;
        }
    }
    s->frame_floor = 1u;
    s->prev = NULL;
    s->next = rt->cont_stacks;
    if (rt->cont_stacks) rt->cont_stacks->prev = s;
    rt->cont_stacks = s;
    rt->num_cont_stacks++;
    rt->cont_stack_bytes += wasm__exec_stack_bytes(s);
    return s;
}

WASM_PRIVATE void wasm__cont_stack_release(wasm_runtime_t* rt, wasm__exec_stack_t* s) {
    if (s->prev)
        s->prev->next = s->next;
    else
        rt->cont_stacks = s->next;
    if (s->next) s->next->prev = s->prev;
    rt->num_cont_stacks--;
    rt->cont_stack_bytes -= wasm__exec_stack_bytes(s);
    if (rt->num_pooled_cont_stacks >= WASM__CONT_STACK_POOL_MIN && rt->num_pooled_cont_stacks >= rt->num_cont_stacks) {
        wasm__cont_stack_free(rt, s);
        return;
    }
    wasm__cont_stack_clear(rt, s);
    wasm__exec_stack_trim(rt, s, rt->cont_initial_stack_values, rt->cont_initial_call_depth);
    s->prev = NULL;
    s->next = rt->cont_stack_pool;
    rt->cont_stack_pool = s;
    rt->num_pooled_cont_stacks++;
}

static void wasm__cont_trim_pool(wasm_runtime_t* rt) {
    while (rt->num_pooled_cont_stacks > WASM__CONT_STACK_POOL_MIN && rt->num_pooled_cont_stacks > rt->num_cont_stacks) {
        wasm__exec_stack_t* s = rt->cont_stack_pool;

        rt->cont_stack_pool = s->next;
        rt->num_pooled_cont_stacks--;
        wasm__cont_stack_free(rt, s);
    }
}

/* Sets the lowest clear bit below count and returns its index, or returns UINT32_MAX if there is none. */
static uint32_t wasm__cont_claim_bit(uint32_t* bits, uint32_t count) {
    uint32_t w;

    for (w = 0; w * 32u < count; w++) {
        uint8_t* word = (uint8_t*)&bits[w];
        uint32_t width = count - w * 32u < 32u ? count - w * 32u : 32u;
        uint32_t seen = (uint32_t)wasm__atomic_load(word, 4u);

        for (;;) {
            uint32_t b = 0;
            uint32_t prev;

            while (b < width && ((seen >> b) & 1u) != 0) b++;
            if (b == width) break;
            prev = (uint32_t)wasm__atomic_compare_exchange(word, 4u, seen, seen | ((uint32_t)1u << b));
            if (prev == seen) return w * 32u + b;
            seen = prev;
        }
    }
    return UINT32_MAX;
}

static void wasm__cont_clear_bit(uint32_t* bits, uint32_t i) {
    uint8_t* word = (uint8_t*)&bits[i / 32u];
    uint32_t seen = (uint32_t)wasm__atomic_load(word, 4u);

    for (;;) {
        uint32_t prev = (uint32_t)wasm__atomic_compare_exchange(word, 4u, seen, seen & ~((uint32_t)1u << (i % 32u)));

        if (prev == seen) return;
        seen = prev;
    }
}

static int wasm__cont_take_tag(wasm__cont_table_t* table) {
    uint32_t i;

    wasm__platform_cont_tags_lock();
    i = wasm__cont_claim_bit(wasm__cont_tag_bits, WASM__CONT_UNIQUE_TAGS);
    if (i != UINT32_MAX) {
        table->tag = (uintptr_t)i + 1u;
        table->base = 0;
        table->limit = WASM__CONT_MAX_ENTRIES;
    } else {
        i = wasm__cont_claim_bit(wasm__cont_slice_bits, WASM__CONT_SLICES);
        if (i != UINT32_MAX) {
            table->tag = WASM__CONT_TAG_MAX;
            table->base = i << WASM__CONT_SLICE_BITS;
            table->limit = WASM__CONT_SLICE_ENTRIES;
        }
    }
    wasm__platform_cont_tags_unlock();
    return table->tag != 0;
}

static void wasm__cont_give_back_tag(const wasm__cont_table_t* table) {
    if (!table->tag) return;
    wasm__platform_cont_tags_lock();
    if (table->tag == WASM__CONT_TAG_MAX)
        wasm__cont_clear_bit(wasm__cont_slice_bits, table->base >> WASM__CONT_SLICE_BITS);
    else
        wasm__cont_clear_bit(wasm__cont_tag_bits, (uint32_t)table->tag - 1u);
    wasm__platform_cont_tags_unlock();
}

WASM_PRIVATE int wasm__cont_claim_tag(wasm_runtime_t* rt) {
    return rt->conts.tag != 0 || wasm__cont_take_tag(&rt->conts);
}

WASM_PRIVATE uintptr_t wasm__cont_ref(const wasm_runtime_t* rt, const wasm__cont_object_t* k) {
    return (rt->conts.tag << WASM__CONT_TAG_SHIFT) | ((uintptr_t)k->gen << WASM__CONT_GEN_SHIFT) |
           ((uintptr_t)k->index << 1) | (uintptr_t)1u;
}

/* Returns the entry ref names, with ref's generation in *out_gen, or NULL if ref is no continuation reference
 * of rt. */
static wasm__cont_object_t* wasm__cont_decode(const wasm_runtime_t* rt, uintptr_t ref, uint32_t* out_gen) {
    uint32_t index = ((uint32_t)(ref >> 1) & (WASM__CONT_MAX_ENTRIES - 1u)) - rt->conts.base;

    if ((ref & 1u) == 0 || (ref >> WASM__CONT_TAG_SHIFT) != rt->conts.tag || index >= rt->conts.count) return NULL;
    *out_gen = (uint32_t)(ref >> WASM__CONT_GEN_SHIFT) & WASM__CONT_GEN_MAX;
    return wasm__cont_at(&rt->conts, index);
}

/* Returns a new entry, or NULL with rt's error set. */
static wasm__cont_object_t* wasm__cont_grow(wasm_runtime_t* rt) {
    wasm__cont_table_t* table = &rt->conts;
    wasm__cont_object_t* k;

    if (table->tag == 0 && !wasm__cont_take_tag(table)) {
        WASM__SET_ERR(rt, WASM_ERR_OOM, "%s", "out of continuation tags: too many runtimes hold continuations");
        return NULL;
    }
    if (table->count >= table->limit) {
        WASM__SET_ERR(rt, WASM_ERR_OOM, "continuation limit %u reached", (unsigned)table->limit);
        return NULL;
    }
    if (table->count == table->num_blocks * WASM__CONT_BLOCK_ENTRIES) {
        if (table->num_blocks == table->cap_blocks) {
            uint32_t cap = table->cap_blocks ? table->cap_blocks * 2u : 4u;
            wasm__cont_object_t** blocks =
                (wasm__cont_object_t**)wasm__realloc_array(&rt->allocator, table->blocks, cap, sizeof(*blocks));

            if (!blocks) goto oom;
            table->blocks = blocks;
            table->cap_blocks = cap;
        }
        table->blocks[table->num_blocks] = (wasm__cont_object_t*)wasm__malloc_array(
            &rt->allocator, WASM__CONT_BLOCK_ENTRIES, sizeof(wasm__cont_object_t));
        if (!table->blocks[table->num_blocks]) goto oom;
        table->num_blocks++;
    }
    k = wasm__cont_at(table, table->count);
    memset(k, 0, sizeof(*k));
    k->index = table->base + table->count++;
    k->stale_low = UINT32_MAX;
    k->marking_low = UINT32_MAX;
    return k;

oom:
    WASM__SET_ERR(rt, WASM_ERR_OOM, "%s", "out of memory for a continuation");
    return NULL;
}

static wasm__cont_object_t* wasm__cont_new(wasm_runtime_t* rt, wasm__exec_stack_t* top, wasm__exec_stack_t* bottom,
                                           wasm_module_t* mod, uint32_t type_index) {
    wasm__cont_table_t* table = &rt->conts;
    wasm__cont_object_t* k;

    if (table->free_head) {
        k = wasm__cont_at(table, table->free_head - 1u);
        table->free_head = k->next_free;
    } else {
        k = wasm__cont_grow(rt);
        if (!k) return NULL;
    }
    k->in_use = 1;
    table->live++;
    k->top = top;
    k->bottom = bottom;
    if (mod && type_index < mod->num_types) {
        k->module = mod;
        k->type_index = type_index;
    }
    return k;
}

/* k must no longer own stacks or arguments. */
static void wasm__cont_free_entry(wasm_runtime_t* rt, wasm__cont_object_t* k) {
    wasm__cont_table_t* table = &rt->conts;

    k->top = NULL;
    k->bottom = NULL;
    k->start_module = NULL;
    k->start_func = 0;
    k->args = NULL;
    k->num_args = 0;
    k->module = NULL;
    k->type_index = 0;
    k->in_use = 0;
    k->stale = 0;
    table->live--;
    if (++k->gen > WASM__CONT_GEN_MAX) {
        table->retired++;
        return;
    }
    k->next_free = table->free_head;
    table->free_head = k->index - table->base + 1u;
}

static void wasm__cont_free_stacks(wasm_runtime_t* rt, wasm__cont_object_t* k) {
    wasm__exec_stack_t* s = k->top;

    while (s) {
        wasm__exec_stack_t* next = s == k->bottom ? NULL : s->parent;

        wasm__cont_stack_release(rt, s);
        s = next;
    }
    wasm__free(&rt->allocator, k->args);
    k->top = NULL;
    k->bottom = NULL;
    k->start_module = NULL;
    k->args = NULL;
    k->num_args = 0;
}

WASM_PRIVATE wasm__cont_object_t* wasm__cont_check(wasm_runtime_t* rt, uintptr_t ref, wasm_error_t* out_err) {
    wasm__cont_object_t* k;
    uint32_t gen = 0;

    *out_err = WASM_ERR_TRAP;
    if (!ref) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null continuation reference");
        return NULL;
    }
    k = wasm__cont_decode(rt, ref, &gen);
    if (!k || gen > k->gen || (gen == k->gen && !k->in_use)) {
        *out_err = WASM_ERR_MALFORMED;
        WASM__SET_ERR(rt, WASM_ERR_MALFORMED, "%s", "invalid continuation reference");
        return NULL;
    }
    if (gen != k->gen) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "continuation already consumed");
        return NULL;
    }
    if (k->stale) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "continuation runs code of a freed module");
        return NULL;
    }
    *out_err = WASM_OK;
    return k;
}

WASM_PRIVATE const wasm__cont_object_t* wasm__cont_live(const wasm_runtime_t* rt, uintptr_t ref) {
    uint32_t gen = 0;
    const wasm__cont_object_t* k = wasm__cont_decode(rt, ref, &gen);

    return k && k->in_use && gen == k->gen ? k : NULL;
}

WASM_PRIVATE int wasm__cont_consumed(const wasm_runtime_t* rt, uintptr_t ref) {
    uint32_t gen = 0;
    const wasm__cont_object_t* k = wasm__cont_decode(rt, ref, &gen);

    return k && gen < k->gen && (gen >= k->swept_gen || (gen >= k->stale_low && gen <= k->stale_high));
}

#ifndef NDEBUG
WASM_PRIVATE int wasm__cont_issued(const wasm_runtime_t* rt, uintptr_t ref) {
    uint32_t gen = 0;
    const wasm__cont_object_t* k = wasm__cont_decode(rt, ref, &gen);

    return k && (gen < k->gen || (gen == k->gen && k->in_use));
}
#endif

WASM_PRIVATE wasm__cont_object_t* wasm__cont_mark(wasm_runtime_t* rt, uintptr_t ref) {
    uint32_t gen = 0;
    wasm__cont_object_t* k = wasm__cont_decode(rt, ref, &gen);

    if (!k) return NULL;
    if (gen < k->gen) {
        if (gen < k->marking_low) k->marking_low = gen;
        if (gen > k->marking_high) k->marking_high = gen;
        return NULL;
    }
    if (gen != k->gen || !k->in_use || k->marked) return NULL;
    k->marked = 1;
    return k;
}

WASM_PRIVATE void wasm__cont_clear_marks(wasm_runtime_t* rt) {
    uint32_t i;

    for (i = 0; i < rt->conts.count; i++) {
        wasm__cont_object_t* k = wasm__cont_at(&rt->conts, i);

        k->marked = 0;
        k->marking_low = UINT32_MAX;
        k->marking_high = 0;
    }
}

WASM_PRIVATE void wasm__cont_sweep(wasm_runtime_t* rt) {
    wasm__cont_table_t* table = &rt->conts;
    uint32_t i;

    for (i = 0; i < table->count; i++) {
        wasm__cont_object_t* k = wasm__cont_at(table, i);

        if (k->in_use && !k->marked) wasm__cont_drop_stacks(rt, k);
        if (k->gen > WASM__CONT_GEN_MAX && k->marking_high < k->marking_low) {
            k->gen = 0;
            table->retired--;
            k->next_free = table->free_head;
            table->free_head = i + 1u;
        }
        k->stale_low = k->marking_low;
        k->stale_high = k->marking_high;
        k->swept_gen = k->gen;
    }
    table->retired_swept = table->retired;
    wasm__cont_trim_pool(rt);
}

WASM_PRIVATE int wasm__cont_collection_due(const wasm_runtime_t* rt, int creating) {
    const wasm__cont_table_t* table = &rt->conts;
    uint32_t retired = table->retired - table->retired_swept;

    if (creating && table->limit != 0 && !table->free_head && table->count == table->limit) return 1;
    return retired >= WASM__CONT_RETIRED_MIN && (size_t)retired >= rt->gc_heap_size / sizeof(wasm__cont_object_t);
}

WASM_PRIVATE wasm_error_t wasm__cont_new_func(wasm_runtime_t* rt, wasm_module_t* mod, uint32_t type_index,
                                              wasm_module_t* func_mod, uint32_t func_idx,
                                              wasm__cont_object_t** out) {
    (void)wasm__linked_func_resolve(&func_mod, &func_idx);
    wasm__gc_collect_handles_before_cont(rt);
    *out = wasm__cont_new(rt, NULL, NULL, mod, type_index);
    if (!*out) return WASM_ERR_OOM;
    (*out)->start_module = func_mod;
    (*out)->start_func = func_idx;
    return WASM_OK;
}

WASM_PRIVATE const wasm_functype_t* wasm__cont_start_type(const wasm__cont_object_t* k) {
    if (!k->start_module) return NULL;
    return wasm__module_functype(k->start_module, k->start_module->funcs[k->start_func].type_idx);
}

static void wasm__cont_collect_if_needed(wasm_runtime_t* rt) {
    size_t threshold = rt->cont_gc_threshold ? rt->cont_gc_threshold : WASM__CONT_GC_MIN_BYTES;

    if (rt->cont_stack_bytes < threshold && (rt->max_cont_stacks == 0 || rt->num_cont_stacks < rt->max_cont_stacks))
        return;
    (void)wasm__gc_collect(rt, 0);
    if (rt->cont_stack_bytes <= WASM__CONT_GC_MIN_BYTES / 2u)
        rt->cont_gc_threshold = WASM__CONT_GC_MIN_BYTES;
    else
        rt->cont_gc_threshold = rt->cont_stack_bytes > SIZE_MAX / 2u ? SIZE_MAX : rt->cont_stack_bytes * 2u;
}

WASM_PRIVATE wasm_error_t wasm__cont_start(wasm_runtime_t* rt, wasm__cont_object_t* k) {
    wasm__exec_stack_t* s;
    wasm_error_t err;

    wasm__cont_collect_if_needed(rt);
    s = wasm__cont_stack_new(rt);
    if (!s) return WASM_ERR_OOM;
    err = wasm__exec_stack_reserve(rt, s, k->num_args);
    if (err != WASM_OK) {
        wasm__cont_stack_release(rt, s);
        if (err == WASM_ERR_STACK_OVERFLOW)
            WASM__SET_ERR(rt, WASM_ERR_STACK_OVERFLOW, "continuation operand stack limit %u exceeded",
                          (unsigned)rt->cont_stack_values);
        return err;
    }
    if (k->num_args > 0) memcpy(s->stack, k->args, k->num_args * sizeof(*s->stack));
    s->sp = k->num_args;
    s->start_module = k->start_module;
    s->start_func = k->start_func;
    wasm__free(&rt->allocator, k->args);
    k->args = NULL;
    k->num_args = 0;
    k->start_module = NULL;
    k->top = s;
    k->bottom = s;
    return WASM_OK;
}

/* Returns WASM_ERR_STACK_OVERFLOW or WASM_ERR_OOM, with rt's error set, if s cannot hold the slots. */
static wasm_error_t wasm__cont_push(wasm_runtime_t* rt, wasm__exec_stack_t* s, const wasm__slot_t* args,
                                    uint32_t slots) {
    wasm_error_t err = wasm__exec_stack_reserve(rt, s, slots);

    if (err != WASM_OK) {
        if (err == WASM_ERR_STACK_OVERFLOW)
            WASM__SET_ERR(rt, WASM_ERR_STACK_OVERFLOW, "continuation operand stack limit %u exceeded",
                          (unsigned)s->max_stack);
        return err;
    }
    if (slots > 0) memcpy(&s->stack[s->sp], args, slots * sizeof(*args));
    s->sp += slots;
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__cont_bind(wasm_runtime_t* rt, wasm__cont_object_t* k, wasm_module_t* mod,
                                          uint32_t type_index, const wasm__slot_t* args, uint32_t slots,
                                          wasm__cont_object_t** out) {
    wasm__exec_stack_t* top = k->top;
    wasm__slot_t* bound = k->args;

    if (top) {
        wasm_error_t err = wasm__cont_push(rt, top, args, slots);

        if (err != WASM_OK) return err;
    } else if (slots > 0) {
        bound = (wasm__slot_t*)wasm__realloc_array(&rt->allocator, k->args, k->num_args + slots, sizeof(*bound));
        if (!bound) {
            WASM__SET_ERR(rt, WASM_ERR_OOM, "%s", "out of memory for continuation arguments");
            return WASM_ERR_OOM;
        }
        k->args = bound;
        memcpy(&bound[k->num_args], args, slots * sizeof(*args));
    }
    *out = wasm__cont_new(rt, top, k->bottom, mod, type_index);
    if (!*out) {
        if (top) top->sp -= slots;
        return WASM_ERR_OOM;
    }
    if (!top) {
        (*out)->start_module = k->start_module;
        (*out)->start_func = k->start_func;
        (*out)->args = bound;
        (*out)->num_args = k->num_args + slots;
    }
    wasm__cont_free_entry(rt, k);
    return WASM_OK;
}

#if WASM_REGISTER_VM
/* Starts or continues k, which has stacks, on top of rt->exec with the slots of args; resume_op holds its handlers.
 * Returns WASM__ERR_CALL_FRAME or WASM__ERR_RESUME_FRAME, or an error with k and rt->exec as they were. */
static wasm_error_t wasm__cont_enter(wasm_runtime_t* rt, wasm__cont_object_t* k, const wasm__slot_t* args,
                                     uint32_t slots, const uint64_t* resume_op) {
    wasm__exec_stack_t* top = k->top;
    wasm__exec_stack_t* parent = rt->exec;
    wasm_error_t err = wasm__cont_push(rt, top, args, slots);
    int is_new = top->call_frame_sp == 0;

    if (err != WASM_OK) return err;
    if (is_new) {
        uint32_t bound = top->sp - slots;

        rt->exec = top;
        top->sp = 0;
        err = wasm__run_push_frame(rt, &top->start_module->funcs[top->start_func], 0, rt->ret_cont);
        if (err != WASM_OK) {
            rt->exec = parent;
            top->sp = bound;
            return err;
        }
        top->start_module = NULL;
    }
    top->parked = 0;
    k->bottom->parent = parent;
    k->bottom->handlers = resume_op;
    wasm__cont_free_entry(rt, k);
    rt->exec = top;
    return is_new ? WASM__ERR_CALL_FRAME : WASM__ERR_RESUME_FRAME;
}

static int wasm__cont_calls_host(const wasm__cont_object_t* k) {
    return !k->top && k->start_module->funcs[k->start_func].is_import;
}

/* Puts k's bound arguments and the slots of args at s->sp, for the host function k calls, and consumes k. args may be
 * the slots from s->sp up. */
static wasm_error_t wasm__cont_place_args(wasm_runtime_t* rt, wasm__exec_stack_t* s, wasm__cont_object_t* k,
                                          const wasm__slot_t* args, uint32_t slots) {
    uint32_t bound = k->num_args;
    int in_place = args == &s->stack[s->sp];
    wasm__slot_t* dst;
    wasm_error_t err = WASM_ERR_STACK_OVERFLOW;

    if (bound <= s->max_stack - s->sp && slots <= s->max_stack - s->sp - bound)
        err = wasm__exec_stack_reserve(rt, s, bound + slots);
    if (err != WASM_OK) {
        if (err == WASM_ERR_STACK_OVERFLOW)
            WASM__SET_ERR(rt, WASM_ERR_STACK_OVERFLOW, "operand stack limit %u exceeded", (unsigned)s->max_stack);
        return err;
    }
    dst = &s->stack[s->sp];
    if (slots > 0) memmove(dst + bound, in_place ? dst : args, slots * sizeof(*dst));
    if (bound > 0) memcpy(dst, k->args, bound * sizeof(*dst));
    wasm__cont_drop_stacks(rt, k);
    return WASM_OK;
}

/* Calls import on the arguments at rt->exec->sp for the resume that the top frame of rt->exec, whose pc is past it, is
 * at. */
static wasm_error_t wasm__cont_run_host(wasm_runtime_t* rt, const wasm_func_t* import) {
    wasm_error_t err = wasm__run_host_func(rt, import);

    if (err == WASM_OK) return WASM__ERR_RESUME_FRAME;
    if (err == WASM__ERR_EXCEPTION) return wasm__exn_unwind(rt);
    if (err == WASM_YIELD) rt->resume_pc = rt->exec->call_frames[rt->exec->call_frame_sp - 1u].pc;
    return err;
}

/* Returns the outermost stack that a suspension, or switch if is_switch is nonzero, of the tag captures, with the
 * handler of its resume in *out_handler, or NULL with rt's error set if no resume above rt->loop_stack handles it. */
static wasm__exec_stack_t* wasm__cont_find_handler(wasm_runtime_t* rt, uint64_t tag_identity, uint32_t is_switch,
                                                   const uint64_t** out_handler) {
    wasm__exec_stack_t* s;

    for (s = rt->exec; s != rt->loop_stack && s->parent; s = s->parent) {
        const wasm__exec_stack_t* parent = s->parent;
        const wasm_module_t* mod = parent->call_frames[parent->call_frame_sp - 1u].func->module;
        const uint64_t* handler = s->handlers + WASM__RESUME_WORDS;
        const uint64_t* end = handler + (size_t)(uint32_t)s->handlers[2] * WASM__RESUME_HANDLER_WORDS;

        for (; handler < end; handler += WASM__RESUME_HANDLER_WORDS) {
            uint32_t tag = (uint32_t)handler[0];

            if ((uint32_t)(handler[0] >> 32) != is_switch || mod->tags[tag].identity != tag_identity) continue;
            *out_handler = handler;
            return s;
        }
    }
    if (s->parent)
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "unhandled tag: a suspension cannot leave a host function call");
    else
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "unhandled tag");
    return NULL;
}

/* Detaches the stacks from inner through outer, which are a continuation, from their resumer. */
static void wasm__cont_detach(wasm__exec_stack_t* inner, wasm__exec_stack_t* outer) {
    inner->parked = 1;
    outer->parent = NULL;
    outer->handlers = NULL;
}

WASM_PRIVATE wasm_error_t wasm__cont_run_new(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_module_t* mod = rt->exec->call_frames[rt->exec->call_frame_sp - 1u].func->module;
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    uint32_t ref_id = wasm__slot_funcref(s);
    wasm__cont_object_t* k;
    wasm_error_t err;

    if (s->u64 == 0) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null function reference");
        return WASM_ERR_TRAP;
    }
    if (ref_id >= rt->num_func_refs || !rt->func_refs[ref_id].module) return WASM_ERR_MALFORMED;
    err = wasm__cont_new_func(rt, mod, (uint32_t)(pc[1] >> 32), rt->func_refs[ref_id].module,
                              rt->func_refs[ref_id].func_idx, &k);
    if (err == WASM_OK) wasm__slot_set_ref(s, wasm__cont_ref(rt, k));
    return err;
}

WASM_PRIVATE wasm_error_t wasm__cont_run_bind(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_module_t* mod = rt->exec->call_frames[rt->exec->call_frame_sp - 1u].func->module;
    wasm__slot_t* args = &fp[(uint32_t)pc[1]];
    uint32_t slots = (uint32_t)(pc[1] >> 32);
    wasm__cont_object_t* bound;
    wasm__cont_object_t* k;
    wasm_error_t err;

    wasm__gc_collect_handles_before_cont(rt);
    k = wasm__cont_check(rt, wasm__slot_ref(&args[slots]), &err);
    if (!k) return err;
    err = wasm__cont_bind(rt, k, mod, (uint32_t)pc[2], args, slots, &bound);
    if (err == WASM_OK) wasm__slot_set_ref(args, wasm__cont_ref(rt, bound));
    return err;
}

WASM_PRIVATE wasm_error_t wasm__cont_run_suspend(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm__exec_stack_t* inner = rt->exec;
    wasm__call_frame_t* cf = &inner->call_frames[inner->call_frame_sp - 1u];
    uint32_t base = (uint32_t)pc[1];
    uint32_t slots = (uint32_t)pc[2];
    const uint64_t* handler = NULL;
    wasm__exec_stack_t* parent;
    wasm__exec_stack_t* outer;
    wasm__call_frame_t* resumer;
    const wasm_func_t* func;
    wasm__cont_object_t* k;
    wasm__slot_t* dst;
    int64_t distance;
    uint32_t held;
    uint32_t i;

    wasm__gc_collect_handles_before_cont(rt);
    outer = wasm__cont_find_handler(rt, cf->func->module->tags[pc[1] >> 32].identity, 0, &handler);
    if (!outer) return WASM_ERR_TRAP;
    parent = outer->parent;
    resumer = &parent->call_frames[parent->call_frame_sp - 1u];
    func = resumer->func;
    k = wasm__cont_new(rt, inner, outer, func->module, (uint32_t)handler[1]);
    if (!k) return WASM_ERR_OOM;
    held = (uint32_t)(handler[1] >> 32);
    distance = (int64_t)handler[2] >> 32;
    if (held < func->num_held)
        wasm__exn_drop_held(rt, &parent->stack[resumer->base + func->held_base + held], func->num_held - held);
    dst = &parent->stack[resumer->base + (uint32_t)handler[2]];
    for (i = 0; i < slots; i++) dst[i] = fp[base + i];
    wasm__slot_set_ref(&dst[slots], wasm__cont_ref(rt, k));
    cf->pc = pc + 3;
    inner->sp = cf->base + base;
    resumer->pc = outer->handlers + distance;
    wasm__cont_detach(inner, outer);
    rt->exec = parent;
    if (distance <= 0 && wasm__runtime_take_interrupt(rt)) {
        rt->resume_pc = resumer->pc++;
        return WASM_ERR_INTERRUPTED;
    }
    return WASM__ERR_RESUME_FRAME;
}

WASM_PRIVATE wasm_error_t wasm__cont_run_switch(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm__exec_stack_t* inner = rt->exec;
    wasm__call_frame_t* cf = &inner->call_frames[inner->call_frame_sp - 1u];
    wasm_module_t* mod = cf->func->module;
    wasm__slot_t* args = &fp[(uint32_t)pc[1]];
    uint32_t slots = (uint32_t)(pc[1] >> 32);
    const uint64_t* handler = NULL;
    const wasm_func_t* import = NULL;
    wasm__cont_object_t* captured;
    wasm__exec_stack_t* parent;
    wasm__exec_stack_t* outer;
    wasm__cont_object_t* k;
    wasm__slot_t target;
    wasm_error_t err;

    wasm__gc_collect_handles_before_cont(rt);
    k = wasm__cont_check(rt, wasm__slot_ref(&args[slots]), &err);
    if (!k) return err;
    outer = wasm__cont_find_handler(rt, mod->tags[pc[2] >> 32].identity, 1u, &handler);
    if (!outer) return WASM_ERR_TRAP;
    if (wasm__cont_calls_host(k)) {
        import = &k->start_module->funcs[k->start_func];
    } else if (!k->top) {
        err = wasm__cont_start(rt, k);
        if (err != WASM_OK) return err;
    }
    captured = wasm__cont_new(rt, inner, outer, mod, (uint32_t)pc[2]);
    if (!captured) return WASM_ERR_OOM;
    parent = outer->parent;
    target = args[slots];
    wasm__slot_set_ref(&args[slots], wasm__cont_ref(rt, captured));
    rt->exec = parent;
    err = import ? wasm__cont_place_args(rt, parent, k, args, slots + 1u)
                 : wasm__cont_enter(rt, k, args, slots + 1u, outer->handlers);
    if (err != WASM_OK && err != WASM__ERR_CALL_FRAME && err != WASM__ERR_RESUME_FRAME) {
        rt->exec = inner;
        args[slots] = target;
        wasm__cont_free_entry(rt, captured);
        return err;
    }
    cf->pc = pc + 3;
    inner->sp = cf->base + (uint32_t)pc[1];
    wasm__cont_detach(inner, outer);
    return import ? wasm__cont_run_host(rt, import) : err;
}

WASM_PRIVATE wasm_error_t wasm__cont_run_resume(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm__exec_stack_t* exec = rt->exec;
    wasm__call_frame_t* cf = &exec->call_frames[exec->call_frame_sp - 1u];
    wasm__slot_t* args = &fp[(uint32_t)pc[1]];
    uint32_t slots = (uint32_t)(pc[1] >> 32);
    const wasm_func_t* import = NULL;
    uint32_t sp = exec->sp;
    wasm__cont_object_t* k;
    wasm_error_t err;

    k = wasm__cont_check(rt, wasm__slot_ref(&args[slots]), &err);
    if (!k) return err;
    if (wasm__cont_calls_host(k)) {
        import = &k->start_module->funcs[k->start_func];
    } else if (!k->top) {
        err = wasm__cont_start(rt, k);
        if (err != WASM_OK) return err;
    }
    exec->sp = cf->base + (uint32_t)pc[1];
    cf->pc = pc + WASM__RESUME_WORDS + (size_t)(uint32_t)pc[2] * WASM__RESUME_HANDLER_WORDS;
    err = import ? wasm__cont_place_args(rt, exec, k, args, slots) : wasm__cont_enter(rt, k, args, slots, pc);
    if (err == WASM_OK) return wasm__cont_run_host(rt, import);
    if (err != WASM__ERR_CALL_FRAME && err != WASM__ERR_RESUME_FRAME) {
        exec->sp = sp;
        cf->pc = pc + 1;
    }
    return err;
}

/* Raises rt's pending exception where k waits or, if it has not run, at the op at pc that resumes it. */
static wasm_error_t wasm__cont_enter_throwing(wasm_runtime_t* rt, wasm__cont_object_t* k, const uint64_t* pc) {
    wasm__exec_stack_t* exec = rt->exec;
    wasm__call_frame_t* cf = &exec->call_frames[exec->call_frame_sp - 1u];

    exec->sp = cf->base + (uint32_t)pc[1];
    cf->pc = pc + WASM__RESUME_WORDS + (size_t)(uint32_t)pc[2] * WASM__RESUME_HANDLER_WORDS;
    if (!k->top || k->top->call_frame_sp == 0)
        wasm__cont_drop_stacks(rt, k);
    else
        (void)wasm__cont_enter(rt, k, NULL, 0, pc);
    return wasm__exn_unwind(rt);
}

WASM_PRIVATE wasm_error_t wasm__cont_run_resume_throw(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    wasm_module_t* mod = rt->exec->call_frames[rt->exec->call_frame_sp - 1u].func->module;
    wasm__slot_t* ref = &fp[(uint32_t)pc[1]] + (uint32_t)(pc[1] >> 32);
    uint32_t slots = 0;
    wasm__cont_object_t* k;
    wasm_error_t err;

    wasm__gc_collect_handles_if_needed(rt);
    k = wasm__cont_check(rt, wasm__slot_ref(ref), &err);
    if (!k) return err;
    err = wasm__exn_throw_slots(rt, mod, (uint32_t)(pc[2] >> 32), ref, &slots);
    return err == WASM_OK ? wasm__cont_enter_throwing(rt, k, pc) : err;
}

WASM_PRIVATE wasm_error_t wasm__cont_run_resume_throw_ref(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm__slot_t* operands = &fp[(uint32_t)pc[1]];
    wasm__cont_object_t* k;
    wasm_error_t err;

    wasm__gc_collect_handles_if_needed(rt);
    if (!wasm__exn_live(rt, wasm__slot_ref(&operands[0]))) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null exception reference");
        return WASM_ERR_TRAP;
    }
    k = wasm__cont_check(rt, wasm__slot_ref(&operands[1]), &err);
    if (!k) return err;
    (void)wasm__exn_throw_ref(rt, wasm__slot_ref(&operands[0]));
    return wasm__cont_enter_throwing(rt, k, pc);
}

WASM_PRIVATE void wasm__cont_finish(wasm_runtime_t* rt, uint32_t slots) {
    wasm__exec_stack_t* s = rt->exec;
    wasm__exec_stack_t* parent = s->parent;
    wasm__slot_t* dst = &parent->stack[parent->sp];
    uint32_t i;

    for (i = 0; i < slots; i++) dst[i] = s->stack[i];
    s->call_frame_sp = 0;
    wasm__cont_stack_release(rt, s);
    rt->exec = parent;
}
#else
WASM_PRIVATE wasm_error_t wasm__cont_resume(wasm_runtime_t* rt, wasm__cont_object_t* k, const wasm__slot_t* args,
                                            uint32_t slots, const uint32_t* handlers) {
    wasm__exec_stack_t* top = k->top;
    wasm__exec_stack_t* parent = rt->exec;
    wasm_error_t err = wasm__cont_push(rt, top, args, slots);

    if (err != WASM_OK) return err;
    if (top->call_frame_sp == 0) {
        uint32_t bound = top->sp - slots;

        rt->exec = top;
        top->sp = 0;
        err = wasm__push_call_frame(top->start_module, top->start_func, 1, NULL);
        if (err != WASM_OK) {
            rt->exec = parent;
            top->sp = bound;
            return err;
        }
        top->start_module = NULL;
    }
    top->parked = 0;
    k->bottom->parent = parent;
    k->bottom->handlers = handlers;
    wasm__cont_free_entry(rt, k);
    rt->exec = top;
    return WASM_OK;
}

WASM_PRIVATE wasm__exec_stack_t* wasm__cont_find_handler(wasm_runtime_t* rt, const wasm__exec_stack_t* barrier,
                                                         uint64_t tag_identity, uint32_t kind,
                                                         const uint32_t** out_handler) {
    wasm__exec_stack_t* s;

    for (s = rt->exec; s != barrier && s->parent; s = s->parent) {
        const wasm__exec_stack_t* parent = s->parent;
        const wasm_module_t* mod = parent->call_frames[parent->call_frame_sp - 1u].module;
        const uint32_t* entry = s->handlers + 1;
        uint32_t i;

        for (i = 0; i < s->handlers[0]; i++, entry += WASM__HANDLER_WORDS) {
            if (entry[0] == kind && entry[1] < mod->num_tags && mod->tags[entry[1]].identity == tag_identity) {
                *out_handler = entry;
                return s;
            }
        }
    }
    if (s->parent)
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "unhandled tag: a suspension cannot leave a host function call");
    else
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "unhandled tag");
    return NULL;
}

WASM_PRIVATE wasm_error_t wasm__cont_suspend(wasm_runtime_t* rt, wasm__exec_stack_t* outer, const uint32_t* handler,
                                             uint32_t payload_slots) {
    wasm__exec_stack_t* inner = rt->exec;
    wasm__exec_stack_t* parent = outer->parent;
    const wasm__call_frame_t* resumer = &parent->call_frames[parent->call_frame_sp - 1u];
    const uint32_t* desc = handler + 3;
    uint32_t dst = resumer->sp_base + desc[2];
    wasm__cont_object_t* k;

    if (desc[1] != payload_slots + 1u || dst > parent->cap_stack || desc[1] > parent->cap_stack - dst)
        return WASM_ERR_MALFORMED;
    k = wasm__cont_new(rt, inner, outer, resumer->module, handler[2]);
    if (!k) return WASM_ERR_OOM;
    inner->sp -= payload_slots;
    if (payload_slots > 0)
        memcpy(&parent->stack[dst], &inner->stack[inner->sp], payload_slots * sizeof(wasm__slot_t));
    wasm__slot_set_ref(&parent->stack[dst + payload_slots], wasm__cont_ref(rt, k));
    parent->sp = dst + desc[1];
    inner->parked = 1;
    outer->parent = NULL;
    outer->handlers = NULL;
    rt->exec = parent;
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__cont_switch(wasm_runtime_t* rt, wasm__cont_object_t* k, wasm__exec_stack_t* outer,
                                            wasm_module_t* mod, uint32_t type_index, uint32_t slots,
                                            wasm_module_t** out_mod, uint32_t* out_func_idx, uint32_t* out_slots) {
    wasm__exec_stack_t* inner = rt->exec;
    wasm__exec_stack_t* parent = outer->parent;
    wasm__exec_stack_t* start = k->top;
    wasm__slot_t* args = &inner->stack[inner->sp - slots - 1u];
    wasm__slot_t target = args[slots];
    wasm__cont_object_t* captured = wasm__cont_new(rt, inner, outer, mod, type_index);
    wasm_error_t err = WASM__ERR_CALL_FRAME;

    if (!captured) return WASM_ERR_OOM;
    wasm__slot_set_ref(&args[slots], wasm__cont_ref(rt, captured));
    if (!start) {
        uint32_t bound = k->num_args;

        if (bound > parent->max_stack - parent->sp || slots + 1u > parent->max_stack - parent->sp - bound) {
            WASM__SET_ERR(rt, WASM_ERR_STACK_OVERFLOW, "operand stack limit %u exceeded",
                          (unsigned)parent->max_stack);
            err = WASM_ERR_STACK_OVERFLOW;
        } else {
            err = wasm__exec_stack_reserve(rt, parent, bound + slots + 1u);
        }
        if (err == WASM_OK) {
            if (bound > 0) memcpy(&parent->stack[parent->sp], k->args, bound * sizeof(*args));
            memcpy(&parent->stack[parent->sp + bound], args, (slots + 1u) * sizeof(*args));
            parent->sp += bound + slots + 1u;
            *out_mod = k->start_module;
            *out_func_idx = k->start_func;
            *out_slots = bound + slots + 1u;
            wasm__cont_drop_stacks(rt, k);
            rt->exec = parent;
            err = WASM__ERR_CALL_FRAME;
        }
    } else {
        rt->exec = parent;
        err = wasm__cont_resume(rt, k, args, slots + 1u, outer->handlers);
    }
    if (err != WASM_OK && err != WASM__ERR_CALL_FRAME) {
        rt->exec = inner;
        args[slots] = target;
        wasm__cont_free_entry(rt, captured);
        return err;
    }
    inner->sp -= slots + 1u;
    inner->parked = 1;
    outer->parent = NULL;
    outer->handlers = NULL;
    return err;
}

#endif

WASM_PRIVATE void wasm__cont_unwind(wasm_runtime_t* rt, wasm__exec_stack_t* base) {
    while (rt->exec != base && rt->exec->parent) {
        wasm__exec_stack_t* parent = rt->exec->parent;

        wasm__cont_stack_release(rt, rt->exec);
        rt->exec = parent;
    }
}

WASM_PRIVATE void wasm__cont_drop_stacks(wasm_runtime_t* rt, wasm__cont_object_t* k) {
    wasm__cont_free_stacks(rt, k);
    wasm__cont_free_entry(rt, k);
}

static int wasm__cont_stack_uses(const wasm__exec_stack_t* s, const wasm_module_t* mod) {
    uint32_t i;

    if (s->start_module == mod) return 1;
    for (i = 0; i < s->call_frame_sp; i++) {
        if (wasm__frame_module(&s->call_frames[i]) == mod) return 1;
    }
    return 0;
}

WASM_PRIVATE void wasm__cont_invalidate_using(wasm_runtime_t* rt, const wasm_module_t* mod) {
    uint32_t i;

    for (i = 0; i < rt->conts.count; i++) {
        wasm__cont_object_t* k = wasm__cont_at(&rt->conts, i);
        const wasm__exec_stack_t* s;

        if (!k->in_use) continue;
        if (k->start_module == mod) {
            wasm__cont_free_stacks(rt, k);
            k->stale = 1;
            continue;
        }
        for (s = k->top; s; s = s == k->bottom ? NULL : s->parent) {
            if (!wasm__cont_stack_uses(s, mod)) continue;
            wasm__cont_free_stacks(rt, k);
            k->stale = 1;
            break;
        }
    }
}

WASM_PRIVATE void wasm__cont_free_all(wasm_runtime_t* rt) {
    wasm__cont_table_t* table = &rt->conts;
    uint32_t i;

    for (i = 0; i < table->count; i++) {
        wasm__cont_object_t* k = wasm__cont_at(table, i);

        if (k->in_use) wasm__free(&rt->allocator, k->args);
    }
    for (i = 0; i < table->num_blocks; i++) wasm__free(&rt->allocator, table->blocks[i]);
    wasm__free(&rt->allocator, table->blocks);
    wasm__cont_give_back_tag(table);
    memset(table, 0, sizeof(*table));
    while (rt->cont_stacks) {
        wasm__exec_stack_t* s = rt->cont_stacks;

        rt->cont_stacks = s->next;
        wasm__cont_stack_free(rt, s);
    }
    while (rt->cont_stack_pool) {
        wasm__exec_stack_t* s = rt->cont_stack_pool;

        rt->cont_stack_pool = s->next;
        wasm__cont_stack_free(rt, s);
    }
    rt->num_cont_stacks = 0;
    rt->num_pooled_cont_stacks = 0;
    rt->cont_stack_bytes = 0;
    rt->exec = &rt->main_stack;
}
