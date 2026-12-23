#include "lower.h"
#include "lower_atomic.h"
#include "lower_bulk.h"
#include "lower_cont.h"
#include "lower_control.h"
#include "lower_exceptions.h"
#include "lower_gc.h"
#include "lower_locals.h"
#include "lower_memory.h"
#include "lower_scalar.h"
#include "lower_simd.h"
#include "run.h"
#include "../internal/alloc.h"
#include "../internal/slot.h"
#include "../memory_internal.h"
#include "../module.h"
#include "../runtime.h"
#include "../types/canonical.h"
#include <string.h>


/* Words of the longest op, not counting the targets of a br_table. */
#define WASM__MAX_OP_WORDS 6u
/* Slots an op's 16-bit field can name. */
#define WASM__FIELD_SLOTS 65536u
/* Operands from the top that may name slots other than their own, which bounds the search for one. */
#define WASM__PENDING_WINDOW 32u

WASM_PRIVATE int wasm__lower_reserve(wasm__lower_t* t, void** buf, uint32_t* cap, uint32_t need, size_t size) {
    uint32_t new_cap = *cap ? *cap : 32u;
    void* grown;

    if (need <= *cap) return 1;
    while (new_cap < need) {
        if (new_cap > UINT32_MAX / 2u) {
            t->failed = 1;
            return 0;
        }
        new_cap *= 2u;
    }
    grown = wasm__realloc_array(t->allocator, *buf, new_cap, size);
    if (!grown) {
        t->failed = 1;
        return 0;
    }
    *buf = grown;
    *cap = new_cap;
    return 1;
}

WASM_PRIVATE uint64_t wasm__lower_pack(uint32_t w0, uint32_t w1, uint32_t upper) {
    return (uint64_t)(w0 & 0xFFFFu) | ((uint64_t)(w1 & 0xFFFFu) << 16) | ((uint64_t)upper << 32);
}

WASM_PRIVATE uint64_t wasm__lower_pack4(uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3) {
    return wasm__lower_pack(w0, w1, (w2 & 0xFFFFu) | (w3 << 16));
}

WASM_PRIVATE void wasm__lower_word(wasm__lower_t* t, uint64_t word) {
    if (t->len == t->code_cap) {
        void* code = t->code;

        if (!wasm__lower_reserve(t, &code, &t->code_cap, t->len + 1u, sizeof(*t->code))) return;
        t->code = (uint64_t*)code;
    }
    t->code[t->len++] = word;
}

WASM_PRIVATE void wasm__lower_reloc(wasm__lower_t* t, uint32_t kind, uint32_t index) {
    void* relocs = t->relocs;

    if (!wasm__lower_reserve(t, &relocs, &t->relocs_cap, t->num_relocs + 1u, sizeof(*t->relocs))) return;
    t->relocs = (wasm__reloc_t*)relocs;
    t->relocs[t->num_relocs].word = t->len;
    t->relocs[t->num_relocs].kind = kind;
    t->relocs[t->num_relocs++].index = index;
    wasm__lower_word(t, wasm__reloc_value(t->mod, kind, index));
}

/* After a failure, ops overwrite the start of the buffer, which later patches of the last op may still reach. */
WASM_PRIVATE void wasm__lower_op(wasm__lower_t* t, uint32_t op, uint64_t operands) {
    if (t->code_cap - t->len < WASM__MAX_OP_WORDS) {
        void* code = t->code;

        if (wasm__lower_reserve(t, &code, &t->code_cap, t->len + WASM__MAX_OP_WORDS, sizeof(*t->code)))
            t->code = (uint64_t*)code;
        else
            t->len = 0;
    }
    t->last.kind = WASM__LAST_NONE;
    t->last.at = t->len;
    t->last.before = t->acc;
    t->last.marks = t->num_offsets;
    wasm__lower_word(t, wasm__op_word(op));
    wasm__lower_word(t, operands);
}

