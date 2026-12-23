#include "lower_gc.h"
#include "gc.h"
#include "lower_control.h"
#include "lower_scalar.h"
#include "state.h"
#include "../internal/field.h"
#include "../internal/gc_types.h"
#include "../internal/slot.h"
#include "../portable.h"
#include "../types/canonical.h"
#include "../types/references.h"
#include <string.h>

#if WASM_REGISTER_VM

/* Most slots of operands an allocation names one by one. */
#define WASM__NEW_MAX_FIELDS 64u

static const wasm_valtype_t wasm__lower_ref_type = WASM_TYPE_ANYREF;

/* Returns the position of field in WASM__R_FIELD_GETS, or 8 for a v128. */
static uint32_t wasm__lower_get_kind(const wasm_fieldtype_t* field, int is_signed) {
    uint32_t code = wasm__field_code(field);

    switch (WASM__FIELD_KIND(code)) {
        case WASM__FIELD_I8:
            return is_signed ? 1u : 0u;
        case WASM__FIELD_I16:
            return is_signed ? 3u : 2u;
        case WASM__FIELD_BITS32:
            return WASM__FIELD_TYPE(code) == WASM_TYPE_F32 ? 6u : 4u;
        case WASM__FIELD_BITS64:
            return WASM__FIELD_TYPE(code) == WASM_TYPE_F64 ? 7u : 5u;
        case WASM__FIELD_V128:
            return 8u;
        default:
            return 5u;
    }
}

/* Returns the position of field in WASM__R_FIELD_SETS, or 4 for a v128. */
static uint32_t wasm__lower_set_kind(const wasm_fieldtype_t* field) {
    static const uint8_t kinds[9] = { 0, 0, 1, 1, 2, 3, 2, 3, 4 };

    return kinds[wasm__lower_get_kind(field, 0)];
}

/* Pushes the result of the get just emitted, a value of kind in slot dst. */
static void wasm__lower_push_got(wasm__lower_t* t, uint32_t dst, uint32_t kind) {
    if (kind == 8u) {
        wasm__lower_def(t, dst, WASM__ACC_V128);
        wasm__lower_push_v128(t);
        return;
    }
    wasm__lower_def(t, dst, kind == 6u ? WASM__ACC_F32 : kind == 7u ? WASM__ACC_F64 : WASM__ACC_INT);
    wasm__lower_push_temp(t);
    t->stack[t->sp - 1u].bits = kind == 0u ? 8 : kind == 2u ? 16 : 0;
}

/* Sets *imm to the constant v that a set of kind stores, if it fits a signed immediate of bits bits. */
static int wasm__lower_set_imm(const wasm__operand_t* v, uint32_t kind, uint32_t bits, uint32_t* imm) {
    int64_t value;

    if (v->kind != WASM__E_CONST) return 0;
    value = kind == 0u ? (int8_t)v->imm : kind == 1u ? (int16_t)v->imm : kind == 2u ? (int32_t)v->imm : (int64_t)v->imm;
    *imm = (uint32_t)value;
    return bits == 16u ? wasm__lower_fits16(value) : wasm__lower_fits32((uint64_t)value);
}

static void wasm__lower_struct_get(wasm__lower_t* t, int is_signed) {
    const wasm_structtype_t* st = wasm__module_const_structtype(t->mod, wasm__read_leb128_u32(&t->r));
    uint32_t index = wasm__read_leb128_u32(&t->r);
    uint32_t kind = wasm__lower_get_kind(&st->fields[index], is_signed);
    uint32_t offset = st->field_offsets ? st->field_offsets[index] : 0u;
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t op = kind == 8u ? WASM__R_sget_v : WASM__R_sget_u8_s + kind * 2u + (t->acc.i == x.slot);
    uint32_t slot = wasm__lower_use(t, x.slot, 0);

    wasm__lower_trap_op(t, op, wasm__lower_pack(wasm__lower_dst(t, x.home), slot, offset));
    wasm__lower_push_got(t, x.home, kind);
}

