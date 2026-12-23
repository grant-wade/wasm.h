#include "run.h"
#include "../internal/config.h"
#include "calls.h"
#include "cont.h"
#include "frames.h"
#include "interpreter.h"
#include "numeric.h"
#include "ops.h"
#include "slots.h"
#include "stack.h"
#include "state.h"
#include "../link.h"
#include "../memory_internal.h"
#include "../module.h"
#include "../portable.h"
#include "../runtime.h"
#include "../support.h"
#include "../types/canonical.h"
#include "../types/references.h"
#include "../validate/function.h"
#include "../values.h"
#include <stdio.h>
#include <string.h>

#if WASM_REGISTER_VM

/* How handlers reach the next one; WASM_VM_DISPATCH forces a choice. */
#define WASM__DISPATCH_TAIL 1   /* functions that tail call each other */
#define WASM__DISPATCH_GOTO 2   /* labels of one function, reached by computed goto */
#define WASM__DISPATCH_SWITCH 3 /* cases of one switch, in standard C */
#ifdef WASM_VM_DISPATCH
#define WASM__DISPATCH_MODE WASM_VM_DISPATCH
#elif defined(__has_attribute) && !defined(_WIN32) && (defined(__aarch64__) || defined(__x86_64__))
#if __has_attribute(musttail) && __has_attribute(preserve_none)
#define WASM__DISPATCH_MODE WASM__DISPATCH_TAIL
#else
#define WASM__DISPATCH_MODE WASM__DISPATCH_GOTO
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define WASM__DISPATCH_MODE WASM__DISPATCH_GOTO
#else
#define WASM__DISPATCH_MODE WASM__DISPATCH_SWITCH
#endif

#if defined(__GNUC__) || defined(__clang__)
#define WASM__UNLIKELY(x) __builtin_expect(!!(x), 0)
#define WASM__KEEP_LOOP(p) __asm__ volatile("" : "+r"(p))
#else
#define WASM__UNLIKELY(x) (x)
#define WASM__KEEP_LOOP(p) ((void)0)
#endif

WASM_INLINE uint32_t wasm__op_clz32(uint32_t v) {
#if defined(__GNUC__) || defined(__clang__)
    return v ? (uint32_t)__builtin_clz(v) : 32u;
#else
    return wasm__clz32(v);
#endif
}

WASM_INLINE uint32_t wasm__op_ctz32(uint32_t v) {
#if defined(__GNUC__) || defined(__clang__)
    return v ? (uint32_t)__builtin_ctz(v) : 32u;
#else
    return wasm__ctz32(v);
#endif
}

WASM_INLINE uint32_t wasm__op_popcnt32(uint32_t v) {
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_popcount(v);
#else
    return wasm__popcnt32(v);
#endif
}

WASM_INLINE uint32_t wasm__op_clz64(uint64_t v) {
#if defined(__GNUC__) || defined(__clang__)
    return v ? (uint32_t)__builtin_clzll(v) : 64u;
#else
    return wasm__clz64(v);
#endif
}

WASM_INLINE uint32_t wasm__op_ctz64(uint64_t v) {
#if defined(__GNUC__) || defined(__clang__)
    return v ? (uint32_t)__builtin_ctzll(v) : 64u;
#else
    return wasm__ctz64(v);
#endif
}

WASM_INLINE uint32_t wasm__op_popcnt64(uint64_t v) {
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_popcountll(v);
#else
    return wasm__popcnt64(v);
#endif
}

#if WASM__BIG_ENDIAN
#define wasm__op_get16 wasm__load_le16
#define wasm__op_get32 wasm__load_le32
#define wasm__op_get64 wasm__load_le64
#define wasm__op_put16 wasm__store_le16
#define wasm__op_put32 wasm__store_le32
#define wasm__op_put64 wasm__store_le64
#else
WASM_INLINE uint16_t wasm__op_get16(const uint8_t* p) {
    uint16_t v;

    memcpy(&v, p, sizeof(v));
    return v;
}

WASM_INLINE uint32_t wasm__op_get32(const uint8_t* p) {
    uint32_t v;

    memcpy(&v, p, sizeof(v));
    return v;
}

WASM_INLINE uint64_t wasm__op_get64(const uint8_t* p) {
    uint64_t v;

    memcpy(&v, p, sizeof(v));
    return v;
}

