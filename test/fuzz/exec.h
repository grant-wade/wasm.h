#ifndef WASM_TEST_FUZZ_EXEC_H
#define WASM_TEST_FUZZ_EXEC_H

#include <stddef.h>
#include <stdint.h>

/* What running a module in several ways found. */
typedef struct fuzz_result_t {
    char* report;    /* the first difference, or NULL */
    char* log;       /* what every call did */
    uint64_t digest; /* of the log and the fuel used */
    uint32_t num_calls;
    uint32_t num_traps;
    int is_cut_short; /* a call needed too much fuel or memory, and it and those after it were not compared */
} fuzz_result_t;

/* Calls the exports of the module in bytes, with stubs for its imports, in runtimes that translate it normally, that do so
 * plainly, that do not meter fuel, and that stop over and over, and compares what they do. A module made by fuzz_generate
 * must load. */
void fuzz_check(const uint8_t* bytes, size_t size, int is_generated, fuzz_result_t* out);

void fuzz_result_free(fuzz_result_t* result);

#endif
