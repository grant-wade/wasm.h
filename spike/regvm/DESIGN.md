# Register VM design

The contract for moving `src/exec` from the stack interpreter to a register VM. `spike/regvm` is a working prototype of the scalar part: reuse its ideas and code, fix its shortcuts. This directory is deleted in phase 4.

## Goal

One engine, as fast as it can reasonably be, with every feature `wasm.h` has. The gate is the corax self-build, with output identical to the native compiler's: the target for phase 5 is at most 96 G cycles on the Mac (prototype 91.6 G, stack interpreter 169.4 G), and earlier phases may be a little over it. Breaking the public API is allowed where it makes the result simpler or faster; list each break in the phase report.

## Build flag

`WASM_REGISTER_VM` (0 by default until phase 4) selects the engine at compile time; `./cbuild --register-vm` sets it for every target. The two engines never coexist in one binary. With the flag off, everything builds and tests exactly as on `main`.

With the flag on, a function that uses a feature not yet ported loads, and traps when called with an error message naming the unsupported instruction. It never miscompiles.

## Files

- `src/exec/ops.h`: op lists, operand word layouts, branch encoding. `src/exec/ops_<area>.h`: the op list of an area phase 3 fills in.
- `src/exec/lower.{h,c}`: the translator's core: pending operands, emission, labels, relocations, offset tables, charges. `src/exec/lower_<area>.c`: one file per instruction area (scalar, control, memory, gc, bulk, exceptions, cont, simd, atomic).
- `src/exec/run.{h,c}`: dispatch, entry, suspension, calls. Handler bodies live in one `run_<area>.inc` per area, compiled only through `run.c`.

Keep areas in separate files, with small registration points in shared files, because phase 3 has three agents working at once. AGENTS.md rules on headers, C99, warnings, amalgamation, and `wasm_runtime_sources` apply.

## Frames

- Locals and operands share the slots of `wasm__exec_stack_t`. A frame is its locals, then one slot per operand stack position; a v128 takes two. A callee's frame starts at its arguments in the caller's frame, and results are left there.
- A side array holds one small record per active call: function, resume pc, return pc, frame base as a slot index, and distance from the caller's base. It gives backtraces, the call depth limit, GC, exceptions, and continuations one way to walk frames. Return addresses are not kept in slots.
- The slot array grows by moving. Nothing but the running handlers holds a pointer into it, and they reload the frame pointer after anything that can grow it.
- `max_stack_values` counts locals and operands. The frame arena and its config fields go away.
- A local is zeroed at entry if it can be read before it is written, and always if it is a reference.

## Code

- Code is an array of `uint64_t`: a handler address, then a word of 16-bit slot numbers and immediates, then any further words. Handler addresses go through one accessor, so a denser encoding can be tried later.
- The operand word's fields, from the low bits, are W0 to W3. Computations write slot W0 from slots W1 and W2 or an immediate in the upper half. Branches test W0 and W1 and hold their distance in the upper half. Loads have the result in W0, the address in W1, and the offset above; stores the address in W0 and the value in W1. `src/exec/ops.h` describes the rest.
- Handler bodies are written once and build three ways: tail calls where the compiler has `musttail` and `preserve_none` (clang, and GCC 16 on arm64 and x86-64, both verified), computed goto on other GCC and clang versions, and a standard C switch elsewhere (MSVC). `WASM_VM_DISPATCH` forces each mode for tests. With an empty `asm` before each jump, computed goto is as fast as tail calls with clang.
- MSVC does not optimize a function as large as all handlers together, so with the switch they are spread over functions that pass on the ops they lack. `WASM__NEXT_LOOP(name)` between the includes in `run.c` starts the next function. `cbuild` turns on MSVC's warning C4883, which reports a function too large to optimize.
- 32-bit hosts are supported.
- Slots beyond 16 bits are reached with wide move ops through six low scratch slots, two for each of an op's three operands. No valid function is rejected for its size. A call moves parameters past the scratch slots up itself, so a frame has its final layout at every stop.
- A v128 is two slots of its frame in slot order.
- Code that holds pointers into its module instance (globals, tables, functions) records a relocation for each, applied by `wasm__copy_translation`. Specialize on declared minimum sizes only, never on current ones.
- Each op that can trap, call, or stop maps to the bytecode offset of the Wasm instruction responsible, also when ops are fused.

## Translator

- Pending operands (locals, constants, offsets, scaled and indexed addresses) emit nothing until needed, as in the prototype. Known traps from the prototype: a pending entry may name the slot one above its own, which the next push overwrites; an i32 slot may have dirty upper bits after `i32.wrap_i64`; folding a wrapped address constant into a load offset changes which accesses trap.
- It uses the heights, operand types, and stack maps validation already computes, and runs in linear time in the size of the body, including for deep stacks and many locals.
- An operand that would read slots further up than the one above its own is computed at once. Operations with a constant on the left (`2 * (x rotr y)`) lead to such operands.

## Accumulators

The last i32/i64, f64, and f32 results stay in machine registers, and with tail calls the last v128 (`WASM__VEC_ACC`). An accumulator is written through to its slot, is invalid at labels, and never survives an op that can collect, suspend, or move the stack.

