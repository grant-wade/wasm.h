#ifndef WASM_TEST_FUZZ_GEN_H
#define WASM_TEST_FUZZ_GEN_H

#include <stddef.h>
#include <stdint.h>

/* The choices a module is made from: the bytes of data and then zeros or, if data is NULL, random numbers. */
typedef struct fuzz_source_t {
    const uint8_t* data;
    size_t size;
    uint64_t seed;
} fuzz_source_t;

/* A generated module. */
typedef struct fuzz_module_t {
    uint8_t* bytes; /* released with free */
    size_t size;
    uint32_t num_sites; /* functions, statements, and operands it was asked for */
} fuzz_module_t;

/* Makes the module that source stands for, which is valid. drops, if not NULL, holds a nonzero byte at the index of each site
 * to leave out: statements go, and operands and the results of functions become zeros. */
void fuzz_generate(const fuzz_source_t* source, const uint8_t* drops, uint32_t num_drops, fuzz_module_t* out);

#endif
