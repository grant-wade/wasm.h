#include "vector.h"
#include "compare.h"
#include "float.h"
#include "integer_small.h"
#include "integer_wide.h"
#include "lanes.h"

WASM_PRIVATE wasm__v128_t wasm__simd_unary(uint32_t subop, const wasm__v128_t* x) {
    switch (subop) {
        case 0x4D:
            return wasm__simd_bitwise_not(x);
        case 0x5E:
            return wasm__simd_demote_f64x2_zero(x);
        case 0x5F:
            return wasm__simd_promote_low_f32x4(x);
        case 0x60:
        case 0x61:
        case 0x62:
            return wasm__simd_i8x16_unary(subop, x);
        case 0x67:
        case 0x68:
        case 0x69:
        case 0x6A:
        case 0xE0:
        case 0xE1:
        case 0xE3:
            return wasm__simd_f32x4_unary(subop, x);
        case 0x74:
        case 0x75:
        case 0x7A:
        case 0x94:
        case 0xEC:
        case 0xED:
        case 0xEF:
            return wasm__simd_f64x2_unary(subop, x);
        case 0x7C:
        case 0x7D:
        case 0x7E:
        case 0x7F:
            return wasm__simd_extadd_pairwise(subop, x);
        case 0x80:
        case 0x81:
        case 0x87:
        case 0x88:
        case 0x89:
        case 0x8A:
            return wasm__simd_i16x8_unary(subop, x);
        case 0xA0:
        case 0xA1:
        case 0xA7:
        case 0xA8:
        case 0xA9:
        case 0xAA:
            return wasm__simd_i32x4_unary(subop, x);
        case 0xC0:
        case 0xC1:
        case 0xC7:
        case 0xC8:
        case 0xC9:
        case 0xCA:
            return wasm__simd_i64x2_unary(subop, x);
        case 0xF8:
        case 0xF9:
            return wasm__simd_trunc_sat_f32x4(subop, x);
        case 0x101:
        case 0x102:
            return wasm__simd_trunc_sat_f32x4(subop - 0x101u + 0xF8u, x);
        case 0xFA:
        case 0xFB:
            return wasm__simd_convert_i32x4(subop, x);
        case 0xFC:
        case 0xFD:
            return wasm__simd_trunc_sat_f64x2_zero(subop, x);
        case 0x103:
        case 0x104:
            return wasm__simd_trunc_sat_f64x2_zero(subop - 0x103u + 0xFCu, x);
        default:
            return wasm__simd_convert_low_i32x4_to_f64x2(subop, x);
    }
}

