#include "lower_memory.h"
#include "state.h"
#include "../internal/slot.h"


WASM_PRIVATE uint32_t wasm__lower_address(wasm__lower_t* t, wasm__operand_t* e, uint64_t offset, uint32_t width,
                                          uint32_t* slot, uint32_t* upper) {
    if (e->kind == WASM__E_CONST) {
        uint64_t base = t->mem_64 ? e->imm : (uint32_t)e->imm;

        if (base <= UINT32_MAX && offset <= UINT32_MAX - base && base + offset + width <= t->mem_bytes) {
            *slot = WASM__NO_SLOT;
            *upper = (uint32_t)(base + offset);
            return WASM__MODE_K;
        }
    }
    if (e->kind == WASM__E_OFFSET && offset == 0 && e->is_64 == t->mem_64 && width <= t->mem_bytes) {
        *slot = e->slot;
        *upper = (uint32_t)e->imm;
        return (t->mem_64 ? WASM__MODE_M64C : WASM__MODE_M32C) + (t->acc.i == e->slot);
    }
    if (e->kind == WASM__E_OFFSET && offset <= 0xFFFFu && e->is_64 == t->mem_64 && offset + width <= t->mem_bytes &&
        wasm__lower_fits16((int64_t)e->imm)) {
        *slot = e->slot;
        *upper = ((uint32_t)e->imm & 0xFFFFu) | ((uint32_t)offset << 16);
        return (t->mem_64 ? WASM__MODE_M64O : WASM__MODE_M32O) + (t->acc.i == e->slot);
    }
    *upper = (uint32_t)offset;
    if (!t->mem_64 && offset <= UINT32_MAX) {
        *slot = wasm__lower_slot(t, e);
        return WASM__MODE_M32 + (t->acc.i == *slot);
    }
    *slot = wasm__lower_clean_slot(t, e);
    if (t->mem_64 && offset <= UINT32_MAX && offset + width <= t->mem_bytes)
        return WASM__MODE_M64 + (t->acc.i == *slot);
    return WASM__MODE_M64G;
}

WASM_PRIVATE int wasm__lower_is_indexed(const wasm__lower_t* t, const wasm__operand_t* e, uint64_t offset,
                                        uint32_t width) {
    return e->kind == WASM__E_INDEXED && e->is_64 == t->mem_64 && offset <= UINT32_MAX &&
           offset + width <= t->mem_bytes;
}

WASM_PRIVATE int wasm__lower_is_plain(const wasm__lower_t* t, uint32_t memory, uint64_t offset, uint32_t width) {
    return memory == 0 && offset <= UINT32_MAX && (!t->mem_64 || offset + width <= t->mem_bytes);
}

WASM_PRIVATE void wasm__lower_address_op(wasm__lower_t* t, uint32_t memory, uint32_t field, uint64_t offset,
                                         uint32_t width, int is_atomic) {
    uint32_t op = t->mod->memories[memory].is_64 ? WASM__OP_mem_at64 : WASM__OP_mem_at32;

    wasm__lower_trap_op(t, op, wasm__lower_pack(is_atomic ? width - 1u : 0u, field, width));
    wasm__lower_reloc(t, WASM__RELOC_MEMORY, memory);
    wasm__lower_word(t, offset);
    t->acc.i = WASM__NO_SLOT;
}

