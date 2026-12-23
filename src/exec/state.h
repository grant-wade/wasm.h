#ifndef WASM_EXEC_STATE_H
#define WASM_EXEC_STATE_H

#include "../module.h"
#include "../reader.h"
#include "../runtime.h"

#if WASM_REGISTER_VM
/* A running call. */
struct wasm__call_frame_t {
    const wasm__code_t* pc;  /* where the frame resumes: past the first word of the op it stopped at, or its first op */
    const wasm__code_t* ret; /* what returning from it runs: its caller's pc, or a wasm_runtime_t.ret_* */
    wasm_func_t* func;
    uint32_t base;  /* index of its first slot, which is its first local, in the stack's slots */
    uint32_t delta; /* slots from its caller's base to its own */
};
#else
/* A try or try_table block that is running: the only blocks that keep a label at run time. */
typedef struct wasm__label_t {
    const uint32_t* handler;                 /* its clause table in the translated body */
    struct wasm__exception_object_t* caught; /* the exception a legacy catch clause of it is handling, or NULL */
    uint32_t sp_base;
    uint8_t opcode;
    uint8_t active_catch;
} wasm__label_t;
struct wasm__call_frame_t {
    wasm_module_t* module;
    uint32_t func_idx;
    uint32_t sp_base;
    wasm__slot_t* locals;
    wasm__label_t* labels;
    uint32_t lsp;
    const uint32_t* pc;    /* where the frame resumes, or NULL once it has branched to its end */
    const uint32_t* op_at; /* the instruction it is running, for backtraces */
    wasm__reader_t r;      /* bytecode for handlers that decode their own immediates, set before each one */
    wasm_func_t* func;
    wasm_value_t* results_dst; /* where a root frame's results go */
    wasm__arena_mark_t arena_saved;
};
#endif

WASM_INLINE wasm_module_t* wasm__frame_module(const wasm__call_frame_t* cf) {
#if WASM_REGISTER_VM
    return cf->func->module;
#else
    return cf->module;
#endif
}

WASM_INLINE uint32_t wasm__frame_func_idx(const wasm__call_frame_t* cf) {
#if WASM_REGISTER_VM
    return (uint32_t)(cf->func - cf->func->module->funcs);
#else
    return cf->func_idx;
#endif
}

/* Returns the index in the stack's slots of cf's first slot. */
WASM_INLINE uint32_t wasm__frame_base(const wasm__call_frame_t* cf) {
#if WASM_REGISTER_VM
    return cf->base;
#else
    return cf->sp_base;
#endif
}

/* Returns the index in the stack's slots of the bottom of cf's operand stack. */
WASM_INLINE uint32_t wasm__frame_operand_base(const wasm__call_frame_t* cf) {
#if WASM_REGISTER_VM
    return cf->base + cf->func->operand_base;
#else
    return cf->sp_base;
#endif
}

/* Returns the locals of cf, a frame of s, or NULL if it has none. */
WASM_INLINE wasm__slot_t* wasm__frame_locals(const wasm__exec_stack_t* s, const wasm__call_frame_t* cf) {
#if WASM_REGISTER_VM
    return s->stack + cf->base;
#else
    (void)s;
    return cf->locals;
#endif
}

/* Returns the slot of local index in func's locals. */
WASM_INLINE uint32_t wasm__func_local_slot(const wasm_func_t* func, uint32_t index) {
    return func->local_slots ? func->local_slots[index] : index;
}

#define WASM__ERR_EXCEPTION ((wasm_error_t) - 1)
#define WASM__ERR_CALL_FRAME ((wasm_error_t) - 2)
#define WASM__ERR_RETURN_FRAME ((wasm_error_t) - 3)
#define WASM__ERR_RESUME_FRAME ((wasm_error_t) - 4)
#define WASM__ERR_TAIL_CALL_FRAME ((wasm_error_t) - 5)
#define WASM__PUSH(rt) (&(rt)->exec->stack[(rt)->exec->sp++])
#define WASM__POP(rt) (&(rt)->exec->stack[--(rt)->exec->sp])
#define WASM__PEEK(rt) (&(rt)->exec->stack[(rt)->exec->sp - 1])
#define WASM__TRAP(code) \
    do {                 \
        err = (code);    \
        goto cleanup;    \
    } while (0)

/* Bulk instructions pay for their size on top of the unit every instruction costs: one more
 * unit per WASM__FUEL_BYTES_PER_UNIT bytes or WASM__FUEL_ELEMS_PER_UNIT elements they touch. */
#define WASM__FUEL_BYTES_PER_UNIT 64u
#define WASM__FUEL_ELEMS_PER_UNIT 8u
#define WASM__CHARGE_FUEL(rt, units)                    \
    do {                                                \
        if ((rt)->fuel_enabled) {                       \
            uint64_t wasm__units = (uint64_t)(units);   \
            if ((rt)->fuel < wasm__units) {             \
                (rt)->fuel = 0;                         \
                WASM__TRAP(WASM_ERR_OUT_OF_FUEL);       \
            }                                           \
            (rt)->fuel -= wasm__units;                  \
        }                                               \
    } while (0)
#define WASM__CHARGE_BYTES(rt, bytes) WASM__CHARGE_FUEL(rt, (uint64_t)(bytes) / WASM__FUEL_BYTES_PER_UNIT)
#define WASM__CHARGE_ELEMS(rt, count) WASM__CHARGE_FUEL(rt, (uint64_t)(count) / WASM__FUEL_ELEMS_PER_UNIT)

#endif /* WASM_EXEC_STATE_H */
