#ifndef WASM_SRC_EXEC_OPS_BULK_H
#define WASM_SRC_EXEC_OPS_BULK_H

/* Ops of the table instructions, memory.init, and data.drop, in the format of ops.h. The word after the operand word of
 * the table ops points at the table. */

/* table.get: result W0, index W1. table.set: index W0, value W1; func for function references, any for the
 * references the collector moves, and ref for others, with the type of the value in W2; tset_slow stores what they do
 * not. */
#define WASM__R_TABLE_ACCESSES(X)                                                                     \
    X(tget_func_s) X(tget_func_a) X(tget_ref_s) X(tget_ref_a) X(tset_slow) X(tset_func_ss) X(tset_func_as) \
    X(tset_func_sa) X(tset_any_ss) X(tset_any_as) X(tset_any_sa) X(tset_ref_ss) X(tset_ref_as)        \
    X(tset_ref_sa) X(table_size)

/* Instructions that call C, by the slot of their first operand. table_copy has another word for the source table. The
 * upper half of the operand word is the segment index of the last four; memory_init has a word for the memory index. */
#define WASM__R_BULK_C_OPS(X) \
    X(table_grow) X(table_fill) X(table_copy) X(table_init) X(elem_drop) X(memory_init) X(data_drop)

#define WASM__R_BULK_OPS(X) WASM__R_TABLE_ACCESSES(X) WASM__R_BULK_C_OPS(X)

#endif /* WASM_SRC_EXEC_OPS_BULK_H */