static void wasm__lower_struct_set(wasm__lower_t* t) {
    const wasm_structtype_t* st = wasm__module_const_structtype(t->mod, wasm__read_leb128_u32(&t->r));
    uint32_t index = wasm__read_leb128_u32(&t->r);
    const wasm_fieldtype_t* field = &st->fields[index];
    uint32_t kind = wasm__lower_set_kind(field);
    uint32_t offset = st->field_offsets ? st->field_offsets[index] : 0u;
    wasm__operand_t v = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t value = 0;
    uint32_t slot;
    uint32_t op;

    if (wasm__lower_set_imm(&v, kind, 16u, &value)) {
        op = WASM__R_sset_8_ss + kind * 5u + 3u + (t->acc.i == x.slot);
        slot = wasm__lower_use(t, x.slot, 0);
        wasm__lower_trap_op(t, op, wasm__lower_pack(slot, value, offset));
        return;
    }
    (void)wasm__lower_slot(t, &v);
    if (kind == 4u) {
        slot = wasm__lower_use(t, x.slot, 0);
        value = wasm__lower_use_v128(t, v.slot, 1);
        wasm__lower_trap_op(t, WASM__R_sset_v, wasm__lower_pack(slot, value, offset));
        return;
    }
    if (kind == 2u && t->acc.f32 == v.slot)
        op = WASM__R_sset_f32_s + (t->acc.i == x.slot);
    else if (kind == 3u && t->acc.f64 == v.slot)
        op = WASM__R_sset_f64_s + (t->acc.i == x.slot);
    else
        op = WASM__R_sset_8_ss + kind * 5u + wasm__lower_variant(t->acc.i, x.slot, v.slot);
    slot = wasm__lower_use(t, x.slot, 0);
    wasm__lower_trap_op(t, op, wasm__lower_pack(slot, wasm__lower_use(t, v.slot, 1), offset));
}

static void wasm__lower_array_get(wasm__lower_t* t, int is_signed) {
    const wasm_arraytype_t* at = wasm__module_const_arraytype(t->mod, wasm__read_leb128_u32(&t->r));
    uint32_t kind = wasm__lower_get_kind(&at->field, is_signed);
    wasm__operand_t i = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t op = kind == 8u ? WASM__R_aget_v : WASM__R_aget_u8_ss + kind * 5u;
    uint32_t slot;
    uint32_t index;

    if (kind != 8u && i.kind == WASM__E_CONST) {
        op += 3u + (t->acc.i == x.slot);
        slot = wasm__lower_use(t, x.slot, 0);
        wasm__lower_trap_op(t, op, wasm__lower_pack(wasm__lower_dst(t, x.home), slot, (uint32_t)i.imm));
    } else {
        (void)wasm__lower_slot(t, &i);
        if (kind != 8u) op += wasm__lower_variant(t->acc.i, x.slot, i.slot);
        slot = wasm__lower_use(t, x.slot, 0);
        index = wasm__lower_use(t, i.slot, 1);
        wasm__lower_trap_op(t, op, wasm__lower_pack4(wasm__lower_dst(t, x.home), slot, index, 0));
    }
    wasm__lower_push_got(t, x.home, kind);
}

static void wasm__lower_array_set(wasm__lower_t* t) {
    const wasm_arraytype_t* at = wasm__module_const_arraytype(t->mod, wasm__read_leb128_u32(&t->r));
    uint32_t kind = wasm__lower_set_kind(&at->field);
    wasm__operand_t v = wasm__lower_pop(t);
    wasm__operand_t i = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t op = WASM__R_aset_8_sss + kind * 7u;
    uint32_t value = 0;
    uint32_t slot;
    uint32_t index;

    (void)wasm__lower_slot(t, &i);
    if (wasm__lower_set_imm(&v, kind, 32u, &value)) {
        op += 4u + wasm__lower_variant(t->acc.i, x.slot, i.slot);
        slot = wasm__lower_use(t, x.slot, 0);
        wasm__lower_trap_op(t, op, wasm__lower_pack(slot, wasm__lower_use(t, i.slot, 1), value));
        return;
    }
    (void)wasm__lower_slot(t, &v);
    if (kind == 4u)
        op = WASM__R_aset_v;
    else if (kind == 2u && t->acc.f32 == v.slot)
        op = WASM__R_aset_f32_ss + wasm__lower_variant(t->acc.i, x.slot, i.slot);
    else if (kind == 3u && t->acc.f64 == v.slot)
        op = WASM__R_aset_f64_ss + wasm__lower_variant(t->acc.i, x.slot, i.slot);
    else
        op += t->acc.i == x.slot ? 1u : t->acc.i == i.slot ? 2u : t->acc.i == v.slot ? 3u : 0u;
    slot = wasm__lower_use(t, x.slot, 0);
    index = wasm__lower_use(t, i.slot, 1);
    value = kind == 4u ? wasm__lower_use_v128(t, v.slot, 2) : wasm__lower_use(t, v.slot, 2);
    wasm__lower_trap_op(t, op, wasm__lower_pack4(slot, index, value, 0));
}