WASM_INLINE void wasm__op_put16(uint8_t* p, uint16_t v) {
    memcpy(p, &v, sizeof(v));
}

WASM_INLINE void wasm__op_put32(uint8_t* p, uint32_t v) {
    memcpy(p, &v, sizeof(v));
}

WASM_INLINE void wasm__op_put64(uint8_t* p, uint64_t v) {
    memcpy(p, &v, sizeof(v));
}
#endif

/* Returns r, computed from x and y, with the bits wasm__f32_result_bits gives a NaN. */
WASM_INLINE float wasm__f32_checked(float r, float x, float y) {
    uint32_t a;
    uint32_t b;

    if (!WASM__UNLIKELY(r != r)) return r;
    memcpy(&a, &x, sizeof(a));
    memcpy(&b, &y, sizeof(b));
    a = wasm__f32_result_bits(r, a, b);
    memcpy(&r, &a, sizeof(r));
    return r;
}

/* Returns r, computed from x and y, with the bits wasm__f64_result_bits gives a NaN. */
WASM_INLINE double wasm__f64_checked(double r, double x, double y) {
    uint64_t a;
    uint64_t b;

    if (!WASM__UNLIKELY(r != r)) return r;
    memcpy(&a, &x, sizeof(a));
    memcpy(&b, &y, sizeof(b));
    a = wasm__f64_result_bits(r, a, b);
    memcpy(&r, &a, sizeof(r));
    return r;
}

WASM_INLINE int wasm__run_interrupted(const wasm_runtime_t* rt) {
#if defined(__GNUC__) || defined(__clang__)
    return __atomic_load_n(&rt->interrupt_requested, __ATOMIC_RELAXED) != 0u;
#else
    return *(const volatile size_t*)&rt->interrupt_requested != 0u;
#endif
}

static WASM__COLD void wasm__run_unsupported(wasm_runtime_t* rt, uint64_t what) {
    uint32_t op = (uint32_t)what;

    if (op == 0)
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "the register VM does not support v128 values");
    else if (op >= 0xFB)
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "the register VM does not support instruction 0x%02X 0x%02X", (unsigned)op,
                      (unsigned)(what >> 32));
    else
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "the register VM does not support instruction 0x%02X", (unsigned)op);
}

static WASM__COLD void wasm__run_null_function(wasm_runtime_t* rt) {
    WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "null function reference");
}

/* Makes mod the module whose memory 0 the running handlers use. */
static void wasm__run_set_module(wasm_runtime_t* rt, const wasm_module_t* mod) {
    rt->memory0 = mod->num_memories > 0 ? wasm__memory_at(mod, 0) : NULL;
}

/* Must run after anything that can move rt's stack arrays or run code of another module, before handlers do.
 * rt->exec must hold a frame. */
static void wasm__run_sync(wasm_runtime_t* rt) {
    wasm__exec_stack_t* exec = rt->exec;

    rt->slots_end = exec->stack + exec->cap_stack;
    rt->last_frame = exec->call_frames + exec->cap_call_frames - 1u;
    wasm__run_set_module(rt, exec->call_frames[exec->call_frame_sp - 1u].func->module);
}

/* Pushes a frame for func whose slots start at rt->exec->sp, delta slots above its caller's, where its arguments
 * are; it returns to ret. */
static wasm_error_t wasm__run_push_frame(wasm_runtime_t* rt, wasm_func_t* func, uint32_t delta, const uint64_t* ret) {
    wasm__exec_stack_t* exec = rt->exec;
    wasm__call_frame_t* cf;
    wasm_error_t err;

    if (exec->call_frame_sp >= exec->max_call_frames) {
        WASM__SET_ERR(rt, WASM_ERR_CALL_STACK_EXHAUSTED, "call frame depth exceeded limit %u",
                      (unsigned)exec->max_call_frames);
        return WASM_ERR_CALL_STACK_EXHAUSTED;
    }
    if (func->is_import) return WASM_ERR_MALFORMED;
    if (!func->ops) {
        err = wasm__prepare_function(func->module, (uint32_t)(func - func->module->funcs));
        if (err != WASM_OK) return err;
    }
    if (func->num_slots > exec->max_stack - exec->sp) {
        WASM__SET_ERR(rt, WASM_ERR_STACK_OVERFLOW, "operand stack limit %u exceeded", (unsigned)exec->max_stack);
        return WASM_ERR_STACK_OVERFLOW;
    }
    if (func->max_label_depth > rt->max_labels) {
        WASM__SET_ERR(rt, WASM_ERR_CALL_STACK_EXHAUSTED, "function label depth %u exceeds limit %u",
                      (unsigned)func->max_label_depth, (unsigned)rt->max_labels);
        return WASM_ERR_CALL_STACK_EXHAUSTED;
    }
    err = wasm__exec_stack_reserve(rt, exec, func->num_slots);
    if (err == WASM_OK) err = wasm__exec_stack_reserve_frame(rt, exec);
    if (err != WASM_OK) return err;

    cf = &exec->call_frames[exec->call_frame_sp++];
    cf->pc = func->ops;
    cf->ret = ret;
    cf->func = func;
    cf->base = exec->sp;
    cf->delta = delta;
    if (func->zero_end > func->zero_start)
        memset(&exec->stack[cf->base + func->zero_start], 0,
               (func->zero_end - func->zero_start) * sizeof(*exec->stack));
    return WASM_OK;
}

