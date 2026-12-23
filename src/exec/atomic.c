#include "atomic.h"
#include "state.h"
#include "../atomics.h"
#include "../instructions.h"
#include "../internal/slot.h"
#include "../memory_internal.h"
#include "../module.h"
#include "../platform/threads.h"
#include "../reader.h"
#include "../runtime.h"
#include <stdio.h>


WASM_PRIVATE WASM__MAYBE_UNUSED uint64_t wasm__run_atomic_rmw(uint8_t* p, uint32_t size, uint32_t kind, uint64_t operand) {
    uint64_t old = wasm__atomic_load(p, size);

    for (;;) {
        uint64_t desired;
        uint64_t observed;

        switch (kind) {
            case WASM__RMW_ADD:
                desired = old + operand;
                break;
            case WASM__RMW_SUB:
                desired = old - operand;
                break;
            case WASM__RMW_AND:
                desired = old & operand;
                break;
            case WASM__RMW_OR:
                desired = old | operand;
                break;
            case WASM__RMW_XOR:
                desired = old ^ operand;
                break;
            default:
                desired = operand;
                break;
        }
        observed = wasm__atomic_compare_exchange(p, size, old, desired);
        if (observed == old) return old;
        old = observed;
    }
}

/* Sets *p to the host address of the size bytes a notify or wait names. */
static wasm_error_t wasm__run_atomic_address(wasm_runtime_t* rt, const wasm__slot_t* base, const uint64_t* pc,
                                             uint32_t size, uint8_t** p) {
    const wasm_memory_t* memory = (const wasm_memory_t*)(uintptr_t)pc[2];
    uint64_t addr;

    if (!wasm__memory_effective_addr(memory, wasm__slot_index(base, memory->is_64), pc[3], &addr) ||
        !wasm__memory_access_in_bounds(addr, size, wasm__memory_byte_size(memory)))
        return WASM_ERR_OUT_OF_BOUNDS;
    if ((addr & (size - 1u)) != 0) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "unaligned atomic");
        return WASM_ERR_TRAP;
    }
    *p = memory->data + addr;
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_atomic_notify(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_memory_t* memory = (const wasm_memory_t*)(uintptr_t)pc[2];
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    uint8_t* p = NULL;
    wasm_error_t err = wasm__run_atomic_address(rt, s, pc, 4u, &p);

    if (err != WASM_OK) return err;
    wasm__slot_set_u32(s, memory->is_shared ? wasm__platform_atomic_notify(p, wasm__slot_u32(s + 1)) : 0u);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__run_atomic_wait(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc) {
    const wasm_memory_t* memory = (const wasm_memory_t*)(uintptr_t)pc[2];
    uint32_t size = (uint32_t)(pc[1] >> 32);
    wasm__slot_t* s = &fp[(uint32_t)pc[1]];
    uint8_t* p = NULL;
    wasm_error_t err = wasm__run_atomic_address(rt, s, pc, size, &p);
    int result;

    if (err != WASM_OK) return err;
    if (!memory->is_shared) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "expected shared memory");
        return WASM_ERR_TRAP;
    }
    result = wasm__platform_atomic_wait(p, size, wasm__slot_index(s + 1, size == 8u), wasm__slot_i64(s + 2),
                                        &rt->interrupt_requested);
    if (result == 3 && wasm__runtime_take_interrupt(rt)) return WASM_ERR_INTERRUPTED;
    if (result < 0) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "atomic wait would block without thread support");
        return WASM_ERR_TRAP;
    }
    wasm__slot_set_i32(s, result);
    return WASM_OK;
}
