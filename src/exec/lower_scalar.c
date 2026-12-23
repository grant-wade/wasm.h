#include "lower_scalar.h"
#include "lower_locals.h"
#include "run.h"
#include "../internal/slot.h"
#include "../module.h"
#include "../portable.h"
#include <string.h>


/* Positions in ops.h's lists. */
enum {
    WASM__BIN_ADD,
    WASM__BIN_SUB,
    WASM__BIN_MUL,
    WASM__BIN_AND = 7,
    WASM__BIN_OR,
    WASM__BIN_XOR,
    WASM__BIN_SHL,
    WASM__BIN_SHR_U = 12,
    WASM__BIN_ROTL,
    WASM__BIN_ROTR
};
static const uint8_t wasm__int_cmp_inverse[10] = { 1, 0, 8, 9, 6, 7, 4, 5, 2, 3 };
static const uint8_t wasm__int_cmp_mirror[10] = { 0, 1, 4, 5, 2, 3, 8, 9, 6, 7 };

WASM_PRIVATE uint32_t wasm__lower_inverse_cmp(uint32_t cmp) {
    return wasm__int_cmp_inverse[cmp];
}

/* Whether the instruction after a push consumes it at once without writing its slot. */
static int wasm__lower_next_is_store(const wasm__lower_t* t) {
    return *t->r.ptr >= 0x36 && *t->r.ptr <= 0x3E;
}

static void wasm__lower_constant(wasm__lower_t* t, uint64_t bits) {
    uint8_t next = *t->r.ptr;

    if (!wasm__lower_next_is_store(t) && next != 0x6A && next != 0x7C) wasm__lower_guard(t);
    wasm__lower_push_const(t, bits);
}

static void wasm__lower_get_local(wasm__lower_t* t, uint32_t slot, uint32_t index) {
    uint32_t slots = wasm__valtype_slots(t->func->locals[index]);
    wasm__operand_t e;

    if (t->local_uses && t->local_uses[slot].is_forwarded) {
        if (!wasm__lower_next_is_store(t)) wasm__lower_guard(t);
        wasm__lower_push(t, t->local_uses[slot].value);
        return;
    }
    if (!t->init[index] && !wasm__lower_is_set_once(t, slot)) {
        if (t->zero_start == WASM__NO_SLOT || slot < t->zero_start) t->zero_start = slot;
        if (slot + slots > t->zero_end) t->zero_end = slot + slots;
    }
    if (!wasm__lower_next_is_store(t)) wasm__lower_guard(t);
    memset(&e, 0, sizeof(e));
    e.kind = WASM__E_LOCAL;
    e.slots = (uint8_t)slots;
    e.slot = slot;
    if (t->local_uses) e.bits = t->local_uses[slot].value.bits;
    wasm__lower_push(t, e);
}

static void wasm__lower_set_local(wasm__lower_t* t, uint32_t slot, uint32_t index, int is_tee) {
    wasm__operand_t v = wasm__lower_pop(t);
    uint32_t i;

    if (wasm__lower_forward(t, slot, &v)) {
        if (!is_tee) return;
        wasm__lower_guard(t);
        wasm__lower_push(t, v);
        return;
    }
    if (!t->init[index]) {
        t->init[index] = 1;
        t->init_log[t->num_init++] = index;
    }
    if (v.kind != WASM__E_LOCAL || v.slot != slot || v.dirty) {
        for (i = t->settled; i < t->sp; i++) {
            if (t->stack[i].kind != WASM__E_TEMP && wasm__lower_reads(&t->stack[i], slot))
                wasm__lower_settle(t, &t->stack[i]);
        }
        if (wasm__lower_end_copies(t, slot, &v)) {
        } else if (v.kind == WASM__E_TEMP && !v.dirty && t->last.kind != WASM__LAST_NONE && t->last.dst == v.slot) {
            uint32_t kind = t->last.kind;
            uint64_t* operands = &t->code[t->last.at + 1u];

            *operands = (*operands & ~(uint64_t)0xFFFFu) | slot;
            if (t->acc.i == v.slot) t->acc.i = WASM__NO_SLOT;
            if (t->acc.f64 == v.slot) t->acc.f64 = WASM__NO_SLOT;
            if (t->acc.f32 == v.slot) t->acc.f32 = WASM__NO_SLOT;
            wasm__lower_def(t, slot, t->last.cls);
            t->last.kind = kind == WASM__LAST_ADD ? (uint32_t)WASM__LAST_OTHER : kind;
        } else {
            wasm__lower_put(t, &v, slot);
        }
    }
    if (is_tee) {
        wasm__lower_guard(t);
        if (v.kind > WASM__E_CONST) v.bits = 0;
        if (v.kind != WASM__E_CONST) {
            v.kind = WASM__E_LOCAL;
            v.slot = slot;
            v.dirty = 0;
        }
        wasm__lower_push(t, v);
    }
}