/* Replaces the top operand with op of it; op is the _s variant of two. */
static void wasm__lower_ref_unary(wasm__lower_t* t, uint32_t op) {
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t slot = wasm__lower_slot(t, &x);

    op += t->acc.i == slot;
    slot = wasm__lower_use(t, slot, 0);
    wasm__lower_trap_op(t, op, wasm__lower_pack(wasm__lower_dst(t, x.home), slot, 0));
    wasm__lower_def(t, x.home, WASM__ACC_INT);
    wasm__lower_push_temp(t);
}

static void wasm__lower_ref_i31(wasm__lower_t* t) {
    wasm__operand_t* e = &t->stack[t->sp - 1u];

    if (e->kind == WASM__E_CONST) {
        e->imm = (uint32_t)(e->imm << 1) | 1u;
        wasm__lower_settle(t, e);
        return;
    }
    wasm__lower_ref_unary(t, WASM__R_ref_i31_s);
}

static void wasm__lower_get_desc(wasm__lower_t* t) {
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t slot = wasm__lower_use(t, x.slot, 0);

    (void)wasm__read_leb128_u32(&t->r);
    wasm__lower_trap_op(t, WASM__R_get_desc, wasm__lower_pack(wasm__lower_dst(t, x.home), slot, 0));
    wasm__lower_forget_floats(t);
    wasm__lower_def(t, x.home, WASM__ACC_INT);
    wasm__lower_push_temp(t);
}

/* What a cast's test comes down to. */
typedef enum { WASM__ALWAYS, WASM__IS_NULL, WASM__IS_NOT_NULL, WASM__IS_TYPE } wasm__cast_test_t;

/* Reads the heap type of a cast of the top operand and sets *ref to its test, whose kind only WASM__IS_TYPE needs. */
static wasm__cast_test_t wasm__lower_read_cast(wasm__lower_t* t, int nullable, wasm__ref_test_t* ref) {
    wasm_valtype_t operand = (wasm_valtype_t)t->info->operand_types[t->at];
    uint32_t target = 0;
    uint32_t type_idx = 0;
    const wasm_comptype_t* type;

    memset(ref, 0, sizeof(*ref));
    if (!wasm__read_cast_target(t->mod, &t->r, nullable, &target, &type_idx)) {
        t->r.malformed = 1;
        return WASM__ALWAYS;
    }
    ref->spec = nullable ? WASM__TEST_NULLABLE : 0u;
    switch (WASM__CAST_KIND(target)) {
        case WASM__CAST_TOP:
            return nullable ? WASM__ALWAYS : WASM__IS_NOT_NULL;
        case WASM__CAST_BOTTOM:
            if (nullable) return WASM__IS_NULL;
            break;
        case WASM__CAST_I31:
            ref->kind = WASM__TEST_I31;
            return WASM__IS_TYPE;
        case WASM__CAST_SUBTYPE:
            type = &t->mod->types[type_idx];
            if (!type->display || type->depth >= WASM__TYPE_IDS) break;
            ref->kind = operand == WASM_TYPE_STRUCTREF || operand == WASM_TYPE_ARRAYREF || operand == WASM_TYPE_NONE
                            ? WASM__TEST_OBJ
                            : WASM__TEST_ANY;
            ref->spec |= type->depth;
            ref->what = type_idx;
            return WASM__IS_TYPE;
        default:
            break;
    }
    ref->kind = WASM__TEST_OTHER;
    ref->what = (uint64_t)target | ((uint64_t)type_idx << 32);
    return WASM__IS_TYPE;
}

