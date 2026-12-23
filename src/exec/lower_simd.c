#include "lower_simd.h"
#include "lower_memory.h"
#include "../instructions.h"
#include "../simd/v128.h"
#include <string.h>


#if WASM__VEC_ACC
#define WASM__VEC_STORE_A (WASM__OP_v128_store_a_m32_s - WASM__OP_v128_store_m32_s)
#else
#define WASM__VEC_STORE_A 0u
#endif

/* What wasm__lower_vec_bin may do with its operands. */
enum {
    WASM__BIN_ORDERED, /* nothing */
    WASM__BIN_COMMUTES,
    WASM__BIN_SWAPPED /* the op takes them in the other order */
};

/* Records the v128 result of the op just emitted and pushes it. */
static void wasm__lower_vec_result(wasm__lower_t* t, uint32_t dst) {
    wasm__lower_def(t, dst, WASM__ACC_V128);
    wasm__lower_push_v128(t);
}

/* bytes points at 16 bytes. */
static void wasm__lower_vec_words(wasm__lower_t* t, const uint8_t* bytes) {
    uint64_t words[2];

    memcpy(words, bytes, sizeof(words));
    wasm__lower_word(t, words[0]);
    wasm__lower_word(t, words[1]);
}

/* Pushes the v128 at bytes; its slots are those from home. */
static void wasm__lower_vec_const(wasm__lower_t* t, const uint8_t* bytes, uint32_t home) {
    wasm__lower_op(t, WASM__OP_const_v, wasm__lower_dst(t, home));
    wasm__lower_vec_words(t, bytes);
    wasm__lower_def(t, home, WASM__ACC_V128);
    (void)wasm__lower_set_last(t, WASM__LAST_V128_CONST);
    wasm__lower_push_v128(t);
}

static int wasm__lower_is_last_const(const wasm__lower_t* t, const wasm__operand_t* e) {
    return t->last.kind == WASM__LAST_V128_CONST && e->kind == WASM__E_TEMP && t->last.dst == e->slot;
}

/* op is the _ss variant, and how a WASM__BIN_*. */
static void wasm__lower_vec_bin(wasm__lower_t* t, uint32_t op, uint32_t how) {
    wasm__operand_t y = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t dst = x.home;
    uint32_t field_x;
    uint32_t field_y;

    if (how == WASM__BIN_SWAPPED || (how == WASM__BIN_COMMUTES && wasm__lower_is_last_const(t, &x))) {
        wasm__operand_t swap = x;

        x = y;
        y = swap;
    }
    if (wasm__lower_is_last_const(t, &y) && y.slot != x.slot) {
        uint64_t lo = t->code[t->last.at + 2u];
        uint64_t hi = t->code[t->last.at + 3u];

        wasm__lower_undo(t);
        wasm__lower_op(t, op + (t->acc.v128 == x.slot ? 4u : 1u), wasm__lower_pack(dst, x.slot, 0));
        wasm__lower_word(t, lo);
        wasm__lower_word(t, hi);
    } else {
        uint32_t variant = wasm__lower_variant(t->acc.v128, x.slot, y.slot);

        if (variant != 0) op += variant + 1u;
        field_x = wasm__lower_use_v128(t, x.slot, 0);
        field_y = wasm__lower_use_v128(t, y.slot, 1);
        wasm__lower_op(t, op, wasm__lower_pack(wasm__lower_dst(t, dst), field_x, field_y));
    }
    wasm__lower_vec_result(t, dst);
}

static void wasm__lower_vec_un(wasm__lower_t* t, uint32_t op) {
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t field = wasm__lower_use_v128(t, x.slot, 0);

    op += t->acc.v128 == x.slot;
    wasm__lower_op(t, op, wasm__lower_pack(wasm__lower_dst(t, x.home), field, 0));
    wasm__lower_vec_result(t, x.home);
}