static void wasm__lower_global(wasm__lower_t* t, uint32_t index, int is_set) {
    const wasm_global_t* global = &t->mod->globals[index];
    uint32_t dst = wasm__lower_next_home(t);
    int is_ref = global->type != WASM_TYPE_I32 && global->type != WASM_TYPE_I64 && global->type != WASM_TYPE_F32 &&
                 global->type != WASM_TYPE_F64;
    int is_64 = is_ref ? sizeof(uintptr_t) == 8u : global->type == WASM_TYPE_I64 || global->type == WASM_TYPE_F64;

    if (global->type == WASM_TYPE_V128) {
        if (is_set) {
            wasm__operand_t v = wasm__lower_pop(t);

            wasm__lower_op(t, WASM__OP_gset_v, wasm__lower_use_v128(t, wasm__lower_slot(t, &v), 0));
            wasm__lower_reloc(t, WASM__RELOC_CELL, index);
            return;
        }
        wasm__lower_guard(t);
        wasm__lower_op(t, WASM__OP_gget_v, wasm__lower_dst(t, dst));
        wasm__lower_reloc(t, WASM__RELOC_CELL, index);
        wasm__lower_def(t, dst, WASM__ACC_V128);
        wasm__lower_push_v128(t);
    } else if (!is_set) {
        uint32_t op = is_64 ? WASM__OP_gget64 : WASM__OP_gget32;

        wasm__lower_guard(t);
        if (global->type == WASM_TYPE_FUNCREF || global->type == WASM_TYPE_NOFUNC) op = WASM__OP_gget_func;
        wasm__lower_op(t, op, wasm__lower_dst(t, dst));
        wasm__lower_reloc(t, WASM__RELOC_CELL, index);
        wasm__lower_def(t, dst, WASM__ACC_INT);
        if ((global->type == WASM_TYPE_I32 || global->type == WASM_TYPE_I64) &&
            wasm__lower_set_last(t, WASM__LAST_GLOBAL)) {
            t->last.is_64 = is_64;
            t->last.cmp = index;
        }
        wasm__lower_push_temp(t);
    } else {
        wasm__operand_t v = wasm__lower_pop(t);
        int is_sum = v.kind == WASM__E_OFFSET && v.is_64 == is_64 && !is_ref;
        uint32_t slot = is_sum ? v.slot : wasm__lower_slot(t, &v);
        uint32_t field = wasm__lower_use(t, slot, 0);

        if (is_ref) {
            wasm__lower_op(t, WASM__OP_gset_ref, field);
            wasm__lower_reloc(t, WASM__RELOC_GLOBAL, index);
            wasm__lower_forget_floats(t);
            return;
        }
        if (!is_sum && t->last.kind == WASM__LAST_GLOBAL_SUM && t->last.dst == slot && t->last.cmp == index) {
            t->code[t->last.at] = wasm__op_word(is_64 ? WASM__OP_gadd64 : WASM__OP_gadd32);
            return;
        }
        if (is_sum)
            wasm__lower_op(t, is_64 ? WASM__OP_gset64_sum : WASM__OP_gset32_sum,
                           wasm__lower_pack(field, 0, (uint32_t)v.imm));
        else if (t->acc.i == slot)
            wasm__lower_op(t, is_64 ? WASM__OP_gset64_a : WASM__OP_gset32_a, field);
        else
            wasm__lower_op(t, is_64 ? WASM__OP_gset64_s : WASM__OP_gset32_s, field);
        wasm__lower_reloc(t, WASM__RELOC_CELL, index);
        if ((global->type == WASM_TYPE_I32 || global->type == WASM_TYPE_I64) &&
            wasm__lower_set_last(t, WASM__LAST_SET_GLOBAL)) {
            t->last.dst = WASM__NO_SLOT;
            t->last.is_64 = is_64;
            t->last.cmp = index;
            t->last.x = v;
            if (!is_sum) t->last.x.imm = 0;
        }
    }
}

