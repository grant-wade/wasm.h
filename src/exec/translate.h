#ifndef WASM_SRC_EXEC_TRANSLATE_H
#define WASM_SRC_EXEC_TRANSLATE_H

#include "../internal/config.h"
#include "../module.h"
#include "../runtime.h"

/* What validating a function body tells its translation. */
typedef struct wasm__body_info_t {
    const uint32_t* heights;      /* operand stack slots before the instruction at each byte offset */
    const uint8_t* operand_types; /* type each drop and select operates on, and of the top operand of each 0xFB
                                     instruction that has one, at its byte offset */
    uint32_t max_height;          /* greatest slot height the body reaches */
    const uint32_t* maps;         /* stack maps as in wasm_func_t */
    uint32_t num_maps;
    const uint32_t* map_refs;
    uint32_t num_map_refs;
    uint32_t max_blocks;          /* deepest nesting of blocks, counting the body */
    uint32_t num_held;            /* most nested legacy catch clauses, down to one a rethrow names */
} wasm__body_info_t;

WASM_PRIVATE wasm_error_t wasm__translate_function(wasm_module_t* mod, uint32_t func_idx, const wasm__body_info_t* info);

WASM_PRIVATE wasm_error_t wasm__copy_translation(const wasm_allocator_t* a, wasm_func_t* dst, const wasm_func_t* src);

/* Whether functions translated in from run the same in rt. */
WASM_INLINE int wasm__translation_fits(const wasm_runtime_t* rt, const wasm_runtime_t* from) {
    return rt->meters_fuel == from->meters_fuel;
}

WASM_PRIVATE void wasm__free_translation(const wasm_allocator_t* a, wasm_func_t* func);

/* Returns the word a relocation of kind, a WASM__RELOC_*, stands for; the object may be missing while a module is only
 * compiled. */
WASM_PRIVATE uint64_t wasm__reloc_value(const wasm_module_t* mod, uint32_t kind, uint32_t index);

/* Returns the bytecode offset of the instruction a frame of func whose pc is op is at. */
WASM_PRIVATE uint32_t wasm__translated_offset(const wasm_func_t* func, const wasm__code_t* op);

/* Returns the position of the first of func's catches from position from on that covers pc, where a frame of func is,
 * following delegates, or func->num_catches if none does. */
WASM_PRIVATE uint32_t wasm__find_catch(const wasm_func_t* func, const wasm__code_t* pc, uint32_t from);

#endif /* WASM_SRC_EXEC_TRANSLATE_H */