static void wasm__lower_vec_tern(wasm__lower_t* t, uint32_t op) {
    wasm__operand_t z = wasm__lower_pop(t);
    wasm__operand_t y = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t field_x = wasm__lower_use_v128(t, x.slot, 0);
    uint32_t field_y = wasm__lower_use_v128(t, y.slot, 1);
    uint32_t field_z = wasm__lower_use_v128(t, z.slot, 2);

    wasm__lower_op(t, op, wasm__lower_pack4(wasm__lower_dst(t, x.home), field_x, field_y, field_z));
    wasm__lower_vec_result(t, x.home);
}

/* op is the _ss variant; mask is the width of a lane less one. */
static void wasm__lower_vec_shift(wasm__lower_t* t, uint32_t op, uint32_t mask) {
    wasm__operand_t count = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    int is_imm = count.kind == WASM__E_CONST;
    uint32_t upper = is_imm ? (uint32_t)count.imm & mask : wasm__lower_slot(t, &count);
    uint32_t field = wasm__lower_use_v128(t, x.slot, 0);

    if (!is_imm) upper = wasm__lower_use(t, upper, 1);
    if (t->acc.v128 == x.slot) op += 2u;
    wasm__lower_op(t, op + (uint32_t)is_imm, wasm__lower_pack(wasm__lower_dst(t, x.home), field, upper));
    wasm__lower_vec_result(t, x.home);
}

/* Returns how many bits the result of test instruction subop has. */
static uint8_t wasm__simd_test_bits(uint32_t subop) {
    return subop == 0x64 ? 16 : subop == 0x84 ? 8 : subop == 0xA4 ? 4 : subop == 0xC4 ? 2 : 1;
}

/* bits is as in wasm__operand_t. */
static void wasm__lower_vec_test(wasm__lower_t* t, uint32_t op, uint8_t bits) {
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t field = wasm__lower_use_v128(t, x.slot, 0);

    op += t->acc.v128 == x.slot;
    wasm__lower_op(t, op, wasm__lower_pack(wasm__lower_dst(t, x.home), field, 0));
    wasm__lower_def(t, x.home, WASM__ACC_INT);
    wasm__lower_push_temp(t);
    t->stack[t->sp - 1u].bits = bits;
}

/* subop is a splat instruction, from 0x0F to 0x14. */
static void wasm__lower_vec_splat(wasm__lower_t* t, uint32_t subop) {
    static const uint16_t ops[6] = { WASM__OP_splat8_s,  WASM__OP_splat16_s, WASM__OP_splat32_s,
                                     WASM__OP_splat64_s, WASM__OP_splat32_s, WASM__OP_splat64_s };
    static const uint8_t widths[6] = { 1, 2, 4, 8, 4, 8 };
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t op = ops[subop - 0x0Fu];
    uint32_t slot;

    if (x.kind == WASM__E_CONST) {
        uint32_t width = widths[subop - 0x0Fu];
        uint8_t bytes[16];
        uint32_t i;

        for (i = 0; i < 16; i++) bytes[i] = (uint8_t)(x.imm >> (i % width * 8u));
        wasm__lower_vec_const(t, bytes, x.home);
        return;
    }
    slot = wasm__lower_slot(t, &x);
    if (t->acc.i == slot)
        op++;
    else if (subop == 0x13 && t->acc.f32 == slot)
        op = WASM__OP_splat_f32_a;
    else if (subop == 0x14 && t->acc.f64 == slot)
        op = WASM__OP_splat_f64_a;
    slot = wasm__lower_use(t, slot, 0);
    wasm__lower_op(t, op, wasm__lower_pack(wasm__lower_dst(t, x.home), slot, 0));
    wasm__lower_vec_result(t, x.home);
}