WASM_PRIVATE int wasm__lower_read_entry(const wasm_module_t* mod, const wasm_func_t* func, wasm__frame_entry_t* entry) {
    static const uint8_t opcodes[2][3] = { { 0x41, 0x6B, 0x49 }, { 0x42, 0x7D, 0x54 } };
    const uint8_t* ops;
    wasm__reader_t r;
    uint64_t amount;

    r.ptr = func->code;
    r.end = func->code + func->code_len;
    r.malformed = 0;
    if (func->code_len < 24u || *r.ptr++ != 0x23) return 0;
    entry->global = wasm__read_leb128_u32(&r);
    if (entry->global >= mod->num_globals) return 0;
    entry->is_64 = mod->globals[entry->global].type == WASM_TYPE_I64;
    ops = opcodes[entry->is_64];
    if ((!entry->is_64 && mod->globals[entry->global].type != WASM_TYPE_I32) || *r.ptr++ != 0x22) return 0;
    entry->locals[0] = wasm__read_leb128_u32(&r);
    if (*r.ptr++ != ops[0]) return 0;
    amount = (uint64_t)wasm__read_leb128_i64(&r);
    entry->addend = 0u - amount;
    if (r.end - r.ptr < 3 || r.ptr[0] != ops[1] || r.ptr[1] != 0x22) return 0;
    r.ptr += 2;
    entry->locals[1] = wasm__read_leb128_u32(&r);
    if (*r.ptr++ != ops[0]) return 0;
    entry->limit = (uint64_t)wasm__read_leb128_i64(&r);
    if (r.end - r.ptr < 8 || r.ptr[0] != ops[2] || r.ptr[1] != 0x04 || r.ptr[2] != 0x40 || r.ptr[3] != 0x00 ||
        r.ptr[4] != 0x0B || r.ptr[5] != 0x20 || entry->locals[0] == entry->locals[1] || !wasm__lower_fits32(entry->addend))
        return 0;
    entry->trap_at = (uint32_t)(r.ptr + 3 - func->code);
    r.ptr += 6;
    if (wasm__read_leb128_u32(&r) != entry->locals[1] || *r.ptr++ != 0x24 ||
        wasm__read_leb128_u32(&r) != entry->global || r.malformed)
        return 0;
    entry->end = (uint32_t)(r.ptr - func->code);
    return 1;
}

/* Translates the start of the function t's reader is at the second byte of if wasm__lower_read_entry knows it; returns 0,
 * having done nothing, if not. */
static int wasm__lower_enter(wasm__lower_t* t) {
    wasm__frame_entry_t entry;
    uint32_t slots[2];
    uint32_t i;

    if (t->len != 0 || t->is_metered || t->gap != WASM__NO_SLOT || wasm__lower_plainly(t) ||
        t->r.ptr != t->func->code + 1 || !wasm__lower_read_entry(t->mod, t->func, &entry))
        return 0;
    for (i = 0; i < 2u; i++) {
        uint32_t index = entry.locals[i];

        if (!t->init[index]) t->init_log[t->num_init++] = index;
        t->init[index] = 1;
        slots[i] = t->local_slots ? t->local_slots[index] : index;
    }
    wasm__lower_mark(t, entry.trap_at);
    wasm__lower_op(t, entry.is_64 ? WASM__OP_enter64 : WASM__OP_enter32,
                   wasm__lower_pack(slots[0], slots[1], (uint32_t)entry.addend));
    wasm__lower_reloc(t, WASM__RELOC_CELL, entry.global);
    wasm__lower_word(t, entry.limit);
    wasm__lower_def(t, slots[1], WASM__ACC_INT);
    t->last.kind = WASM__LAST_NONE;
    t->r.ptr = t->func->code + entry.end;
    return 1;
}

static void wasm__lower_select(wasm__lower_t* t) {
    wasm__operand_t cond = wasm__lower_pop(t);
    wasm__operand_t y = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t slot_x = wasm__lower_clean_slot(t, &x);
    uint32_t slot_y = wasm__lower_clean_slot(t, &y);
    uint32_t slot_cond = wasm__lower_slot(t, &cond);

    if (x.slots == WASM__V128_SLOTS) {
        slot_x = wasm__lower_use_v128(t, slot_x, 0);
        slot_y = wasm__lower_use_v128(t, slot_y, 1);
        slot_cond = wasm__lower_use(t, slot_cond, 2);
        wasm__lower_op(t, WASM__OP_select_v, wasm__lower_pack4(wasm__lower_dst(t, x.home), slot_x, slot_y, slot_cond));
        wasm__lower_def(t, x.home, WASM__ACC_V128);
        wasm__lower_push_v128(t);
        return;
    }
    slot_x = wasm__lower_use(t, slot_x, 0);
    slot_y = wasm__lower_use(t, slot_y, 1);
    wasm__lower_op(t, WASM__OP_select_s + (t->acc.i == slot_cond),
                   wasm__lower_pack4(wasm__lower_dst(t, x.home), slot_x, slot_y, wasm__lower_use(t, slot_cond, 2)));
    wasm__lower_def(t, x.home, WASM__ACC_INT);
    wasm__lower_push_temp(t);
}

/* Adds more to the addend *imm of an operand of 64 or 32 bits; returns 0 if the sum is not a sign-extended 32-bit one. */
static int wasm__lower_add_imm(int is_64, uint64_t* imm, uint64_t more) {
    uint64_t sum = *imm + more;

    if (!is_64) sum = (uint64_t)(int64_t)(int32_t)(uint32_t)sum;
    if (!wasm__lower_fits32(sum)) return 0;
    *imm = sum;
    return 1;
}