/* Keeps the first slot at result, where a call left count results, for the accumulators. */
static void wasm__run_keep_result(wasm_runtime_t* rt, const wasm__slot_t* result, uint32_t count) {
    rt->call_result.u64 = count > 0 ? result->u64 : 0u;
}

/* Calls import on the arguments at rt->exec->sp, leaving its results there. */
static wasm_error_t wasm__run_host_func(wasm_runtime_t* rt, const wasm_func_t* import) {
    wasm__exec_stack_t* exec = rt->exec;
    const wasm_functype_t* type = wasm__module_functype(import->module, import->type_idx);
    uint32_t base = exec->sp;
    wasm_error_t err = wasm__call_host_from_stack(import->module, type, import, &exec->stack[base]);

    wasm__run_sync(rt);
    if (err == WASM_OK) {
        exec->sp = base;
        wasm__run_keep_result(rt, &exec->stack[base], type->num_results);
    } else if (err == WASM_YIELD) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "host function yielded outside a resumable call");
        return WASM_ERR_TRAP;
    }
    return err;
}

/* Replaces callee, if it is an import of a Wasm function, with that function; returns 0 if it is a host function. */
static int wasm__run_resolve(wasm_func_t** callee) {
    wasm_module_t* mod = (*callee)->module;
    uint32_t func_idx = (uint32_t)(*callee - mod->funcs);

    if (!wasm__linked_func_resolve(&mod, &func_idx)) return 0;
    *callee = &mod->funcs[func_idx];
    return 1;
}

/* Calls callee from frame cf on the arguments delta slots into it. Returns WASM_OK after a host function
 * returns, or WASM__ERR_CALL_FRAME with a frame for a Wasm function on top. Both arrays may have moved. */
static WASM__NOINLINE wasm_error_t wasm__run_call(wasm_runtime_t* rt, wasm__call_frame_t* cf, wasm_func_t* callee,
                                                  uint32_t delta, const uint64_t* next) {
    wasm__exec_stack_t* exec = rt->exec;
    const wasm_module_t* mod = cf->func->module;
    wasm_error_t err;

    cf->pc = next;
    exec->call_frame_sp = (uint32_t)(cf - exec->call_frames) + 1u;
    exec->sp = cf->base + delta;
    if (callee->is_import && !wasm__run_resolve(&callee)) return wasm__run_host_func(rt, callee);
    err = wasm__run_push_frame(rt, callee, delta, callee->module == mod ? next : rt->ret_reload);
    wasm__run_sync(rt);
    return err == WASM_OK ? WASM__ERR_CALL_FRAME : err;
}

/* As wasm__run_call, in place of frame cf on slots argument slots from slot src, with a host function's results at
 * the frame's base. Returns WASM__ERR_RETURN_FRAME with rt->run_error set if cf is gone but its callee failed. */
