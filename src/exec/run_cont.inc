/* Handlers of the stack switching instructions. */

WASM__C_OP(cont_new, wasm__cont_run_new, 2)
WASM__C_OP(cont_bind, wasm__cont_run_bind, 3)
WASM__FRAME_OP(suspend, wasm__cont_run_suspend)
WASM__FRAME_OP(cont_switch, wasm__cont_run_switch)
WASM__FRAME_OP(resume, wasm__cont_run_resume)
WASM__FRAME_OP(resume_throw, wasm__cont_run_resume_throw)
WASM__FRAME_OP(resume_throw_ref, wasm__cont_run_resume_throw_ref)
/* cf is below the frame that returned. */
WASM__OP(cont_exit) {
    wasm__cont_finish(rt, cf[1].func->result_slots);
    wasm__run_sync(rt);
    cf = WASM__TOP_FRAME();
    WASM__LOAD_FRAME();
    WASM__DISPATCH();
}