WASM_PRIVATE void wasm__lower_mark(wasm__lower_t* t, uint32_t offset) {
    void* offsets = t->offsets;

    if (!wasm__lower_reserve(t, &offsets, &t->offsets_cap, t->num_offsets * 2u + 2u, sizeof(*t->offsets))) return;
    t->offsets = (uint32_t*)offsets;
    t->offsets[t->num_offsets * 2u] = t->len;
    t->offsets[t->num_offsets * 2u + 1u] = offset;
    t->num_offsets++;
}

WASM_PRIVATE void wasm__lower_trap_op(wasm__lower_t* t, uint32_t op, uint64_t operands) {
    uint32_t marks = t->num_offsets;

    wasm__lower_mark(t, t->at);
    wasm__lower_op(t, op, operands);
    t->last.marks = marks;
}

WASM_PRIVATE uint32_t wasm__lower_position(const wasm__lower_t* t, uint32_t slot) {
    return slot < t->gap ? slot : slot + WASM__WIDE_SCRATCH;
}

WASM_PRIVATE uint32_t wasm__lower_use(wasm__lower_t* t, uint32_t slot, uint32_t k) {
    uint32_t position = wasm__lower_position(t, slot);

    if (position < WASM__FIELD_SLOTS) return position;
    wasm__lower_op(t, WASM__OP_get_wide, wasm__lower_pack(t->gap + k * 2u, 0, position));
    return t->gap + k * 2u;
}

WASM_PRIVATE uint32_t wasm__lower_use_v128(wasm__lower_t* t, uint32_t slot, uint32_t k) {
    uint32_t field = wasm__lower_use(t, slot, k);

    if (wasm__lower_position(t, slot) >= WASM__FIELD_SLOTS)
        wasm__lower_op(t, WASM__OP_get_wide, wasm__lower_pack(field + 1u, 0, wasm__lower_position(t, slot) + 1u));
    return field;
}

WASM_PRIVATE uint32_t wasm__lower_dst(wasm__lower_t* t, uint32_t slot) {
    uint32_t position = wasm__lower_position(t, slot);

    if (position < WASM__FIELD_SLOTS) return position;
    t->put_from = position;
    return t->gap;
}

WASM_PRIVATE void wasm__lower_def(wasm__lower_t* t, uint32_t slot, wasm__acc_class_t cls) {
    if (t->gap != WASM__NO_SLOT || wasm__lower_plainly(t)) {
        if (t->put_from != WASM__NO_SLOT) {
            wasm__lower_op(t, WASM__OP_put_wide, wasm__lower_pack(t->gap, 0, t->put_from));
            if (cls == WASM__ACC_V128)
                wasm__lower_op(t, WASM__OP_put_wide, wasm__lower_pack(t->gap + 1u, 0, t->put_from + 1u));
        }
        t->put_from = WASM__NO_SLOT;
        wasm__lower_forget(t);
        return;
    }
    t->last.kind = WASM__LAST_OTHER;
    t->last.dst = slot;
    t->last.cls = cls;
    if (t->acc.i == slot) t->acc.i = WASM__NO_SLOT;
    if (t->acc.f64 == slot) t->acc.f64 = WASM__NO_SLOT;
    if (t->acc.f32 == slot) t->acc.f32 = WASM__NO_SLOT;
    if (t->acc.v128 == slot || t->acc.v128 + 1u == slot) t->acc.v128 = WASM__NO_SLOT;
    if (cls == WASM__ACC_V128) {
#if WASM__VEC_ACC
        t->acc.v128 = slot;
#endif
        if (t->acc.i == slot + 1u) t->acc.i = WASM__NO_SLOT;
        if (t->acc.f64 == slot + 1u) t->acc.f64 = WASM__NO_SLOT;
        if (t->acc.f32 == slot + 1u) t->acc.f32 = WASM__NO_SLOT;
    }
    if (cls == WASM__ACC_INT) t->acc.i = slot;
    if (cls == WASM__ACC_F64) t->acc.f64 = slot;
    if (cls == WASM__ACC_F32) t->acc.f32 = slot;
}

WASM_PRIVATE int wasm__lower_set_last(wasm__lower_t* t, uint32_t kind) {
    if (t->gap != WASM__NO_SLOT || wasm__lower_plainly(t)) return 0;
    t->last.kind = kind;
    return 1;
}

