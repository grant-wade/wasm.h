#include "lower.h"
#include "lower_atomic.h"
#include "lower_bulk.h"
#include "lower_cont.h"
#include "lower_control.h"
#include "lower_exceptions.h"
#include "lower_gc.h"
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

#if WASM_REGISTER_VM

/* Words of the longest op, not counting the targets of a br_table. */
#define WASM__MAX_OP_WORDS 6u
/* Slots an op's 16-bit field can name. */
#define WASM__FIELD_SLOTS 65536u
/* Operands from the top that may name slots other than their own, which bounds the search for one. */
#define WASM__PENDING_WINDOW 32u

WASM_PRIVATE void wasm__lower_unsupported(wasm__lower_t* t, uint32_t op, uint32_t subop) {
    if (t->is_unsupported) return;
    t->is_unsupported = 1;
    t->unsupported = (uint64_t)op | ((uint64_t)subop << 32);
}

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

/* Returns the word a relocation stands for; the object may be missing while a module is only compiled. */
static uint64_t wasm__reloc_value(const wasm_module_t* mod, uint32_t kind, uint32_t index) {
    const void* p = NULL;

    switch (kind) {
        case WASM__RELOC_FUNC:
            p = &mod->funcs[index];
            break;
        case WASM__RELOC_TABLE:
            p = wasm__table_at(mod, index);
            break;
        case WASM__RELOC_MEMORY:
            p = wasm__memory_at(mod, index);
            break;
        case WASM__RELOC_GLOBAL:
            p = &mod->globals[index];
            break;
        case WASM__RELOC_TYPE:
            p = &mod->types[index];
            break;
        case WASM__RELOC_TYPE_ID:
            return mod->types[index].canonical_id;
        default: {
            const wasm_global_t* global = &mod->globals[index];
            const wasm_value_t* cell = global->is_import ? global->import_value : &global->value;

            if (cell) p = &cell->of;
            break;
        }
    }
    return (uint64_t)(uintptr_t)p;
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
    wasm__lower_op(t, WASM__R_get_wide, wasm__lower_pack(t->gap + k * 2u, 0, position));
    return t->gap + k * 2u;
}

WASM_PRIVATE uint32_t wasm__lower_use_v128(wasm__lower_t* t, uint32_t slot, uint32_t k) {
    uint32_t field = wasm__lower_use(t, slot, k);

    if (wasm__lower_position(t, slot) >= WASM__FIELD_SLOTS)
        wasm__lower_op(t, WASM__R_get_wide, wasm__lower_pack(field + 1u, 0, wasm__lower_position(t, slot) + 1u));
    return field;
}

WASM_PRIVATE uint32_t wasm__lower_dst(wasm__lower_t* t, uint32_t slot) {
    uint32_t position = wasm__lower_position(t, slot);

    if (position < WASM__FIELD_SLOTS) return position;
    t->put_from = position;
    return t->gap;
}

