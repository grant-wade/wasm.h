#include "lower_bulk.h"
#include "slots.h"
#include "../internal/slot.h"
#include "../memory_internal.h"

#if WASM_REGISTER_VM

static int wasm__lower_is_func_table(const wasm_table_t* table) {
    return table->reftype == WASM_TYPE_FUNCREF || table->reftype == WASM_TYPE_NOFUNC;
}

static void wasm__lower_table_get(wasm__lower_t* t) {
    uint32_t index = wasm__read_leb128_u32(&t->r);
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t slot = wasm__lower_clean_slot(t, &x);
    uint32_t op = (wasm__lower_is_func_table(&t->mod->tables[index]) ? WASM__R_tget_func_s : WASM__R_tget_ref_s) +
                  (t->acc.i == slot);

    slot = wasm__lower_use(t, slot, 0);
    wasm__lower_trap_op(t, op, wasm__lower_pack(wasm__lower_dst(t, x.home), slot, 0));
    wasm__lower_reloc(t, WASM__RELOC_TABLE, index);
    wasm__lower_def(t, x.home, WASM__ACC_INT);
    wasm__lower_push_temp(t);
}

static void wasm__lower_table_set(wasm__lower_t* t) {
    uint32_t index = wasm__read_leb128_u32(&t->r);
    const wasm_table_t* table = &t->mod->tables[index];
    wasm_valtype_t top = wasm__ref_top_type(table->reftype);
    wasm__operand_t v = wasm__lower_pop(t);
    wasm__operand_t x = wasm__lower_pop(t);
    uint32_t slot = wasm__lower_clean_slot(t, &x);
    uint32_t op = wasm__lower_is_func_table(table) ? WASM__R_tset_func_ss
                  : top == WASM_TYPE_ANYREF        ? WASM__R_tset_any_ss
                                                   : WASM__R_tset_ref_ss;

    op += wasm__lower_variant(t->acc.i, slot, v.slot);
    slot = wasm__lower_use(t, slot, 0);
    wasm__lower_trap_op(t, op, wasm__lower_pack(slot, wasm__lower_use(t, v.slot, 1), (uint32_t)top));
    wasm__lower_reloc(t, WASM__RELOC_TABLE, index);
    wasm__lower_forget_floats(t);
}

static void wasm__lower_table_size(wasm__lower_t* t) {
    uint32_t dst = wasm__lower_next_home(t);

    wasm__lower_guard(t);
    wasm__lower_op(t, WASM__R_table_size, wasm__lower_dst(t, dst));
    wasm__lower_reloc(t, WASM__RELOC_TABLE, wasm__read_leb128_u32(&t->r));
    wasm__lower_def(t, dst, WASM__ACC_INT);
    wasm__lower_push_temp(t);
}

/* Emits op, which calls C with count operands and imm, then the tables or the memory that words gives. */
static void wasm__lower_bulk_call(wasm__lower_t* t, uint32_t op, uint32_t count, uint32_t imm, uint32_t num_tables,
                                  const uint32_t* tables, int has_result) {
    static const wasm_valtype_t type = WASM_TYPE_I64;
    uint32_t i;

    wasm__lower_c_op(t, op, count, imm);
    for (i = 0; i < num_tables; i++) wasm__lower_reloc(t, WASM__RELOC_TABLE, tables[i]);
    if (op == WASM__R_memory_init) wasm__lower_word(t, tables[0]);
    wasm__lower_c_results(t, count, &type, has_result ? 1u : 0u);
}

WASM_PRIVATE void wasm__lower_bulk(wasm__lower_t* t, uint8_t op, uint32_t subop) {
    uint32_t first;
    uint32_t indices[2] = { 0, 0 };

    if (op == 0x25) {
        wasm__lower_table_get(t);
        return;
    }
    if (op == 0x26) {
        wasm__lower_table_set(t);
        return;
    }
    if (subop == 0x10) {
        wasm__lower_table_size(t);
        return;
    }
    first = wasm__read_leb128_u32(&t->r);
    switch (subop) {
        case 0x08:
            indices[0] = wasm__read_leb128_u32(&t->r);
            wasm__lower_bulk_call(t, WASM__R_memory_init, 3, first, 0, indices, 0);
            break;
        case 0x09:
            wasm__lower_bulk_call(t, WASM__R_data_drop, 0, first, 0, indices, 0);
            break;
        case 0x0C:
            indices[0] = wasm__read_leb128_u32(&t->r);
            wasm__lower_bulk_call(t, WASM__R_table_init, 3, first, 1, indices, 0);
            break;
        case 0x0D:
            wasm__lower_bulk_call(t, WASM__R_elem_drop, 0, first, 0, indices, 0);
            break;
        case 0x0E:
            indices[0] = first;
            indices[1] = wasm__read_leb128_u32(&t->r);
            wasm__lower_bulk_call(t, WASM__R_table_copy, 3, 0, 2, indices, 0);
            break;
        case 0x0F:
            indices[0] = first;
            wasm__lower_bulk_call(t, WASM__R_table_grow, 2, 0, 1, indices, 1);
            break;
        default: /* table.fill */
            indices[0] = first;
            wasm__lower_bulk_call(t, WASM__R_table_fill, 3, 0, 1, indices, 0);
            break;
    }
}
#endif /* WASM_REGISTER_VM */