WASM_PRIVATE void wasm__lower_undo(wasm__lower_t* t) {
    t->len = t->last.at;
    t->acc = t->last.before;
    t->num_offsets = t->last.marks;
    while (t->num_relocs > 0 && t->relocs[t->num_relocs - 1u].word >= t->len) t->num_relocs--;
}

WASM_PRIVATE int wasm__lower_loads_base(const wasm__lower_t* t, const wasm__operand_t* e) {
    return t->load.op.kind != WASM__LAST_NONE && t->load.op.at + 2u == t->len && t->load.op.dst == e->slot &&
           e->slot >= t->num_local_slots && e->index != e->slot && t->load.load == (e->is_64 ? 1u : 0u) &&
           e->is_64 == t->mem_64;
}

WASM_PRIVATE void wasm__lower_replace_load(wasm__lower_t* t, uint32_t op, uint64_t operands) {
    uint32_t at = t->at;

    t->last = t->load.op;
    wasm__lower_undo(t);
    t->at = t->load.instruction;
    wasm__lower_trap_op(t, op, operands);
    wasm__lower_word(t, t->load.addend | ((uint64_t)t->load.offset << 32));
    t->at = at;
    t->load.op.kind = WASM__LAST_NONE;
}

WASM_PRIVATE void wasm__lower_forget(wasm__lower_t* t) {
    t->acc.i = t->acc.f64 = t->acc.f32 = t->acc.v128 = WASM__NO_SLOT;
    t->last.kind = WASM__LAST_NONE;
    t->add.kind = WASM__LAST_NONE;
    t->load.op.kind = WASM__LAST_NONE;
}

WASM_PRIVATE void wasm__lower_forget_floats(wasm__lower_t* t) {
    t->acc.f64 = t->acc.f32 = t->acc.v128 = WASM__NO_SLOT;
}

WASM_PRIVATE void wasm__lower_end_charge(wasm__lower_t* t) {
    t->charge = WASM__NO_SLOT;
}

WASM_PRIVATE void wasm__lower_charge_more(wasm__lower_t* t, uint64_t units) {
    if (t->charge != WASM__NO_SLOT) t->code[t->charge] += units;
}

WASM_PRIVATE uint32_t wasm__lower_next_home(const wasm__lower_t* t) {
    return t->sp > 0 ? t->stack[t->sp - 1u].home + t->stack[t->sp - 1u].slots : t->num_local_slots;
}

WASM_PRIVATE int wasm__lower_reads(const wasm__operand_t* e, uint32_t slot) {
    if (e->kind == WASM__E_CONST) return 0;
    if (e->kind == WASM__E_SCALED) return e->index == slot;
    return e->slot == slot || (e->kind == WASM__E_INDEXED && e->index == slot);
}

WASM_PRIVATE void wasm__lower_guard(wasm__lower_t* t) {
    wasm__operand_t* top;

    if (t->sp == 0) return;
    top = &t->stack[t->sp - 1u];
    if (top->kind > WASM__E_CONST && wasm__lower_reads(top, wasm__lower_next_home(t))) wasm__lower_settle(t, top);
}

WASM_PRIVATE wasm__operand_t wasm__lower_pop(wasm__lower_t* t) {
    t->sp--;
    if (t->settled > t->sp) t->settled = t->sp;
    return t->stack[t->sp];
}

/* Returns whether e, not yet computed, reads an operand slot that a push may overwrite unseen by wasm__lower_guard. */
static int wasm__lower_reads_far(const wasm__operand_t* e) {
    if (e->kind <= WASM__E_CONST) return 0;
    return (e->kind != WASM__E_SCALED && e->slot > e->home + 1u) || (e->kind != WASM__E_OFFSET && e->index > e->home + 1u);
}

WASM_PRIVATE void wasm__lower_push(wasm__lower_t* t, wasm__operand_t e) {
    e.home = wasm__lower_next_home(t);
    t->stack[t->sp++] = e;
    if (wasm__lower_reads_far(&t->stack[t->sp - 1u])) wasm__lower_settle(t, &t->stack[t->sp - 1u]);
    if (t->sp - t->settled > WASM__PENDING_WINDOW) {
        wasm__operand_t* oldest = &t->stack[t->settled++];

        if (oldest->kind == WASM__E_LOCAL || oldest->kind > WASM__E_CONST) wasm__lower_settle(t, oldest);
    }
}