static WASM__NOINLINE wasm_error_t wasm__run_tail_call(wasm_runtime_t* rt, wasm__call_frame_t* cf,
                                                       wasm_func_t* callee, uint32_t src, uint32_t slots,
                                                       const uint64_t* next) {
    wasm__exec_stack_t* exec = rt->exec;
    const wasm_module_t* mod = cf->func->module;
    const uint64_t* ret = cf->ret;
    uint32_t base = cf->base;
    uint32_t delta = cf->delta;

    cf->pc = next;
    exec->call_frame_sp = (uint32_t)(cf - exec->call_frames) + 1u;
    if (callee->is_import && !wasm__run_resolve(&callee)) {
        const wasm_functype_t* type = wasm__module_functype(callee->module, callee->type_idx);
        wasm_error_t err;

        exec->sp = base + src;
        err = wasm__run_host_func(rt, callee);
        if (err == WASM_OK)
            memmove(&exec->stack[base], &exec->stack[base + src],
                    wasm__valtypes_slots(type->results, type->num_results) * sizeof(*exec->stack));
        return err;
    }
    if (slots > 0) memmove(&exec->stack[base], &exec->stack[base + src], slots * sizeof(*exec->stack));
    if (callee->module != mod && ret != rt->ret_exit) ret = rt->ret_reload;
    exec->sp = base;
    exec->call_frame_sp--;
    rt->run_error = wasm__run_push_frame(rt, callee, delta, ret);
    if (rt->run_error != WASM_OK) return WASM__ERR_RETURN_FRAME;
    wasm__run_sync(rt);
    return WASM__ERR_CALL_FRAME;
}

static WASM__NOINLINE void wasm__run_set_global(wasm_runtime_t* rt, wasm_global_t* global, const wasm__slot_t* s) {
    wasm__global_set_value(global, wasm__value_from_slot(rt, global->type, &global->ref_type, s));
}

static WASM__NOINLINE wasm_error_t wasm__run_ref_func(wasm_module_t* mod, uint32_t func_idx, wasm__slot_t* s) {
    wasm_value_t value;
    wasm_error_t err;

    if (mod->funcs[func_idx].funcref_id != UINT32_MAX) {
        wasm__slot_set_funcref(s, mod->funcs[func_idx].funcref_id);
        return WASM_OK;
    }
    err = wasm__make_funcref(mod, func_idx, &value);
    if (err == WASM_OK) wasm__slot_from_value(s, &value);
    return err;
}

/* Runs memory.copy within memory; returns 0 without effect if it is out of bounds. */
static WASM__NOINLINE int wasm__run_copy(wasm_memory_t* memory, const wasm__slot_t* dst_slot,
                                         const wasm__slot_t* src_slot, const wasm__slot_t* len_slot) {
    uint64_t size = wasm__memory_byte_size(memory);
    uint64_t dst = wasm__slot_index(dst_slot, memory->is_64);
    uint64_t src = wasm__slot_index(src_slot, memory->is_64);
    uint64_t len = wasm__slot_index(len_slot, memory->is_64);

    if (!wasm__range_in_bounds_u64(src, len, size) || !wasm__range_in_bounds_u64(dst, len, size)) return 0;
    if (len > 0) memmove(memory->data + dst, memory->data + src, (size_t)len);
    return 1;
}

/* Runs memory.fill of memory; returns 0 without effect if it is out of bounds. */
static WASM__NOINLINE int wasm__run_fill(wasm_memory_t* memory, const wasm__slot_t* dst_slot,
                                         const wasm__slot_t* value, const wasm__slot_t* len_slot) {
    uint64_t dst = wasm__slot_index(dst_slot, memory->is_64);
    uint64_t len = wasm__slot_index(len_slot, memory->is_64);

    if (!wasm__range_in_bounds_u64(dst, len, wasm__memory_byte_size(memory))) return 0;
    if (len > 0) memset(memory->data + dst, (int)(wasm__slot_u32(value) & 0xFFu), (size_t)len);
    return 1;
}

/* Handlers share pc, fp (slot 0 of the frame), cf (its record), mem and msize (memory 0), and the accumulators a
 * (i32, i64, and references), fa (f64), and sa (f32). */
#define WASM__W0 ((uint16_t)w)
#define WASM__W1 ((uint16_t)(w >> 16))
#define WASM__W2 ((uint16_t)(w >> 32))
#define WASM__W3 ((uint16_t)(w >> 48))
#define WASM__WU ((uint32_t)(w >> 32))
#define WASM__WI ((int64_t)w >> 32)
#define WASM__U(i) (fp[i].u64)

#define WASM__SET_i(i, v) WASM__U(i) = a = (v)
#define WASM__SET_f32(i, v) (sa = (v), wasm__slot_set_f32(&fp[i], sa))
#define WASM__SET_f64(i, v) (fp[i].f64 = fa = (v))
#define WASM__SET_b32(i, v)            \
    do {                               \
        uint32_t bits_ = (v);          \
        WASM__U(i) = bits_;            \
        memcpy(&sa, &bits_, 4);        \
    } while (0)
