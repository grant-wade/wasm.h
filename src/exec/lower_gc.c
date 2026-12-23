#include "lower_gc.h"

#if WASM_REGISTER_VM

WASM_PRIVATE void wasm__lower_gc(wasm__lower_t* t, uint8_t op) {
    wasm__lower_unsupported(t, op, op == 0xFB ? wasm__read_leb128_u32(&t->r) : 0u);
}
#endif /* WASM_REGISTER_VM */
