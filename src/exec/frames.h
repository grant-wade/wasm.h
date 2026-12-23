#ifndef WASM_SRC_EXEC_FRAMES_H
#define WASM_SRC_EXEC_FRAMES_H

#include "../internal/config.h"
#include "../internal/slot.h"
#include "../module.h"
#include "stack.h"

WASM_PRIVATE void wasm__clear_backtrace(wasm_runtime_t* rt);

/* Records the running frames innermost first, from rt->exec through its parents down to the frames above
 * base_frame_sp of base_stack. */
WASM_PRIVATE void wasm__capture_backtrace(wasm_runtime_t* rt, const wasm__exec_stack_t* base_stack,
                                          uint32_t base_frame_sp);

WASM_PRIVATE uint32_t wasm__visible_call_stack_depth(const wasm_runtime_t* rt);

/* Returns the topmost reference the collector traces on the operand stack of s's frame frame_index, for
 * wasm__stack_map_ref, or 0 if there is none. */
WASM_PRIVATE uint32_t wasm__frame_stack_map(const wasm__exec_stack_t* s, uint32_t frame_index);

/* Sets the operand slot and slot kind of ref, not 0, on func's operand stack; returns the next one down, or 0. */
WASM_INLINE uint32_t wasm__stack_map_ref(const wasm_func_t* func, uint32_t ref, uint32_t* slot, uint32_t* kind) {
    const uint32_t* entry = &func->stack_map_refs[(size_t)(ref - 1u) * 2u];

    *slot = entry[1] >> WASM__SLOT_KIND_BITS;
    *kind = entry[1] & ((1u << WASM__SLOT_KIND_BITS) - 1u);
    return entry[0];
}

/* Returns the type of the function s starts when first resumed, whose leading parameters its
 * operand slots hold, or NULL if s has a frame or no such function. */
WASM_PRIVATE const wasm_functype_t* wasm__stack_start_type(const wasm__exec_stack_t* s);

#ifndef NDEBUG
/* Aborts unless each reference slot of the frames on rt's live stacks, by stack map or local type,
 * holds null or a value of its kind the runtime knows. */
WASM_PRIVATE void wasm__check_stack_maps(const wasm_runtime_t* rt);
#endif

WASM_PRIVATE int wasm__visible_call_frame_info(const wasm_runtime_t* rt,
                                         uint32_t depth,
                                         wasm_module_t** out_module,
                                         uint32_t* out_func_idx,
                                         uint32_t* out_offset);

#endif /* WASM_SRC_EXEC_FRAMES_H */
