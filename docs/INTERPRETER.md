# Interpreter

Validation of a function body is followed by its translation into register code, which the handlers in `src/exec/run.c` run. This page describes the structures both sides share. Comments in the headers named here have the details.

## Files

| Files in `src/exec/` | Contents |
| --- | --- |
| `ops.h`, `ops_<area>.h` | The ops, their operand words, relocation and catch clause kinds. |
| `translate.{h,c}` | Translating, copying, and freeing functions, and lookups in translated ones. |
| `lower.{h,c}`, `lower_<area>.{h,c}` | Translation of instructions, by area. |
| `run.{h,c}`, `run_<area>.inc` | Dispatch, calls, entry, and resumption; handlers, by area. |
| `state.h`, `stack.{h,c}`, `frames.{h,c}` | Call frames, fuel, execution stacks, backtraces, and stack maps. |
| `exceptions.c`, `cont.c`, `gc.c`, `bulk.c`, `atomic.c`, `calls.c` | C functions the handlers call. |

## Frames

- Locals and operands share the 8-byte slots of `wasm__exec_stack_t`. A frame is its locals, the exceptions its legacy catch clauses hold, then one slot per operand stack position; a v128 takes two. A callee's frame starts at its arguments in the caller's frame, and its results are left there.
- `wasm__call_frame_t` records each running call. `pc` is where the frame resumes, one word past the start of the op it stopped at, and `ret` is what returning runs: the caller's `pc`, or an op of `wasm_runtime_t.ret_*`.
- The slot array grows by moving. Only running handlers hold pointers into it. `wasm__run_sync` runs after anything that can move the stacks or run code of another module.
- A call zeroes the locals that can be read before they are written, and those that hold references.
- A frame of more than 65,536 slots reserves six low slots, through which `get_wide` and `put_wide` move operands an op's fields cannot name.

## Code

- An op is a handler word, an operand word of four 16-bit fields, W0 to W3 from the low bits, and any further words. Results go to slot W0. Suffixes of an op's name say where its operands are: `s` a slot, `a` an accumulator, `i` an immediate.
- The last i32, i64, or reference, the last f64, the last f32, and, with tail calls, the last v128 are also in accumulators. A result is always written to its slot too. Accumulators are undefined where branches arrive and after ops that collect, suspend, or move the stacks.
- A word that points into the module instance has an entry in `relocs`, which `wasm__copy_translation` applies to each instance of a compiled module. Code depends only on declared minimum sizes of memories and tables.
- `op_offsets` maps each op that can trap, call, or stop to the bytecode offset of the instruction it belongs to.

## Translation

