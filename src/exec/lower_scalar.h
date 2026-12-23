#ifndef WASM_SRC_EXEC_LOWER_SCALAR_H
#define WASM_SRC_EXEC_LOWER_SCALAR_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates op, which t's reader is past: a local, global, constant, drop, select, numeric, or reference
 * instruction. */
WASM_PRIVATE void wasm__lower_scalar(wasm__lower_t* t, uint8_t op);

/* Returns the position in WASM__R_INT_CMPS of the opposite of the comparison at cmp. */
WASM_PRIVATE uint32_t wasm__lower_inverse_cmp(uint32_t cmp);

/* Translates a saturating truncation, by its 0xFC subopcode. */
WASM_PRIVATE void wasm__lower_trunc_sat(wasm__lower_t* t, uint32_t subop);

/* Translates an instruction of the wide arithmetic proposal, by its 0xFC subopcode. */
WASM_PRIVATE void wasm__lower_wide_arithmetic(wasm__lower_t* t, uint32_t subop);
#endif

#endif /* WASM_SRC_EXEC_LOWER_SCALAR_H */