## GC maps

Before an op that can collect or stop, pending operands move to their own slots if any operand is a reference, which makes the validator's map exact. Every reference is therefore found in exactly the slots that hold it, and stale slots are never traced.

The validator records a map as the topmost reference on the operand stack, and each reference names the next one down. An entry covers the instructions up to the next entry, so recording is linear in the size of the body. `wasm__frame_stack_map` and `wasm__stack_map_ref` walk them.

## Fuel and stops

- `wasm_config_t.meter_fuel` chooses metering when the runtime is created. Setting fuel on an unmetered runtime is an error. A metering runtime starts with `UINT64_MAX` units.
- Metered translation emits a `charge` op at the start of each basic block; unmetered code has none. A block ends at a branch, at a label something branches to, and after a call or another instruction that can throw or suspend. Ending it at calls keeps the total exact when an exception leaves the rest of the block unrun.
- The total for a call that finishes equals the interpreter's: one unit per instruction except `block`, `loop`, `end`, `delegate`, and the reinterpretations, where `else`, `catch`, and `catch_all` cost their unit when the body before them runs into them, plus the charges for the size of bulk instructions.
- A trap reports the whole block it is in as used.
- A fuel stop falls before a block runs. A charge larger than the fuel left takes all of it and keeps the rest as `rt->fuel_debt`, which resuming pays first; until it is paid, resuming stops again. A call therefore finishes with any positive budget per step, however small, and the total stays the same. Calls that cannot be resumed and cancelled calls drop their debt.
- A bulk instruction charges for its size when it runs, after it has checked its bounds, with `wasm__charge_fuel` or `WASM__CHARGE_BYTES` and `WASM__CHARGE_ELEMS`. If the fuel does not cover it, it returns `WASM_ERR_OUT_OF_FUEL` before it has an effect; once the debt is paid it runs again, and the same call charges nothing. One that then fails without an effect, as `memory.grow` can, returns the units with `wasm__refund_fuel`. Sizes known in translation join the block's charge (`wasm__lower_charge_more`).
- The interpreter still stops at any instruction, with the same debt for bulk instructions.
- The API is the same in both builds until phase 4.
- Interrupts are polled at function entry and on backward branches, as today. A loop branch stops after it has moved its operands, at the start of the loop, and the frame reports the loop's first instruction.
- Stops leave the frames in place with `rt->resume_pc` set to where the call goes on. `rt->nonresumable_depth` decides whether the call is suspended or fails. A host function that yields in a tail call resumes at `rt->ret_yielded`, with its results at the start of the frame that made the call.
- A module compiled for one kind of metering is validated and translated again when it is instantiated in a runtime of the other.
- NaN results, trap order, error codes, and messages stay as they are.

## Exceptions

Try blocks cost nothing to enter. Each function has a table of clauses (`wasm__catch_t` in `src/module.h`), ordered by the end of the words they cover, those of inner blocks first and in source order within a block. Each names the next clause that covers all it covers, and an entry of kind `WASM__CATCH_DELEGATE` sends the search on to a later entry. `wasm__find_catch(func, pc, from)` returns the next clause that covers a frame's pc, by binary search and then along those links. A clause lands directly at its label with the values in the label's slots. Only labels of the function body need code of their own, a return at the end of the function.

`wasm__exn_unwind` hands the pending exception to the innermost clause that catches it, through the parents of a continuation's stack down to where the running loop started. It changes nothing if none does, and the backtrace of an uncaught exception starts at the throw. Ops that throw call it and go on in the frame it returns. A host function returns `WASM__ERR_EXCEPTION`, which leaves the loop, and `wasm__run_frames` calls it. A host tail call that throws has given up its frame.

A legacy catch clause holds its exception only if a `rethrow` in it names it. The slots for held exceptions follow the locals, one for each level of nested clauses (`num_held`, counted in validation), are zeroed at entry, and point to entries of `rt->held_exns`. `exn_drop` releases them where a branch, return, or tail call leaves the clause, and unwinding and dropping frames release them too. A branch emitted by other means than `wasm__lower_jump` must check `wasm__lower_leaves_held`, as `wasm__lower_in_place` does.

## Continuations

A continuation's first frame returns to `cont_exit`. A frame that waits on another stack has `pc` after its op, and its stack's `sp` at the op's operands, where the results go. `parked` marks a stack that waits after `suspend` or `switch`: its top frame uses the stack map of the next instruction, because `cont.bind` may have added results. The handlers of a resume follow its op, which `handlers` of the resumed stack points to.

## Working with the core

**Frame record** (`src/exec/state.h`)
- `pc` is always where the frame resumes: one word past the start of the op it stopped at, or `func->ops` before the first.
- `ret` is what returning runs: the caller's `pc`, `rt->ret_exit` for a host call, or `rt->ret_reload` when the caller is another module.
- The `wasm__frame_*` helpers work for both engines. `wasm__translated_offset(func, pc)` gives the bytecode offset.