/* offset is the first byte of the lane. */
static void wasm__lower_vec_lane(wasm__lower_t* t, uint32_t op, uint32_t offset, wasm__acc_class_t cls, uint8_t bits) {
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t field = wasm__lower_use_v128(t, x.slot, 0);

    wasm__lower_op(t, op, wasm__lower_pack(wasm__lower_dst(t, x.home), field, offset));
    wasm__lower_def(t, x.home, cls);
    wasm__lower_push_temp(t);
    t->stack[t->sp - 1u].bits = bits;
}

/* op takes the new lane from a slot, and acc_op, if not 0, from the accumulator that mirrors slot acc. */
static void wasm__lower_vec_set_lane(wasm__lower_t* t, uint32_t op, uint32_t offset, uint32_t acc_op,
                                     const uint32_t* acc) {
    wasm__operand_t value = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t slot = wasm__lower_slot(t, &value);
    uint32_t field;

    if (acc_op != 0 && *acc == slot) op = acc_op;
    field = wasm__lower_use_v128(t, x.slot, 0);
    slot = wasm__lower_use(t, slot, 1);
    wasm__lower_op(t, op, wasm__lower_pack4(wasm__lower_dst(t, x.home), field, slot, offset));
    wasm__lower_vec_result(t, x.home);
}

#if WASM__VEC_SLOW_SHUFFLE
/* Whether lanes is step bytes of the first operand from byte at, step of the second, and so on, or, with *swapped set,
 * those of the second first. */
static int wasm__lower_is_interleave(const uint8_t* lanes, uint32_t step, uint32_t at, int* swapped) {
    uint32_t i;

    *swapped = lanes[0] >= 16u;
    for (i = 0; i < 16; i++) {
        uint32_t pair = i / step;
        uint32_t lane = at + pair / 2u * step + i % step + (((pair & 1u) != 0) != *swapped ? 16u : 0u);

        if (lanes[i] != lane) return 0;
    }
    return 1;
}

/* Translates a shuffle by lanes that has an op of its own; returns 0 for others. */
static int wasm__lower_vec_common_shuffle(wasm__lower_t* t, const uint8_t* lanes) {
    static const uint16_t ops[4] = { WASM__OP_i8x16_interleave_low_ss, WASM__OP_i8x16_interleave_high_ss,
                                     WASM__OP_i16x8_interleave_low_ss, WASM__OP_i16x8_interleave_high_ss };
    wasm__operand_t y;
    wasm__operand_t x;
    uint32_t field[2];
    uint64_t at[4];
    int swapped;
    uint32_t i;

    for (i = 0; i < 4; i++) {
        if (!wasm__lower_is_interleave(lanes, 1u + i / 2u, (i & 1u) * 8u, &swapped)) continue;
        wasm__lower_vec_bin(t, ops[i], swapped ? WASM__BIN_SWAPPED : WASM__BIN_ORDERED);
        return 1;
    }
    for (i = 0; i < 16; i++) {
        if (lanes[i] % 4u != i % 4u || lanes[i] / 4u != lanes[i / 4u * 4u] / 4u) return 0;
    }
    y = wasm__lower_pop(t);
    x = wasm__lower_pop(t);
    field[0] = wasm__lower_use_v128(t, x.slot, 0);
    field[1] = wasm__lower_use_v128(t, y.slot, 1);
    for (i = 0; i < 4; i++) at[i] = field[lanes[i * 4u] / 16u] * 2u + lanes[i * 4u] % 16u / 4u;
    wasm__lower_op(t, WASM__OP_shuffle32, wasm__lower_dst(t, x.home));
    wasm__lower_word(t, at[0] | (at[1] << 32));
    wasm__lower_word(t, at[2] | (at[3] << 32));
    wasm__lower_vec_result(t, x.home);
    return 1;
}
#endif

