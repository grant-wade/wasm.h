#include "lower_atomic.h"
#include "lower_memory.h"
#include "../instructions.h"

#if WASM_REGISTER_VM

WASM_PRIVATE void wasm__lower_atomic(wasm__lower_t* t, uint8_t op) {
    static const wasm_valtype_t i32 = WASM_TYPE_I32;
    uint32_t subop = wasm__read_leb128_u32(&t->r);
    uint32_t kind; /* position of the op's group of sizes, 8 for cmpxchg */
    uint32_t size_log2;
    uint32_t value = 0;
    uint32_t replacement = 0;
    uint32_t to;
    wasm_valtype_t type;
    wasm__memarg_t memarg;
    wasm__operand_t operands[3];
    uint32_t count;
    uint32_t i;

    if (subop == 0x03) {
        (void)wasm__read_u8(&t->r);
        wasm__lower_op(t, WASM__R_atomic_fence, 0);
        return;
    }
    if (!wasm__atomic_access(subop, &size_log2, &type) || wasm__read_memarg(&t->r, &memarg) != WASM_OK) {
        wasm__lower_unsupported(t, op, subop);
        return;
    }
    if (subop < 0x10) {
        count = subop == 0x00 ? 2u : 3u;
        wasm__lower_c_op(t, subop == 0x00 ? WASM__R_atomic_notify : WASM__R_atomic_wait, count, 1u << size_log2);
        wasm__lower_reloc(t, WASM__RELOC_MEMORY, memarg.memory_index);
        wasm__lower_word(t, memarg.offset);
        wasm__lower_c_results(t, count, &i32, 1);
        return;
    }
    kind = (subop - 0x10u) / 7u;
    count = kind == 0 ? 1u : kind == 8u ? 3u : 2u;
    for (i = count; i-- > 0;) operands[i] = wasm__lower_pop(t);
    for (i = 0; i < count; i++) (void)wasm__lower_slot(t, &operands[i]);
    if (count > 1) value = wasm__lower_use(t, operands[1].slot, 1);
    if (count > 2) replacement = wasm__lower_use(t, operands[2].slot, 2);
    wasm__lower_address_op(t, memarg.memory_index, wasm__lower_use(t, operands[0].slot, 0), memarg.offset,
                           1u << size_log2, 1);
    to = WASM__R_atomic_load8 + kind * 4u + size_log2;
    if (kind == 1) {
        wasm__lower_op(t, to, wasm__lower_pack(0, value, 0));
        return;
    }
    wasm__lower_op(t, to, wasm__lower_pack(wasm__lower_dst(t, operands[0].home), value, replacement));
    wasm__lower_def(t, operands[0].home, WASM__ACC_INT);
    wasm__lower_push_temp(t);
}
#endif /* WASM_REGISTER_VM */