- An operand stays pending as a local, constant, offset, shift, rotation, or scaled or indexed address until an op needs it, and comparisons join the branches that test them. A load that only such a comparison, a sum, or an address uses joins it too, and traps as the instruction it is; the second load of a `ld_ptr` op has its own entry in `op_offsets`.
- A local that is set once, before every read, stands for its value, with no op, if that is a constant, another local, or an address in one, and no read follows a set of the other local. If it is that other local plus a constant that the other local is set to, `step32` or `step64` does both sets there. `wasm__lower_scan_locals` reads the body for this before its translation.
- Where a loop repeats if a local it just stepped passes a comparison, one `count` op does all of it. A loop that starts by comparing a local and leaving repeats at the op after that branch. If the body reads the counter at once, the loop starts with an `lda` of it, which `count` skips. An interrupt at a `count` stops at the loop's start.
- Before an instruction that can collect or stop, `wasm__lower_settle_refs` moves every operand to its own slot if any is a reference. The stack maps from validation then name exactly the slots that hold references.
- Read operands with `wasm__lower_slot` or `wasm__lower_clean_slot`, then `wasm__lower_use`. Get the result's field from `wasm__lower_dst`, emit the op with all its words, then call `wasm__lower_def`. Wide frames depend on that order.
- Use `wasm__lower_trap_op` for ops that can trap, call, or stop, and `wasm__lower_end_charge` after instructions that can branch, throw, or suspend and where branches arrive.
- An i32 in a slot may have upper bits set after `i32.wrap_i64`; `wasm__lower_clean_slot` clears them.
- With `WASM_PLAIN_TRANSLATION` defined, `wasm_runtime_t.translates_plainly` turns off pending operands, accumulators, fused ops, known bits, and jump threading. The [fuzzers](BUILDING.md#ci-and-fuzzing) compare the two translations.

## Dispatch

Handler bodies are written once and build three ways, which `WASM_VM_DISPATCH` or `./cbuild --vm-dispatch` selects:

| Mode | Handlers | Default for |
| --- | --- | --- |
| 1, `tail` | Functions that tail call each other | GCC and Clang with `musttail` on arm64 and x86-64; on Windows, Clang that also has `preserve_none` |
| 2, `goto` | Labels reached by computed goto | Other versions of GCC on arm64, and of Clang on arm64 and x86-64 |
| 3, `switch` | Cases of a switch | Other compilers, versions, and targets |

`tail` handlers use the `preserve_none` calling convention where the compiler has it.

With optimization, a translation unit with the implementation compiles in under half a minute with `tail` and `switch`, in about half a minute with MSVC, and in up to several minutes with `goto`, depending on the target.

With `switch`, handlers of the same kind share the code they end with (`WASM__SHARES_CODE`), and the vector and atomic ones are in a second function, `wasm__run_vector_loop`. MSVC's compile time grows faster than the size of a function, and warning C4883, which `cbuild` turns on, reports one too large to optimize. MSVC for ARM64 compiles `wasm__run_loop` without optimization; Clang for ARM64 Windows uses `tail`.

## Calls

- A call checks the frame of the callee against `frame_slots`, which is `UINT32_MAX` if a frame needs more than that. Its op also does the last moves or constant of its arguments.
- `enter32` and `enter64` do the start of a function that lowers a stack pointer global and traps if it passes a limit. A caller that finds a 64-bit one with `wasm__lower_read_entry` uses a `_framed` call, which runs `enter64` too.

## Ops that call C

`WASM__C_OP(name, fn, len)` defines an op of `len` words that calls `fn`, a `wasm__c_op_t`, which may collect and move the stacks. Emit it with `wasm__lower_c_op`, any further words, and `wasm__lower_c_results`; its operands are in their own slots from the one in the lower half of the operand word. `fn` returns

- `WASM_OK` to go on with the next op,
- `WASM_ERR_OUT_OF_FUEL` or `WASM_ERR_INTERRUPTED`, before it has an effect, to stop and run again, or with `rt->resume_pc` set to go on there,
- `WASM__ERR_CALL_FRAME` or `WASM__ERR_RESUME_FRAME` to start or go on in the top frame, `WASM__ERR_EXCEPTION` to unwind, or
- an error to trap.

## Fuel and stops

- Code of a metering runtime starts each basic block with a `charge` op. A block ends at a branch, where branches arrive, and after a call or another instruction that can throw or suspend. Bulk instructions charge for their size when they run, after checking their bounds.
- A charge the fuel does not cover takes what is left and stops with the rest as `rt->fuel_debt`, which resuming pays first.
- Interrupts are polled at function entry and on backward branches.
- A stop leaves the frames in place and sets `rt->resume_pc`. `rt->nonresumable_depth` decides whether the call is suspended or fails.

## Exceptions and continuations

- Entering a try block runs nothing. `wasm__find_catch` searches a function's `catches` for the clauses that cover a frame's `pc`, from the inside out, and `wasm__exn_unwind` goes on in the frame of the clause it finds.
- A legacy catch clause holds its exception in a slot of the frame only if a `rethrow` names it; `exn_drop` releases it where a branch, return, or tail call leaves the clause.
- Each running continuation has its own `wasm__exec_stack_t`, and its first frame returns to `cont_exit`. The handlers of a `resume` follow its op.