/* Appends the word of an op that makes test ref. */
static void wasm__lower_test_word(wasm__lower_t* t, const wasm__ref_test_t* ref) {
    if (ref->kind == WASM__TEST_OBJ || ref->kind == WASM__TEST_ANY)
        wasm__lower_reloc(t, WASM__RELOC_TYPE_ID, (uint32_t)ref->what);
    else
        wasm__lower_word(t, ref->kind == WASM__TEST_DESC ? ref->spec : ref->what);
}

/* Returns the variant of ref's op, whose first is base, for the reference in slot. */
static uint32_t wasm__lower_test_op(const wasm__lower_t* t, uint32_t base, const wasm__ref_test_t* ref, uint32_t slot) {
    return base + ref->kind + (ref->kind != WASM__TEST_OTHER && t->acc.i == slot);
}

WASM_PRIVATE void wasm__lower_ref_branch(wasm__lower_t* t, const wasm__last_op_t* test, int on_zero, int is_loop) {
    wasm__ref_test_t ref = test->ref;
    uint32_t slot = test->x.slot;
    uint32_t field;

    if (on_zero) ref.spec ^= WASM__TEST_INVERT;
    if (ref.kind == WASM__TEST_DESC) {
        field = wasm__lower_use(t, slot, 0);
        wasm__lower_trap_op(t, WASM__R_b_desc, wasm__lower_pack(field, wasm__lower_use(t, ref.desc, 1), 0));
    } else {
        uint32_t op = wasm__lower_test_op(t, WASM__R_b_ref_obj_s, &ref, slot);

        field = wasm__lower_use(t, slot, 0);
        if (is_loop)
            wasm__lower_trap_op(t, op, wasm__lower_pack(field, ref.spec, 0));
        else
            wasm__lower_op(t, op, wasm__lower_pack(field, ref.spec, 0));
    }
    wasm__lower_test_word(t, &ref);
    if (ref.kind >= WASM__TEST_OTHER) {
        wasm__lower_forget_floats(t);
        t->acc.i = t->gap == WASM__NO_SLOT ? slot : WASM__NO_SLOT;
    }
}

static void wasm__lower_ref_test(wasm__lower_t* t, int nullable) {
    wasm__ref_test_t ref;
    wasm__cast_test_t test = wasm__lower_read_cast(t, nullable, &ref);
    wasm__operand_t x;
    uint32_t slot;
    uint32_t op;

    if (test == WASM__IS_NULL || test == WASM__IS_NOT_NULL) {
        wasm__lower_push_const(t, 0);
        wasm__lower_scalar(t, test == WASM__IS_NULL ? 0x51 : 0x52);
        return;
    }
    x = wasm__lower_pop(t);
    if (test == WASM__ALWAYS) {
        wasm__lower_push_const(t, 1);
        return;
    }
    op = wasm__lower_test_op(t, WASM__R_test_obj_s, &ref, x.slot);
    slot = wasm__lower_use(t, x.slot, 0);
    wasm__lower_op(t, op, wasm__lower_pack4(wasm__lower_dst(t, x.home), slot, ref.spec, 0));
    wasm__lower_test_word(t, &ref);
    if (ref.kind == WASM__TEST_OTHER) wasm__lower_forget_floats(t);
    wasm__lower_def(t, x.home, WASM__ACC_INT);
    if (wasm__lower_set_last(t, WASM__LAST_REF_TEST)) {
        t->last.x = x;
        t->last.ref = ref;
    }
    wasm__lower_push_temp(t);
    t->stack[t->sp - 1u].bits = 1;
}

