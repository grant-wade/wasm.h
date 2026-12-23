#ifndef WASM_SRC_EXEC_LOWER_MEMORY_H
#define WASM_SRC_EXEC_LOWER_MEMORY_H

#include "lower.h"

/* Translates op, which t's reader is past: a scalar load or store, memory.size, or memory.grow. */
WASM_PRIVATE void wasm__lower_memory(wasm__lower_t* t, uint8_t op);

/* Translates memory.copy or, if is_fill, memory.fill. */
WASM_PRIVATE void wasm__lower_bulk_memory(wasm__lower_t* t, int is_fill);

/* Position in WASM__OP_VMEM of each address mode; the _a variant of one with an _s follows it. */
enum {
    WASM__MODE_M32,
    WASM__MODE_M64 = 2,
    WASM__MODE_M32C = 4,
    WASM__MODE_M64C = 6,
    WASM__MODE_M32O = 8,
    WASM__MODE_M64O = 10,
    WASM__MODE_M64G = 12,
    WASM__MODE_K,
    WASM__NUM_MODES
};

/* Picks the address mode for a width-byte access of memory 0 at *e + offset. *slot receives the slot of the base, or
 * WASM__NO_SLOT, and *upper the upper half of the op's operand word. The word after that of WASM__MODE_M64G is offset. */
WASM_PRIVATE uint32_t wasm__lower_address(wasm__lower_t* t, wasm__operand_t* e, uint64_t offset, uint32_t width,
                                          uint32_t* slot, uint32_t* upper);

/* Whether an access of memory 0 at e + offset can take e's base and index as its operands. */
WASM_PRIVATE int wasm__lower_is_indexed(const wasm__lower_t* t, const wasm__operand_t* e, uint64_t offset,
                                        uint32_t width);

/* Whether the modes WASM__MODE_M32 and WASM__MODE_M64 can make a width-byte access of memory at any base + offset. */
WASM_PRIVATE int wasm__lower_is_plain(const wasm__lower_t* t, uint32_t memory, uint64_t offset, uint32_t width);

/* Emits the op that puts the host address of width bytes of memory at field + offset, aligned if is_atomic, in the
 * accumulator. The op that uses it must follow at once, its fields already taken. */
WASM_PRIVATE void wasm__lower_address_op(wasm__lower_t* t, uint32_t memory, uint32_t field, uint64_t offset,
                                         uint32_t width, int is_atomic);

#endif /* WASM_SRC_EXEC_LOWER_MEMORY_H */