static void wasm__lower_vec_shuffle(wasm__lower_t* t, const uint8_t* lanes) {
    wasm__operand_t y;
    wasm__operand_t x;
    uint32_t field_x;
    uint32_t field_y;

#if WASM__VEC_SLOW_SHUFFLE
    if (wasm__lower_vec_common_shuffle(t, lanes)) return;
#endif
    y = wasm__lower_pop(t);
    x = wasm__lower_pop(t);
    field_x = wasm__lower_use_v128(t, x.slot, 0);
    field_y = wasm__lower_use_v128(t, y.slot, 1);
    wasm__lower_op(t, WASM__OP_shuffle_ss + wasm__lower_variant(t->acc.v128, x.slot, y.slot),
                   wasm__lower_pack(wasm__lower_dst(t, x.home), field_x, field_y));
    wasm__lower_vec_words(t, lanes);
    wasm__lower_vec_result(t, x.home);
}

static void wasm__lower_v128_load(wasm__lower_t* t, uint32_t memory, uint64_t offset) {
    wasm__operand_t e = wasm__lower_pop(t);
    uint32_t slot;
    uint32_t upper;
    uint32_t mode;

    if (memory != 0) {
        slot = wasm__lower_slot(t, &e);
        wasm__lower_address_op(t, memory, wasm__lower_use(t, slot, 0), offset, 16, 0);
        wasm__lower_op(t, WASM__OP_v128_load_p, wasm__lower_dst(t, e.home));
    } else if (wasm__lower_is_indexed(t, &e, offset, 16)) {
        uint32_t op = WASM__OP_v128_load_x32_ss + (t->mem_64 ? 3u : 0u) + wasm__lower_variant(t->acc.i, e.slot, e.index);

        slot = wasm__lower_use(t, e.slot, 0);
        upper = wasm__lower_use(t, e.index, 1);
        wasm__lower_trap_op(t, op, wasm__lower_pack4(wasm__lower_dst(t, e.home), slot, upper, e.scale));
        wasm__lower_word(t, (uint32_t)e.imm | (offset << 32));
    } else {
        mode = wasm__lower_address(t, &e, offset, 16, &slot, &upper);
        slot = slot == WASM__NO_SLOT ? 0u : wasm__lower_use(t, slot, 0);
        wasm__lower_trap_op(t, WASM__OP_v128_load_m32_s + mode,
                            wasm__lower_pack(wasm__lower_dst(t, e.home), slot, upper));
        if (mode == WASM__MODE_M64G) wasm__lower_word(t, offset);
    }
    wasm__lower_vec_result(t, e.home);
}

static void wasm__lower_v128_store(wasm__lower_t* t, uint32_t memory, uint64_t offset) {
    wasm__operand_t v = wasm__lower_pop(t);
    wasm__operand_t e = wasm__lower_pop(t);
    uint32_t from_acc = t->acc.v128 == v.slot ? WASM__VEC_STORE_A : 0u;
    uint32_t value;
    uint32_t slot;
    uint32_t upper;
    uint32_t mode;

    if (memory != 0) {
        slot = wasm__lower_slot(t, &e);
        value = wasm__lower_use_v128(t, v.slot, 1);
        wasm__lower_address_op(t, memory, wasm__lower_use(t, slot, 0), offset, 16, 0);
        wasm__lower_op(t, WASM__OP_v128_store_p + from_acc, wasm__lower_pack(0, value, 0));
    } else if (wasm__lower_is_indexed(t, &e, offset, 16)) {
        uint32_t op = WASM__OP_v128_store_x32_ss + from_acc + (t->mem_64 ? 3u : 0u) +
                      wasm__lower_variant(t->acc.i, e.slot, e.index);

        value = wasm__lower_use_v128(t, v.slot, 0);
        slot = wasm__lower_use(t, e.slot, 1);
        wasm__lower_trap_op(t, op, wasm__lower_pack4(value, slot, wasm__lower_use(t, e.index, 2), e.scale));
        wasm__lower_word(t, (uint32_t)e.imm | (offset << 32));
    } else {
        mode = wasm__lower_address(t, &e, offset, 16, &slot, &upper);
        slot = slot == WASM__NO_SLOT ? 0u : wasm__lower_use(t, slot, 0);
        value = wasm__lower_use_v128(t, v.slot, 1);
        wasm__lower_trap_op(t, WASM__OP_v128_store_m32_s + from_acc + mode, wasm__lower_pack(slot, value, upper));
        if (mode == WASM__MODE_M64G) wasm__lower_word(t, offset);
    }
}