static void wasm__lower_ref_cast(wasm__lower_t* t, int nullable, int by_descriptor) {
    wasm__ref_test_t ref;
    wasm__cast_test_t test = wasm__lower_read_cast(t, nullable, &ref);
    uint32_t desc = 0;
    wasm__operand_t x;
    uint32_t slot;
    uint32_t op;

    if (t->r.malformed || (test == WASM__ALWAYS && !by_descriptor)) return;
    if (by_descriptor) {
        ref.kind = WASM__TEST_DESC;
        ref.spec = nullable ? WASM__TEST_NULLABLE : 0u;
        desc = wasm__lower_pop(t).slot;
    } else if (test != WASM__IS_TYPE) {
        ref.kind = WASM__TEST_OTHER;
        ref.what = test == WASM__IS_NULL ? (WASM__CAST_BOTTOM << WASM__CAST_KIND_SHIFT) | WASM__CAST_NULLABLE
                                         : WASM__CAST_TOP << WASM__CAST_KIND_SHIFT;
    }
    x = wasm__lower_pop(t);
    op = by_descriptor ? WASM__R_cast_desc : wasm__lower_test_op(t, WASM__R_cast_obj_s, &ref, x.slot);
    slot = wasm__lower_use(t, x.slot, 0);
    if (by_descriptor) desc = wasm__lower_use(t, desc, 1);
    wasm__lower_trap_op(t, op, wasm__lower_pack4(wasm__lower_dst(t, x.home), slot, by_descriptor ? desc : ref.spec, 0));
    wasm__lower_test_word(t, &ref);
    if (ref.kind >= WASM__TEST_OTHER) wasm__lower_forget_floats(t);
    wasm__lower_def(t, x.home, WASM__ACC_INT);
    wasm__lower_push_temp(t);
}

/* Branches to label depth if the reference x is null or, if on_null is 0, if it is not. */
static void wasm__lower_null_branch(wasm__lower_t* t, uint32_t depth, wasm__operand_t x, int on_null) {
    wasm__cond_t cond;

    memset(&cond, 0, sizeof(cond));
    cond.test.kind = WASM__LAST_INT_CMP;
    cond.test.cmp = on_null ? 0u : wasm__lower_inverse_cmp(0u);
    cond.test.is_64 = 1;
    cond.test.x = x;
    cond.test.y.kind = WASM__E_CONST;
    wasm__lower_br_if(t, depth, cond);
}

static void wasm__lower_br_on_cast(wasm__lower_t* t, int on_fail, int by_descriptor) {
    int nullable = (wasm__read_u8(&t->r) & 0x02u) != 0;
    uint32_t depth = wasm__read_leb128_u32(&t->r);
    uint32_t desc = 0;
    wasm__cond_t cond;
    wasm__cast_test_t test;

    wasm__skip_heaptype(&t->r);
    memset(&cond, 0, sizeof(cond));
    test = wasm__lower_read_cast(t, nullable, &cond.test.ref);
    if (t->r.malformed) return;
    if (by_descriptor) {
        desc = wasm__lower_pop(t).slot;
        cond.test.ref.kind = WASM__TEST_DESC;
        cond.test.ref.spec = nullable ? WASM__TEST_NULLABLE : 0u;
        cond.test.ref.desc = desc;
    } else if (test == WASM__IS_NULL || test == WASM__IS_NOT_NULL) {
        wasm__lower_null_branch(t, depth, t->stack[t->sp - 1u], (test == WASM__IS_NULL) != on_fail);
        return;
    } else if (test == WASM__ALWAYS) {
        cond.test.ref.kind = WASM__TEST_OTHER;
        cond.test.ref.what = (WASM__CAST_TOP << WASM__CAST_KIND_SHIFT) | WASM__CAST_NULLABLE;
    }
    if (on_fail) cond.test.ref.spec ^= WASM__TEST_INVERT;
    cond.test.kind = WASM__LAST_REF_TEST;
    cond.test.x = t->stack[t->sp - 1u];
    wasm__lower_br_if(t, depth, cond);
}

/* Moves the operands below the top count into their own slots if the collector traces any. */
static void wasm__lower_settle_below(wasm__lower_t* t, uint32_t count) {
    t->sp -= count;
    if (t->settled > t->sp) t->settled = t->sp;
    wasm__lower_settle_refs(t);
    if (count == 0) wasm__lower_guard(t);
    t->sp += count;
}

/* Pushes the reference the allocation just emitted leaves in slot dst. */
static void wasm__lower_push_new(wasm__lower_t* t, uint32_t dst) {
    wasm__lower_forget_floats(t);
    wasm__lower_def(t, dst, WASM__ACC_INT);
    wasm__lower_push_temp(t);
}