WASM_PRIVATE void wasm__lower_push_temp(wasm__lower_t* t) {
    wasm__operand_t e;

    memset(&e, 0, sizeof(e));
    e.slots = 1;
    e.slot = wasm__lower_next_home(t);
    wasm__lower_push(t, e);
}

WASM_PRIVATE void wasm__lower_push_v128(wasm__lower_t* t) {
    wasm__operand_t e;

    memset(&e, 0, sizeof(e));
    e.slots = WASM__V128_SLOTS;
    e.slot = wasm__lower_next_home(t);
    wasm__lower_push(t, e);
}

WASM_PRIVATE void wasm__lower_push_const(wasm__lower_t* t, uint64_t bits) {
    wasm__operand_t e;

    memset(&e, 0, sizeof(e));
    e.kind = WASM__E_CONST;
    e.slots = 1;
    e.imm = bits;
    wasm__lower_push(t, e);
}

WASM_PRIVATE void wasm__lower_push_types(wasm__lower_t* t, const wasm_valtype_t* types, uint32_t count) {
    uint32_t i;

    for (i = 0; i < count; i++) {
        if (types[i] == WASM_TYPE_V128)
            wasm__lower_push_v128(t);
        else
            wasm__lower_push_temp(t);
    }
}

WASM_PRIVATE uint32_t wasm__lower_variant(uint32_t acc, uint32_t x, uint32_t y) {
    if (acc == WASM__NO_SLOT) return 0;
    return acc == x ? 1u : acc == y ? 2u : 0u;
}

WASM_PRIVATE int wasm__lower_fits32(uint64_t v) {
    return v + UINT64_C(0x80000000) <= UINT64_C(0xFFFFFFFF);
}

WASM_PRIVATE int wasm__lower_fits16(int64_t v) {
    return v >= -32768 && v <= 32767;
}