/* As wasm__lower_pending_bin, for a sum. */
static int wasm__lower_pending_sum(wasm__lower_t* t, int is_64, wasm__operand_t base, wasm__operand_t index) {
    int is_scaled;

    if (base.kind == WASM__E_SCALED && index.kind != WASM__E_SCALED) {
        wasm__operand_t swap = base;

        base = index;
        index = swap;
    }
    is_scaled = index.kind == WASM__E_SCALED && index.is_64 == is_64;
    if (!is_scaled && is_64 != t->mem_64) return 0;
    if (!is_scaled) {
        if (index.kind != WASM__E_OFFSET || index.is_64 != is_64) {
            (void)wasm__lower_slot(t, &index);
            index.imm = 0;
        }
        index.index = index.slot;
        index.scale = 1;
    }
    if (base.kind > WASM__E_OFFSET || (base.kind == WASM__E_OFFSET &&
                                       (base.is_64 != is_64 || !wasm__lower_add_imm(is_64, &index.imm, base.imm))))
        wasm__lower_settle(t, &base);
    index.kind = WASM__E_INDEXED;
    index.slot = base.slot;
    index.is_64 = (uint8_t)is_64;
    index.dirty = 0;
    index.bits = 0;
    wasm__lower_push(t, index);
    return 1;
}

/* Returns how far e shifts its operand left or, if it is not such a shift of width bits, 0. */
static uint32_t wasm__lower_left_shift(const wasm__operand_t* e, uint32_t width) {
    uint32_t by;

    if (e->is_64 != (width == 64u)) return 0;
    if (e->kind == WASM__E_SHIFTED) return e->imm == WASM__SHIFT_LEFT ? e->scale : 0u;
    if (e->kind != WASM__E_SCALED || e->imm != 0) return 0;
    for (by = 0; (1u << by) < e->scale; by++) {
    }
    return (1u << by) == e->scale ? by : 0u;
}

/* As wasm__lower_pending_bin, for x | y that is a rotation, or x ^ y of a rotation, for which it emits an op. */
static int wasm__lower_rotation(wasm__lower_t* t, uint32_t bin, int is_64, wasm__operand_t x, wasm__operand_t y) {
    uint32_t width = is_64 ? 64u : 32u;
    uint32_t dst = x.home;
    uint32_t slot;
    uint32_t op;

    if (bin == WASM__BIN_OR) {
        uint32_t by;

        if (x.kind == WASM__E_SHIFTED && x.imm == WASM__SHIFT_RIGHT) {
            wasm__operand_t swap = x;

            x = y;
            y = swap;
        }
        by = wasm__lower_left_shift(&x, width);
        if (by == 0 || y.kind != WASM__E_SHIFTED || y.imm != WASM__SHIFT_RIGHT || y.is_64 != is_64 ||
            y.slot != x.index || by + y.scale != width)
            return 0;
        y.imm = WASM__SHIFT_ROTATE;
        y.scale = (uint16_t)by;
        wasm__lower_push(t, y);
        return 1;
    }
    if (x.kind == WASM__E_SHIFTED && x.imm == WASM__SHIFT_ROTATE && x.is_64 == is_64) {
        wasm__operand_t swap = x;

        x = y;
        y = swap;
    }
    if (y.kind != WASM__E_SHIFTED || y.imm != WASM__SHIFT_ROTATE || y.is_64 != is_64) return 0;
    slot = wasm__lower_slot(t, &x);
    op = (is_64 ? WASM__OP_i64_xor_rotl_ss : WASM__OP_i32_xor_rotl_ss) + (t->acc.i == slot);
    slot = wasm__lower_use(t, slot, 0);
    wasm__lower_op(t, op, wasm__lower_pack4(wasm__lower_dst(t, dst), slot, wasm__lower_use(t, y.slot, 1), y.scale));
    wasm__lower_def(t, dst, WASM__ACC_INT);
    wasm__lower_push_temp(t);
    return 1;
}

/* As wasm__lower_pending_bin, for a shift or rotation, a WASM__SHIFT_*, by less than the width. */
static int wasm__lower_pending_shift(wasm__lower_t* t, uint32_t shift, int is_64, wasm__operand_t x, uint32_t by) {
    if (x.kind > WASM__E_LOCAL || by == 0) return 0;
    x.kind = WASM__E_SHIFTED;
    x.index = x.slot;
    x.imm = shift;
    x.scale = (uint16_t)by;
    x.is_64 = (uint8_t)is_64;
    x.dirty = 0;
    x.bits = 0;
    wasm__lower_push(t, x);
    return 1;
}

/* Tries to leave x op y, for a width of 64 or 32 bits, as an operand no op computes yet; returns 0, having done nothing,
 * if it cannot. */