static void wasm__lower_load(wasm__lower_t* t, uint8_t op, uint32_t memory, uint64_t offset) {
    /* Position in WASM__OP_LOADS and width of each load from i32.load up. */
    static const uint8_t ops[14] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 5, 9, 7, 10, 0 };
    static const uint8_t widths[14] = { 4, 8, 4, 8, 1, 1, 2, 2, 1, 1, 2, 2, 4, 4 };
    uint32_t load = ops[op - 0x28u];
    uint32_t width = widths[op - 0x28u];
    wasm__operand_t e = wasm__lower_pop(t);
    wasm__acc_class_t cls = op == 0x2A ? WASM__ACC_F32 : op == 0x2B ? WASM__ACC_F64 : WASM__ACC_INT;

    if (memory != 0) {
        uint32_t slot = wasm__lower_slot(t, &e);

        wasm__lower_address_op(t, memory, wasm__lower_use(t, slot, 0), offset, width, 0);
        wasm__lower_op(t, WASM__OP_ld_u32_p + load, wasm__lower_dst(t, e.home));
    } else if (wasm__lower_is_indexed(t, &e, offset, width) && (load <= 1u || load == 5u) &&
               wasm__lower_loads_base(t, &e)) {
        uint32_t to = load == 5u ? WASM__OP_ld_ptr_u8_32 : load == 0 ? WASM__OP_ld_ptr_u32_32 : WASM__OP_ld_ptr_u64_32;

        wasm__lower_replace_load(t, to + (t->mem_64 != 0), wasm__lower_pack4(e.home, t->load.slot, e.index, e.scale));
        wasm__lower_word(t, (uint32_t)e.imm | (offset << 32));
        wasm__lower_mark(t, t->at);
        if (!t->failed) t->offsets[t->num_offsets * 2u - 2u] = t->last.at + 1u;
    } else if (wasm__lower_is_indexed(t, &e, offset, width)) {
        uint32_t to = WASM__OP_ld_u32_x32_ss + load * 6u + (t->mem_64 ? 3u : 0u) +
                      wasm__lower_variant(t->acc.i, e.slot, e.index);
        uint32_t base = wasm__lower_use(t, e.slot, 0);
        uint32_t index = wasm__lower_use(t, e.index, 1);

        wasm__lower_trap_op(t, to, wasm__lower_pack4(wasm__lower_dst(t, e.home), base, index, e.scale));
        wasm__lower_word(t, (uint32_t)e.imm | (offset << 32));
    } else {
        uint32_t slot;
        uint32_t upper;
        uint32_t mode = wasm__lower_address(t, &e, offset, width, &slot, &upper);
        uint32_t base = slot;

        slot = slot == WASM__NO_SLOT ? 0u : wasm__lower_use(t, slot, 0);
        wasm__lower_trap_op(t, WASM__OP_ld_u32_m32_s + load * WASM__NUM_MODES + mode,
                            wasm__lower_pack(wasm__lower_dst(t, e.home), slot, upper));
        if (mode == WASM__MODE_M64G) wasm__lower_word(t, offset);
        wasm__lower_def(t, e.home, cls);
        if (mode < WASM__MODE_M64G && wasm__lower_set_last(t, WASM__LAST_OTHER)) {
            t->load.op = t->last;
            t->load.instruction = t->at;
            t->load.load = load;
            t->load.slot = base;
            t->load.addend = e.kind == WASM__E_OFFSET ? (uint32_t)e.imm : 0u;
            t->load.offset = (uint32_t)offset;
        }
        wasm__lower_push_temp(t);
        t->stack[t->sp - 1u].bits = load == 5 ? 8 : load == 7 ? 16 : 0;
        return;
    }
    wasm__lower_def(t, e.home, cls);
    wasm__lower_push_temp(t);
    t->stack[t->sp - 1u].bits = load == 5 ? 8 : load == 7 ? 16 : 0;
}

static void wasm__lower_store(wasm__lower_t* t, uint8_t op, uint32_t memory, uint64_t offset) {
    /* Position in WASM__OP_STORES and width of each store from i32.store up. */
    static const uint8_t ops[9] = { 2, 3, 2, 3, 0, 1, 0, 1, 2 };
    static const uint8_t widths[9] = { 4, 8, 4, 8, 1, 2, 1, 2, 4 };
    uint32_t store = ops[op - 0x36u];
    uint32_t width = widths[op - 0x36u];
    wasm__operand_t v = wasm__lower_pop(t);
    wasm__operand_t e = wasm__lower_pop(t);
    int64_t imm = 0;
    int is_imm = 0;
    uint32_t value;
    uint32_t slot;
    uint32_t upper;
    uint32_t mode;
    uint32_t how; /* the _s, _a, or _i variant */

    if (v.kind == WASM__E_CONST && memory == 0) {
        imm = width == 4 ? (int64_t)(int32_t)(uint32_t)v.imm : (int64_t)v.imm;
        is_imm = wasm__lower_fits16(imm);
    }
    if (!is_imm) {
        if (v.kind >= WASM__E_CONST && e.kind > WASM__E_CONST && wasm__lower_reads(&e, v.home))
            wasm__lower_settle(t, &e);
        (void)wasm__lower_slot(t, &v);
    }
    if (memory != 0) {
        slot = wasm__lower_slot(t, &e);
        value = wasm__lower_use(t, v.slot, 1);
        wasm__lower_address_op(t, memory, wasm__lower_use(t, slot, 0), offset, width, 0);
        wasm__lower_op(t, WASM__OP_st_8_p + store, wasm__lower_pack(0, value, 0));
        return;
    }
    if (wasm__lower_is_indexed(t, &e, offset, width)) {
        uint32_t variant = wasm__lower_variant(t->acc.i, e.slot, e.index);

        how = is_imm ? 2u : t->acc.i == v.slot ? 1u : 0u;
        if (how == 1u) variant = 0;
        value = is_imm ? (uint32_t)imm : wasm__lower_use(t, v.slot, 0);
        slot = wasm__lower_use(t, e.slot, 1);
        wasm__lower_trap_op(t, WASM__OP_st_8_x32_ss_s + store * 18u + (t->mem_64 ? 9u : 0u) + variant * 3u + how,
                            wasm__lower_pack4(value, slot, wasm__lower_use(t, e.index, 2), e.scale));
        wasm__lower_word(t, (uint32_t)e.imm | (offset << 32));
        return;
    }
    mode = wasm__lower_address(t, &e, offset, width, &slot, &upper);
    how = is_imm ? 2u : t->acc.i == v.slot ? 1u : 0u;
    slot = slot == WASM__NO_SLOT ? 0u : wasm__lower_use(t, slot, 0);
    if (op == 0x39 && !is_imm && t->acc.f64 == v.slot)
        wasm__lower_trap_op(t, WASM__OP_st_f64_m32_s + mode, wasm__lower_pack(slot, 0, upper));
    else if (op == 0x38 && !is_imm && t->acc.f32 == v.slot)
        wasm__lower_trap_op(t, WASM__OP_st_f32_m32_s + mode, wasm__lower_pack(slot, 0, upper));
    else {
        value = is_imm ? (uint32_t)imm : wasm__lower_use(t, v.slot, 1);
        wasm__lower_trap_op(t, WASM__OP_st_8_m32_s_s + store * (WASM__NUM_MODES * 3u) + mode * 3u + how,
                            wasm__lower_pack(slot, value, upper));
    }
    if (mode == WASM__MODE_M64G) wasm__lower_word(t, offset);
}

