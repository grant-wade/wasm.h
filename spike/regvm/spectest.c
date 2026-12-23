/* test/spectest_runner.c with its calls run by regvm; calls regvm does not support run in the interpreter. */
#define WASM_IMPL
#include "wasm.h"
#include "regvm.h"

static unsigned rv_ran, rv_fell_back;

static void rv_report(void) {
    fprintf(stderr, "regvm: %u calls, %u fell back\n", rv_ran, rv_fell_back);
}

static wasm_error_t rv_spec_call(wasm_module_t* mod, uint32_t index, const wasm_value_t* args, uint32_t num_args,
                                 wasm_value_t* results, uint32_t num_results) {
    wasm_error_t err = regvm_call_index(mod, index, args, num_args, results, num_results);

    if (!rv_ran && !rv_fell_back) atexit(rv_report);
    if (err != RV_ERR_UNSUPPORTED) {
        rv_ran++;
        return err;
    }
    rv_fell_back++;
    return wasm_call_index(mod, index, args, num_args, results, num_results);
}
#define wasm_call_index rv_spec_call
#include "../../test/spectest_runner.c"