static int wasm__lower_pending_bin(wasm__lower_t* t, uint32_t bin, int is_64, wasm__operand_t x, wasm__operand_t y) {
    uint64_t imm = y.imm;

    if (y.kind != WASM__E_CONST && (bin == WASM__BIN_OR || bin == WASM__BIN_XOR))
        return wasm__lower_rotation(t, bin, is_64, x, y);
    if (y.kind != WASM__E_CONST) return bin == WASM__BIN_ADD && wasm__lower_pending_sum(t, is_64, x, y);
    if (bin == WASM__BIN_AND && x.bits > 0 && x.kind <= WASM__E_LOCAL && !x.dirty &&
        (~imm & ((UINT64_C(1) << x.bits) - 1u)) == 0 && (x.kind == WASM__E_LOCAL || x.home == wasm__lower_next_home(t))) {
        wasm__lower_push(t, x);
        return 1;
    }
    if ((bin == WASM__BIN_MUL || bin == WASM__BIN_SHL) &&
        (x.kind <= WASM__E_LOCAL || (x.kind == WASM__E_OFFSET && x.is_64 == is_64))) {
        uint32_t shift = (uint32_t)imm & (is_64 ? 63u : 31u);
        uint64_t scale = bin == WASM__BIN_MUL ? imm : shift < 16u ? UINT64_C(1) << shift : 0u;
        uint64_t addend = 0;

        if (bin == WASM__BIN_SHL && shift >= 16u) return wasm__lower_pending_shift(t, WASM__SHIFT_LEFT, is_64, x, shift);
        if (scale == 0 || scale > 0xFFFFu) return 0;
        if (x.kind == WASM__E_OFFSET && !wasm__lower_add_imm(is_64, &addend, x.imm * scale)) return 0;
        x.index = x.slot;
        x.scale = (uint16_t)scale;
        x.imm = addend;
        x.kind = WASM__E_SCALED;
        x.is_64 = (uint8_t)is_64;
        x.dirty = 0;
        x.bits = 0;
        wasm__lower_push(t, x);
        return 1;
    }
    if (bin >= WASM__BIN_SHR_U && bin <= WASM__BIN_ROTR) {
        uint32_t by = (uint32_t)(bin == WASM__BIN_ROTR ? 0u - imm : imm) & (is_64 ? 63u : 31u);

        return wasm__lower_pending_shift(t, bin == WASM__BIN_SHR_U ? WASM__SHIFT_RIGHT : WASM__SHIFT_ROTATE, is_64, x, by);
    }
    if (bin == WASM__BIN_ADD || bin == WASM__BIN_SUB) {
        if (bin == WASM__BIN_SUB) imm = 0u - imm;
        if (x.kind > WASM__E_CONST && x.kind != WASM__E_SHIFTED && x.is_64 == is_64) {
            if (!wasm__lower_add_imm(is_64, &x.imm, imm)) return 0;
            wasm__lower_push(t, x);
            return 1;
        }
        if (!wasm__lower_fits32(imm) || x.kind >= WASM__E_CONST) return 0;
        x.kind = WASM__E_OFFSET;
        x.bits = 0;
        x.imm = imm;
        x.is_64 = (uint8_t)is_64;
        x.dirty = 0;
        wasm__lower_push(t, x);
        return 1;
    }
    return 0;
}

/* op is an i32 or i64 binary or comparison opcode. */
static void wasm__lower_int_bin(wasm__lower_t* t, uint8_t op) {
    wasm__operand_t y = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    int is_cmp = op <= 0x5A;
    int is_64 = (op >= 0x51 && op <= 0x5A) || op >= 0x7C;
    uint32_t rel = op - (is_cmp ? (is_64 ? 0x51u : 0x46u) : (is_64 ? 0x7Cu : 0x6Au));
    int can_trap = !is_cmp && rel >= 3u && rel <= 6u;
    int commutes = !is_cmp && (rel == WASM__BIN_ADD || rel == WASM__BIN_MUL || (rel >= WASM__BIN_AND && rel <= WASM__BIN_XOR));
    uint32_t dst = x.home;
    uint32_t slot_x;
    uint32_t slot_y;
    uint32_t base;
    uint64_t operands;

    if (x.kind == WASM__E_CONST && y.kind == WASM__E_CONST) wasm__lower_settle(t, &x);
    if (x.kind == WASM__E_CONST && (commutes || is_cmp)) {
        wasm__operand_t swap = x;

        x = y;
        y = swap;
        if (is_cmp) rel = wasm__int_cmp_mirror[rel];
    }
    if (!is_64) {
        if (x.kind == WASM__E_CONST) x.imm = (uint64_t)(int64_t)(int32_t)(uint32_t)x.imm;
        if (y.kind == WASM__E_CONST) y.imm = (uint64_t)(int64_t)(int32_t)(uint32_t)y.imm;
    }
    if (!is_cmp && x.kind != WASM__E_CONST && wasm__lower_pending_bin(t, rel, is_64, x, y)) return;

    base = (is_cmp ? (is_64 ? WASM__OP_i64_eq_ss : WASM__OP_i32_eq_ss) : (is_64 ? WASM__OP_i64_add_ss : WASM__OP_i32_add_ss)) +
           rel * 6u;
    if (y.kind == WASM__E_CONST && wasm__lower_fits32(y.imm)) {
        slot_x = wasm__lower_slot(t, &x);
        base += 3u + (t->acc.i == slot_x);
        operands = wasm__lower_pack(0, wasm__lower_use(t, slot_x, 0), (uint32_t)y.imm);
    } else if (x.kind == WASM__E_CONST && wasm__lower_fits32(x.imm)) {
        slot_y = wasm__lower_slot(t, &y);
        base += 5u;
        operands = wasm__lower_pack(0, wasm__lower_use(t, slot_y, 0), (uint32_t)x.imm);
    } else {
        slot_x = wasm__lower_slot(t, &x);
        slot_y = wasm__lower_slot(t, &y);
        base += wasm__lower_variant(t->acc.i, slot_x, slot_y);
        slot_x = wasm__lower_use(t, slot_x, 0);
        operands = wasm__lower_pack4(0, slot_x, wasm__lower_use(t, slot_y, 1), 0);
    }
    operands |= wasm__lower_dst(t, dst);
    if (can_trap)
        wasm__lower_trap_op(t, base, operands);
    else
        wasm__lower_op(t, base, operands);
    wasm__lower_def(t, dst, WASM__ACC_INT);
    if (is_cmp) {
        if (wasm__lower_set_last(t, WASM__LAST_INT_CMP)) {
            t->last.cmp = rel;
            t->last.is_64 = is_64;
            t->last.x = x;
            t->last.y = y;
        }
        wasm__lower_push_temp(t);
        t->stack[t->sp - 1u].bits = 1;
    } else if (!is_64 && rel == WASM__BIN_AND && y.kind == WASM__E_CONST) {
        uint32_t mask = (uint32_t)y.imm;

        if (mask <= 0xFFFFu && wasm__lower_set_last(t, WASM__LAST_AND)) {
            t->last.x = x;
            t->last.y = y;
        }
        wasm__lower_push_temp(t);
        if ((mask & (mask + 1u)) == 0 && mask < 0xFFFFFFu) t->stack[t->sp - 1u].bits = (uint8_t)wasm__popcnt32(mask);
    } else {
        wasm__lower_push_temp(t);
    }
}