WASM_PRIVATE void wasm__lower_memory(wasm__lower_t* t, uint8_t op) {
    if (op == 0x3F || op == 0x40) {
        static const wasm_valtype_t type = WASM_TYPE_I64;
        uint32_t memory = wasm__read_leb128_u32(&t->r);

        if (op == 0x3F) {
            uint32_t dst = wasm__lower_next_home(t);

            wasm__lower_guard(t);
            wasm__lower_op(t, memory == 0 ? WASM__OP_mem_size : WASM__OP_mem_size_n, wasm__lower_dst(t, dst));
            if (memory != 0) wasm__lower_reloc(t, WASM__RELOC_MEMORY, memory);
            wasm__lower_forget_floats(t);
            wasm__lower_def(t, dst, WASM__ACC_INT);
            wasm__lower_push_temp(t);
        } else {
            wasm__lower_c_op(t, memory == 0 ? WASM__OP_mem_grow : WASM__OP_mem_grow_n, 1, memory);
            if (memory != 0) wasm__lower_reloc(t, WASM__RELOC_MEMORY, memory);
            wasm__lower_c_results(t, 1, &type, 1);
        }
    } else {
        wasm__memarg_t memarg;

        if (wasm__read_memarg(&t->r, &memarg) != WASM_OK)
            t->r.malformed = 1;
        else if (op < 0x36)
            wasm__lower_load(t, op, memarg.memory_index, memarg.offset);
        else
            wasm__lower_store(t, op, memarg.memory_index, memarg.offset);
    }
}

/* Returns the position in WASM__OP_COPY_SIZES of a length of bytes, or -1. */
static int wasm__lower_copy_size(const wasm__lower_t* t, const wasm__operand_t* length) {
#define WASM__COPY_SIZE(n, p, T) n,
    static const uint8_t sizes[] = { WASM__OP_COPY_SIZES(WASM__COPY_SIZE, 0, 0) };
#undef WASM__COPY_SIZE
    uint32_t i;

    if (length->kind != WASM__E_CONST || length->imm > t->mem_bytes) return -1;
    for (i = 0; i < sizeof(sizes); i++) {
        if ((uint64_t)sizes[i] == length->imm) return (int)i;
    }
    return -1;
}

/* Returns the slot of the base of e, an address of memory 0, and leaves in *offset the rest of it, which fits 16 bits. */
static uint32_t wasm__lower_base(wasm__lower_t* t, wasm__operand_t* e, uint32_t* offset) {
    *offset = 0;
    if (e->kind == WASM__E_OFFSET && e->is_64 == t->mem_64 && wasm__lower_fits16((int64_t)e->imm)) {
        *offset = (uint32_t)e->imm & 0xFFFFu;
        return e->slot;
    }
    return wasm__lower_slot(t, e);
}

