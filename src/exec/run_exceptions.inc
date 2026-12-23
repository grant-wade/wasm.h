/* Handlers of the exception instructions. */

WASM__FRAME_OP(throw, wasm__exn_run_throw)
WASM__FRAME_OP(rethrow, wasm__exn_run_rethrow)
WASM__FRAME_OP(throw_ref, wasm__exn_run_throw_ref)
WASM__OP(exn_drop) {
    const uint64_t w = pc[1];
    wasm__exn_drop_held(rt, &fp[WASM__WU], (uint32_t)w);
    WASM__NEXT(2);
}
