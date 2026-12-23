/* Handlers of the exception instructions. */

WASM__C_OP(throw, wasm__exn_run_throw, 3)
WASM__C_OP(rethrow, wasm__exn_run_rethrow, 2)
WASM__C_OP(throw_ref, wasm__exn_run_throw_ref, 2)
WASM__OP(exn_drop) {
    const uint64_t w = pc[1];
    wasm__exn_drop_held(rt, &fp[WASM__WU], (uint32_t)w);
    WASM__NEXT(2);
}
