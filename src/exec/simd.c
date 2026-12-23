#include "simd.h"
#include "../simd/lanes.h"
#include "../simd/v128.h"
#include "../simd/vector.h"
#include <string.h>

#if !WASM_REGISTER_VM

WASM_INLINE const wasm__v128_t* wasm__simd_operand(const wasm__slot_t* slots) {
    return (const wasm__v128_t*)(const void*)slots;
}

WASM_PRIVATE WASM__NOINLINE void wasm__exec_simd_unary(uint32_t subop, wasm__slot_t* operand) {
    wasm__v128_t result = wasm__simd_unary(subop, wasm__simd_operand(operand));

    memcpy(operand, &result, sizeof(result));
}

WASM_PRIVATE WASM__NOINLINE void wasm__exec_simd_binary(uint32_t subop, wasm__slot_t* lhs, const void* rhs) {
    wasm__v128_t result = wasm__simd_binary(subop, wasm__simd_operand(lhs), (const wasm__v128_t*)rhs);

    memcpy(lhs, &result, sizeof(result));
}

WASM_PRIVATE WASM__NOINLINE void wasm__exec_simd_ternary(uint32_t subop, wasm__slot_t* operands) {
    wasm__v128_t result = wasm__simd_ternary(subop, wasm__simd_operand(operands),
                                             wasm__simd_operand(operands + WASM__V128_SLOTS),
                                             wasm__simd_operand(operands + 2u * WASM__V128_SLOTS));

    memcpy(operands, &result, sizeof(result));
}

WASM_PRIVATE WASM__NOINLINE void wasm__exec_simd_shift(uint32_t subop, wasm__slot_t* operand, uint32_t amount) {
    wasm__v128_t result = wasm__simd_shift(subop, wasm__simd_operand(operand), amount);

    memcpy(operand, &result, sizeof(result));
}

WASM_PRIVATE WASM__NOINLINE uint32_t wasm__exec_simd_test(uint32_t subop, const wasm__slot_t* operand) {
    return wasm__simd_test(subop, wasm__simd_operand(operand));
}

WASM_PRIVATE WASM__NOINLINE void wasm__exec_simd_splat(uint32_t subop, wasm__slot_t* slot) {
    wasm__v128_t result = wasm__simd_splat(subop, wasm__slot_u64(slot));

    memcpy(slot, &result, sizeof(result));
}

WASM_PRIVATE WASM__NOINLINE void wasm__exec_simd_extract_lane(uint32_t subop, uint32_t lane, wasm__slot_t* operand) {
    const wasm__v128_t* value = wasm__simd_operand(operand);
    uint64_t bits;

    switch (subop) {
        case 0x15:
            bits = (uint32_t)(int32_t)wasm__v128_get_i8(value, lane);
            break;
        case 0x16:
            bits = wasm__v128_get_u8(value, lane);
            break;
        case 0x18:
            bits = (uint32_t)(int32_t)wasm__v128_get_i16(value, lane);
            break;
        case 0x19:
            bits = wasm__v128_get_u16(value, lane);
            break;
        case 0x1B:
        case 0x1F:
            bits = wasm__v128_get_u32(value, lane);
            break;
        default:
            bits = wasm__v128_get_u64(value, lane);
            break;
    }
    wasm__slot_set_u64(operand, bits);
}

WASM_PRIVATE WASM__NOINLINE void wasm__exec_simd_replace_lane(uint32_t subop, uint32_t lane, wasm__slot_t* vector,
                                                              const wasm__slot_t* scalar) {
    wasm__v128_t* value = (wasm__v128_t*)(void*)vector;
    uint64_t bits = wasm__slot_u64(scalar);

    switch (subop) {
        case 0x17:
            wasm__v128_set_u8(value, lane, (uint32_t)bits);
            break;
        case 0x1A:
            wasm__v128_set_u16(value, lane, (uint32_t)bits);
            break;
        case 0x1C:
        case 0x20:
            wasm__v128_set_u32(value, lane, (uint32_t)bits);
            break;
        default:
            wasm__v128_set_u64(value, lane, bits);
            break;
    }
}

WASM_PRIVATE WASM__NOINLINE void wasm__exec_simd_shuffle(wasm__slot_t* lhs, const wasm__slot_t* rhs, const void* mask) {
    wasm__v128_t result = wasm__simd_shuffle(wasm__simd_operand(lhs), wasm__simd_operand(rhs), (const uint8_t*)mask);

    memcpy(lhs, &result, sizeof(result));
}

WASM_PRIVATE WASM__NOINLINE wasm__slot_t* wasm__exec_simd_memory(uint32_t subop, uint32_t lane, wasm__slot_t* sp,
                                                                 uint8_t* p) {
    wasm__v128_t result;

    if (subop <= 0x0A || subop >= 0x5C) {
        result = wasm__simd_load(subop, p);
        memcpy(sp - 1, &result, sizeof(result));
        return sp + 1;
    }
    switch (subop) {
        case 0x0B:
            memcpy(p, sp - WASM__V128_SLOTS, sizeof(result.bytes));
            return sp - WASM__V128_SLOTS - 1u;
        case 0x54:
        case 0x55:
        case 0x56:
        case 0x57:
            memcpy(&result, sp - WASM__V128_SLOTS, sizeof(result));
            if (subop == 0x54)
                wasm__v128_set_u8(&result, lane, *p);
            else if (subop == 0x55)
                wasm__v128_set_u16(&result, lane, wasm__v128_bits16(p));
            else if (subop == 0x56)
                wasm__v128_set_u32(&result, lane, wasm__v128_bits32(p));
            else
                wasm__v128_set_u64(&result, lane, wasm__v128_bits64(p));
            memcpy(sp - WASM__V128_SLOTS - 1u, &result, sizeof(result));
            return sp - 1;
        default:
            memcpy(&result, sp - WASM__V128_SLOTS, sizeof(result));
            if (subop == 0x58)
                *p = wasm__v128_get_u8(&result, lane);
            else if (subop == 0x59)
                wasm__v128_put16(p, wasm__v128_get_u16(&result, lane));
            else if (subop == 0x5A)
                wasm__v128_put32(p, wasm__v128_get_u32(&result, lane));
            else
                wasm__v128_put64(p, wasm__v128_get_u64(&result, lane));
            return sp - WASM__V128_SLOTS - 1u;
    }
}
#endif /* !WASM_REGISTER_VM */
