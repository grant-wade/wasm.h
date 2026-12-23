/* bench/wasm_bench.c with its kernels run by regvm. */
#define WASM_IMPL
#include "wasm.h"
#include "regvm.h"
#define wasm_call regvm_call
#include "../../bench/wasm_bench.c"
