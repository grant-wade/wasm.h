#ifndef WASM_EXEC_STATE_H
#define WASM_EXEC_STATE_H

#include "../memory_internal.h"
#include "../module.h"
#include "../reader.h"
#include "../runtime.h"

/* A running call. */
struct wasm__call_frame_t {
    const uint64_t* pc;  /* where the frame resumes: past the first word of the op it stopped at, or its first op */
    const uint64_t* ret; /* what returning from it runs: its caller's pc, or a wasm_runtime_t.ret_* */
    wasm_func_t* func;
    uint32_t base;       /* index of its first slot, which is its first local, in the stack's slots */
    uint32_t delta;      /* slots from its caller's base to its own */
};

WASM_INLINE wasm_module_t* wasm__frame_module(const wasm__call_frame_t* cf) {
    return cf->func->module;
}

WASM_INLINE uint32_t wasm__frame_func_idx(const wasm__call_frame_t* cf) {
    return (uint32_t)(cf->func - cf->func->module->funcs);
}

/* Returns the index in the stack's slots of cf's first slot. */
WASM_INLINE uint32_t wasm__frame_base(const wasm__call_frame_t* cf) {
    return cf->base;
}

/* Returns the index in the stack's slots of the bottom of cf's operand stack. */
WASM_INLINE uint32_t wasm__frame_operand_base(const wasm__call_frame_t* cf) {
    return cf->base + cf->func->operand_base;
}

/* Returns the locals of cf, a frame of s. */
WASM_INLINE wasm__slot_t* wasm__frame_locals(const wasm__exec_stack_t* s, const wasm__call_frame_t* cf) {
    return s->stack + cf->base;
}

/* Returns the slot of local index in func's locals. */
WASM_INLINE uint32_t wasm__func_local_slot(const wasm_func_t* func, uint32_t index) {
    return func->local_slots ? func->local_slots[index] : index;
}

#define WASM__ERR_EXCEPTION ((wasm_error_t) - 1)    /* rt's pending exception was thrown */
#define WASM__ERR_CALL_FRAME ((wasm_error_t) - 2)   /* the top frame is to start */
#define WASM__ERR_RETURN_FRAME ((wasm_error_t) - 3) /* the frame that made a tail call is gone; see rt->run_error */
#define WASM__ERR_RESUME_FRAME ((wasm_error_t) - 4) /* the top frame is to go on at its pc */

/* Bulk instructions pay for their size on top of the unit every instruction costs: one more
 * unit per WASM__FUEL_BYTES_PER_UNIT bytes or WASM__FUEL_ELEMS_PER_UNIT elements they touch. */
#define WASM__FUEL_BYTES_PER_UNIT 64u
#define WASM__FUEL_ELEMS_PER_UNIT 8u

/* Charges the running instruction units for its size, before it has any effect. On WASM_ERR_OUT_OF_FUEL the call
 * must stop, and the instruction runs again, charging nothing, once the debt this leaves is paid. */
WASM_INLINE wasm_error_t wasm__charge_fuel(wasm_runtime_t* rt, uint64_t units) {
    if (!rt->meters_fuel) return WASM_OK;
    if (rt->fuel_prepaid) {
        rt->fuel_prepaid = 0;
        return WASM_OK;
    }
    if (units <= rt->fuel) {
        rt->fuel -= units;
        return WASM_OK;
    }
    rt->fuel_debt = units - rt->fuel;
    rt->fuel = 0;
    rt->fuel_prepaid = 1;
    return WASM_ERR_OUT_OF_FUEL;
}

/* Returns units wasm__charge_fuel took for an instruction that then had no effect. */
WASM_INLINE void wasm__refund_fuel(wasm_runtime_t* rt, uint64_t units) {
    if (rt->meters_fuel) rt->fuel = units > UINT64_MAX - rt->fuel ? UINT64_MAX : rt->fuel + units;
}

/* Pays the suspended call's debt; returns WASM_ERR_OUT_OF_FUEL if some is left. */
WASM_INLINE wasm_error_t wasm__pay_fuel_debt(wasm_runtime_t* rt) {
    uint64_t paid = rt->fuel < rt->fuel_debt ? rt->fuel : rt->fuel_debt;

    rt->fuel -= paid;
    rt->fuel_debt -= paid;
    return rt->fuel_debt > 0 ? WASM_ERR_OUT_OF_FUEL : WASM_OK;
}

/* Forgets what a call that will not be resumed owes. */
WASM_INLINE void wasm__drop_fuel_debt(wasm_runtime_t* rt) {
    rt->fuel_debt = 0;
    rt->fuel_prepaid = 0;
}

/* Returns the units memory.grow of memory by pages costs, 0 if that passes its maximum. */
WASM_INLINE uint64_t wasm__grow_units(const wasm_memory_t* memory, uint64_t pages) {
    uint64_t page_size = memory->page_size ? memory->page_size : WASM_PAGE_SIZE;

    if (pages > memory->max_pages - wasm__memory_pages(memory)) return 0;
    return pages > UINT64_MAX / page_size ? UINT64_MAX : pages * page_size / WASM__FUEL_BYTES_PER_UNIT;
}

#endif /* WASM_EXEC_STATE_H */