WASM_PRIVATE wasm__v128_t wasm__simd_binary(uint32_t subop, const wasm__v128_t* x, const wasm__v128_t* y) {
    switch (subop) {
        case 0x0E:
        case 0x100:
            return wasm__simd_swizzle(x, y);
        case 0x23:
        case 0x24:
        case 0x25:
        case 0x26:
        case 0x27:
        case 0x28:
        case 0x29:
        case 0x2A:
        case 0x2B:
        case 0x2C:
            return wasm__simd_cmp_i8x16(subop, x, y);
        case 0x2D:
        case 0x2E:
        case 0x2F:
        case 0x30:
        case 0x31:
        case 0x32:
        case 0x33:
        case 0x34:
        case 0x35:
        case 0x36:
            return wasm__simd_cmp_i16x8(subop, x, y);
        case 0x37:
        case 0x38:
        case 0x39:
        case 0x3A:
        case 0x3B:
        case 0x3C:
        case 0x3D:
        case 0x3E:
        case 0x3F:
        case 0x40:
            return wasm__simd_cmp_i32x4(subop, x, y);
        case 0x41:
        case 0x42:
        case 0x43:
        case 0x44:
        case 0x45:
        case 0x46:
            return wasm__simd_cmp_f32x4(subop, x, y);
        case 0x47:
        case 0x48:
        case 0x49:
        case 0x4A:
        case 0x4B:
        case 0x4C:
            return wasm__simd_cmp_f64x2(subop, x, y);
        case 0x4E:
        case 0x4F:
        case 0x50:
        case 0x51:
            return wasm__simd_bitwise_binary(subop, x, y);
        case 0x65:
        case 0x66:
        case 0x6E:
        case 0x6F:
        case 0x70:
        case 0x71:
        case 0x72:
        case 0x73:
        case 0x76:
        case 0x77:
        case 0x78:
        case 0x79:
        case 0x7B:
            return wasm__simd_i8x16_binary(subop, x, y);
        case 0x82:
        case 0x85:
        case 0x86:
        case 0x8E:
        case 0x8F:
        case 0x90:
        case 0x91:
        case 0x92:
        case 0x93:
        case 0x95:
        case 0x96:
        case 0x97:
        case 0x98:
        case 0x99:
        case 0x9B:
        case 0x9C:
        case 0x9D:
        case 0x9E:
        case 0x9F:
            return wasm__simd_i16x8_binary(subop, x, y);
        case 0x111:
            return wasm__simd_i16x8_binary(0x82, x, y);
        case 0xAE:
        case 0xB1:
        case 0xB5:
        case 0xB6:
        case 0xB7:
        case 0xB8:
        case 0xB9:
        case 0xBA:
        case 0xBC:
        case 0xBD:
        case 0xBE:
        case 0xBF:
            return wasm__simd_i32x4_binary(subop, x, y);
        case 0xCE:
        case 0xD1:
        case 0xD5:
        case 0xDC:
        case 0xDD:
        case 0xDE:
        case 0xDF:
            return wasm__simd_i64x2_binary(subop, x, y);
        case 0xD6:
        case 0xD7:
        case 0xD8:
        case 0xD9:
        case 0xDA:
        case 0xDB:
            return wasm__simd_cmp_i64x2(subop, x, y);
        case 0xE4:
        case 0xE5:
        case 0xE6:
        case 0xE7:
        case 0xE8:
        case 0xE9:
        case 0xEA:
        case 0xEB:
            return wasm__simd_f32x4_binary(subop, x, y);
        case 0x10D:
        case 0x10E:
            return wasm__simd_f32x4_binary(subop - 0x10Du + 0xE8u, x, y);
        case 0x10F:
        case 0x110:
            return wasm__simd_f64x2_binary(subop - 0x10Fu + 0xF4u, x, y);
        case 0x112:
            return wasm__simd_relaxed_dot_i8x16_i7x16_s(x, y);
        default:
            return wasm__simd_f64x2_binary(subop, x, y);
    }
}

WASM_PRIVATE wasm__v128_t wasm__simd_ternary(uint32_t subop, const wasm__v128_t* x, const wasm__v128_t* y,
                                             const wasm__v128_t* z) {
    switch (subop) {
        case 0x105:
        case 0x106:
        case 0x107:
        case 0x108:
            return wasm__simd_relaxed_madd(subop, x, y, z);
        case 0x113:
            return wasm__simd_relaxed_dot_i8x16_i7x16_add_s(x, y, z);
        default:
            return wasm__simd_bitselect(x, y, z);
    }
}

WASM_PRIVATE WASM__MAYBE_UNUSED wasm__v128_t wasm__simd_shift(uint32_t subop, const wasm__v128_t* x, uint32_t count) {
    if (subop <= 0x6D) return wasm__simd_i8x16_shift(subop, x, count);
    if (subop <= 0x8D) return wasm__simd_i16x8_shift(subop, x, count);
    if (subop <= 0xAD) return wasm__simd_i32x4_shift(subop, x, count);
    return wasm__simd_i64x2_shift(subop, x, count);
}

WASM_PRIVATE WASM__MAYBE_UNUSED uint32_t wasm__simd_test(uint32_t subop, const wasm__v128_t* x) {
    switch (subop) {
        case 0x53:
            return (uint32_t)wasm__simd_any_true(x);
        case 0x63:
            return (uint32_t)wasm__simd_all_true_i8x16(x);
        case 0x64:
            return (uint32_t)wasm__simd_bitmask_i8x16(x);
        case 0x83:
            return (uint32_t)wasm__simd_all_true_i16x8(x);
        case 0x84:
            return (uint32_t)wasm__simd_bitmask_i16x8(x);
        case 0xA3:
            return (uint32_t)wasm__simd_all_true_i32x4(x);
        case 0xA4:
            return (uint32_t)wasm__simd_bitmask_i32x4(x);
        case 0xC3:
            return (uint32_t)wasm__simd_all_true_i64x2(x);
        default:
            return (uint32_t)wasm__simd_bitmask_i64x2(x);
    }
}

