#include "fuzz/exec.h"
#include "fuzz/gen.h"

#include <stdio.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    fuzz_source_t source = { NULL, 0, 0 };
    fuzz_module_t module;
    fuzz_result_t result;

    if (size == 0) return 0;
    source.data = data;
    source.size = size;
    fuzz_generate(&source, NULL, 0, &module);
    fuzz_check(module.bytes, module.size, 1, &result);
    if (result.report) {
        fputs(result.report, stderr);
        abort();
    }
    fuzz_result_free(&result);
    free(module.bytes);
    return 0;
}
