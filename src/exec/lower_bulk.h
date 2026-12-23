#ifndef WASM_SRC_EXEC_LOWER_BULK_H
#define WASM_SRC_EXEC_LOWER_BULK_H

#include "lower.h"

#if WASM_REGISTER_VM
/* Translates table.get, table.set, or, by its 0xFC subopcode, memory.init, data.drop, or a table instruction. t's
 * reader is past op and subop. */
WASM_PRIVATE void wasm__lower_bulk(wasm__lower_t* t, uint8_t op, uint32_t subop);
#endif

#endif /* WASM_SRC_EXEC_LOWER_BULK_H */