/* Emits a memory.copy or, if is_fill, memory.fill of memory 0 that needs no fuel for its size. */
static void wasm__lower_move(wasm__lower_t* t, int is_fill, wasm__operand_t* dst, wasm__operand_t* src,
                             wasm__operand_t* length) {
    int size = wasm__lower_copy_size(t, length);
    int is_zero = is_fill && src->kind == WASM__E_CONST && (src->imm & 0xFFu) == 0;
    uint32_t dst_offset = 0;
    uint32_t src_offset = 0;
    uint32_t slot_dst;
    uint32_t slot_src;

    if (length->kind != WASM__E_CONST || length->imm > t->mem_bytes) {
        slot_dst = wasm__lower_slot(t, dst);
        slot_src = wasm__lower_slot(t, src);
        (void)wasm__lower_slot(t, length);
        slot_dst = wasm__lower_use(t, slot_dst, 0);
        slot_src = wasm__lower_use(t, slot_src, 1);
        wasm__lower_trap_op(t, (is_fill ? WASM__OP_fill32 : WASM__OP_copy32) + (t->mem_64 != 0),
                            wasm__lower_pack4(slot_dst, slot_src, wasm__lower_use(t, length->slot, 2), 0));
        wasm__lower_forget_floats(t);
        return;
    }
    slot_dst = wasm__lower_base(t, dst, &dst_offset);
    if (size >= 0 && is_zero) {
        wasm__lower_trap_op(t, (t->mem_64 ? WASM__OP_zero64_2 : WASM__OP_zero32_2) + (uint32_t)size,
                            wasm__lower_pack(wasm__lower_use(t, slot_dst, 0), 0, (uint32_t)(int32_t)(int16_t)dst_offset));
        return;
    }
    slot_src = is_fill ? wasm__lower_slot(t, src) : wasm__lower_base(t, src, &src_offset);
    slot_dst = wasm__lower_use(t, slot_dst, 0);
    slot_src = wasm__lower_use(t, slot_src, 1);
    if (size >= 0 && !is_fill) {
        wasm__lower_trap_op(t, (t->mem_64 ? WASM__OP_copy64_2 : WASM__OP_copy32_2) + (uint32_t)size,
                            wasm__lower_pack4(slot_dst, slot_src, dst_offset, src_offset));
        return;
    }
    wasm__lower_trap_op(t, (is_fill ? WASM__OP_fill32_i : WASM__OP_copy32_i) + (t->mem_64 != 0),
                        wasm__lower_pack4(slot_dst, slot_src, dst_offset, src_offset));
    wasm__lower_word(t, length->imm);
    wasm__lower_forget_floats(t);
}

WASM_PRIVATE void wasm__lower_bulk_memory(wasm__lower_t* t, int is_fill) {
    uint32_t memory = wasm__read_leb128_u32(&t->r);
    uint32_t from = is_fill ? memory : wasm__read_leb128_u32(&t->r);
    wasm__operand_t length;
    wasm__operand_t src;
    wasm__operand_t dst;
    uint32_t slot_dst;
    uint32_t slot_src;
    uint32_t op;

    wasm__lower_settle_refs(t);
    length = wasm__lower_pop(t);
    src = wasm__lower_pop(t);
    dst = wasm__lower_pop(t);
    if ((memory | from) == 0) {
        int is_sized = wasm__lower_copy_size(t, &length) >= 0 &&
                       (!is_fill || (src.kind == WASM__E_CONST && (src.imm & 0xFFu) == 0));

        if (!t->is_metered || is_sized) {
            if (is_sized) wasm__lower_charge_more(t, length.imm / WASM__FUEL_BYTES_PER_UNIT);
            wasm__lower_move(t, is_fill, &dst, &src, &length);
            return;
        }
    }
    slot_dst = wasm__lower_slot(t, &dst);
    slot_src = wasm__lower_slot(t, &src);
    (void)wasm__lower_slot(t, &length);
    slot_dst = wasm__lower_use(t, slot_dst, 0);
    slot_src = wasm__lower_use(t, slot_src, 1);
    if ((memory | from) == 0)
        op = is_fill ? WASM__OP_fill : WASM__OP_copy;
    else
        op = is_fill ? WASM__OP_fill_n : WASM__OP_copy_n;
    wasm__lower_trap_op(t, op, wasm__lower_pack4(slot_dst, slot_src, wasm__lower_use(t, length.slot, 2), 0));
    if ((memory | from) != 0) wasm__lower_reloc(t, WASM__RELOC_MEMORY, memory);
    if ((memory | from) != 0 && !is_fill) wasm__lower_reloc(t, WASM__RELOC_MEMORY, from);
    wasm__lower_forget(t);
}
