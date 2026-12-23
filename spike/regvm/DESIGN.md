# Register VM design

The contract for moving `src/exec` from the stack interpreter to a register VM. `spike/regvm` is a working prototype of the scalar part: reuse its ideas and code, fix its shortcuts. This directory is deleted in phase 4.

## Goal

One engine, as fast as it can reasonably be, with every feature `wasm.h` has. The gate is the corax self-build, with output identical to the native compiler's: the target for phase 5 is at most 96 G cycles on the Mac (prototype 91.6 G, stack interpreter 169.4 G), and earlier phases may be a little over it. Breaking the public API is allowed where it makes the result simpler or faster; list each break in the phase report.

## Build flag

`WASM_REGISTER_VM` (0 by default until phase 4) selects the engine at compile time; `./cbuild --register-vm` sets it for every target. The two engines never coexist in one binary. With the flag off, everything builds and tests exactly as on `main`.

With the flag on, a function that uses a feature not yet ported loads, and traps when called with an error message naming the unsupported instruction. It never miscompiles.

## Files

- `src/exec/ops.h`: op lists, operand word layouts, branch encoding.
- `src/exec/lower.{h,c}`: the translator's core: pending operands, emission, labels, relocations, offset tables. `src/exec/lower_<area>.c`: one file per instruction area (scalar, control, memory, and later gc, simd, atomic, exceptions, cont).
- `src/exec/run.{h,c}`: dispatch, entry, suspension, calls. Handler bodies live in one file per area, compiled only through `run.c`.

Keep areas in separate files, with small registration points in shared files, because phase 3 has three agents working at once. AGENTS.md rules on headers, C99, warnings, amalgamation, and `wasm_runtime_sources` apply.

## Frames

- Locals and operands share the slots of `wasm__exec_stack_t`. A frame is its locals, then one slot per operand stack position; a v128 takes two. A callee's frame starts at its arguments in the caller's frame, and results are left there.
- A side array holds one small record per active call: function, resume pc, frame base as a slot index, and open exception handlers. It gives backtraces, the call depth limit, GC, exceptions, and continuations one way to walk frames. Return addresses are not kept in slots.
- The slot array grows by moving. Nothing but the running handlers holds a pointer into it, and they reload the frame pointer after anything that can grow it.
- `max_stack_values` counts locals and operands. The frame arena and its config fields go away.
- A local is zeroed at entry if it can be read before it is written, and always if it is a reference.

## Code

- Code is an array of `uint64_t`: a handler address, then a word of 16-bit slot numbers and immediates, then any further words. Handler addresses go through one accessor, so a denser encoding can be tried later.
- The operand word's fields, from the low bits, are W0 to W3. Computations write slot W0 from slots W1 and W2 or an immediate in the upper half. Branches test W0 and W1 and hold their distance in the upper half. Loads have the result in W0, the address in W1, and the offset above; stores the address in W0 and the value in W1. `src/exec/ops.h` describes the rest.
- Handler bodies are written once and build three ways: tail calls where the compiler has `musttail` and `preserve_none` (clang, and GCC 16 on arm64 and x86-64, both verified), computed goto on other GCC and clang versions, and a standard C switch elsewhere (MSVC). A define forces each mode for tests.
- 32-bit hosts are supported.
- Slots beyond 16 bits are reached with wide move ops through low scratch slots. No valid function is rejected for its size.
- Code that holds pointers into its module instance (globals, tables, functions) records a relocation for each, applied by `wasm__copy_translation`. Specialize on declared minimum sizes only, never on current ones.
- Each op that can trap, call, or stop maps to the bytecode offset of the Wasm instruction responsible, also when ops are fused.

## Translator

- Pending operands (locals, constants, offsets, scaled and indexed addresses) emit nothing until needed, as in the prototype. Known traps from the prototype: a pending entry may name the slot one above its own, which the next push overwrites; an i32 slot may have dirty upper bits after `i32.wrap_i64`; folding a wrapped address constant into a load offset changes which accesses trap.
- It uses the heights, operand types, and stack maps validation already computes, and runs in linear time in the size of the body, including for deep stacks and many locals.

## Accumulators

The last i32/i64, f64, and f32 results stay in machine registers. An accumulator is written through to its slot, is invalid at labels, and never survives an op that can collect, suspend, or move the stack.

## GC maps

The map at a safepoint is the validator's map minus operand positions whose value is still pending elsewhere. Every reference is therefore found in exactly the slots that hold it, and stale slots are never traced.

## Fuel and stops

- `wasm_config_t` chooses metering when the runtime is created. Metered translation emits a charge op at the start of each basic block; unmetered code has none. The total for a call that finishes equals today's: one unit per instruction except `block`, `loop`, and `end`, plus the bulk charges.
- A fuel stop falls before a block runs, with every operand in its slot, and resuming continues there. Setting fuel on an unmetered runtime is an error.
- Interrupts are polled at function entry and on backward branches, as today.
- NaN results, trap order, error codes, and messages stay as they are.

## Phases

1. Core: everything above for scalar instructions, memory 0, globals, tables as far as `call_indirect` needs them, calls of all kinds including imports, other modules, and tail calls, stack growth, traps, backtraces, interrupts, and the three dispatch modes.
2. GC maps, suspend and resume, host yields, fuel, and module copying.
3. In parallel: (a) GC, reference, table, and bulk instructions; (b) exceptions and stack switching; (c) SIMD, atomics, and other memories.
4. Make it the only engine, delete the old one and `spike/`, port the translator tests, update docs, Zig bindings, and the changelog.
5. Performance work.
