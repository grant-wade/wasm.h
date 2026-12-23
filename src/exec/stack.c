#include "stack.h"
#include "state.h"
#include "../internal/alloc.h"
#include "../runtime.h"
#include <string.h>

#ifdef WASM_STACK_STRESS
/* Byte that fills stack memory a stack does not hold. */
#define WASM__STACK_POISON 0xA5
#endif

/* Moves s's operand slots to a block of cap slots, keeping as many as fit, which must include those below s->sp;
 * returns 0 if out of memory. */
static int wasm__exec_stack_move_slots(wasm_runtime_t* rt, wasm__exec_stack_t* s, uint32_t cap) {
    size_t old_size = (size_t)s->cap_stack * sizeof(wasm__slot_t);
    size_t new_size;
    wasm__slot_t* slots;

    if (sizeof(wasm__slot_t) > SIZE_MAX / (size_t)cap) return 0;
    new_size = (size_t)cap * sizeof(wasm__slot_t);
#ifdef WASM_STACK_STRESS
    slots = (wasm__slot_t*)wasm__alloc_sized(&rt->allocator, new_size, WASM__ALIGNOF(wasm__slot_t));
    if (!slots) return 0;
    memset(slots, WASM__STACK_POISON, new_size);
    if (s->stack) {
        memcpy(slots, s->stack, old_size < new_size ? old_size : new_size);
        memset(s->stack, WASM__STACK_POISON, old_size);
    }
    wasm__free_sized(&rt->allocator, s->stack, old_size, WASM__ALIGNOF(wasm__slot_t));
#else
    slots = (wasm__slot_t*)wasm__resize_sized(&rt->allocator, s->stack, old_size, new_size,
                                               WASM__ALIGNOF(wasm__slot_t));
    if (!slots) return 0;
#endif
    s->stack = slots;
    s->cap_stack = cap;
    return 1;
}

/* Moves s's call frames to an array of cap frames, which must hold s->call_frame_sp; returns 0 if out of memory. */
static int wasm__exec_stack_move_frames(wasm_runtime_t* rt, wasm__exec_stack_t* s, uint32_t cap) {
    size_t old_size = (size_t)s->cap_call_frames * sizeof(wasm__call_frame_t);
    size_t new_size;
    wasm__call_frame_t* frames;

    if (sizeof(wasm__call_frame_t) > SIZE_MAX / (size_t)cap) return 0;
    new_size = (size_t)cap * sizeof(wasm__call_frame_t);
#ifdef WASM_STACK_STRESS
    frames = (wasm__call_frame_t*)wasm__alloc_sized(&rt->allocator, new_size, WASM__ALIGNOF(wasm__call_frame_t));
    if (!frames) return 0;
    memset(frames, WASM__STACK_POISON, new_size);
    if (s->call_frames) {
        memcpy(frames, s->call_frames, old_size < new_size ? old_size : new_size);
        memset(s->call_frames, WASM__STACK_POISON, old_size);
    }
    wasm__free_sized(&rt->allocator, s->call_frames, old_size, WASM__ALIGNOF(wasm__call_frame_t));
#else
    frames = (wasm__call_frame_t*)wasm__resize_sized(&rt->allocator, s->call_frames, old_size, new_size,
                                                      WASM__ALIGNOF(wasm__call_frame_t));
    if (!frames) return 0;
#endif
    s->call_frames = frames;
    s->cap_call_frames = cap;
    return 1;
}

/* Returns the capacity after cap that holds need, doubling up to max. */
static uint32_t wasm__exec_stack_next_cap(uint32_t cap, uint32_t need, uint32_t max) {
#ifdef WASM_STACK_STRESS
    (void)max;
    return need > cap ? need : cap;
#else
    uint32_t next = cap > max / 2u ? max : cap * 2u;

    return next < need ? need : next;
#endif
}

