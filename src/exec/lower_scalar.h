#ifndef WASM_SRC_EXEC_LOWER_SCALAR_H
#define WASM_SRC_EXEC_LOWER_SCALAR_H

#include "lower.h"

/* How a function starts that lowers a stack pointer and traps if that passes a limit, as enter32 and enter64 do. */
typedef struct wasm__frame_entry_t {
    uint32_t global;
    int is_64;
    uint32_t locals[2]; /* indices of those that get the global's old and new value */
    uint64_t addend;
    uint64_t limit;
    uint32_t trap_at; /* offset of the instruction that traps */
    uint32_t end;     /* offset after the start */
} wasm__frame_entry_t;

/* Returns whether func, a function of mod with a validated body or one yet to be, starts so. */
WASM_PRIVATE int wasm__lower_read_entry(const wasm_module_t* mod, const wasm_func_t* func, wasm__frame_entry_t* entry);

/* Translates op, which t's reader is past: a local, global, constant, drop, select, numeric, or reference
 * instruction. */
WASM_PRIVATE void wasm__lower_scalar(wasm__lower_t* t, uint8_t op);

/* Returns the position in WASM__OP_INT_CMPS of the opposite of the comparison at cmp. */
WASM_PRIVATE uint32_t wasm__lower_inverse_cmp(uint32_t cmp);

/* Translates a saturating truncation, by its 0xFC subopcode. */
WASM_PRIVATE void wasm__lower_trunc_sat(wasm__lower_t* t, uint32_t subop);

/* Translates an instruction of the wide arithmetic proposal, by its 0xFC subopcode. */
WASM_PRIVATE void wasm__lower_wide_arithmetic(wasm__lower_t* t, uint32_t subop);

#endif /* WASM_SRC_EXEC_LOWER_SCALAR_H */
