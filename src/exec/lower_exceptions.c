#include "lower_exceptions.h"

#if WASM_REGISTER_VM

WASM_PRIVATE void wasm__lower_exceptions(wasm__lower_t* t, uint8_t op) {
    wasm__lower_unsupported(t, op, 0);
}
#endif /* WASM_REGISTER_VM */