WASM_PRIVATE WASM__MAYBE_UNUSED wasm__v128_t wasm__simd_splat(uint32_t subop, uint64_t scalar) {
    wasm__v128_t result;
    uint32_t lane;

    switch (subop) {
        case 0x0F:
            memset(result.bytes, (int)(uint8_t)scalar, sizeof(result.bytes));
            break;
        case 0x10:
            for (lane = 0; lane < 8; lane++) wasm__v128_set_u16(&result, lane, (uint32_t)scalar);
            break;
        case 0x11:
        case 0x13:
            for (lane = 0; lane < 4; lane++) wasm__v128_set_u32(&result, lane, (uint32_t)scalar);
            break;
        default:
            for (lane = 0; lane < 2; lane++) wasm__v128_set_u64(&result, lane, scalar);
            break;
    }
    return result;
}

WASM_PRIVATE WASM__MAYBE_UNUSED wasm__v128_t wasm__simd_load(uint32_t subop, const uint8_t* p) {
    wasm__v128_t result = wasm__v128_zero();
    uint32_t i;

    switch (subop) {
        case 0x00:
            memcpy(result.bytes, p, sizeof(result.bytes));
            break;
        case 0x01:
            for (i = 0; i < 8; i++) wasm__v128_set_i16(&result, i, (int8_t)p[i]);
            break;
        case 0x02:
            for (i = 0; i < 8; i++) wasm__v128_set_u16(&result, i, p[i]);
            break;
        case 0x03:
            for (i = 0; i < 4; i++) wasm__v128_set_i32(&result, i, (int16_t)wasm__v128_bits16(p + i * 2u));
            break;
        case 0x04:
            for (i = 0; i < 4; i++) wasm__v128_set_u32(&result, i, wasm__v128_bits16(p + i * 2u));
            break;
        case 0x05:
            for (i = 0; i < 2; i++) wasm__v128_set_i64(&result, i, (int32_t)wasm__v128_bits32(p + i * 4u));
            break;
        case 0x06:
            for (i = 0; i < 2; i++) wasm__v128_set_u64(&result, i, wasm__v128_bits32(p + i * 4u));
            break;
        case 0x07:
            memset(result.bytes, *p, sizeof(result.bytes));
            break;
        case 0x08:
            for (i = 0; i < 8; i++) wasm__v128_set_u16(&result, i, wasm__v128_bits16(p));
            break;
        case 0x09:
            for (i = 0; i < 4; i++) wasm__v128_set_u32(&result, i, wasm__v128_bits32(p));
            break;
        case 0x0A:
            for (i = 0; i < 2; i++) wasm__v128_set_u64(&result, i, wasm__v128_bits64(p));
            break;
        case 0x5C:
            wasm__v128_set_u32(&result, 0, wasm__v128_bits32(p));
            break;
        default:
            wasm__v128_set_u64(&result, 0, wasm__v128_bits64(p));
            break;
    }
    return result;
}

static wasm__v128_t wasm__vec_bytes(wasm__vec_t v) {
    wasm__v128_t bytes;

    wasm__vec_store(bytes.bytes, v);
    return bytes;
}

WASM_PRIVATE WASM__NOINLINE wasm__vec_t wasm__vec_call1(uint32_t subop, wasm__vec_t x) {
    wasm__v128_t a = wasm__vec_bytes(x);
    wasm__v128_t result = wasm__simd_unary(subop, &a);

    return wasm__vec_load(result.bytes);
}

WASM_PRIVATE WASM__NOINLINE wasm__vec_t wasm__vec_call2(uint32_t subop, wasm__vec_t x, wasm__vec_t y) {
    wasm__v128_t a = wasm__vec_bytes(x);
    wasm__v128_t b = wasm__vec_bytes(y);
    wasm__v128_t result = wasm__simd_binary(subop, &a, &b);

    return wasm__vec_load(result.bytes);
}

WASM_PRIVATE WASM__NOINLINE wasm__vec_t wasm__vec_call3(uint32_t subop, wasm__vec_t x, wasm__vec_t y, wasm__vec_t z) {
    wasm__v128_t a = wasm__vec_bytes(x);
    wasm__v128_t b = wasm__vec_bytes(y);
    wasm__v128_t c = wasm__vec_bytes(z);
    wasm__v128_t result = wasm__simd_ternary(subop, &a, &b, &c);

    return wasm__vec_load(result.bytes);
}

WASM_PRIVATE WASM__MAYBE_UNUSED WASM__NOINLINE wasm__vec_t wasm__vec_call_shuffle(wasm__vec_t x, wasm__vec_t y, const uint8_t* lanes) {
    wasm__v128_t a = wasm__vec_bytes(x);
    wasm__v128_t b = wasm__vec_bytes(y);
    wasm__v128_t result = wasm__simd_shuffle(&a, &b, lanes);

    return wasm__vec_load(result.bytes);
}