/* Emits the allocation of an object of size bytes of type type_idx whose fields, or the length elements of an array
 * type, are the top count operands, spanning slots slots; offsets holds where each goes, or is NULL if they are the
 * elements. */
static void wasm__lower_new(wasm__lower_t* t, uint32_t type_idx, uint32_t count, uint32_t slots, uint32_t size,
                            const uint32_t* offsets) {
    const wasm_comptype_t* type = &t->mod->types[type_idx];
    int is_array = type->kind == WASM_COMP_ARRAY;
    uint32_t fields[WASM__NEW_MAX_FIELDS + 1u];
    uint32_t first = t->sp - count;
    uint32_t num = 0;
    uint32_t dst;
    uint32_t op;
    uint32_t i;
    uint32_t j;

    wasm__lower_settle_below(t, count);
    for (i = 0; i < count; i++) (void)wasm__lower_slot(t, &t->stack[first + i]);
    for (i = 0; i < count; i++) {
        const wasm__operand_t* e = &t->stack[first + i];
        uint32_t offset = offsets ? offsets[i] : type->of.array.data_offset + i * type->of.array.elem_size;

        for (j = 0; j < e->slots; j++) fields[num++] = (e->slot + j) | ((offset + j * 8u) << 16);
    }
    if (is_array)
        op = WASM__R_new_fixed;
    else
        op = num == 0 ? WASM__R_new_0 : num <= 2u ? WASM__R_new_2 : num <= 4u ? WASM__R_new_4 : WASM__R_new_n;
    t->sp = first;
    dst = wasm__lower_next_home(t);
    wasm__lower_trap_op(t, op, wasm__lower_pack4(dst, dst, size, slots));
    wasm__lower_reloc(t, WASM__RELOC_TYPE, type_idx);
    wasm__lower_word(t, (uint64_t)type_idx | ((uint64_t)(is_array ? count : 0u) << 32));
    if (op == WASM__R_new_4 && num == 3u) fields[num++] = fields[2];
    if (num % 2u != 0) {
        fields[num] = fields[num - 1u];
        num++;
    }
    for (i = 0; i < num; i += 2u) wasm__lower_word(t, (uint64_t)fields[i] | ((uint64_t)fields[i + 1u] << 32));
    wasm__lower_push_new(t, dst);
}

/* Whether handlers can fill in a new object of size bytes from slots of the frame. */
static int wasm__lower_fills(const wasm__lower_t* t, uint64_t size, uint32_t slots) {
#if WASM__BIG_ENDIAN
    (void)t;
    (void)size;
    (void)slots;
    return 0;
#else
    return t->gap == WASM__NO_SLOT && size > 0 && size <= 0xFFFFu && slots <= WASM__NEW_MAX_FIELDS;
#endif
}

static void wasm__lower_struct_new(wasm__lower_t* t, int is_default) {
    uint32_t type_idx = wasm__read_leb128_u32(&t->r);
    const wasm_structtype_t* st = wasm__module_const_structtype(t->mod, type_idx);
    uint32_t count = is_default ? 0u : st->num_fields;
    uint32_t slots = 0;
    uint32_t i;

    for (i = 0; i < count; i++) slots += wasm__field_slots(wasm__field_code(&st->fields[i]));
    if (wasm__lower_fills(t, st->object_size, slots) && (!is_default || st->object_size <= WASM__NEW_INLINE_BYTES)) {
        wasm__lower_new(t, type_idx, count, slots, st->object_size, st->field_offsets);
        return;
    }
    wasm__lower_c_op(t, WASM__R_struct_new, count, type_idx);
    wasm__lower_word(t, count);
    wasm__lower_c_results(t, count, &wasm__lower_ref_type, 1);
}

static void wasm__lower_struct_new_desc(wasm__lower_t* t, int is_default) {
    uint32_t type_idx = wasm__read_leb128_u32(&t->r);
    const wasm_structtype_t* st = wasm__module_const_structtype(t->mod, type_idx);
    uint32_t count = is_default ? 0u : st->num_fields;
    uint32_t slots = 0;
    uint32_t i;

    for (i = 0; i < count; i++) slots += wasm__field_slots(wasm__field_code(&st->fields[i]));
    wasm__lower_c_op(t, WASM__R_struct_new_desc, count + 1u, type_idx);
    wasm__lower_word(t, (uint64_t)slots << 1 | (count > 0 ? 1u : 0u));
    wasm__lower_c_results(t, count + 1u, &wasm__lower_ref_type, 1);
}