#define WASM__SET_b64(i, v)            \
    do {                               \
        uint64_t bits_ = (v);          \
        WASM__U(i) = bits_;            \
        memcpy(&fa, &bits_, 8);        \
    } while (0)

#define WASM__DIV0(y) \
    if (WASM__UNLIKELY((y) == 0)) WASM__TRAP_OP(WASM_ERR_DIV_BY_ZERO)
#define WASM__TRUNC(fn, T)                   \
    T v_;                                    \
    wasm_error_t err_ = fn((double)x, &v_);  \
    if (WASM__UNLIKELY(err_ != WASM_OK)) WASM__TRAP_OP(err_)

#define WASM__NEXT(n)     \
    do {                  \
        pc += (n);        \
        WASM__DISPATCH(); \
    } while (0)
#define WASM__JUMP(poll)                 \
    do {                                 \
        if (poll) WASM__POLL_BRANCH();   \
        pc += WASM__WI;                  \
        WASM__DISPATCH();                \
    } while (0)
/* A frame's pc is one word past the start of the op it stopped at, or func->ops before its first. */
#define WASM__POLL_BRANCH()                       \
    if (WASM__UNLIKELY(wasm__run_interrupted(rt))) { \
        pc += 1;                                  \
        WASM__INTERRUPTED();                      \
    }
#define WASM__TRAP_OP(code)            \
    do {                               \
        rt->run_error = (code);        \
        WASM__STOP();                  \
    } while (0)
#define WASM__LOAD_MEMORY()                                                  \
    do {                                                                     \
        mem = rt->memory0 ? rt->memory0->data : NULL;                        \
        msize = rt->memory0 ? wasm__memory_byte_size(rt->memory0) : 0u;      \
    } while (0)
#define WASM__TOP_FRAME() (&rt->exec->call_frames[rt->exec->call_frame_sp - 1u])
/* Loads the registers from cf, the top frame. */
#define WASM__LOAD_FRAME()                       \
    do {                                         \
        fp = rt->exec->stack + cf->base;         \
        pc = cf->pc;                             \
        WASM__LOAD_MEMORY();                     \
    } while (0)
#define WASM__LOAD_RESULT()                      \
    do {                                         \
        uint32_t low_;                           \
        a = rt->call_result.u64;                 \
        low_ = (uint32_t)a;                      \
        memcpy(&fa, &a, 8);                      \
        memcpy(&sa, &low_, 4);                   \
    } while (0)
#define WASM__POLL_ENTRY() \
    if (WASM__UNLIKELY(wasm__run_interrupted(rt))) WASM__INTERRUPTED()
/* Starts callee, whose frame cf and fp are at. */
#define WASM__START()                                               \
    do {                                                            \
        wasm__slot_t* zero_ = fp + callee->zero_start;              \
        wasm__slot_t* const zero_end_ = fp + callee->zero_end;      \
        while (zero_ < zero_end_) {                                 \
            zero_[0].u64 = 0;                                       \
            zero_[1].u64 = 0;                                       \
            zero_ += 2;                                             \
            WASM__KEEP_LOOP(zero_);                                 \
        }                                                           \
        pc = callee->ops;                                           \
        WASM__POLL_ENTRY();                                         \
        WASM__DISPATCH();                                           \
    } while (0)
/* Starts the function of cf, a frame wasm__run_push_frame made. */
#define WASM__START_FRAME()    \
    do {                       \
        WASM__LOAD_FRAME();    \
        fa = 0;                \
        sa = 0;                \
        WASM__POLL_ENTRY();    \
        WASM__DISPATCH();      \
    } while (0)
#define WASM__RETURN()       \
    do {                     \
        pc = cf->ret;        \
        fp -= cf->delta;     \
        cf--;                \
        WASM__DISPATCH();    \
    } while (0)

/* Bodies of the handlers that end or retry an op. */
#define WASM__STOP_BODY                                                          \
    cf->pc = pc + 1;                                                             \
    rt->exec->call_frame_sp = (uint32_t)(cf - rt->exec->call_frames) + 1u;       \
    WASM__LEAVE();