**Running** (`src/exec/run.c`)
- Call `wasm__run_sync` after anything that can move the stacks or switch modules.
- After a call the accumulators hold its first result; a resume restores that.
- `exec->sp` bounds the operands the collector reads in the top frame. It is the start of the arguments while a host function runs or has yielded, and the end of the frame at other stops.
- `rt->run_error` is what the last run ended with, and `rt->resume_pc` is set only if it can go on.

**Lowering** (`src/exec/lower.h`)
- Read operands with `wasm__lower_slot` or `wasm__lower_clean_slot`, then `wasm__lower_use` for the op field. Write results with `wasm__lower_dst`, emit the op and all its words, then call `wasm__lower_def`. Wide frames depend on that order.
- Use `wasm__lower_trap_op` for anything that can trap, call, or stop. Call `wasm__lower_guard` before writing a slot no operand was popped from.
- References never stay pending as constants.
- Call `wasm__lower_settle_refs` before popping the operands of an instruction that can collect or stop.
- Call `wasm__lower_end_charge` after an instruction that can branch, throw, or suspend, and where branches arrive. `wasm__lower_bind`, `wasm__lower_cond_branch`, and `wasm__lower_call` do it themselves. After a fused op for two instructions, both are in the same charge.
- An op that collects must not read references through `wasm__lower_use`: the scratch slots of a wide frame are not traced. `wasm__lower_c_op` passes operands in their own slots.

**v128 values**
- `wasm__lower_push_v128`, `wasm__lower_use_v128`, and `wasm__lower_def` with `WASM__ACC_V128` are the v128 forms of `push_temp`, `use`, and `def`. `wasm__lower_dst` serves both. `wasm__lower_push_types` picks by type.
- Handlers read and write a v128 with `WASM__VL` and `WASM__VS`, which keep its accumulator right. `src/simd/vector.h` has a `WASM__VEC_<name>` for each instruction, on native vectors.
- A v128 operand is a temporary or a local. `wasm__lower_slot` gives its first slot.
- An op whose result is in W0 and whose last words are its own lets a following `local.set` retarget it, as scalar ops do.
- Handlers read all operands before they write the result, which may overlap them. `WASM__MOVE_V128` does.

**Calling C code**
- `WASM__C_OP(name, fn, len)` in a `run_<area>.inc` defines the op `name` of `len` words that calls `fn`, a `wasm__c_op_t` (`run.h`). `ref_func`, `mem_grow`, `copy`, and `fill` use it.
- `fn(rt, fp, pc)` reads its operand word at `pc[1]` and reaches the frame through the top of `rt->exec`. `fp` is stale once anything moves the stacks. It may collect: the frame's pc and `exec->sp` are set.
- `WASM__FRAME_OP(name, fn)` is for ops that always go on elsewhere, and reaches the next op faster.
- It returns `WASM_OK` to go on with the next op; `WASM_ERR_OUT_OF_FUEL` or `WASM_ERR_INTERRUPTED`, before it has an effect, to stop and run again, or with `rt->resume_pc` set to stop there; `WASM__ERR_CALL_FRAME` to start the frame it pushed; `WASM__ERR_RESUME_FRAME` to go on at the pc of the top frame of `rt->exec`, which may be another stack, with `rt->call_result` in the accumulators; `WASM__ERR_EXCEPTION` to unwind; or an error to trap.
- Emit it with `wasm__lower_c_op(t, op, count, imm)`, any further words, and `wasm__lower_c_results(t, count, types, n)`: the top `count` operands are in their own slots from slot `(uint32_t)pc[1]`, `imm` is `pc[1] >> 32`, and results go where the operands started. An op with its own operand fields uses `wasm__lower_trap_op` and must then call `wasm__lower_forget`.

**Filling in an area** (gc, bulk, exceptions, cont, simd, atomic): list ops in `ops_<area>.h`, translate them in `lower_<area>.c`, put handlers in `run_<area>.inc`, and keep the C functions they call in `src/exec/<area>.c`, whose header `run.c` includes. `run.c`, `ops.h`, `lower.c`, `build.c`, and `amalgamation.h` have these registered. Wide arithmetic goes in `wasm__lower_wide_arithmetic` (`lower_scalar.c`), and other memories in `lower_memory.c` and `run_memory.inc`, including `memory.copy` and `memory.fill`; `memory.init` and `data.drop` belong to bulk.

Put includes above any `#if`, because the amalgamator expands each file once.

## Phases

1. Core: everything above for scalar instructions, memory 0, globals, tables as far as `call_indirect` needs them, calls of all kinds including imports, other modules, and tail calls, stack growth, traps, backtraces, interrupts, and the three dispatch modes.
2. GC maps, suspend and resume, host yields, fuel, and module copying.
3. In parallel: (a) GC, reference, table, and bulk instructions; (b) exceptions and stack switching; (c) SIMD, atomics, wide arithmetic, and other memories.
4. Bring MSVC's compile time down (69 s at `/O2` and 487 s at `/O1` for `run.c`, against 10 s for the interpreter), trying its own tail call support first. Make the register VM the only engine, delete the old one and `spike/`, port the translator tests, update docs, Zig bindings, and the changelog.
5. Performance work.
