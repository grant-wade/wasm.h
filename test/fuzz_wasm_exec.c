#include "fuzz/exec.h"

#include <stdio.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    fuzz_result_t result;

    fuzz_check(data, size, 0, &result);
    if (result.report) {
        fputs(result.report, stderr);
        abort();
    }
    fuzz_result_free(&result);
    return 0;
}