WASM_PRIVATE void wasm__lower_def(wasm__lower_t* t, uint32_t slot, wasm__acc_class_t cls) {
    if (t->gap != WASM__NO_SLOT) {
        if (t->put_from != WASM__NO_SLOT) {
            wasm__lower_op(t, WASM__R_put_wide, wasm__lower_pack(t->gap, 0, t->put_from));
            if (cls == WASM__ACC_V128)
                wasm__lower_op(t, WASM__R_put_wide, wasm__lower_pack(t->gap + 1u, 0, t->put_from + 1u));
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
    if (t->gap != WASM__NO_SLOT) return 0;
    t->last.kind = kind;
    return 1;
}

WASM_PRIVATE void wasm__lower_undo(wasm__lower_t* t) {
    t->len = t->last.at;
    t->acc = t->last.before;
    t->num_offsets = t->last.marks;
    while (t->num_relocs > 0 && t->relocs[t->num_relocs - 1u].word >= t->len) t->num_relocs--;
}

WASM_PRIVATE void wasm__lower_forget(wasm__lower_t* t) {
    t->acc.i = t->acc.f64 = t->acc.f32 = t->acc.v128 = WASM__NO_SLOT;
    t->last.kind = WASM__LAST_NONE;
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
        wasm__lower_op(t, WASM__R_mov_v, wasm__lower_pack(wasm__lower_dst(t, dst), x, 0));
        wasm__lower_def(t, dst, WASM__ACC_V128);
        return;
    }
    switch (e->kind) {
        case WASM__E_CONST:
            if (wasm__lower_fits32(e->imm)) {
                wasm__lower_op(t, WASM__R_const32, wasm__lower_pack(wasm__lower_dst(t, dst), 0, (uint32_t)e->imm));
                wasm__lower_def(t, dst, WASM__ACC_INT);
                (void)wasm__lower_set_last(t, WASM__LAST_CONST);
                return;
            }
            wasm__lower_op(t, WASM__R_const64, wasm__lower_dst(t, dst));
            wasm__lower_word(t, e->imm);
            break;
        case WASM__E_OFFSET:
            if (t->last.kind == WASM__LAST_GLOBAL && t->last.dst == e->slot && t->last.is_64 == e->is_64 &&
                e->slot >= t->num_local_slots) {
                t->acc = t->last.before;
                t->code[t->last.at] = wasm__op_word(e->is_64 ? WASM__R_gget64_add : WASM__R_gget32_add);
                t->code[t->last.at + 1u] = wasm__lower_pack(dst, 0, (uint32_t)e->imm);
                break;
            }
            x = wasm__lower_use(t, e->slot, 0);
            wasm__lower_op(t, (e->is_64 ? WASM__R_i64_add_si : WASM__R_i32_add_si) + (t->acc.i == e->slot),
                           wasm__lower_pack(wasm__lower_dst(t, dst), x, (uint32_t)e->imm));
            wasm__lower_def(t, dst, WASM__ACC_INT);
            if (dst == e->slot && wasm__lower_fits16((int64_t)e->imm) && wasm__lower_set_last(t, WASM__LAST_ADD)) {
                t->last.is_64 = e->is_64;
                t->last.x = *e;
            }
            return;
        case WASM__E_SCALED:
            x = wasm__lower_use(t, e->index, 0);
            wasm__lower_op(t, (e->is_64 ? WASM__R_i64_mul_si : WASM__R_i32_mul_si) + (t->acc.i == e->index),
                           wasm__lower_pack(wasm__lower_dst(t, dst), x, e->scale));
            break;
        case WASM__E_INDEXED: {
            uint32_t v = (e->is_64 ? 3u : 0u) + wasm__lower_variant(t->acc.i, e->slot, e->index);

            x = wasm__lower_use(t, e->slot, 0);
            y = wasm__lower_use(t, e->index, 1);
            if (e->scale == 1 && e->imm == 0)
                wasm__lower_op(t, (e->is_64 ? WASM__R_i64_add_ss - 3u : WASM__R_i32_add_ss) + v,
                               wasm__lower_pack4(wasm__lower_dst(t, dst), x, y, 0));
            else
                wasm__lower_op(t, (e->imm == 0 ? WASM__R_madd32_ss : WASM__R_maddd32_ss) + v,
                               wasm__lower_pack4(wasm__lower_dst(t, dst), x, y, e->scale));
            if (e->imm != 0) wasm__lower_word(t, e->imm);
            break;
        }
        default:
            if (e->dirty) {
                x = wasm__lower_use(t, e->slot, 0);
                wasm__lower_op(t, WASM__R_wrap_s + (t->acc.i == e->slot),
                               wasm__lower_pack(wasm__lower_dst(t, dst), x, 0));
                break;
            }
            if (e->slot == dst) return;
            if (t->last.kind == WASM__LAST_MOV) {
                t->code[t->last.at] = wasm__op_word(WASM__R_mov2);
                t->code[t->last.at + 1u] |= (uint64_t)(dst | (e->slot << 16)) << 32;
                wasm__lower_def(t, dst, WASM__ACC_INT);
                t->last.kind = WASM__LAST_NONE;
                return;
            }
            x = wasm__lower_use(t, e->slot, 0);
            wasm__lower_op(t, WASM__R_mov, wasm__lower_pack(wasm__lower_dst(t, dst), x, 0));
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
    wasm__lower_trap_op(t, WASM__R_charge, 1);
    t->charge = t->last.at + 1u;
    wasm__lower_forget(t);
}

static void wasm__lower_instruction(wasm__lower_t* t) {
    uint8_t op = wasm__read_u8(&t->r);

    if (op == 0xFC)
        wasm__lower_prefixed(t);
    else if (op == 0xFB || (op >= 0xD3 && op <= 0xD6))
        wasm__lower_gc(t, op);
    else if (op == 0xFD)
        wasm__lower_simd(t, op);
    else if (op == 0xFE)
        wasm__lower_atomic(t, op);
    else if (op >= 0xE0 && op <= 0xE6)
        wasm__lower_cont(t, op);
    else if (op == 0x25 || op == 0x26)
        wasm__lower_bulk(t, op, 0);
    else if ((op >= 0x06 && op <= 0x0A) || op == 0x18 || op == 0x19 || op == 0x1F)
        wasm__lower_exceptions(t, op);
    else if (op == 0x3F || op == 0x40 || (op >= 0x28 && op <= 0x3E))
        wasm__lower_memory(t, op);
    else if (op <= 0x05 || (op >= 0x0B && op <= 0x15))
        wasm__lower_control(t, op);
    else if ((op >= 0x1A && op <= 0x1C) || (op >= 0x20 && op <= 0x24) || (op >= 0x41 && op <= 0xC4) ||
             (op >= 0xD0 && op <= 0xD2))
        wasm__lower_scalar(t, op);
    else
        wasm__lower_unsupported(t, op, 0);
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

static wasm_error_t wasm__lower_body(wasm__lower_t* t, const wasm_functype_t* type) {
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
    t->stack = (wasm__operand_t*)wasm__malloc_array(t->allocator, (size_t)t->info->max_height + 2u, sizeof(*t->stack));
    t->blocks = (wasm__block_t*)wasm__malloc_array(t->allocator, (size_t)t->info->max_blocks + 1u, sizeof(*t->blocks));
    if (!t->stack || !t->blocks) return WASM_ERR_OOM;

    wasm__lower_forget(t);
    wasm__lower_end_charge(t);
    wasm__lower_mark(t, wasm__lower_entry_offset(t->func));
    wasm__lower_open_body(t, type);
    t->r.ptr = t->func->code;
    t->r.end = t->func->code + t->func->code_len;
    while (!t->is_done && !t->is_unsupported && !t->failed) {
        if (t->is_dead) wasm__lower_skip_dead(t);
        if (t->r.ptr >= t->r.end) return WASM_ERR_MALFORMED;
        t->at = (uint32_t)(t->r.ptr - t->func->code);
        if (t->is_metered) wasm__lower_charge(t);
        wasm__lower_instruction(t);
        if (t->r.malformed) return WASM_ERR_MALFORMED;
    }
    if (t->is_unsupported && !t->failed) {
        t->len = 0;
        t->num_offsets = 1;
        t->num_relocs = 0;
        t->num_branches = 0;
        t->num_catches = 0;
        wasm__lower_trap_op(t, WASM__R_unsupported, t->unsupported);
    }
    return t->failed ? WASM_ERR_OOM : WASM_OK;
}

static void wasm__lower_free(wasm__lower_t* t) {
    wasm__free(t->allocator, t->code);
    wasm__free(t->allocator, t->offsets);
    wasm__free(t->allocator, t->relocs);
    wasm__free(t->allocator, t->stack);
    wasm__free(t->allocator, t->blocks);
    wasm__free(t->allocator, t->fixups);
    wasm__free(t->allocator, t->branches);
    wasm__free(t->allocator, t->catches);
    wasm__free(t->allocator, t->local_slots);
    wasm__free(t->allocator, t->init);
    wasm__free(t->allocator, t->init_log);
}

/* Returns a copy of the bytes at src, or NULL if there are none or, with *failed set, if out of memory. */
static void* wasm__lower_copy(const wasm_allocator_t* a, const void* src, size_t count, size_t size, int* failed) {
    void* copy;

    if (count == 0) return NULL;
    copy = wasm__malloc_array(a, count, size);
    if (!copy)
        *failed = 1;
    else
        memcpy(copy, src, count * size);
    return copy;
}

/* Sets func's frame layout from t. */
static void wasm__lower_layout(const wasm__lower_t* t, wasm_func_t* func, uint32_t param_slots) {
    uint32_t start = t->zero_start;
    uint32_t end = t->zero_end;
    uint32_t i;

    func->operand_base = wasm__lower_position(t, t->num_local_slots);
    func->num_slots = func->operand_base + t->info->max_height;
    if (t->gap != WASM__NO_SLOT) {
        start = param_slots <= t->gap ? param_slots : param_slots + WASM__WIDE_SCRATCH;
        end = func->operand_base;
        for (i = 0; t->local_slots && i < func->num_locals; i++)
            t->local_slots[i] = wasm__lower_position(t, t->local_slots[i]);
    }
    if (start >= end) start = end = 0;
    end += (end - start) & 1u;
    if (func->num_slots < end) func->num_slots = end;
    if (func->num_slots == 0) func->num_slots = 1;
    func->zero_start = start;
    func->zero_end = end;
    func->shifted_params = param_slots > t->gap ? param_slots - t->gap : 0u;
    func->num_held = t->info->num_held;
    func->held_base = wasm__lower_position(t, t->num_local_slots - t->info->num_held);
}

/* Returns func's frame_slots in rt, where max_blocks is the deepest nesting of its blocks. */
static uint32_t wasm__lower_frame_slots(const wasm_func_t* func, uint32_t max_blocks, const wasm_runtime_t* rt) {
    return max_blocks > rt->max_labels || func->shifted_params > 0 ? UINT32_MAX : func->num_slots;
}

WASM_PRIVATE wasm_error_t wasm__translate_function(wasm_module_t* mod, uint32_t func_idx, const wasm__body_info_t* info) {
    wasm_func_t* func = &mod->funcs[func_idx];
    const wasm_functype_t* type = wasm__module_functype(mod, func->type_idx);
    const wasm_memory_t* memory = mod->num_memories > 0 ? &mod->memories[0] : NULL;
    uint64_t* code;
    uint32_t* maps;
    uint32_t* map_refs;
    int failed = 0;
    wasm__lower_t t;
    wasm_error_t err;

    if (!type) return WASM_ERR_MALFORMED;
    memset(&t, 0, sizeof(t));
    t.allocator = &mod->rt->allocator;
    t.mod = mod;
    t.func = func;
    t.info = info;
    t.is_metered = mod->rt->meters_fuel;
    t.mem_64 = memory && memory->is_64;
    t.mem_bytes = memory ? memory->pages * (uint64_t)wasm__memory_page_size(memory) : 0u;
    err = wasm__lower_body(&t, type);
    if (err == WASM_OK) wasm__lower_order_catches(&t);
    if (err == WASM_OK) wasm__lower_thread_jumps(&t);
    maps = (uint32_t*)wasm__lower_copy(t.allocator, info->maps, (size_t)info->num_maps * 2u, sizeof(uint32_t), &failed);
    map_refs = (uint32_t*)wasm__lower_copy(t.allocator, info->map_refs, (size_t)info->num_map_refs * 2u, sizeof(uint32_t),
                                           &failed);
    if (err == WASM_OK && (failed || t.failed)) err = WASM_ERR_OOM;
    if (err != WASM_OK) {
        wasm__free(t.allocator, maps);
        wasm__free(t.allocator, map_refs);
        wasm__lower_free(&t);
        return err;
    }
    code = (uint64_t*)wasm__realloc_array(t.allocator, t.code, t.len, sizeof(*code));
    if (code) t.code = code;
    wasm__free_translation(t.allocator, func);
    func->param_slots = wasm__valtypes_slots(type->params, type->num_params);
    func->result_slots = wasm__valtypes_slots(type->results, type->num_results);
    wasm__lower_layout(&t, func, func->param_slots);
    func->ops = t.code;
    func->num_ops = t.len;
    func->op_offsets = t.offsets;
    func->num_op_offsets = t.num_offsets;
    func->relocs = t.relocs;
    func->num_relocs = t.num_relocs;
    func->catches = t.catches;
    func->num_catches = t.num_catches;
    func->local_slots = t.local_slots;
    func->num_local_slots = t.num_local_slots;
    func->stack_maps = maps;
    func->num_stack_maps = info->num_maps;
    func->stack_map_refs = map_refs;
    func->num_stack_map_refs = info->num_map_refs;
    t.code = NULL;
    t.offsets = NULL;
    t.relocs = NULL;
    t.catches = NULL;
    t.local_slots = NULL;
    wasm__lower_free(&t);
    func->frame_slots = wasm__lower_frame_slots(func, info->max_blocks, mod->rt);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__copy_translation(const wasm_allocator_t* a, wasm_func_t* dst, const wasm_func_t* src) {
    int failed = 0;
    uint64_t* ops;
    uint32_t* offsets;
    wasm__reloc_t* relocs;
    wasm__catch_t* catches;
    uint32_t* local_slots;
    uint32_t* maps;
    uint32_t* map_refs;
    uint32_t i;

    if (!src->ops) return WASM_OK;
    ops = (uint64_t*)wasm__lower_copy(a, src->ops, src->num_ops, sizeof(*ops), &failed);
    offsets = (uint32_t*)wasm__lower_copy(a, src->op_offsets, (size_t)src->num_op_offsets * 2u, sizeof(uint32_t),
                                          &failed);
    relocs = (wasm__reloc_t*)wasm__lower_copy(a, src->relocs, src->num_relocs, sizeof(*relocs), &failed);
    catches = (wasm__catch_t*)wasm__lower_copy(a, src->catches, src->num_catches, sizeof(*catches), &failed);
    local_slots = (uint32_t*)wasm__lower_copy(a, src->local_slots, src->local_slots ? src->num_locals : 0u,
                                              sizeof(uint32_t), &failed);
    maps = (uint32_t*)wasm__lower_copy(a, src->stack_maps, (size_t)src->num_stack_maps * 2u, sizeof(uint32_t), &failed);
    map_refs = (uint32_t*)wasm__lower_copy(a, src->stack_map_refs, (size_t)src->num_stack_map_refs * 2u,
                                           sizeof(uint32_t), &failed);
    if (failed) {
        wasm__free(a, ops);
        wasm__free(a, offsets);
        wasm__free(a, relocs);
        wasm__free(a, catches);
        wasm__free(a, local_slots);
        wasm__free(a, maps);
        wasm__free(a, map_refs);
        return WASM_ERR_OOM;
    }
    for (i = 0; i < src->num_relocs; i++)
        ops[relocs[i].word] = wasm__reloc_value(dst->module, relocs[i].kind, relocs[i].index);
    wasm__free_translation(a, dst);
    dst->ops = ops;
    dst->num_ops = src->num_ops;
    dst->op_offsets = offsets;
    dst->num_op_offsets = src->num_op_offsets;
    dst->relocs = relocs;
    dst->num_relocs = src->num_relocs;
    dst->catches = catches;
    dst->num_catches = src->num_catches;
    dst->num_held = src->num_held;
    dst->held_base = src->held_base;
    dst->num_slots = src->num_slots;
    dst->shifted_params = src->shifted_params;
    dst->frame_slots = wasm__lower_frame_slots(dst, src->max_label_depth, dst->module->rt);
    dst->operand_base = src->operand_base;
    dst->zero_start = src->zero_start;
    dst->zero_end = src->zero_end;
    dst->local_slots = local_slots;
    dst->num_local_slots = src->num_local_slots;
    dst->param_slots = src->param_slots;
    dst->result_slots = src->result_slots;
    dst->stack_maps = maps;
    dst->num_stack_maps = src->num_stack_maps;
    dst->stack_map_refs = map_refs;
    dst->num_stack_map_refs = src->num_stack_map_refs;
    return WASM_OK;
}

WASM_PRIVATE void wasm__free_translation(const wasm_allocator_t* a, wasm_func_t* func) {
    wasm__free(a, func->ops);
    wasm__free(a, func->op_offsets);
    wasm__free(a, func->relocs);
    wasm__free(a, func->catches);
    wasm__free(a, func->local_slots);
    wasm__free(a, func->stack_maps);
    wasm__free(a, func->stack_map_refs);
    func->ops = NULL;
    func->op_offsets = NULL;
    func->relocs = NULL;
    func->catches = NULL;
    func->local_slots = NULL;
    func->stack_maps = NULL;
    func->stack_map_refs = NULL;
    func->num_ops = 0;
    func->num_op_offsets = 0;
    func->num_relocs = 0;
    func->num_catches = 0;
    func->num_held = 0;
    func->shifted_params = 0;
    func->num_slots = 0;
    func->frame_slots = UINT32_MAX;
    func->num_local_slots = 0;
    func->num_stack_maps = 0;
    func->num_stack_map_refs = 0;
}

WASM_PRIVATE uint32_t wasm__translated_offset(const wasm_func_t* func, const wasm__code_t* pc) {
    uint32_t index;
    uint32_t lo = 0;
    uint32_t hi;

    if (!func || !func->ops || func->num_op_offsets == 0) return 0;
    if (!pc || pc <= func->ops) return func->op_offsets[1];
    index = (uint32_t)(pc - func->ops) - 1u;
    hi = func->num_op_offsets;
    while (hi - lo > 1u) {
        uint32_t mid = lo + (hi - lo) / 2u;

        if (func->op_offsets[mid * 2u] <= index)
            lo = mid;
        else
            hi = mid;
    }
    return func->op_offsets[lo * 2u + 1u];
}

WASM_PRIVATE uint32_t wasm__find_catch(const wasm_func_t* func, const wasm__code_t* pc, uint32_t from) {
    uint32_t at = pc > func->ops ? (uint32_t)(pc - func->ops) - 1u : 0u;
    uint32_t hi = func->num_catches;
    uint32_t i = from;

    while (i < hi) {
        uint32_t mid = i + (hi - i) / 2u;

        if (func->catches[mid].end <= at)
            i = mid + 1u;
        else
            hi = mid;
    }
    while (i < func->num_catches) {
        const wasm__catch_t* clause = &func->catches[i];

        if (at < clause->start)
            i = clause->next;
        else if (clause->kind == WASM__CATCH_DELEGATE)
            i = clause->target;
        else
            break;
    }
    return i;
}
#undef WASM__MAX_OP_WORDS
#undef WASM__FIELD_SLOTS
#undef WASM__PENDING_WINDOW
#endif /* WASM_REGISTER_VM */