static void wasm__lower_eqz(wasm__lower_t* t, int is_64) {
    const wasm__operand_t* e = &t->stack[t->sp - 1u];

    if (!is_64 && e->kind == WASM__E_TEMP && t->last.kind == WASM__LAST_INT_CMP && t->last.dst == e->slot) {
        uint32_t inverse = wasm__int_cmp_inverse[t->last.cmp];
        uint32_t first = t->last.is_64 ? WASM__OP_i64_eq_ss : WASM__OP_i32_eq_ss;
        uint32_t v;

        for (v = 0; v < 6u; v++) {
            if (t->code[t->last.at] != wasm__op_word(first + t->last.cmp * 6u + v)) continue;
            t->code[t->last.at] = wasm__op_word(first + inverse * 6u + v);
            t->last.cmp = inverse;
            return;
        }
    }
    if (!is_64 && e->kind == WASM__E_TEMP && t->last.kind == WASM__LAST_REF_TEST && t->last.dst == e->slot) {
        t->code[t->last.at + 1u] ^= (uint64_t)WASM__TEST_INVERT << 32;
        t->last.ref.spec ^= WASM__TEST_INVERT;
        return;
    }
    wasm__lower_push_const(t, 0);
    wasm__lower_int_bin(t, is_64 ? 0x51 : 0x46);
}

/* base is the _ss variant of the op; cmp its position among the comparisons if is_cmp. */
static void wasm__lower_float_bin(wasm__lower_t* t, uint32_t base, wasm__acc_class_t cls, int is_cmp, uint32_t cmp) {
    wasm__operand_t y = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    const wasm__operand_t* imm = NULL;
    uint32_t acc;
    uint32_t dst = x.home;

    if (x.kind == WASM__E_CONST && y.kind == WASM__E_CONST) wasm__lower_settle(t, &x);
    if (x.kind == WASM__E_CONST || y.kind == WASM__E_CONST) {
        wasm__operand_t* e = x.kind == WASM__E_CONST ? &y : &x;
        uint32_t slot = wasm__lower_slot(t, e);

        imm = e == &x ? &y : &x;
        acc = cls == WASM__ACC_F64 ? t->acc.f64 : t->acc.f32;
        base += imm == &x ? 5u : acc == slot ? 4u : 3u;
        slot = wasm__lower_use(t, slot, 0);
        wasm__lower_op(t, base, wasm__lower_pack(wasm__lower_dst(t, dst), slot,
                                                 cls == WASM__ACC_F32 ? (uint32_t)imm->imm : 0u));
        if (cls == WASM__ACC_F64) wasm__lower_word(t, imm->imm);
    } else {
        uint32_t slot_x = wasm__lower_slot(t, &x);
        uint32_t slot_y = wasm__lower_slot(t, &y);

        acc = cls == WASM__ACC_F64 ? t->acc.f64 : t->acc.f32;
        base += wasm__lower_variant(acc, slot_x, slot_y);
        slot_x = wasm__lower_use(t, slot_x, 0);
        slot_y = wasm__lower_use(t, slot_y, 1);
        wasm__lower_op(t, base, wasm__lower_pack4(wasm__lower_dst(t, dst), slot_x, slot_y, 0));
    }
    wasm__lower_def(t, dst, is_cmp ? WASM__ACC_INT : cls);
    if (is_cmp && !imm && wasm__lower_set_last(t, WASM__LAST_FLT_CMP)) {
        t->last.cmp = cmp;
        t->last.is_64 = cls == WASM__ACC_F64;
        t->last.x = x;
        t->last.y = y;
    }
    wasm__lower_push_temp(t);
}