static void wasm__lower_array_new_fixed(wasm__lower_t* t) {
    uint32_t type_idx = wasm__read_leb128_u32(&t->r);
    uint32_t count = wasm__read_leb128_u32(&t->r);
    const wasm_arraytype_t* at = wasm__module_const_arraytype(t->mod, type_idx);
    uint64_t slots = (uint64_t)count * wasm__field_slots(wasm__field_code(&at->field));
    uint64_t size = at->data_offset + (uint64_t)count * at->elem_size;

    wasm__lower_charge_more(t, count / WASM__FUEL_ELEMS_PER_UNIT);
    if (slots <= WASM__NEW_MAX_FIELDS && wasm__lower_fills(t, size, (uint32_t)slots)) {
        wasm__lower_new(t, type_idx, count, (uint32_t)slots, (uint32_t)size, NULL);
        return;
    }
    wasm__lower_c_op(t, WASM__R_array_new_fixed, count, type_idx);
    wasm__lower_word(t, count);
    wasm__lower_c_results(t, count, &wasm__lower_ref_type, 1);
}

static void wasm__lower_array_new(wasm__lower_t* t, int is_default) {
    static const uint64_t ones[9] = { 0, UINT64_C(0x0101010101010101), UINT64_C(0x0001000100010001), 0,
                                      UINT64_C(0x0000000100000001), 0, 0, 0, 1 };
    uint32_t type_idx = wasm__read_leb128_u32(&t->r);
    const wasm_arraytype_t* at = wasm__module_const_arraytype(t->mod, type_idx);
    uint32_t count = is_default ? 1u : 2u;
    wasm__operand_t* value = is_default ? NULL : &t->stack[t->sp - 2u];
    uint32_t len;
    uint32_t dst;
    uint64_t elem;

    if (t->is_metered || at->elem_size > 8u || !wasm__lower_fills(t, 1, 1)) {
        uint32_t slots = is_default ? 0u : value->slots;

        wasm__lower_c_op(t, WASM__R_array_newc, count, type_idx);
        wasm__lower_word(t, slots);
        wasm__lower_c_results(t, count, &wasm__lower_ref_type, 1);
        return;
    }
    elem = (uint64_t)type_idx | ((uint64_t)WASM__ELEM_WORD(at->elem_size, at->data_offset) << 32);
    wasm__lower_settle_below(t, count);
    if (value && value->kind == WASM__E_CONST && value->imm == 0) value = NULL;
    if (value) (void)wasm__lower_slot(t, value);
    len = wasm__lower_slot(t, &t->stack[t->sp - 1u]);
    dst = t->stack[t->sp - count].home;
    if (value)
        wasm__lower_trap_op(t, WASM__R_array_new, wasm__lower_pack4(dst, value->slot, len, value->home));
    else
        wasm__lower_trap_op(t, WASM__R_array_new0, wasm__lower_pack4(dst, 0, len, 0));
    wasm__lower_reloc(t, WASM__RELOC_TYPE, type_idx);
    wasm__lower_word(t, elem);
    if (value) wasm__lower_word(t, ones[at->elem_size]);
    t->sp -= count;
    if (t->settled > t->sp) t->settled = t->sp;
    wasm__lower_push_new(t, dst);
}

/* Translates an instruction that calls C with a type index, count operands, and a segment index if has_segment. */
static void wasm__lower_gc_call(wasm__lower_t* t, uint32_t op, uint32_t count, int has_segment, int has_result) {
    uint32_t type_idx = wasm__read_leb128_u32(&t->r);
    uint32_t segment = has_segment ? wasm__read_leb128_u32(&t->r) : 0u;

    wasm__lower_c_op(t, op, count, type_idx);
    if (has_segment) wasm__lower_word(t, segment);
    wasm__lower_c_results(t, count, &wasm__lower_ref_type, has_result ? 1u : 0u);
}

