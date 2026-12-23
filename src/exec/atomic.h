#ifndef WASM_SRC_EXEC_ATOMIC_H
#define WASM_SRC_EXEC_ATOMIC_H

#include "../internal/config.h"

#if !WASM_REGISTER_VM
WASM_PRIVATE wasm_error_t wasm__exec_atomic(wasm_module_t* mod, wasm__call_frame_t* cf);
#else
/* Read-modify-writes, in the order of their subopcodes. */
enum { WASM__RMW_ADD, WASM__RMW_SUB, WASM__RMW_AND, WASM__RMW_OR, WASM__RMW_XOR, WASM__RMW_XCHG };

#if defined(__GNUC__) || defined(__clang__)
typedef uint64_t wasm__op_atomic64_t __attribute__((aligned(8)));
#else
typedef uint64_t wasm__op_atomic64_t;
#endif

/* Applies kind, a WASM__RMW_*, to the size bytes at p; returns the value they had. */
WASM_PRIVATE uint64_t wasm__run_atomic_rmw(uint8_t* p, uint32_t size, uint32_t kind, uint64_t operand);

/* The functions of the ops atomic_notify and atomic_wait, each a wasm__c_op_t. */

WASM_PRIVATE wasm_error_t wasm__run_atomic_notify(wasm_runtime_t* rt, union wasm__slot_t* fp, const uint64_t* pc);

WASM_PRIVATE wasm_error_t wasm__run_atomic_wait(wasm_runtime_t* rt, union wasm__slot_t* fp, const uint64_t* pc);
#endif

#endif /* WASM_SRC_EXEC_ATOMIC_H */