/* op is the _s variant. */
static void wasm__lower_unary(wasm__lower_t* t, uint32_t op, wasm__acc_class_t from, wasm__acc_class_t to,
                              int can_trap) {
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t slot = wasm__lower_slot(t, &x);
    uint32_t acc = from == WASM__ACC_INT ? t->acc.i : from == WASM__ACC_F64 ? t->acc.f64 : t->acc.f32;
    uint64_t operands;

    op += acc == slot;
    slot = wasm__lower_use(t, slot, 0);
    operands = wasm__lower_pack(wasm__lower_dst(t, x.home), slot, 0);
    if (can_trap)
        wasm__lower_trap_op(t, op, operands);
    else
        wasm__lower_op(t, op, operands);
    wasm__lower_def(t, x.home, to);
    wasm__lower_push_temp(t);
}

WASM_PRIVATE void wasm__lower_trunc_sat(wasm__lower_t* t, uint32_t subop) {
    wasm__lower_unary(t, WASM__OP_i32_sat_f32_s_s + subop * 2u, (subop & 2u) ? WASM__ACC_F64 : WASM__ACC_F32,
                      WASM__ACC_INT, 0);
}

WASM_PRIVATE void wasm__lower_wide_arithmetic(wasm__lower_t* t, uint32_t subop) {
    uint32_t count = subop <= 0x14 ? 4u : 2u;
    uint32_t field[4] = { 0, 0, 0, 0 };
    wasm__operand_t operands[4];
    uint32_t dst;
    uint32_t i;

    for (i = count; i-- > 0;) operands[i] = wasm__lower_pop(t);
    for (i = 0; i < count; i++) (void)wasm__lower_slot(t, &operands[i]);
    for (i = 0; i < count; i++) {
        field[i] = wasm__lower_position(t, operands[i].slot);
        if (field[i] > 0xFFFFu) {
            wasm__lower_op(t, WASM__OP_get_wide, wasm__lower_pack(t->gap + i, 0, field[i]));
            field[i] = t->gap + i;
        }
    }
    dst = operands[0].home;
    wasm__lower_op(t, WASM__OP_add128 + (subop - 0x13u),
                   wasm__lower_pack4(wasm__lower_dst(t, dst), field[0], field[1], field[2]));
    if (count == 4) wasm__lower_word(t, field[3]);
    wasm__lower_def(t, dst, WASM__ACC_V128);
    t->acc.v128 = WASM__NO_SLOT;
    t->last.kind = WASM__LAST_NONE;
    wasm__lower_push_temp(t);
    wasm__lower_push_temp(t);
}

/* op is a unary numeric opcode, not one that keeps the bits of its operand. */
static void wasm__lower_numeric_unary(wasm__lower_t* t, uint8_t op) {
    uint32_t to = 0;

    if (op >= 0x67 && op <= 0x69)
        to = WASM__OP_i32_clz_s + (op - 0x67u) * 2u;
    else if (op >= 0x79 && op <= 0x7B)
        to = WASM__OP_i64_clz_s + (op - 0x79u) * 2u;
    else if (op == 0xC0 || op == 0xC1)
        to = WASM__OP_i32_ext8_s + (op - 0xC0u) * 2u;
    else if (op >= 0xC2 && op <= 0xC4)
        to = WASM__OP_i64_ext8_s + (op - 0xC2u) * 2u;
    else if (op == 0xAC)
        to = WASM__OP_i64_ext32_s;
    if (to != 0)
        wasm__lower_unary(t, to, WASM__ACC_INT, WASM__ACC_INT, 0);
    else if (op >= 0x8B && op <= 0x91)
        wasm__lower_unary(t, WASM__OP_f32_abs_s + (op - 0x8Bu) * 2u, WASM__ACC_F32, WASM__ACC_F32, 0);
    else if (op >= 0x99 && op <= 0x9F)
        wasm__lower_unary(t, WASM__OP_f64_abs_s + (op - 0x99u) * 2u, WASM__ACC_F64, WASM__ACC_F64, 0);
    else if (op >= 0xA8 && op <= 0xAB)
        wasm__lower_unary(t, WASM__OP_i32_trunc_f32_s_s + (op - 0xA8u) * 2u, op <= 0xA9 ? WASM__ACC_F32 : WASM__ACC_F64,
                          WASM__ACC_INT, 1);
    else if (op >= 0xAE && op <= 0xB1)
        wasm__lower_unary(t, WASM__OP_i64_trunc_f32_s_s + (op - 0xAEu) * 2u, op <= 0xAF ? WASM__ACC_F32 : WASM__ACC_F64,
                          WASM__ACC_INT, 1);
    else if (op >= 0xB2 && op <= 0xB6)
        wasm__lower_unary(t, WASM__OP_f32_conv_i32_s_s + (op - 0xB2u) * 2u, op == 0xB6 ? WASM__ACC_F64 : WASM__ACC_INT,
                          WASM__ACC_F32, 0);
    else
        wasm__lower_unary(t, WASM__OP_f64_conv_i32_s_s + (op - 0xB7u) * 2u, op == 0xBB ? WASM__ACC_F32 : WASM__ACC_INT,
                          WASM__ACC_F64, 0);
}