#define WASM__INTERRUPTED_BODY                                                   \
    cf->pc = pc;                                                                 \
    rt->exec->call_frame_sp = (uint32_t)(cf - rt->exec->call_frames) + 1u;       \
    (void)wasm__runtime_take_interrupt(rt);                                      \
    rt->run_error = WASM_ERR_INTERRUPTED;                                        \
    WASM__LEAVE();
#define WASM__OUT_OF_BOUNDS_BODY                                                 \
    if (mem != rt->memory0->data || msize != wasm__memory_byte_size(rt->memory0)) { \
        WASM__LOAD_MEMORY();                                                     \
        WASM__DISPATCH();                                                        \
    }                                                                            \
    WASM__TRAP_OP(WASM_ERR_OUT_OF_BOUNDS);

#if WASM__DISPATCH_MODE == WASM__DISPATCH_TAIL
#define WASM__RUN_CC __attribute__((preserve_none))
#define WASM__RUN_PARAMS                                                                                      \
    const uint64_t *pc, wasm__slot_t *fp, wasm__call_frame_t *cf, uint8_t *mem, uint64_t msize,               \
        wasm_runtime_t *rt, uint64_t a, double fa, float sa
#define WASM__RUN_ARGS pc, fp, cf, mem, msize, rt, a, fa, sa
#define WASM__UNUSED_ARGS() ((void)pc, (void)fp, (void)cf, (void)mem, (void)msize, (void)rt, (void)a, (void)fa, (void)sa)
typedef WASM__RUN_CC void (*wasm__handler_t)(WASM__RUN_PARAMS);
#define WASM__DISPATCH() __attribute__((musttail)) return ((wasm__handler_t)(uintptr_t)pc[0])(WASM__RUN_ARGS)
#define WASM__STOP() __attribute__((musttail)) return wasm__run_stop(WASM__RUN_ARGS)
#define WASM__INTERRUPTED() __attribute__((musttail)) return wasm__run_stop_interrupted(WASM__RUN_ARGS)
#define WASM__OUT_OF_BOUNDS() __attribute__((musttail)) return wasm__run_out_of_bounds(WASM__RUN_ARGS)
/* Runs the op at pc with the handler of name, which must come before in the source. */
#define WASM__HAND_TO(name) __attribute__((musttail)) return wasm__op_##name(WASM__RUN_ARGS)
#define WASM__LEAVE()        \
    do {                     \
        WASM__UNUSED_ARGS(); \
        return;              \
    } while (0)
#define WASM__OP(name) static WASM__RUN_CC void wasm__op_##name(WASM__RUN_PARAMS)

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#if !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmaybe-musttail-local-addr"
#endif

static WASM__COLD WASM__RUN_CC void wasm__run_stop(WASM__RUN_PARAMS) {
    WASM__STOP_BODY
}

static WASM__COLD WASM__RUN_CC void wasm__run_stop_interrupted(WASM__RUN_PARAMS) {
    WASM__INTERRUPTED_BODY
}

static WASM__COLD WASM__RUN_CC void wasm__run_out_of_bounds(WASM__RUN_PARAMS) {
    WASM__OUT_OF_BOUNDS_BODY
}

#else /* one function holds every handler */
#define WASM__STOP() goto stop
#define WASM__INTERRUPTED() goto interrupted
#define WASM__OUT_OF_BOUNDS() goto out_of_bounds
#define WASM__LEAVE() return NULL
#if WASM__DISPATCH_MODE == WASM__DISPATCH_GOTO
/* Without the empty statement clang takes minutes to compile wasm__run_loop. */
#define WASM__DISPATCH()                      \
    do {                                      \
        __asm__ volatile("");                 \
        goto*(const void*)(uintptr_t)pc[0];   \
    } while (0)
#define WASM__OP(name) wasm__op_##name:
#define WASM__HAND_TO(name) goto wasm__op_##name
#else
#define WASM__DISPATCH() goto dispatch
#define WASM__OP(name) case WASM__R_##name:
#define WASM__HAND_TO(name)   \
    do {                      \
        op = WASM__R_##name;  \
        goto run_op;          \
    } while (0)
#endif
#if defined(__GNUC__) || defined(__clang__)
/* With -Wuninitialized on, clang takes minutes to analyze wasm__run_loop. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wuninitialized"
#endif

/* Runs from pc in frame cf until the frames above the host's caller are gone or one stops. If rt is NULL,
 * returns the addresses of the handlers instead, where dispatch uses them. */