/* op is the first address mode of a load of width bytes that is no lane load. */
static void wasm__lower_vec_load(wasm__lower_t* t, uint32_t op, uint32_t width, uint32_t memory, uint64_t offset) {
    wasm__operand_t e = wasm__lower_pop(t);
    uint32_t slot = wasm__lower_slot(t, &e);
    uint32_t field = wasm__lower_use(t, slot, 0);

    if (wasm__lower_is_plain(t, memory, offset, width)) {
        op += (t->mem_64 ? WASM__MODE_M64 : WASM__MODE_M32) + (t->acc.i == slot);
        wasm__lower_trap_op(t, op, wasm__lower_pack(wasm__lower_dst(t, e.home), field, (uint32_t)offset));
    } else {
        wasm__lower_address_op(t, memory, field, offset, width, 0);
        wasm__lower_op(t, op + 4u, wasm__lower_dst(t, e.home));
    }
    wasm__lower_vec_result(t, e.home);
}

static void wasm__lower_lane_access(wasm__lower_t* t, uint32_t subop, uint32_t memory, uint64_t offset) {
    int is_store = subop >= 0x58;
    uint32_t size_log2 = subop & 3u;
    uint32_t op = (is_store ? WASM__OP_store_lane8_m32 : WASM__OP_load_lane8_m32) + size_log2 * 3u;
    uint32_t lane = (uint32_t)wasm__read_u8(&t->r) << size_log2;
    wasm__operand_t v = wasm__lower_pop(t);
    wasm__operand_t e = wasm__lower_pop(t);
    uint32_t slot = wasm__lower_slot(t, &e);
    uint32_t address = wasm__lower_use(t, slot, 0);
    uint32_t value = wasm__lower_use_v128(t, v.slot, 1);
    uint32_t w0 = is_store ? address : wasm__lower_dst(t, e.home);
    uint32_t w1 = is_store ? value : address;

    if (wasm__lower_is_plain(t, memory, offset, 1u << size_log2)) {
        wasm__lower_trap_op(t, op + (t->mem_64 != 0), wasm__lower_pack(w0, w1, (uint32_t)offset));
    } else {
        wasm__lower_address_op(t, memory, address, offset, 1u << size_log2, 0);
        wasm__lower_op(t, op + 2u, wasm__lower_pack(w0, w1, 0));
    }
    wasm__lower_word(t, is_store ? lane : value | (lane << 16));
    if (!is_store) wasm__lower_vec_result(t, e.home);
}