WASM_PRIVATE void wasm__lower_put(wasm__lower_t* t, const wasm__operand_t* e, uint32_t dst) {
    uint32_t x;
    uint32_t y;

    if (e->slots == WASM__V128_SLOTS) {
        if (e->slot == dst) return;
        x = wasm__lower_use_v128(t, e->slot, 0);
        wasm__lower_op(t, WASM__OP_mov_v, wasm__lower_pack(wasm__lower_dst(t, dst), x, 0));
        wasm__lower_def(t, dst, WASM__ACC_V128);
        return;
    }
    switch (e->kind) {
        case WASM__E_CONST:
            if (wasm__lower_fits32(e->imm)) {
                wasm__lower_op(t, WASM__OP_const32, wasm__lower_pack(wasm__lower_dst(t, dst), 0, (uint32_t)e->imm));
                wasm__lower_def(t, dst, WASM__ACC_INT);
                (void)wasm__lower_set_last(t, WASM__LAST_CONST);
                return;
            }
            wasm__lower_op(t, WASM__OP_const64, wasm__lower_dst(t, dst));
            wasm__lower_word(t, e->imm);
            break;
        case WASM__E_OFFSET:
            if (t->last.kind == WASM__LAST_GLOBAL && t->last.dst == e->slot && t->last.is_64 == e->is_64 &&
                e->slot >= t->num_local_slots) {
                t->acc = t->last.before;
                t->code[t->last.at] = wasm__op_word(e->is_64 ? WASM__OP_gget64_add : WASM__OP_gget32_add);
                t->code[t->last.at + 1u] = wasm__lower_pack(dst, 0, (uint32_t)e->imm);
                wasm__lower_def(t, dst, WASM__ACC_INT);
                (void)wasm__lower_set_last(t, WASM__LAST_GLOBAL_SUM);
                return;
            }
            x = wasm__lower_use(t, e->slot, 0);
            wasm__lower_op(t, (e->is_64 ? WASM__OP_i64_add_si : WASM__OP_i32_add_si) + (t->acc.i == e->slot),
                           wasm__lower_pack(wasm__lower_dst(t, dst), x, (uint32_t)e->imm));
            wasm__lower_def(t, dst, WASM__ACC_INT);
            if (dst == e->slot && wasm__lower_fits16((int64_t)e->imm) && wasm__lower_set_last(t, WASM__LAST_ADD)) {
                t->last.is_64 = e->is_64;
                t->last.x = *e;
                t->add = t->last;
            }
            return;
        case WASM__E_SHIFTED: {
            static const uint32_t ops[2][3] = { { WASM__OP_i32_shl_si, WASM__OP_i32_shr_u_si, WASM__OP_i32_rotl_si },
                                                { WASM__OP_i64_shl_si, WASM__OP_i64_shr_u_si, WASM__OP_i64_rotl_si } };

            x = wasm__lower_use(t, e->slot, 0);
            wasm__lower_op(t, ops[e->is_64 != 0][e->imm] + (t->acc.i == e->slot),
                           wasm__lower_pack(wasm__lower_dst(t, dst), x, e->scale));
            break;
        }
        case WASM__E_SCALED:
            x = wasm__lower_use(t, e->index, 0);
            if (e->imm != 0) {
                wasm__lower_op(t, (e->is_64 ? WASM__OP_mul_add64_s : WASM__OP_mul_add32_s) + (t->acc.i == e->index),
                               wasm__lower_pack(wasm__lower_dst(t, dst), x, (uint32_t)e->imm));
                wasm__lower_word(t, e->scale);
                break;
            }
            wasm__lower_op(t, (e->is_64 ? WASM__OP_i64_mul_si : WASM__OP_i32_mul_si) + (t->acc.i == e->index),
                           wasm__lower_pack(wasm__lower_dst(t, dst), x, e->scale));
            break;
        case WASM__E_INDEXED: {
            uint32_t v = (e->is_64 ? 3u : 0u) + wasm__lower_variant(t->acc.i, e->slot, e->index);

            if (wasm__lower_loads_base(t, e)) {
                wasm__lower_replace_load(t, e->is_64 ? WASM__OP_ld_madd64 : WASM__OP_ld_madd32,
                                         wasm__lower_pack4(dst, t->load.slot, e->index, e->scale));
                wasm__lower_word(t, e->imm);
                break;
            }
            x = wasm__lower_use(t, e->slot, 0);
            y = wasm__lower_use(t, e->index, 1);
            if (e->scale == 1 && e->imm == 0)
                wasm__lower_op(t, (e->is_64 ? WASM__OP_i64_add_ss - 3u : WASM__OP_i32_add_ss) + v,
                               wasm__lower_pack4(wasm__lower_dst(t, dst), x, y, 0));
            else
                wasm__lower_op(t, (e->imm == 0 ? WASM__OP_madd32_ss : WASM__OP_maddd32_ss) + v,
                               wasm__lower_pack4(wasm__lower_dst(t, dst), x, y, e->scale));
            if (e->imm != 0) wasm__lower_word(t, e->imm);
            break;
        }
        default:
            if (e->dirty) {
                x = wasm__lower_use(t, e->slot, 0);
                wasm__lower_op(t, WASM__OP_wrap_s + (t->acc.i == e->slot),
                               wasm__lower_pack(wasm__lower_dst(t, dst), x, 0));
                break;
            }
            if (e->slot == dst) return;
            if (t->last.kind == WASM__LAST_MOV) {
                t->code[t->last.at] = wasm__op_word(WASM__OP_mov2);
                t->code[t->last.at + 1u] |= (uint64_t)(dst | (e->slot << 16)) << 32;
                wasm__lower_def(t, dst, WASM__ACC_INT);
                t->last.dst = WASM__NO_SLOT;
                (void)wasm__lower_set_last(t, WASM__LAST_MOV2);
                return;
            }
            x = wasm__lower_use(t, e->slot, 0);
            wasm__lower_op(t, WASM__OP_mov, wasm__lower_pack(wasm__lower_dst(t, dst), x, 0));
            wasm__lower_def(t, dst, WASM__ACC_INT);
            (void)wasm__lower_set_last(t, WASM__LAST_MOV);
            return;
    }
    wasm__lower_def(t, dst, WASM__ACC_INT);
}

