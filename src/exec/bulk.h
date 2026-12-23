#ifndef WASM_SRC_EXEC_BULK_H
#define WASM_SRC_EXEC_BULK_H

#include "../internal/config.h"
#include "run.h"

/* The instructions run.c calls out for; ops_bulk.h describes the words they read. */
WASM_PRIVATE wasm_error_t wasm__run_table_grow(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_table_fill(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_table_copy(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_table_init(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_elem_drop(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_memory_init(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);
WASM_PRIVATE wasm_error_t wasm__run_data_drop(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);

#endif /* WASM_SRC_EXEC_BULK_H */
