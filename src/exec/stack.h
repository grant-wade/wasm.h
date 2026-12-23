#ifndef WASM_SRC_EXEC_STACK_H
#define WASM_SRC_EXEC_STACK_H

#include "../internal/config.h"
#include "../internal/slot.h"

/* 1 when every push that could grow a stack moves it to a new block (WASM_STACK_STRESS), else 0. */
#ifdef WASM_STACK_STRESS
#define WASM__STACK_STRESS 1
#else
#define WASM__STACK_STRESS 0
#endif

/* The slots and call frames that one line of execution runs on. */
typedef struct wasm__exec_stack_t {
    wasm__slot_t* stack;
    uint32_t cap_stack; /* slots allocated */
    uint32_t max_stack; /* slots it may grow to */
    uint32_t sp;
    wasm__call_frame_t* call_frames;
    uint32_t cap_call_frames; /* call frames allocated */
    uint32_t max_call_frames; /* call frames it may grow to */
    uint32_t call_frame_sp;
    int parked;                        /* nonzero while a continuation it is the top stack of waits after suspend or
                                          switch */
    uint32_t frame_floor;              /* call frames on it while the frame whose return ends its run is on top */
    struct wasm__exec_stack_t* parent; /* the stack whose top frame resumed this one, while it runs */
    const uint64_t* handlers;          /* the op of that resume, which holds its handlers */
    struct wasm__exec_stack_t* next;   /* next continuation stack in use, or in the pool */
    struct wasm__exec_stack_t* prev;   /* previous continuation stack in use */
    wasm_module_t* start_module;       /* owner of start_func, while no frame has been pushed */
    uint32_t start_func;               /* function a continuation that has not started calls */
} wasm__exec_stack_t;

/* Allocates init_stack slots and init_call_frames frames, each clamped to its maximum, or the maximum if 0. */
WASM_PRIVATE wasm_error_t wasm__exec_stack_init(wasm_runtime_t* rt, wasm__exec_stack_t* s, uint32_t init_stack,
                                                uint32_t max_stack, uint32_t init_call_frames,
                                                uint32_t max_call_frames);

WASM_PRIVATE void wasm__exec_stack_destroy(wasm_runtime_t* rt, wasm__exec_stack_t* s);

/* Grows s to hold slots more slots above s->sp, keeping its contents. Returns WASM_ERR_STACK_OVERFLOW
 * without setting rt's error if that passes s->max_stack, or WASM_ERR_OOM with it set. */
WASM_PRIVATE wasm_error_t wasm__exec_stack_grow(wasm_runtime_t* rt, wasm__exec_stack_t* s, uint32_t slots);

/* Grows s to hold one more call frame. Returns WASM_ERR_CALL_STACK_EXHAUSTED without setting rt's error if
 * s holds s->max_call_frames, or WASM_ERR_OOM with it set. */
WASM_PRIVATE wasm_error_t wasm__exec_stack_grow_frames(wasm_runtime_t* rt, wasm__exec_stack_t* s);

/* Shrinks s's arrays to at most max_slots slots and max_frames call frames, which must hold its contents. */
WASM_PRIVATE void wasm__exec_stack_trim(wasm_runtime_t* rt, wasm__exec_stack_t* s, uint32_t max_slots,
                                        uint32_t max_frames);

/* Returns the bytes of s's slots and call frames. */
WASM_PRIVATE size_t wasm__exec_stack_bytes(const wasm__exec_stack_t* s);

/* As wasm__exec_stack_grow, but returns WASM_OK at once when s already has the room. */
WASM_INLINE wasm_error_t wasm__exec_stack_reserve(wasm_runtime_t* rt, wasm__exec_stack_t* s, uint32_t slots) {
#ifndef WASM_STACK_STRESS
    if (slots <= s->cap_stack - s->sp) return WASM_OK;
#endif
    return wasm__exec_stack_grow(rt, s, slots);
}

/* As wasm__exec_stack_grow_frames, but returns WASM_OK at once when s already has the room. */
WASM_INLINE wasm_error_t wasm__exec_stack_reserve_frame(wasm_runtime_t* rt, wasm__exec_stack_t* s) {
#ifndef WASM_STACK_STRESS
    if (s->call_frame_sp < s->cap_call_frames) return WASM_OK;
#endif
    return wasm__exec_stack_grow_frames(rt, s);
}

/* Returns the live stack after s, or the first one if s is NULL. */
WASM_PRIVATE wasm__exec_stack_t* wasm__next_live_stack(const wasm_runtime_t* rt, const wasm__exec_stack_t* s);

#endif /* WASM_SRC_EXEC_STACK_H */