WASM_PRIVATE void wasm__lower_scalar(wasm__lower_t* t, uint8_t op) {
    switch (op) {
        case 0x1A:
            (void)wasm__lower_pop(t);
            break;
        case 0x1B:
        case 0x1C:
            wasm__skip_immediates(op, &t->r);
            wasm__lower_select(t);
            break;
        case 0x20:
        case 0x21:
        case 0x22: {
            uint32_t index = wasm__read_leb128_u32(&t->r);
            uint32_t slot = t->local_slots ? t->local_slots[index] : index;

            if (op == 0x20)
                wasm__lower_get_local(t, slot, index);
            else
                wasm__lower_set_local(t, slot, index, op == 0x22);
            break;
        }
        case 0x23:
            if (wasm__lower_enter(t)) break;
            /* fall through */
        case 0x24:
            wasm__lower_global(t, wasm__read_leb128_u32(&t->r), op == 0x24);
            break;
        case 0x41:
            wasm__lower_constant(t, (uint32_t)wasm__read_leb128_i32(&t->r));
            break;
        case 0x42:
            wasm__lower_constant(t, (uint64_t)wasm__read_leb128_i64(&t->r));
            break;
        case 0x43: {
            uint32_t bits = wasm__load_le32(t->r.ptr);

            t->r.ptr += 4;
            wasm__lower_constant(t, bits);
            break;
        }
        case 0x44: {
            uint64_t bits = wasm__load_le64(t->r.ptr);

            t->r.ptr += 8;
            wasm__lower_constant(t, bits);
            break;
        }
        case 0x45:
        case 0x50:
            wasm__lower_eqz(t, op == 0x50);
            break;
        case 0xA7: { /* i32.wrap_i64 */
            wasm__operand_t* e = &t->stack[t->sp - 1u];

            if (e->kind > WASM__E_CONST) wasm__lower_settle(t, e);
            if (e->kind == WASM__E_CONST)
                e->imm = (uint32_t)e->imm;
            else if (e->bits == 0)
                e->dirty = 1;
            break;
        }
        case 0xAD: /* i64.extend_i32_u and the reinterpretations keep the slot */
        case 0xBC:
        case 0xBD:
        case 0xBE:
        case 0xBF: {
            wasm__operand_t* e = &t->stack[t->sp - 1u];

            if (e->dirty || e->kind > WASM__E_CONST) wasm__lower_settle(t, e);
            break;
        }
        case 0xD0: { /* A reference must not be left as WASM__E_CONST: stack maps name its own slot. */
            uint32_t dst = wasm__lower_next_home(t);

            wasm__skip_immediates(op, &t->r);
            wasm__lower_guard(t);
            wasm__lower_op(t, WASM__OP_const32, wasm__lower_dst(t, dst));
            wasm__lower_def(t, dst, WASM__ACC_INT);
            wasm__lower_push_temp(t);
            break;
        }
        case 0xD1:
            wasm__lower_push_const(t, 0);
            wasm__lower_int_bin(t, 0x51);
            break;
        case 0xD2: {
            static const wasm_valtype_t type = WASM_TYPE_FUNCREF;

            wasm__lower_c_op(t, WASM__OP_ref_func, 0, wasm__read_leb128_u32(&t->r));
            wasm__lower_c_results(t, 0, &type, 1);
            break;
        }
        default:
            if (op >= 0x5B && op <= 0x60)
                wasm__lower_float_bin(t, WASM__OP_f32_eq_ss + (op - 0x5Bu) * 6u, WASM__ACC_F32, 1, op - 0x5Bu);
            else if (op >= 0x61 && op <= 0x66)
                wasm__lower_float_bin(t, WASM__OP_f64_eq_ss + (op - 0x61u) * 6u, WASM__ACC_F64, 1, op - 0x61u);
            else if (op >= 0x92 && op <= 0x98)
                wasm__lower_float_bin(t, WASM__OP_f32_add_ss + (op - 0x92u) * 6u, WASM__ACC_F32, 0, 0);
            else if (op >= 0xA0 && op <= 0xA6)
                wasm__lower_float_bin(t, WASM__OP_f64_add_ss + (op - 0xA0u) * 6u, WASM__ACC_F64, 0, 0);
            else if (op <= 0x5A || (op >= 0x6A && op <= 0x78) || (op >= 0x7C && op <= 0x8A))
                wasm__lower_int_bin(t, op);
            else
                wasm__lower_numeric_unary(t, op);
            break;
    }
}