static WASM__NOINLINE const void* const* wasm__run_loop(wasm_runtime_t* rt, wasm__call_frame_t* cf,
                                                        const uint64_t* pc) {
#if WASM__DISPATCH_MODE == WASM__DISPATCH_GOTO
    static const void* const labels[WASM__R_COUNT] = {
#define WASM__R_NAME(n) &&wasm__op_##n,
        WASM__R_ALL_OPS
#undef WASM__R_NAME
    };
#endif
    wasm__slot_t* fp;
    uint8_t* mem;
    uint64_t msize;
    uint64_t a = 0;
    double fa = 0;
    float sa = 0;
#if WASM__DISPATCH_MODE == WASM__DISPATCH_GOTO

    if (!rt) return labels;
#else
    uint32_t op;
#endif
    fp = rt->exec->stack + cf->base;
    WASM__LOAD_MEMORY();
    WASM__DISPATCH();
#if WASM__DISPATCH_MODE == WASM__DISPATCH_SWITCH
dispatch:
    op = (uint32_t)pc[0];
run_op:
    switch (op) {
#endif
#endif

#include "run_scalar.inc"
#include "run_control.inc"
#include "run_memory.inc"

#if WASM__DISPATCH_MODE == WASM__DISPATCH_TAIL
#pragma GCC diagnostic pop

static const wasm__handler_t wasm__handlers[WASM__R_COUNT] = {
#define WASM__R_NAME(n) wasm__op_##n,
    WASM__R_ALL_OPS
#undef WASM__R_NAME
};

WASM_PRIVATE uint64_t wasm__op_word(uint32_t op) {
    return (uint64_t)(uintptr_t)wasm__handlers[op];
}

static WASM__NOINLINE void wasm__run_loop(wasm_runtime_t* rt, wasm__call_frame_t* cf, const uint64_t* pc) {
    uint8_t* mem;
    uint64_t msize;

    WASM__LOAD_MEMORY();
    ((wasm__handler_t)(uintptr_t)pc[0])(pc, rt->exec->stack + cf->base, cf, mem, msize, rt, 0, 0, 0);
}
#undef WASM__RUN_CC
#undef WASM__RUN_PARAMS
#undef WASM__RUN_ARGS
#undef WASM__UNUSED_ARGS
#else
#if WASM__DISPATCH_MODE == WASM__DISPATCH_SWITCH
        default:
            return NULL;
    }
#endif
stop:
    WASM__STOP_BODY
interrupted:
    WASM__INTERRUPTED_BODY
out_of_bounds:
    WASM__OUT_OF_BOUNDS_BODY
}

WASM_PRIVATE uint64_t wasm__op_word(uint32_t op) {
#if WASM__DISPATCH_MODE == WASM__DISPATCH_GOTO
    return (uint64_t)(uintptr_t)wasm__run_loop(NULL, NULL, NULL)[op];
#else
    return op;
#endif
}
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
#endif

#undef WASM__OP
#undef WASM__HAND_TO
#undef WASM__LEAVE
#undef WASM__OUT_OF_BOUNDS
#undef WASM__INTERRUPTED
#undef WASM__STOP
#undef WASM__DISPATCH
#undef WASM__OUT_OF_BOUNDS_BODY
#undef WASM__INTERRUPTED_BODY
#undef WASM__STOP_BODY
#undef WASM__RETURN
#undef WASM__START_FRAME
#undef WASM__START
#undef WASM__POLL_ENTRY
#undef WASM__LOAD_RESULT
#undef WASM__LOAD_FRAME
#undef WASM__TOP_FRAME
#undef WASM__LOAD_MEMORY
#undef WASM__TRAP_OP
#undef WASM__POLL_BRANCH
#undef WASM__JUMP
#undef WASM__NEXT
#undef WASM__TRUNC
#undef WASM__DIV0
#undef WASM__SET_i
#undef WASM__SET_f32
#undef WASM__SET_f64
#undef WASM__SET_b32
#undef WASM__SET_b64
#undef WASM__U
#undef WASM__WI
#undef WASM__WU
#undef WASM__W3
#undef WASM__W2
#undef WASM__W1
#undef WASM__W0
#undef WASM__KEEP_LOOP
#undef WASM__UNLIKELY

