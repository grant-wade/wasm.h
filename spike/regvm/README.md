# regvm

A register-based executor for modules loaded by `wasm.h`. It has its own translator and handlers and uses the runtime's loader, validator, memory, tables, globals, and host imports.

| File | Contents |
| --- | --- |
| `regvm.h` | Runtime, calls, and the tail-call and computed-goto dispatchers |
| `regvm_ops.h` | Op lists |
| `regvm_handlers.inc` | Handler bodies |
| `regvm_translate.h` | Translator from Wasm bytecode |
| `bench.c` | `bench/wasm_bench.c` on regvm |
| `run.c` | Any program built on `wasm.h`, on regvm |
| `spectest.c` | `test/spectest_runner.c` on regvm |
| `workloads.c` | C programs to compile to Wasm |

## Design

- A frame holds the locals, the return address, and one slot per operand stack position. A callee's frame starts at its arguments in the caller's frame.
- `local.get`, constants, additions of constants, and scaled indexes emit no op until something needs their value in a slot.
- Each op is a handler address, a word of 16-bit slot numbers and immediates, and up to one more word.
- The last integer, f64, and f32 results are also held in machine registers.

## Build

```sh
cc -std=gnu11 -O3 -DNDEBUG -I. -Ispike/regvm -o regvm_bench spike/regvm/bench.c
cc -std=gnu11 -O3 -DNDEBUG -w -I. -Ispike/regvm -DRV_PROGRAM='"path/to/main.c"' -o regvm_run spike/regvm/run.c
```

`regvm.h` lists the `RV_*` build options. `RV_TAIL=1` needs `musttail` and `preserve_none`.

## Results

Apple M5 Pro, Apple clang 21, `-O3`. Cycles in millions, best of 3; corax is the mean of 2 or 3 runs.

| Program | Interpreter | regvm, tail calls | regvm, computed goto |
| --- | ---: | ---: | ---: |
| corax self-build | 169,400 | 91,600 (1.85x) | 124,700 (1.36x) |
| sha256 | 523 | 337 (1.55x) | 340 (1.54x) |
| sort | 13,078 | 6,517 (2.01x) | 8,164 (1.60x) |
| hash | 1,188 | 642 (1.85x) | 851 (1.40x) |
| matmul | 1,031 | 364 (2.83x) | 371 (2.78x) |
| nbody | 971 | 317 (3.06x) | 518 (1.87x) |
| lz | 950 | 516 (1.84x) | 591 (1.61x) |
| vm | 2,118 | 1,266 (1.67x) | 1,158 (1.83x) |
| mandel | 822 | 282 (2.91x) | 381 (2.16x) |
| queens | 530 | 251 (2.11x) | 326 (1.63x) |

## Not supported

Functions that use SIMD, GC, exceptions, stack switching, atomics, memories other than memory 0, or `return_call_indirect` trap when called, as do calls into other modules. There is no fuel, suspension, backtrace, call depth limit, or stack growth.
