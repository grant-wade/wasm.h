#ifndef WASM_SRC_EXEC_NUMERIC_H
#define WASM_SRC_EXEC_NUMERIC_H

#include "../wasm.h"
#include <string.h>

/* Returns the bits of r, an f32 result computed from operands with bits a and b; a NaN result is a if a is a
 * NaN, else b if b is one, made quiet, else the positive canonical NaN. */
WASM_INLINE uint32_t wasm__f32_result_bits(float r, uint32_t a, uint32_t b) {
    uint32_t bits;

    if (r != r) {
        if ((a & 0x7FFFFFFFu) > 0x7F800000u) return a | 0x00400000u;
        if ((b & 0x7FFFFFFFu) > 0x7F800000u) return b | 0x00400000u;
        return 0x7FC00000u;
    }
    memcpy(&bits, &r, sizeof(bits));
    return bits;
}

/* Returns the bits of r, an f64 result computed from operands with bits a and b; a NaN result is a if a is a
 * NaN, else b if b is one, made quiet, else the positive canonical NaN. */
WASM_INLINE uint64_t wasm__f64_result_bits(double r, uint64_t a, uint64_t b) {
    uint64_t bits;

    if (r != r) {
        if ((a & UINT64_C(0x7FFFFFFFFFFFFFFF)) > UINT64_C(0x7FF0000000000000))
            return a | UINT64_C(0x0008000000000000);
        if ((b & UINT64_C(0x7FFFFFFFFFFFFFFF)) > UINT64_C(0x7FF0000000000000))
            return b | UINT64_C(0x0008000000000000);
        return UINT64_C(0x7FF8000000000000);
    }
    memcpy(&bits, &r, sizeof(bits));
    return bits;
}

#endif /* WASM_SRC_EXEC_NUMERIC_H */
