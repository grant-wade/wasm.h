#ifndef WASM_SRC_EXEC_OPS_BULK_H
#define WASM_SRC_EXEC_OPS_BULK_H

/* Ops of the table instructions, memory.init, and data.drop, in the format of ops.h. */

/* table.get: result W0, index W1, table in the next word. table.set: index W0, value W1, the same. func is for function
 * references, any for those the collector moves, and ref for others, whose type is W2. */
#define WASM__R_TABLE_ACCESSES(X) \
    X(tget_func) X(tget_ref) X(tset_slow) X(tset_func) X(tset_any) X(tset_ref) X(table_size)

/* Ops that call C on operands from the slot in the lower half up, with a segment index in the upper half, then a word
 * for each table, or for memory_init the memory index. */
#define WASM__R_BULK_C_OPS(X) \
    X(table_grow) X(table_fill) X(table_copy) X(table_init) X(elem_drop) X(memory_init) X(data_drop)

#define WASM__R_BULK_OPS(X) WASM__R_TABLE_ACCESSES(X) WASM__R_BULK_C_OPS(X)

#endif /* WASM_SRC_EXEC_OPS_BULK_H */