WASM_PRIVATE void wasm__lower_settle(wasm__lower_t* t, wasm__operand_t* e) {
    wasm__lower_put(t, e, e->home);
    if (e->kind > WASM__E_CONST) e->bits = 0;
    e->kind = WASM__E_TEMP;
    e->dirty = 0;
    e->slot = e->home;
}

WASM_PRIVATE void wasm__lower_settle_top(wasm__lower_t* t, uint32_t count) {
    uint32_t i;

    for (i = t->sp - count; i < t->sp; i++) wasm__lower_settle(t, &t->stack[i]);
}

WASM_PRIVATE void wasm__lower_settle_all(wasm__lower_t* t) {
    for (; t->settled < t->sp; t->settled++) {
        wasm__operand_t* e = &t->stack[t->settled];

        if (e->kind == WASM__E_LOCAL || e->kind > WASM__E_CONST) wasm__lower_settle(t, e);
    }
}

/* Returns whether the operand stack before the instruction being translated holds references the collector traces. */
static int wasm__lower_has_traced_operands(wasm__lower_t* t) {
    while (t->map_cursor < t->info->num_maps && t->info->maps[t->map_cursor * 2u] <= t->at) t->map_cursor++;
    return t->map_cursor > 0 && t->info->maps[t->map_cursor * 2u - 1u] != 0;
}

WASM_PRIVATE void wasm__lower_settle_refs(wasm__lower_t* t) {
    if (wasm__lower_has_traced_operands(t)) wasm__lower_settle_all(t);
}

WASM_PRIVATE void wasm__lower_c_op(wasm__lower_t* t, uint32_t op, uint32_t count, uint32_t imm) {
    uint32_t base;

    wasm__lower_settle_refs(t);
    wasm__lower_settle_top(t, count);
    if (count == 0) wasm__lower_guard(t);
    base = count > 0 ? t->stack[t->sp - count].home : wasm__lower_next_home(t);
    wasm__lower_trap_op(t, op, (uint64_t)wasm__lower_position(t, base) | ((uint64_t)imm << 32));
}

WASM_PRIVATE void wasm__lower_c_results(wasm__lower_t* t, uint32_t count, const wasm_valtype_t* types,
                                        uint32_t num_results) {
    wasm__lower_forget(t);
    t->sp -= count;
    if (t->settled > t->sp) t->settled = t->sp;
    wasm__lower_push_types(t, types, num_results);
}

WASM_PRIVATE uint32_t wasm__lower_slot(wasm__lower_t* t, wasm__operand_t* e) {
    if (e->kind >= WASM__E_CONST) wasm__lower_settle(t, e);
    return e->slot;
}

WASM_PRIVATE uint32_t wasm__lower_clean_slot(wasm__lower_t* t, wasm__operand_t* e) {
    if (e->dirty) wasm__lower_settle(t, e);
    return wasm__lower_slot(t, e);
}

/* Moves t's reader over code that cannot run, up to the instruction that ends or closes the innermost block's arm. */
static void wasm__lower_skip_dead(wasm__lower_t* t) {
    uint32_t depth = 0;

    while (t->r.ptr < t->r.end) {
        uint8_t op = *t->r.ptr;

        if (depth == 0 && (op == 0x05 || op == 0x07 || op == 0x0B || op == 0x18 || op == 0x19)) return;
        t->r.ptr++;
        if (op == 0x02 || op == 0x03 || op == 0x04 || op == 0x06 || op == 0x1F) depth++;
        if (op == 0x0B || op == 0x18) depth--;
        wasm__skip_immediates(op, &t->r);
    }
}

/* Translates a 0xFC instruction. */
static void wasm__lower_prefixed(wasm__lower_t* t) {
    uint32_t subop = wasm__read_leb128_u32(&t->r);

    if (subop <= 0x07)
        wasm__lower_trunc_sat(t, subop);
    else if (subop == 0x0A || subop == 0x0B)
        wasm__lower_bulk_memory(t, subop == 0x0B);
    else if (subop <= 0x11)
        wasm__lower_bulk(t, 0xFC, subop);
    else
        wasm__lower_wide_arithmetic(t, subop);
}

