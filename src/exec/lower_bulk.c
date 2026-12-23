#include "lower_bulk.h"

#if WASM_REGISTER_VM

WASM_PRIVATE void wasm__lower_bulk(wasm__lower_t* t, uint8_t op, uint32_t subop) {
    wasm__lower_unsupported(t, op, subop);
}
#endif /* WASM_REGISTER_VM */