WASM_PRIVATE wasm_error_t wasm__exec_stack_init(wasm_runtime_t* rt, wasm__exec_stack_t* s, uint32_t init_stack,
                                                uint32_t max_stack, uint32_t init_call_frames,
                                                uint32_t max_call_frames) {
    memset(s, 0, sizeof(*s));
    if (max_stack == 0 || max_call_frames == 0) return WASM_ERR_MALFORMED;
    if (init_stack == 0 || init_stack > max_stack) init_stack = max_stack;
    if (init_call_frames == 0 || init_call_frames > max_call_frames) init_call_frames = max_call_frames;
#ifdef WASM_STACK_STRESS
    init_stack = 1u;
    init_call_frames = 1u;
#endif
    s->max_stack = max_stack;
    s->max_call_frames = max_call_frames;
    if (!wasm__exec_stack_move_slots(rt, s, init_stack) || !wasm__exec_stack_move_frames(rt, s, init_call_frames)) {
        wasm__exec_stack_destroy(rt, s);
        return WASM_ERR_OOM;
    }
    return WASM_OK;
}

WASM_PRIVATE void wasm__exec_stack_destroy(wasm_runtime_t* rt, wasm__exec_stack_t* s) {
    wasm__free_sized(&rt->allocator, s->call_frames, (size_t)s->cap_call_frames * sizeof(*s->call_frames),
                     WASM__ALIGNOF(wasm__call_frame_t));
    wasm__free_sized(&rt->allocator, s->stack, (size_t)s->cap_stack * sizeof(*s->stack), WASM__ALIGNOF(wasm__slot_t));
    memset(s, 0, sizeof(*s));
}

WASM_PRIVATE size_t wasm__exec_stack_bytes(const wasm__exec_stack_t* s) {
    return (size_t)s->cap_stack * sizeof(wasm__slot_t) + (size_t)s->cap_call_frames * sizeof(wasm__call_frame_t);
}

WASM_PRIVATE wasm_error_t wasm__exec_stack_grow(wasm_runtime_t* rt, wasm__exec_stack_t* s, uint32_t slots) {
    size_t old_bytes = wasm__exec_stack_bytes(s);

    if (slots > s->max_stack - s->sp) return WASM_ERR_STACK_OVERFLOW;
#ifdef WASM_STACK_STRESS
    if (slots == 0) return WASM_OK;
#else
    if (slots <= s->cap_stack - s->sp) return WASM_OK;
#endif
    if (!wasm__exec_stack_move_slots(rt, s, wasm__exec_stack_next_cap(s->cap_stack, s->sp + slots, s->max_stack))) {
        WASM__SET_ERR(rt, WASM_ERR_OOM, "%s", "out of memory for operand stack");
        return WASM_ERR_OOM;
    }
    if (s != &rt->main_stack) rt->cont_stack_bytes += wasm__exec_stack_bytes(s) - old_bytes;
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__exec_stack_grow_frames(wasm_runtime_t* rt, wasm__exec_stack_t* s) {
    size_t old_bytes = wasm__exec_stack_bytes(s);

    if (s->call_frame_sp >= s->max_call_frames) return WASM_ERR_CALL_STACK_EXHAUSTED;
#ifndef WASM_STACK_STRESS
    if (s->call_frame_sp < s->cap_call_frames) return WASM_OK;
#endif
    if (!wasm__exec_stack_move_frames(
            rt, s, wasm__exec_stack_next_cap(s->cap_call_frames, s->call_frame_sp + 1u, s->max_call_frames))) {
        WASM__SET_ERR(rt, WASM_ERR_OOM, "%s", "out of memory for call frames");
        return WASM_ERR_OOM;
    }
    if (s != &rt->main_stack) rt->cont_stack_bytes += wasm__exec_stack_bytes(s) - old_bytes;
    return WASM_OK;
}

WASM_PRIVATE void wasm__exec_stack_trim(wasm_runtime_t* rt, wasm__exec_stack_t* s, uint32_t max_slots,
                                        uint32_t max_frames) {
    if (s->cap_stack > max_slots) (void)wasm__exec_stack_move_slots(rt, s, max_slots);
    if (s->cap_call_frames > max_frames) (void)wasm__exec_stack_move_frames(rt, s, max_frames);
}

WASM_PRIVATE wasm__exec_stack_t* wasm__next_live_stack(const wasm_runtime_t* rt, const wasm__exec_stack_t* s) {
    if (!s) return (wasm__exec_stack_t*)&rt->main_stack;
    return s == &rt->main_stack ? rt->cont_stacks : s->next;
}