/* Counts the instruction t's reader is at in the charge of its basic block, starting one if none is open. */
static void wasm__lower_charge(wasm__lower_t* t) {
    uint8_t op = *t->r.ptr;

    if (t->is_dead || op == 0x02 || op == 0x03 || op == 0x0B || op == 0x18 || (op >= 0xBC && op <= 0xBF)) return;
    if (t->charge != WASM__NO_SLOT) {
        t->code[t->charge]++;
        return;
    }
    wasm__lower_settle_refs(t);
    wasm__lower_trap_op(t, WASM__OP_charge, 1);
    t->charge = t->last.at + 1u;
    wasm__lower_forget(t);
}

static void wasm__lower_instruction(wasm__lower_t* t) {
    uint8_t op = wasm__read_u8(&t->r);

    if ((op >= 0x41 && op <= 0xC4) || (op >= 0x20 && op <= 0x24) || (op >= 0x1A && op <= 0x1C) ||
        (op >= 0xD0 && op <= 0xD2))
        wasm__lower_scalar(t, op);
    else if (op >= 0x28 && op <= 0x40)
        wasm__lower_memory(t, op);
    else if (op <= 0x05 || (op >= 0x0B && op <= 0x15))
        wasm__lower_control(t, op);
    else if (op == 0xFC)
        wasm__lower_prefixed(t);
    else if (op == 0xFB || (op >= 0xD3 && op <= 0xD6))
        wasm__lower_gc(t, op);
    else if (op == 0xFD)
        wasm__lower_simd(t);
    else if (op == 0xFE)
        wasm__lower_atomic(t);
    else if (op >= 0xE0 && op <= 0xE6)
        wasm__lower_cont(t, op);
    else if (op == 0x25 || op == 0x26)
        wasm__lower_bulk(t, op, 0);
    else if ((op >= 0x06 && op <= 0x0A) || op == 0x18 || op == 0x19 || op == 0x1F)
        wasm__lower_exceptions(t, op);
    else
        t->r.malformed = 1;
}

/* Moves the operands the last instruction pushed or changed into their own slots and forgets what is known of them. */
static void wasm__lower_settle_plainly(wasm__lower_t* t) {
    if (t->settled == t->sp && t->sp > 0) t->settled--;
    for (; t->settled < t->sp; t->settled++) {
        wasm__lower_settle(t, &t->stack[t->settled]);
        t->stack[t->settled].bits = 0;
    }
    wasm__lower_forget(t);
}

/* Returns the bytecode offset of the first instruction that does something, where a function is before it runs. */
static uint32_t wasm__lower_entry_offset(const wasm_func_t* func) {
    wasm__reader_t r;
    uint32_t depth = 0;

    r.ptr = func->code;
    r.end = func->code + func->code_len;
    r.malformed = 0;
    while (r.ptr < r.end) {
        uint8_t op = *r.ptr;

        if (op == 0x02 || op == 0x03)
            depth++;
        else if (op == 0x0B && depth > 0)
            depth--;
        else
            break;
        r.ptr++;
        wasm__skip_immediates(op, &r);
    }
    return (uint32_t)(r.ptr - func->code);
}