/* Stores args in the slots of the frame on top of rt->exec. */
static wasm_error_t wasm__run_store_args(wasm_runtime_t* rt, const wasm_value_t* args, uint32_t count) {
    uint32_t base = rt->exec->call_frames[rt->exec->call_frame_sp - 1u].base;
    uint32_t i;

    for (i = 0; i < count; i++) {
        wasm_value_t value = args[i];
        wasm_error_t err = wasm__anyref_from_host(rt, &value);

        if (err != WASM_OK) return err;
        base += wasm__slot_from_value(&rt->exec->stack[base], &value);
    }
    return WASM_OK;
}

static void wasm__run_load_results(wasm_runtime_t* rt, const wasm_functype_t* type, uint32_t base,
                                   wasm_value_t* results) {
    uint32_t i;

    for (i = 0; i < type->num_results; i++) {
        wasm_value_t value = wasm__value_from_slot(rt, type->results[i],
                                                   type->result_reftypes ? &type->result_reftypes[i] : NULL,
                                                   &rt->exec->stack[base]);

        base += wasm__valtype_slots(type->results[i]);
        results[i] = wasm__anyref_to_host(rt, value);
    }
}

WASM_PRIVATE wasm_error_t wasm__interp(wasm_module_t* mod, uint32_t func_idx,
                                 wasm_value_t* args, uint32_t num_args,
                                 wasm_value_t* results) {
    wasm_runtime_t* rt = mod->rt;
    wasm__exec_stack_t* exec = rt->exec;
    uint32_t base_frame_sp = exec->call_frame_sp;
    uint32_t base = exec->sp;
    const wasm_functype_t* type;
    wasm_func_t* func;
    wasm_error_t err;

    if (func_idx >= mod->num_funcs) return WASM_ERR_MALFORMED;
    func = &mod->funcs[func_idx];
    type = wasm__module_functype(mod, func->type_idx);
    if (!type) return WASM_ERR_MALFORMED;
    if (func->is_import) {
        err = wasm__invoke_host_func(mod, type, func->host_func, args, results, func->host_userdata);
        if (err == WASM_YIELD) {
            WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "host function yielded outside a resumable call");
            err = WASM_ERR_TRAP;
        }
        return err;
    }

    if (wasm__runtime_take_interrupt(rt)) return WASM_ERR_INTERRUPTED;
    if (rt->fuel_enabled) {
        WASM__SET_ERR(rt, WASM_ERR_TRAP, "%s", "the register VM does not meter fuel");
        return WASM_ERR_TRAP;
    }
    rt->ret_exit[0] = wasm__op_word(WASM__R_exit);
    rt->ret_reload[0] = wasm__op_word(WASM__R_reload);
    err = wasm__run_push_frame(rt, func, 0, rt->ret_exit);
    if (err != WASM_OK) return err;
    memset(&exec->stack[base], 0, func->param_slots * sizeof(*exec->stack));
    exec->sp = base + func->num_slots;
    err = wasm__run_store_args(rt, args, num_args < type->num_params ? num_args : type->num_params);
    if (err == WASM_OK) {
        wasm__run_sync(rt);
        (void)wasm__run_loop(rt, &exec->call_frames[base_frame_sp], func->ops);
        err = rt->run_error;
        if (err != WASM_OK && exec->call_frame_sp > base_frame_sp) wasm__capture_backtrace(rt, exec, base_frame_sp);
    }
    exec->call_frame_sp = base_frame_sp;
    exec->sp = base;
    if (err == WASM_OK) wasm__run_load_results(rt, type, base, results);
    return err;
}

WASM_PRIVATE wasm_error_t wasm__interp_resume(wasm_runtime_t* rt,
                                        const wasm_value_t* host_results, uint32_t num_host_results,
                                        wasm_value_t* results, uint32_t num_results) {
    (void)host_results;
    (void)num_host_results;
    (void)results;
    (void)num_results;
    WASM__SET_ERR(rt, WASM_ERR_MALFORMED, "%s", "no call is suspended");
    return WASM_ERR_MALFORMED;
}

WASM_PRIVATE void wasm__interp_cancel(wasm_runtime_t* rt) {
    (void)rt;
}

WASM_PRIVATE void wasm__interp_cancel_using(wasm_runtime_t* rt, const wasm_module_t* mod) {
    if (rt) wasm__cont_invalidate_using(rt, mod);
}
#endif /* WASM_REGISTER_VM */