/* Translates a 0xFB instruction, whose immediates t's reader is at. */
static void wasm__lower_gc_prefixed(wasm__lower_t* t, uint32_t subop) {
    switch (subop) {
        case 0x00:
        case 0x01:
            wasm__lower_struct_new(t, subop == 0x01);
            break;
        case 0x02:
        case 0x03:
        case 0x04:
            wasm__lower_struct_get(t, subop == 0x03);
            break;
        case 0x05:
            wasm__lower_struct_set(t);
            break;
        case 0x06:
        case 0x07:
            wasm__lower_array_new(t, subop == 0x07);
            break;
        case 0x08:
            wasm__lower_array_new_fixed(t);
            break;
        case 0x09:
        case 0x0A:
            wasm__lower_gc_call(t, subop == 0x09 ? WASM__R_array_new_data : WASM__R_array_new_elem, 2, 1, 1);
            break;
        case 0x0B:
        case 0x0C:
        case 0x0D:
            wasm__lower_array_get(t, subop == 0x0C);
            break;
        case 0x0E:
            wasm__lower_array_set(t);
            break;
        case 0x0F:
            wasm__lower_ref_unary(t, WASM__R_array_len_s);
            break;
        case 0x10:
            wasm__lower_gc_call(t, WASM__R_array_fill, 4, 0, 0);
            break;
        case 0x11:
            wasm__lower_gc_call(t, WASM__R_array_copy, 5, 0, 0);
            (void)wasm__read_leb128_u32(&t->r);
            break;
        case 0x12:
        case 0x13:
            wasm__lower_gc_call(t, subop == 0x12 ? WASM__R_array_init_data : WASM__R_array_init_elem, 4, 1, 0);
            break;
        case 0x14:
        case 0x15:
            wasm__lower_ref_test(t, subop == 0x15);
            break;
        case 0x16:
        case 0x17:
            wasm__lower_ref_cast(t, subop == 0x17, 0);
            break;
        case 0x18:
        case 0x19:
            wasm__lower_br_on_cast(t, subop == 0x19, 0);
            break;
        case 0x1A:
        case 0x1B:
            wasm__lower_c_op(t, subop == 0x1A ? WASM__R_any_convert : WASM__R_extern_convert, 1, 0);
            wasm__lower_c_results(t, 1, &wasm__lower_ref_type, 1);
            break;
        case 0x1C:
            wasm__lower_ref_i31(t);
            break;
        case 0x1D:
        case 0x1E:
            wasm__lower_ref_unary(t, subop == 0x1D ? WASM__R_i31_get_s_s : WASM__R_i31_get_u_s);
            break;
        case 0x20:
        case 0x21:
            wasm__lower_struct_new_desc(t, subop == 0x21);
            break;
        case 0x22:
            wasm__lower_get_desc(t);
            break;
        case 0x23:
        case 0x24:
            wasm__lower_ref_cast(t, subop == 0x24, 1);
            break;
        case 0x25:
        case 0x26:
            wasm__lower_br_on_cast(t, subop == 0x26, 1);
            break;
        default:
            wasm__lower_unsupported(t, 0xFB, subop);
            break;
    }
}

WASM_PRIVATE void wasm__lower_gc(wasm__lower_t* t, uint8_t op) {
    uint32_t depth;
    wasm__operand_t x;

    switch (op) {
        case 0xD3:
            wasm__lower_scalar(t, 0x51);
            break;
        case 0xD4:
            wasm__lower_ref_unary(t, WASM__R_nonnull_s);
            break;
        case 0xD5:
            depth = wasm__read_leb128_u32(&t->r);
            x = wasm__lower_pop(t);
            wasm__lower_null_branch(t, depth, x, 1);
            wasm__lower_push(t, x);
            break;
        case 0xD6:
            depth = wasm__read_leb128_u32(&t->r);
            wasm__lower_null_branch(t, depth, t->stack[t->sp - 1u], 0);
            (void)wasm__lower_pop(t);
            break;
        default:
            wasm__lower_gc_prefixed(t, wasm__read_leb128_u32(&t->r));
            break;
    }
}
#undef WASM__NEW_MAX_FIELDS
#endif /* WASM_REGISTER_VM */