/* Gives each local its slot and picks those every call zeroes, the references; returns 0 if out of memory. */
static int wasm__lower_locals(wasm__lower_t* t, uint32_t num_params) {
    const wasm_func_t* func = t->func;
    uint32_t i;

    for (i = 0; i < func->num_locals && func->locals[i] != WASM_TYPE_V128; i++) {
    }
    if (i < func->num_locals || func->num_locals > WASM__FIELD_SLOTS - WASM__WIDE_SCRATCH) {
        t->local_slots = (uint32_t*)wasm__malloc_array(t->allocator, func->num_locals, sizeof(uint32_t));
        if (!t->local_slots) return 0;
    }
    t->init = (uint8_t*)wasm__calloc(t->allocator, (size_t)func->num_locals + 1u, 1u);
    t->init_log = (uint32_t*)wasm__malloc_array(t->allocator, (size_t)func->num_locals + 1u, sizeof(uint32_t));
    if (!t->init || !t->init_log) return 0;
    if (num_params > 0) memset(t->init, 1, num_params);
    t->zero_start = WASM__NO_SLOT;
    for (i = 0; i < func->num_locals; i++) {
        if (t->local_slots) t->local_slots[i] = t->num_local_slots;
        if (i >= num_params && wasm__slot_kind(func->locals[i]) != WASM__SLOT_KIND_NONE) {
            if (t->zero_start == WASM__NO_SLOT) t->zero_start = t->num_local_slots;
            t->zero_end = t->num_local_slots + 1u;
        }
        t->num_local_slots += wasm__valtype_slots(func->locals[i]);
    }
    if (t->info->num_held > 0) {
        if (t->zero_start == WASM__NO_SLOT) t->zero_start = t->num_local_slots;
        t->num_local_slots += t->info->num_held;
        t->zero_end = t->num_local_slots;
    }
    return 1;
}

/* Picks where a wide frame's scratch slots go: after the locals, or among them but not within a v128. */
static uint32_t wasm__lower_find_gap(const wasm__lower_t* t) {
    uint32_t gap = WASM__FIELD_SLOTS - WASM__WIDE_SCRATCH;
    uint32_t local_slots = t->num_local_slots - t->info->num_held;
    uint32_t i;

    if (local_slots <= gap) return local_slots;
    for (i = 0; i < t->func->num_locals && t->local_slots[i] < gap; i++) {
        if (t->local_slots[i] + wasm__valtype_slots(t->func->locals[i]) > gap) return gap - 1u;
    }
    return gap;
}

WASM_PRIVATE wasm_error_t wasm__lower_body(wasm__lower_t* t, const wasm_functype_t* type) {
    void* code = NULL;

    if (!wasm__lower_reserve(t, &code, &t->code_cap, 32u, sizeof(*t->code))) return WASM_ERR_OOM;
    t->code = (uint64_t*)code;
    if (!wasm__lower_locals(t, type->num_params)) return WASM_ERR_OOM;
    t->gap = WASM__NO_SLOT;
    t->put_from = WASM__NO_SLOT;
    if ((uint64_t)t->num_local_slots + t->info->max_height > WASM__FIELD_SLOTS) {
        if ((uint64_t)t->num_local_slots + t->info->max_height > UINT32_MAX / 2u) return WASM_ERR_OOM;
        t->gap = wasm__lower_find_gap(t);
    }
    if (!wasm__lower_scan_locals(t, type->num_params)) return WASM_ERR_OOM;
    t->stack = (wasm__operand_t*)wasm__malloc_array(t->allocator, (size_t)t->info->max_height + 2u, sizeof(*t->stack));
    t->blocks = (wasm__block_t*)wasm__malloc_array(t->allocator, (size_t)t->info->max_blocks + 1u, sizeof(*t->blocks));
    if (!t->stack || !t->blocks) return WASM_ERR_OOM;

    wasm__lower_forget(t);
    wasm__lower_end_charge(t);
    wasm__lower_mark(t, wasm__lower_entry_offset(t->func));
    wasm__lower_open_body(t, type);
    t->r.ptr = t->func->code;
    t->r.end = t->func->code + t->func->code_len;
    while (!t->is_done && !t->failed) {
        if (t->is_dead) wasm__lower_skip_dead(t);
        if (t->r.ptr >= t->r.end) return WASM_ERR_MALFORMED;
        t->at = (uint32_t)(t->r.ptr - t->func->code);
        if (t->is_metered) wasm__lower_charge(t);
        wasm__lower_instruction(t);
        if (t->r.malformed) return WASM_ERR_MALFORMED;
        if (wasm__lower_plainly(t) && !t->is_dead) wasm__lower_settle_plainly(t);
    }
    return t->failed ? WASM_ERR_OOM : WASM_OK;
}

#undef WASM__MAX_OP_WORDS
#undef WASM__FIELD_SLOTS
#undef WASM__PENDING_WINDOW
