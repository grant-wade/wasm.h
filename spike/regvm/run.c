/* A program built on wasm.h, named by RV_PROGRAM, with its wasm_call replaced by regvm_call. */
#define _DEFAULT_SOURCE
#define WASM_ENABLE_PLATFORM 1
#define WASM_IMPL
#include "wasm.h"
#include "regvm.h"

#if RV_PROFILE
static void rv_report(void) {
    regvm_print_profile(45);
}
#endif

static wasm_error_t rv_run_program(wasm_module_t* mod, const char* name, const wasm_value_t* args, uint32_t num_args,
                                   wasm_value_t* results, uint32_t num_results) {
#if RV_PROFILE
    atexit(rv_report);
#endif
    return regvm_call(mod, name, args, num_args, results, num_results);
}
#define wasm_call rv_run_program
#include RV_PROGRAM