static void wasm__lower_simd_memory(wasm__lower_t* t, uint32_t subop) {
    wasm__memarg_t memarg;

    if (wasm__read_memarg(&t->r, &memarg) != WASM_OK) {
        t->r.malformed = 1;
        return;
    }
    if (subop >= 0x54 && subop <= 0x5B) {
        wasm__lower_lane_access(t, subop, memarg.memory_index, memarg.offset);
        return;
    }
    switch (subop) {
        case 0x00:
            wasm__lower_v128_load(t, memarg.memory_index, memarg.offset);
            break;
        case 0x0B:
            wasm__lower_v128_store(t, memarg.memory_index, memarg.offset);
            break;
#define WASM__VEC_CASE(n, code, bytes)                                                                     \
        case code:                                                                                         \
            wasm__lower_vec_load(t, WASM__OP_##n##_m32_s, bytes, memarg.memory_index, memarg.offset);      \
            break;
        WASM__OP_SIMD_LOADS(WASM__VEC_CASE)
#undef WASM__VEC_CASE
        default:
            break;
    }
}

/* Translates a lane extraction or replacement, from 0x15 to 0x22. */
static void wasm__lower_simd_lane(wasm__lower_t* t, uint32_t subop) {
    uint32_t lane = wasm__read_u8(&t->r);

    switch (subop) {
        case 0x15:
            wasm__lower_vec_lane(t, WASM__OP_lane_s8, lane, WASM__ACC_INT, 0);
            break;
        case 0x16:
            wasm__lower_vec_lane(t, WASM__OP_lane_u8, lane, WASM__ACC_INT, 8);
            break;
        case 0x17:
            wasm__lower_vec_set_lane(t, WASM__OP_set_lane8, lane, 0, NULL);
            break;
        case 0x18:
            wasm__lower_vec_lane(t, WASM__OP_lane_s16, lane * 2u, WASM__ACC_INT, 0);
            break;
        case 0x19:
            wasm__lower_vec_lane(t, WASM__OP_lane_u16, lane * 2u, WASM__ACC_INT, 16);
            break;
        case 0x1A:
            wasm__lower_vec_set_lane(t, WASM__OP_set_lane16, lane * 2u, 0, NULL);
            break;
        case 0x1B:
            wasm__lower_vec_lane(t, WASM__OP_lane_u32, lane * 4u, WASM__ACC_INT, 0);
            break;
        case 0x1C:
            wasm__lower_vec_set_lane(t, WASM__OP_set_lane32, lane * 4u, 0, NULL);
            break;
        case 0x1D:
            wasm__lower_vec_lane(t, WASM__OP_lane_u64, lane * 8u, WASM__ACC_INT, 0);
            break;
        case 0x1E:
            wasm__lower_vec_set_lane(t, WASM__OP_set_lane64, lane * 8u, 0, NULL);
            break;
        case 0x1F:
            wasm__lower_vec_lane(t, WASM__OP_lane_f32, lane * 4u, WASM__ACC_F32, 0);
            break;
        case 0x20:
            wasm__lower_vec_set_lane(t, WASM__OP_set_lane32, lane * 4u, WASM__OP_set_lane_f32_a, &t->acc.f32);
            break;
        case 0x21:
            wasm__lower_vec_lane(t, WASM__OP_lane_f64, lane * 8u, WASM__ACC_F64, 0);
            break;
        default:
            wasm__lower_vec_set_lane(t, WASM__OP_set_lane64, lane * 8u, WASM__OP_set_lane_f64_a, &t->acc.f64);
            break;
    }
}

/* Returns the subopcode whose op runs subop. *how receives what a binary op may do with its operands. */
static uint32_t wasm__lower_simd_alias(uint32_t subop, uint32_t* how) {
    *how = WASM__BIN_ORDERED;
    switch (subop) {
        case 0x25: /* the integer comparisons lt_s, lt_u, le_s, and le_u */
        case 0x26:
        case 0x29:
        case 0x2A:
        case 0x2F:
        case 0x30:
        case 0x33:
        case 0x34:
        case 0x39:
        case 0x3A:
        case 0x3D:
        case 0x3E:
            *how = WASM__BIN_SWAPPED;
            return subop + 2u;
        case 0x43: /* the float comparisons lt and le, and those of i64x2 */
        case 0x45:
        case 0x49:
        case 0x4B:
        case 0xD8:
        case 0xDA:
            *how = WASM__BIN_SWAPPED;
            return subop + 1u;
        case 0x23: /* eq and ne */
        case 0x24:
        case 0x2D:
        case 0x2E:
        case 0x37:
        case 0x38:
        case 0x41:
        case 0x42:
        case 0x47:
        case 0x48:
        case 0xD6:
        case 0xD7:
        case 0x4E: /* bitwise */
        case 0x50:
        case 0x51:
        case 0x6E: /* add, mul, min, max, avgr, and dot of integers */
        case 0x6F:
        case 0x70:
        case 0x76:
        case 0x77:
        case 0x78:
        case 0x79:
        case 0x7B:
        case 0x82:
        case 0x8E:
        case 0x8F:
        case 0x90:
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
        case 0xAE:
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
        case 0xCE:
        case 0xD5:
        case 0xDC:
        case 0xDD:
        case 0xDE:
        case 0xDF:
            *how = WASM__BIN_COMMUTES;
            return subop;
        case 0x100:
            return 0x0E;
        case 0x101:
        case 0x102:
            return subop - 0x101u + 0xF8u;
        case 0x103:
        case 0x104:
            return subop - 0x103u + 0xFCu;
        case 0x109:
        case 0x10A:
        case 0x10B:
        case 0x10C:
            return 0x52;
        case 0x10D:
        case 0x10E:
            return subop - 0x10Du + 0xE8u;
        case 0x10F:
        case 0x110:
            return subop - 0x10Fu + 0xF4u;
        case 0x111:
            *how = WASM__BIN_COMMUTES;
            return 0x82;
        default:
            return subop;
    }
}

WASM_PRIVATE void wasm__lower_simd(wasm__lower_t* t) {
    uint32_t how;
    uint32_t subop = wasm__lower_simd_alias(wasm__read_leb128_u32(&t->r), &how);

    if (subop <= 0x0B || (subop >= 0x54 && subop <= 0x5D)) {
        wasm__lower_simd_memory(t, subop);
        return;
    }
    if (subop >= 0x15 && subop <= 0x22) {
        wasm__lower_simd_lane(t, subop);
        return;
    }
    switch (subop) {
        case 0x0C:
            wasm__lower_guard(t);
            wasm__lower_vec_const(t, t->r.ptr, wasm__lower_next_home(t));
            t->r.ptr += 16;
            break;
        case 0x0D:
            wasm__lower_vec_shuffle(t, t->r.ptr);
            t->r.ptr += 16;
            break;
        case 0x0F:
        case 0x10:
        case 0x11:
        case 0x12:
        case 0x13:
        case 0x14:
            wasm__lower_vec_splat(t, subop);
            break;
#define WASM__VEC_CASE(n, code)                             \
        case code:                                          \
            wasm__lower_vec_bin(t, WASM__OP_##n##_ss, how); \
            break;
        WASM__OP_SIMD_BINS(WASM__VEC_CASE)
#undef WASM__VEC_CASE
#define WASM__VEC_CASE(n, code)                      \
        case code:                                   \
            wasm__lower_vec_un(t, WASM__OP_##n##_s); \
            break;
        WASM__OP_SIMD_UNS(WASM__VEC_CASE)
#undef WASM__VEC_CASE
#define WASM__VEC_CASE(n, code)                    \
        case code:                                 \
            wasm__lower_vec_tern(t, WASM__OP_##n); \
            break;
        WASM__OP_SIMD_TERNS(WASM__VEC_CASE)
#undef WASM__VEC_CASE
#define WASM__VEC_CASE(n, code)                                                           \
        case code:                                                                        \
            wasm__lower_vec_shift(t, WASM__OP_##n##_ss, WASM__VEC_SHIFT_BITS(code) - 1u); \
            break;
        WASM__OP_SIMD_SHIFTS(WASM__VEC_CASE)
#undef WASM__VEC_CASE
#define WASM__VEC_CASE(n, code)                                                    \
        case code:                                                                 \
            wasm__lower_vec_test(t, WASM__OP_##n##_s, wasm__simd_test_bits(code)); \
            break;
        WASM__OP_SIMD_TESTS(WASM__VEC_CASE)
#undef WASM__VEC_CASE
        default:
            t->r.malformed = 1;
            break;
    }
}
#undef WASM__VEC_STORE_A
