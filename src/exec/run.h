#ifndef WASM_SRC_EXEC_RUN_H
#define WASM_SRC_EXEC_RUN_H

#include "../internal/config.h"
#include "../internal/slot.h"

#if WASM_REGISTER_VM
/* Runs an instruction for a WASM__C_OP: fp is slot 0 of the top frame of rt->exec, and pc is at the op. It may collect
 * and move the stacks. */
typedef wasm_error_t (*wasm__c_op_t)(wasm_runtime_t* rt, wasm__slot_t* fp, const uint64_t* pc);

/* Returns the handler word of op, one of ops.h's. */
WASM_PRIVATE uint64_t wasm__op_word(uint32_t op);
#endif

#endif /* WASM_SRC_EXEC_RUN_H */
