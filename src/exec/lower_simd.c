#include "lower_simd.h"

#if WASM_REGISTER_VM

WASM_PRIVATE void wasm__lower_simd(wasm__lower_t* t, uint8_t op) {
    wasm__lower_unsupported(t, op, wasm__read_leb128_u32(&t->r));
}
#endif /* WASM_REGISTER_VM */
