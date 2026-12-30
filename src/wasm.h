/*
 * wasm.h — Single-header WebAssembly runtime for C99
 *
 * USAGE:
 *   #define WASM_IMPL
 *   #include "wasm.h"
 *
 * PLATFORM BRIDGES:
 *   Define WASM_ENABLE_PLATFORM to 1 before WASM_IMPL to compile the
 *   platform-backed WASI and Emscripten compatibility helpers.
 *
 * CUSTOM ALLOCATORS:
 *   Every runtime takes a wasm_allocator_t; wasm_libc_allocator() wraps malloc.
 *   static const wasm_allocator_t my_allocator = { &my_ctx, my_alloc, my_resize, my_free };
 *   rt = wasm_runtime_new(&my_allocator, NULL);
 *
 * QUICK START:
 *   wasm_runtime_t *rt;
 *   wasm_module_t *mod;
 *   wasm_value_t args[1];
 *   wasm_value_t result;
 *
 *   rt = wasm_runtime_new(wasm_libc_allocator(), NULL);
 *   if (!rt || wasm_runtime_last_error(rt) != WASM_OK) {
 *       wasm_runtime_free(rt);
 *       return 1;
 *   }
 *   mod = wasm_load(rt, bytecode, bytecode_len);
 *   if (mod == NULL) {
 *       wasm_runtime_free(rt);
 *       return 1;
 *   }
 *
 *   args[0] = wasm_i32(42);
 *   if (wasm_call(mod, "main", args, 1, &result, 1) == WASM_OK) {
 *       printf("result = %d\n", result.of.i32);
 *   }
 *
 *   wasm_module_free(mod);
 *   wasm_runtime_free(rt);
 *
 * INTROSPECTION:
 *   After a successful wasm_load() into mod:
 *   uint32_t export_count = wasm_export_count(mod);
 *   for (uint32_t i = 0; i < export_count; i++) {
 *       printf("export %s kind=%u index=%u\n",
 *              wasm_export_name(mod, i),
 *              (unsigned)wasm_export_kind(mod, i),
 *              (unsigned)wasm_export_index(mod, i));
 *   }
 *   wasm_export_kind_t kind;
 *   uint32_t func_idx;
 *   if (wasm_find_export(mod, "main", &kind, &func_idx) && kind == WASM_EXPORT_FUNC) {
 *       printf("main takes %u params and returns %u values\n",
 *              (unsigned)wasm_func_param_count(mod, func_idx),
 *              (unsigned)wasm_func_result_count(mod, func_idx));
 *       wasm_call_index(mod, func_idx, args, 1, &result, 1);
 *   }
 *
 * COMPATIBILITY:
 *   - C99 or later (no compiler extensions required)
 *   - GCC, Clang, MSVC (2015+), TCC
 *   - Windows, Linux, macOS, *BSD, bare-metal (with libc)
 *   - Little-endian and big-endian
 *   - 32-bit and 64-bit
 *
 * Targets: Wasm 1.0 plus selected post-MVP proposals
 *   - i32, i64, f32, f64, v128, funcref, externref, exnref, and GC reference values
 *   - Imports/exports, including imported and mutable globals
 *   - Multiple linear memories with bounds checks, indexed memory access, and memory.grow
 *   - Tables, call_indirect, and reference-type table operations
 *   - Block/loop/if/br/br_if/br_table control flow with multi-value support
 *   - Bulk memory, sign-extension ops, non-trapping float-to-int conversions, extended const exprs, tail calls, exceptions, SIMD, GC, and Memory64
 *   - Optional WASI stub bindings for common wasi_snapshot_preview1 imports
 *   - Load-time validation plus runtime-configurable feature gating
 *   - Not yet standardized: threads, wide arithmetic, custom page sizes, compact imports, stack switching, and custom descriptors
 *
 * MIT License
 *
 * Copyright (c) 2026 Grant Wade <grant@wade.software>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef WASM_H
#define WASM_H

#if defined(_MSC_VER)
/* Optimized intrinsic paths make the retained scalar SIMD fallbacks appear
 * unreachable after MSVC inlining. Keep that optimizer diagnostic local to
 * this header so consumers can continue to use /W4 /WX. */
#pragma warning(push)
#pragma warning(disable : 4702)
#endif

/* ── Platform detection & compat shims ────────────────────────────── */

#if defined(_MSC_VER)
#if _MSC_VER < 1900
#error "wasm.h requires MSVC 2015 (v19.0) or later"
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#if !defined(__func__)
#define __func__ __FUNCTION__
#endif
#endif

#if defined(_WIN32) && !defined(_CRT_RAND_S)
#define _CRT_RAND_S
#endif

#include <float.h>
#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#ifndef WASM_ENABLE_PLATFORM
#define WASM_ENABLE_PLATFORM 0
#endif

#define WASM_H_VERSION_MAJOR 3
#define WASM_H_VERSION_MINOR 0
#define WASM_H_VERSION_PATCH 0
#define WASM_H_VERSION_STRING "3.0.0"

#ifndef UINT32_MAX
#define UINT32_MAX 0xFFFFFFFFu
#endif

#ifndef INT32_MIN
#define INT32_MIN (-2147483647 - 1)
#endif

#ifndef INT64_MIN
#define INT64_MIN (-9223372036854775807LL - 1LL)
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ── Inline portability ───────────────────────────────────────────── */
#if defined(_MSC_VER) && !defined(__cplusplus)
#define WASM_INLINE static __inline
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L
#define WASM_INLINE static inline
#else
#define WASM_INLINE static
#endif

/* ── Error codes ──────────────────────────────────────────────────── */
typedef enum wasm_error_t {
    WASM_OK = 0,
    WASM_ERR_INVALID_MAGIC,
    WASM_ERR_INVALID_VERSION,
    WASM_ERR_MALFORMED,
    WASM_ERR_INVALID_SECTION,
    WASM_ERR_TYPE_MISMATCH,
    WASM_ERR_UNKNOWN_IMPORT,
    WASM_ERR_UNDEFINED_EXPORT,
    WASM_ERR_STACK_OVERFLOW,
    WASM_ERR_STACK_UNDERFLOW,
    WASM_ERR_OUT_OF_BOUNDS,
    WASM_ERR_UNREACHABLE,
    WASM_ERR_INDIRECT_CALL_TYPE_MISMATCH,
    WASM_ERR_UNDEFINED_ELEMENT,
    WASM_ERR_UNINITIALIZED_TABLE,
    WASM_ERR_DIV_BY_ZERO,
    WASM_ERR_INT_OVERFLOW,
    WASM_ERR_INVALID_CONVERSION,
    WASM_ERR_CALL_STACK_EXHAUSTED,
    WASM_ERR_OOM,
    WASM_ERR_OUT_OF_FUEL,
    WASM_ERR_TRAP,
    /* The guest requested termination, such as WASI proc_exit; see wasm_runtime_exit_code. */
    WASM_ERR_EXIT,
    /* The host stopped execution with wasm_runtime_interrupt. */
    WASM_ERR_INTERRUPTED,
    /* Returned by a host function to suspend the calling Wasm code; see wasm_runtime_resume. */
    WASM_YIELD,
    /* The runtime holds a suspended call; see wasm_runtime_resume and wasm_runtime_cancel. */
    WASM_ERR_SUSPENDED
} wasm_error_t;

/* ── Feature flags ───────────────────────────────────────────────── */
#define WASM_FEATURE_SIGN_EXT ((uint64_t)1 << 0)
#define WASM_FEATURE_NONTRAPPING_FMA ((uint64_t)1 << 1)
#define WASM_FEATURE_MULTI_VALUE ((uint64_t)1 << 2)
#define WASM_FEATURE_MUTABLE_GLOBALS ((uint64_t)1 << 3)
#define WASM_FEATURE_BULK_MEMORY ((uint64_t)1 << 4)
#define WASM_FEATURE_REFERENCE_TYPES ((uint64_t)1 << 5)
#define WASM_FEATURE_MULTI_MEMORY ((uint64_t)1 << 6)
#define WASM_FEATURE_EXTENDED_CONST ((uint64_t)1 << 7)
#define WASM_FEATURE_TAIL_CALL ((uint64_t)1 << 8)
#define WASM_FEATURE_EXCEPTIONS ((uint64_t)1 << 9)
#define WASM_FEATURE_SIMD ((uint64_t)1 << 10)
#define WASM_FEATURE_GC ((uint64_t)1 << 11)
#define WASM_FEATURE_MEMORY64 ((uint64_t)1 << 12)
#define WASM_FEATURE_WIDE_ARITHMETIC ((uint64_t)1 << 13)
#define WASM_FEATURE_CUSTOM_PAGE_SIZES ((uint64_t)1 << 14)
#define WASM_FEATURE_COMPACT_IMPORTS ((uint64_t)1 << 15)
#define WASM_FEATURE_THREADS ((uint64_t)1 << 16)
#define WASM_FEATURE_STACK_SWITCHING ((uint64_t)1 << 17)
#define WASM_FEATURE_CUSTOM_DESCRIPTORS ((uint64_t)1 << 18)
#define WASM_FEATURES_STANDARD                                                                             \
    (WASM_FEATURE_SIGN_EXT | WASM_FEATURE_NONTRAPPING_FMA | WASM_FEATURE_MULTI_VALUE |                     \
     WASM_FEATURE_MUTABLE_GLOBALS | WASM_FEATURE_BULK_MEMORY | WASM_FEATURE_REFERENCE_TYPES |              \
     WASM_FEATURE_MULTI_MEMORY | WASM_FEATURE_EXTENDED_CONST | WASM_FEATURE_TAIL_CALL |                    \
     WASM_FEATURE_EXCEPTIONS | WASM_FEATURE_SIMD | WASM_FEATURE_GC | WASM_FEATURE_MEMORY64)
#define WASM_FEATURES_ALL                                                                                  \
    (WASM_FEATURES_STANDARD | WASM_FEATURE_WIDE_ARITHMETIC | WASM_FEATURE_CUSTOM_PAGE_SIZES |              \
     WASM_FEATURE_COMPACT_IMPORTS | WASM_FEATURE_THREADS | WASM_FEATURE_STACK_SWITCHING |                  \
     WASM_FEATURE_CUSTOM_DESCRIPTORS)

/* ── Value types ──────────────────────────────────────────────────── */
typedef enum wasm_valtype_t {
    WASM_TYPE_NOEXN = 0x10,
    WASM_TYPE_EXNREF = 0x11,
    WASM_TYPE_NOFUNC = 0x0D,
    WASM_TYPE_NOEXTERN = 0x0E,
    WASM_TYPE_NONE = 0x0F,
    WASM_TYPE_ANYREF = 0x12,
    WASM_TYPE_EQREF = 0x13,
    WASM_TYPE_I31REF = 0x14,
    WASM_TYPE_STRUCTREF = 0x15,
    WASM_TYPE_ARRAYREF = 0x16,
    WASM_TYPE_NOCONT = 0x17,
    WASM_TYPE_CONTREF = 0x18,
    WASM_TYPE_EXTERNREF = 0x6F,
    WASM_TYPE_FUNCREF = 0x70,
    WASM_TYPE_V128 = 0x7B,
    WASM_TYPE_I32 = 0x7F,
    WASM_TYPE_I64 = 0x7E,
    WASM_TYPE_F32 = 0x7D,
    WASM_TYPE_F64 = 0x7C,
    WASM_TYPE_VOID = 0x40
} wasm_valtype_t;

typedef struct wasm_module_t wasm_module_t;
typedef struct wasm_gc_header_t wasm_gc_header_t;
typedef struct wasm_runtime_t wasm_runtime_t;
typedef struct wasm_memory_t wasm_memory_t;
typedef struct wasm_table_t wasm_table_t;

typedef struct wasm_value_t {
    wasm_valtype_t type;
    union {
        int32_t i32;
        int64_t i64;
        float f32;
        double f64;
        uint8_t v128[16];
        uint32_t funcref;
        uintptr_t externref;
        uintptr_t gc_ref;
        wasm_gc_header_t* gc_obj;
    } of;
} wasm_value_t;

WASM_INLINE wasm_value_t wasm_i32(int32_t v) {
    wasm_value_t r = { 0 };
    r.type = WASM_TYPE_I32;
    r.of.i32 = v;
    return r;
}

WASM_INLINE wasm_value_t wasm_i64(int64_t v) {
    wasm_value_t r = { 0 };
    r.type = WASM_TYPE_I64;
    r.of.i64 = v;
    return r;
}
WASM_INLINE wasm_value_t wasm_f32(float v) {
    wasm_value_t r = { 0 };
    r.type = WASM_TYPE_F32;
    r.of.f32 = v;
    return r;
}
WASM_INLINE wasm_value_t wasm_f64(double v) {
    wasm_value_t r = { 0 };
    r.type = WASM_TYPE_F64;
    r.of.f64 = v;
    return r;
}
WASM_INLINE wasm_value_t wasm_v128(const uint8_t bytes[16]) {
    wasm_value_t r = { 0 };
    uint32_t i;

    r.type = WASM_TYPE_V128;
    for (i = 0; i < 16; i++) r.of.v128[i] = bytes ? bytes[i] : 0;
    return r;
}
WASM_INLINE wasm_value_t wasm_v128_zero(void) {
    return wasm_v128(NULL);
}
WASM_INLINE wasm_value_t wasm_funcref(uint32_t v) {
    wasm_value_t r = { 0 };
    r.type = WASM_TYPE_FUNCREF;
    r.of.funcref = v;
    return r;
}
WASM_INLINE wasm_value_t wasm_externref(uintptr_t v) {
    wasm_value_t r = { 0 };
    r.type = WASM_TYPE_EXTERNREF;
    r.of.externref = v;
    return r;
}
WASM_INLINE wasm_value_t wasm_i31ref(int32_t v) {
    wasm_value_t r = { 0 };
    r.type = WASM_TYPE_I31REF;
    r.of.gc_ref = ((((uintptr_t)((uint32_t)v & 0x7FFFFFFFu))) << 1) | (uintptr_t)1u;
    return r;
}
WASM_INLINE wasm_value_t wasm_ref_null(wasm_valtype_t type) {
    wasm_value_t r = { 0 };
    r.type = type;
    switch (type) {
        case WASM_TYPE_FUNCREF:
        case WASM_TYPE_NOFUNC:
            r.of.funcref = UINT32_MAX;
            break;
        case WASM_TYPE_EXTERNREF:
        case WASM_TYPE_NOEXTERN:
        case WASM_TYPE_EXNREF:
        case WASM_TYPE_NOEXN:
        case WASM_TYPE_CONTREF:
        case WASM_TYPE_NOCONT:
            r.of.externref = (uintptr_t)0;
            break;
        default:
            r.of.gc_ref = (uintptr_t)0;
            break;
    }
    return r;
}

typedef struct wasm_reftype_t {
    wasm_valtype_t type;
    uint32_t type_index;
    int has_type_index;
    int nullable;
    int exact; /* refers to type_index itself and none of its subtypes */
} wasm_reftype_t;

/* ── Host function callback ───────────────────────────────────────── */
typedef wasm_error_t (*wasm_host_func_t)(
    wasm_module_t* mod,
    const wasm_value_t* args, uint32_t num_args,
    wasm_value_t* results, uint32_t num_results,
    void* userdata);

/* ── Function type signature ──────────────────────────────────────── */
typedef struct wasm_functype_t {
    uint32_t num_params;
    uint32_t num_results;
    wasm_valtype_t* params;
    wasm_valtype_t* results;
    wasm_reftype_t* param_reftypes;
    wasm_reftype_t* result_reftypes;
} wasm_functype_t;

typedef enum wasm_packedtype_t {
    WASM_PACKED_I16 = 0x77,
    WASM_PACKED_I8 = 0x78
} wasm_packedtype_t;

typedef enum wasm_storagetype_kind_t {
    WASM_STORAGE_VALTYPE = 0,
    WASM_STORAGE_PACKED = 1
} wasm_storagetype_kind_t;

typedef struct wasm_storagetype_t {
    wasm_storagetype_kind_t kind;
    union {
        wasm_valtype_t valtype;
        wasm_packedtype_t packed_type;
    } of;
    wasm_reftype_t ref_type;
} wasm_storagetype_t;

typedef struct wasm_fieldtype_t {
    wasm_storagetype_t storage;
    int is_mutable;
} wasm_fieldtype_t;

typedef enum wasm_comptype_kind_t {
    WASM_COMP_FUNC = 0,
    WASM_COMP_STRUCT = 1,
    WASM_COMP_ARRAY = 2,
    WASM_COMP_CONT = 3,
    WASM_COMP_INVALID = 0xFF
} wasm_comptype_kind_t;

/* ── Import binding ───────────────────────────────────────────────── */
typedef struct wasm_import_t {
    const char* module;
    const char* name;
    wasm_functype_t type;
    wasm_module_t* type_module;
    uint32_t type_index;
    int has_type_context;
    wasm_host_func_t func;
    void* userdata;
} wasm_import_t;

typedef enum wasm_import_kind_t {
    WASM_IMPORT_FUNC = 0x00,
    WASM_IMPORT_TABLE = 0x01,
    WASM_IMPORT_MEM = 0x02,
    WASM_IMPORT_GLOBAL = 0x03,
    WASM_IMPORT_TAG = 0x04
} wasm_import_kind_t;

typedef struct wasm_import_info_t {
    const char* module;
    const char* name;
    uint32_t module_len;
    uint32_t name_len;
    wasm_import_kind_t kind;
    uint32_t index;
    uint32_t type_index;
    wasm_valtype_t type;
    wasm_reftype_t ref_type;
    int is_mutable;
    int exact; /* a function import of exactly type_index */
} wasm_import_info_t;

typedef struct wasm_global_import_t {
    const char* module;
    const char* name;
    wasm_valtype_t type;
    wasm_reftype_t ref_type;
    wasm_module_t* type_module; /* module whose type index ref_type has, if it has one */
    int is_mutable;
    wasm_value_t* value; /* must hold a value of the global's type and no host anyref; see wasm_global_set */
} wasm_global_import_t;

/* ── Export entry ──────────────────────────────────────────────────── */
typedef enum wasm_export_kind_t {
    WASM_EXPORT_FUNC = 0x00,
    WASM_EXPORT_TABLE = 0x01,
    WASM_EXPORT_MEM = 0x02,
    WASM_EXPORT_GLOBAL = 0x03,
    WASM_EXPORT_TAG = 0x04
} wasm_export_kind_t;

/* ── Linear memory ────────────────────────────────────────────────── */
#define WASM_PAGE_SIZE 65536u
#define WASM_MEMORY32_MAX_PAGES 65536u
#define WASM_MEMORY64_MAX_PAGES (UINT64_C(1) << 48)

typedef struct wasm_table_import_t {
    const char* module;
    const char* name;
    wasm_table_t* table;
} wasm_table_import_t;

typedef struct wasm_memory_import_t {
    const char* module;
    const char* name;
    wasm_memory_t* memory;
} wasm_memory_import_t;

typedef struct wasm_tag_import_t {
    const char* module;
    const char* name;
    wasm_functype_t type;
    wasm_module_t* type_module;
    uint32_t type_index;
    int has_type_context;
    uint64_t identity;
} wasm_tag_import_t;

/* ── Runtime configuration ────────────────────────────────────────── */
#ifndef WASM_MAX_STACK
#define WASM_MAX_STACK (1024 * 1024)
#endif
#ifndef WASM_MAX_CALL_DEPTH
#define WASM_MAX_CALL_DEPTH 512
#endif
#ifndef WASM_MAX_LABELS
#define WASM_MAX_LABELS 4096
#endif
#ifndef WASM_GC_HEAP_SIZE
#define WASM_GC_HEAP_SIZE (4u * 1024u * 1024u)
#endif
#ifndef WASM_MAX_FUNCTION_LOCALS
#define WASM_MAX_FUNCTION_LOCALS 50000u
#endif
#ifndef WASM_MAX_MEMORY_BYTES
#define WASM_MAX_MEMORY_BYTES 0u
#endif
#ifndef WASM_MAX_GC_HEAP_BYTES
#define WASM_MAX_GC_HEAP_BYTES 0u
#endif
#ifndef WASM_MAX_TABLE_ELEMENTS
#define WASM_MAX_TABLE_ELEMENTS 10000000u
#endif
#ifndef WASM_INITIAL_STACK
#define WASM_INITIAL_STACK 256
#endif
#ifndef WASM_INITIAL_CALL_DEPTH
#define WASM_INITIAL_CALL_DEPTH 32
#endif
#ifndef WASM_CONT_STACK_VALUES
#define WASM_CONT_STACK_VALUES (256 * 1024)
#endif
#ifndef WASM_CONT_CALL_DEPTH
#define WASM_CONT_CALL_DEPTH 128
#endif
#ifndef WASM_CONT_INITIAL_STACK_VALUES
#define WASM_CONT_INITIAL_STACK_VALUES 64
#endif
#ifndef WASM_CONT_INITIAL_CALL_DEPTH
#define WASM_CONT_INITIAL_CALL_DEPTH 8
#endif
#ifndef WASM_MAX_CONT_STACKS
#define WASM_MAX_CONT_STACKS 0u
#endif

typedef struct wasm_config_t {
    uint32_t max_stack_values;    /* 8-byte slots the locals and operands of nested calls may take; a v128 takes two */
    uint32_t max_call_depth;      /* call frames */
    uint32_t max_labels;          /* blocks nested in a function, its body included */
    size_t initial_gc_heap_size;  /* bytes */
    uint32_t cont_stack_values;   /* as max_stack_values, for each continuation */
    uint32_t cont_call_depth;     /* as max_call_depth, for each continuation */
    int lazy_validation;          /* nonzero to validate and translate each function when it is first called */
    /* Limits for untrusted modules; 0 means unlimited. */
    uint32_t max_function_locals; /* locals per function, parameters included */
    uint64_t max_memory_bytes;    /* bytes per linear memory, at instantiation and on growth */
    uint64_t max_total_memory_bytes; /* bytes across the linear memories the runtime's modules define */
    uint64_t max_table_elements;  /* elements per table, at instantiation and on growth */
    uint64_t max_gc_heap_bytes;   /* bytes the GC heap may grow to; caps initial_gc_heap_size */
    uint32_t max_cont_stacks;     /* continuation stacks alive at once */
    uint64_t features;            /* WASM_FEATURE_* bits enabled for loaded modules */
    int meter_fuel;               /* nonzero to count the fuel calls use; see wasm_runtime_set_fuel */
    /* Sizes stacks start with before growing to the limits above; 0 starts at the limit. */
    uint32_t initial_stack_values;      /* slots of the main stack */
    uint32_t initial_call_depth;        /* call frames of the main stack */
    uint32_t cont_initial_stack_values; /* slots of each continuation stack */
    uint32_t cont_initial_call_depth;   /* call frames of each continuation stack */
} wasm_config_t;

/* Memory source for a runtime and for standalone memories and tables. size and new_size are never
   0, p is never NULL, and align is a power of two. free and resize receive the size and alignment
   the block was allocated with. resize returns the block, possibly moved, or NULL leaving the old
   block intact. An allocator used by runtimes on several threads must be thread-safe. */
typedef struct wasm_allocator_t {
    void* ctx;
    void* (*alloc)(void* ctx, size_t size, size_t align);
    void* (*resize)(void* ctx, void* p, size_t old_size, size_t new_size, size_t align);
    void (*free)(void* ctx, void* p, size_t size, size_t align);
} wasm_allocator_t;

/* ── Public API ───────────────────────────────────────────────────── */
/* A static allocator over malloc, realloc, and free that honors alignments beyond malloc's. */
const wasm_allocator_t* wasm_libc_allocator(void);
void wasm_config_default(wasm_config_t* config);
/* Returns NULL when allocator is NULL or lacks a function. The runtime copies *allocator; its ctx
   must outlive the runtime. config may be NULL for the defaults. */
wasm_runtime_t* wasm_runtime_new(const wasm_allocator_t* allocator, const wasm_config_t* config);
void wasm_runtime_free(wasm_runtime_t* rt);
/* The runtime's copy of the allocator passed to wasm_runtime_new. */
const wasm_allocator_t* wasm_runtime_allocator(const wasm_runtime_t* rt);
wasm_error_t wasm_runtime_last_error(const wasm_runtime_t* rt);
const char* wasm_runtime_error_message(const wasm_runtime_t* rt);
void wasm_runtime_clear_error(wasm_runtime_t* rt);
int32_t wasm_runtime_exit_code(const wasm_runtime_t* rt);
void wasm_runtime_set_error(wasm_runtime_t* rt, wasm_error_t err, const char* message);
/* Asks the call running in rt to stop with WASM_ERR_INTERRUPTED; safe to call from any thread.
   Execution stops at the next loop iteration, function entry, atomic wait, or WASI sleep. If no
   call is running, the next one fails before it starts. */
void wasm_runtime_interrupt(wasm_runtime_t* rt);
/* Returns the code a suspended call stopped with (WASM_ERR_OUT_OF_FUEL, WASM_ERR_INTERRUPTED, or
   WASM_YIELD), or WASM_OK if no call is suspended. */
wasm_error_t wasm_runtime_suspended(const wasm_runtime_t* rt);
/* Continues the suspended call. host_results are the yielding host function's results and must be
   empty after a fuel or interrupt stop; results receives the call's results once it finishes. */
wasm_error_t wasm_runtime_resume(wasm_runtime_t* rt, const wasm_value_t* host_results, uint32_t num_host_results,
                                 wasm_value_t* results, uint32_t num_results);
/* Discards the suspended call, if any. */
void wasm_runtime_cancel(wasm_runtime_t* rt);
uint64_t wasm_runtime_features(const wasm_runtime_t* rt);
wasm_error_t wasm_register_import(wasm_runtime_t* rt, const wasm_import_t* imp);
wasm_error_t wasm_register_import_at(wasm_runtime_t* rt, uint32_t function_index, const wasm_import_t* imp);
wasm_error_t wasm_register_global_import(wasm_runtime_t* rt, const wasm_global_import_t* imp);
wasm_error_t wasm_register_global_import_at(wasm_runtime_t* rt, uint32_t global_index, const wasm_global_import_t* imp);
wasm_error_t wasm_register_table_import(wasm_runtime_t* rt, const wasm_table_import_t* imp);
wasm_error_t wasm_register_table_import_at(wasm_runtime_t* rt, uint32_t table_index, wasm_table_t* table);
wasm_error_t wasm_register_memory_import(wasm_runtime_t* rt, const wasm_memory_import_t* imp);
wasm_error_t wasm_register_memory_import_at(wasm_runtime_t* rt, uint32_t memory_index, wasm_memory_t* memory);
wasm_error_t wasm_register_tag_import(wasm_runtime_t* rt, const wasm_tag_import_t* imp);
/* Makes every export of mod, an instance in rt, importable by modules loaded later under the
   module name name. Imports bind to mod's own functions, globals, tables, memories, and tags, so
   mod must outlive the modules that import from it; calls into a freed mod trap. */
wasm_error_t wasm_register_module(wasm_runtime_t* rt, const char* name, wasm_module_t* mod);
void wasm_gc_collect(wasm_runtime_t* rt);
/* Keeps a reference alive across collections until wasm_ref_release. Returns a slot holding the
   value, which collections update when they move the object; read the reference from the slot
   each time it is used. Returns NULL when out of memory. Do not store a host anyref in the slot. */
wasm_value_t* wasm_ref_hold(wasm_runtime_t* rt, wasm_value_t value);
void wasm_ref_release(wasm_runtime_t* rt, wasm_value_t* held);
wasm_module_t* wasm_load(wasm_runtime_t* rt, const uint8_t* bytes, size_t len);
/* Decodes and validates a module without resolving imports, allocating memories or tables, or
   running code. The result supports the introspection functions but cannot be called; pass it
   to wasm_instantiate, as often as needed, and free it with wasm_module_free. */
wasm_module_t* wasm_compile(wasm_runtime_t* rt, const uint8_t* bytes, size_t len);
/* rt may be any runtime, on any thread, and userdata is the instance's before its start function
   runs. Free compiled, and its runtime, after every concurrent instantiation of it finishes. */
wasm_module_t* wasm_instantiate(wasm_runtime_t* rt, const wasm_module_t* compiled, void* userdata);
/* Returns WASM_OK, WASM_ERR_UNKNOWN_IMPORT, or WASM_ERR_TYPE_MISMATCH for rt's binding of an import
   of a compiled module, with rt's error message describing a failure. */
wasm_error_t wasm_import_check(wasm_runtime_t* rt, const wasm_module_t* compiled, uint32_t import_index);
void wasm_module_free(wasm_module_t* mod);
wasm_error_t wasm_call(wasm_module_t* mod, const char* func_name,
                       const wasm_value_t* args, uint32_t num_args,
                       wasm_value_t* results, uint32_t num_results);
wasm_error_t wasm_call_index(wasm_module_t* mod, uint32_t func_idx,
                             const wasm_value_t* args, uint32_t num_args,
                             wasm_value_t* results, uint32_t num_results);
/* A suspended call's results arrive through wasm_runtime_resume, not fmt's result pointers. */
wasm_error_t wasm_call_fmt(wasm_module_t* mod, const char* func_name, const char* fmt, ...);
/* Calls the function a funcref refers to, such as one read from a table or returned by a call. */
wasm_error_t wasm_call_ref(wasm_runtime_t* rt, wasm_value_t funcref,
                           const wasm_value_t* args, uint32_t num_args,
                           wasm_value_t* results, uint32_t num_results);
/* The instance and function index a non-null funcref refers to. Outputs may be NULL. */
wasm_error_t wasm_func_ref_target(const wasm_runtime_t* rt, wasm_value_t funcref, wasm_module_t** out_module,
                                  uint32_t* out_func_idx);
wasm_error_t wasm_bind_host_func(wasm_runtime_t* rt, const char* module_name,
                                 const char* func_name, const char* fmt,
                                 wasm_host_func_t callback, void* userdata);
wasm_error_t wasm_bind_emscripten_stubs(wasm_runtime_t* rt);
wasm_error_t wasm_bind_wasi_stubs(wasm_runtime_t* rt);
/* WASI configuration for one runtime, usable before or after wasm_bind_wasi_stubs. The strings
   are copied. These require WASM_ENABLE_PLATFORM and fail with WASM_ERR_MALFORMED without it. */
wasm_error_t wasm_wasi_set_args(wasm_runtime_t* rt, uint32_t argc, const char* const* argv);
/* Each entry has the form "NAME=value". */
wasm_error_t wasm_wasi_set_env(wasm_runtime_t* rt, uint32_t count, const char* const* env);
/* Lets the guest open files beneath the host directory host_path, which it sees as guest_path. */
wasm_error_t wasm_wasi_preopen_dir(wasm_runtime_t* rt, const char* host_path, const char* guest_path);
uint32_t wasm_memory_count(const wasm_module_t* mod);
wasm_error_t wasm_memory_read(const wasm_module_t* mod, uint32_t memory_index,
                              uint64_t offset, void* dst, size_t len);
wasm_error_t wasm_memory_write(wasm_module_t* mod, uint32_t memory_index,
                               uint64_t offset, const void* src, size_t len);
wasm_error_t wasm_memory_get_string(const wasm_module_t* mod, uint32_t memory_index,
                                    uint64_t offset, char* dst, size_t max_len);
wasm_memory_t* wasm_module_memory(wasm_module_t* mod, uint32_t memory_index);
uint8_t* wasm_memory_data(wasm_module_t* mod, uint32_t memory_index);
uint64_t wasm_memory_size(const wasm_module_t* mod, uint32_t memory_index);
int wasm_memory_is_64(const wasm_module_t* mod, uint32_t memory_index);
/* Writes the maximum page count and returns 1 if the memory has an explicit maximum. */
int wasm_memory_max_pages(const wasm_module_t* mod, uint32_t memory_index, uint64_t* out);
int64_t wasm_memory_grow(wasm_module_t* mod, uint32_t memory_index, uint64_t delta_pages);
/* Creates a zeroed memory for hosts to register with wasm_register_memory_import. It must outlive
   every module that imports it. Its data comes from allocator, which is copied and also grows and
   frees it; allocator's ctx must outlive the memory. Returns NULL for an invalid allocator. */
wasm_memory_t* wasm_memory_new(const wasm_allocator_t* allocator, uint64_t pages, uint64_t max_pages, int is_64);
/* Creates a shared memory (threads proposal) for hosts to register as an import in several runtimes,
   each used by its own thread. It must outlive every module that imports it. Its data is reserved
   from the operating system; allocator, as for wasm_memory_new, holds its bookkeeping. */
wasm_memory_t* wasm_shared_memory_new(const wasm_allocator_t* allocator, uint64_t pages, uint64_t max_pages,
                                      int is_64);
/* Frees a memory from wasm_memory_new or wasm_shared_memory_new. */
void wasm_memory_free(wasm_memory_t* memory);
/* The data and byte size of a memory handle; another thread may grow a shared one at any time. */
uint8_t* wasm_memory_base(wasm_memory_t* memory);
uint64_t wasm_memory_length(const wasm_memory_t* memory);
uint64_t wasm_memory_generation(const wasm_memory_t* memory);
/* memory must come from wasm_memory_new or wasm_shared_memory_new. */
int64_t wasm_host_memory_grow(wasm_memory_t* memory, uint64_t delta_pages);
uint32_t wasm_table_count(const wasm_module_t* mod);
wasm_table_t* wasm_module_table(wasm_module_t* mod, uint32_t table_idx);
int wasm_table_is_64(const wasm_module_t* mod, uint32_t table_idx);
wasm_valtype_t wasm_table_type(const wasm_module_t* mod, uint32_t table_idx);
const wasm_reftype_t* wasm_table_reftype(const wasm_module_t* mod, uint32_t table_idx);
uint64_t wasm_table_size(const wasm_module_t* mod, uint32_t table_idx);
wasm_error_t wasm_table_get(const wasm_module_t* mod, uint32_t table_idx, uint64_t index, wasm_value_t* out_val);
/* Stores val, which must match the table's element type. */
wasm_error_t wasm_table_set(wasm_module_t* mod, uint32_t table_idx, uint64_t index, wasm_value_t val);
/* Adds delta elements set to init and returns the previous size, or -1 if the table cannot grow. */
int64_t wasm_table_grow(wasm_module_t* mod, uint32_t table_idx, uint64_t delta, wasm_value_t init);
/* Creates a table of size null references for hosts to register with wasm_register_table_import, allocated
   from allocator as for wasm_memory_new; max_size UINT32_MAX means no maximum. It must outlive every runtime
   it is registered with. */
wasm_table_t* wasm_table_new(const wasm_allocator_t* allocator, wasm_valtype_t elem_type, uint32_t size,
                             uint32_t max_size);
void wasm_table_free(wasm_table_t* table);
uint32_t wasm_global_count(const wasm_module_t* mod);
wasm_valtype_t wasm_global_type(const wasm_module_t* mod, uint32_t global_idx);
const wasm_reftype_t* wasm_global_reftype(const wasm_module_t* mod, uint32_t global_idx);
int wasm_global_is_mutable(const wasm_module_t* mod, uint32_t global_idx);
/* Store only values of the global's type, and no host anyref, through the returned pointer;
   wasm_global_set_index checks both. */
wasm_value_t* wasm_module_global(wasm_module_t* mod, uint32_t global_idx);
wasm_error_t wasm_global_get_index(const wasm_module_t* mod, uint32_t global_idx, wasm_value_t* out_val);
/* Fails with WASM_ERR_TYPE_MISMATCH for immutable globals and values of the wrong type. */
wasm_error_t wasm_global_set_index(wasm_module_t* mod, uint32_t global_idx, wasm_value_t val);
wasm_error_t wasm_global_get(const wasm_module_t* mod, const char* name, wasm_value_t* out_val);
wasm_error_t wasm_global_set(wasm_module_t* mod, const char* name, wasm_value_t val);
uint32_t wasm_import_count(const wasm_module_t* mod);
const wasm_import_info_t* wasm_import_info(const wasm_module_t* mod, uint32_t index);
uint32_t wasm_export_count(const wasm_module_t* mod);
const char* wasm_export_name(const wasm_module_t* mod, uint32_t index);
const uint8_t* wasm_export_name_bytes(const wasm_module_t* mod, uint32_t index, size_t* out_len);
wasm_export_kind_t wasm_export_kind(const wasm_module_t* mod, uint32_t index);
uint32_t wasm_export_index(const wasm_module_t* mod, uint32_t export_index);
int wasm_find_export(const wasm_module_t* mod, const char* name,
                     wasm_export_kind_t* out_kind, uint32_t* out_index);
int wasm_find_export_bytes(const wasm_module_t* mod, const uint8_t* name, size_t name_len,
                           wasm_export_kind_t* out_kind, uint32_t* out_index);
uint32_t wasm_custom_section_count(const wasm_module_t* mod);
const char* wasm_custom_section_name(const wasm_module_t* mod, uint32_t index);
const uint8_t* wasm_custom_section_name_bytes(const wasm_module_t* mod, uint32_t index, size_t* out_len);
const uint8_t* wasm_custom_section_data(const wasm_module_t* mod, uint32_t index, size_t* out_len);
const uint8_t* wasm_custom_section_find(const wasm_module_t* mod, const char* name, size_t* out_len);
uint32_t wasm_type_count(const wasm_module_t* mod);
wasm_comptype_kind_t wasm_type_kind(const wasm_module_t* mod, uint32_t type_idx);
const wasm_functype_t* wasm_type_functype(const wasm_module_t* mod, uint32_t type_idx);
uint32_t wasm_struct_type_field_count(const wasm_module_t* mod, uint32_t type_idx);
const wasm_fieldtype_t* wasm_struct_type_field(const wasm_module_t* mod, uint32_t type_idx,
                                               uint32_t field_idx);
const wasm_fieldtype_t* wasm_array_type_field(const wasm_module_t* mod, uint32_t type_idx);
/* Returns the function type index of continuation type type_idx, or UINT32_MAX when it is not one. */
uint32_t wasm_cont_type_func(const wasm_module_t* mod, uint32_t type_idx);
/* Returns the index of the type named by type_idx's descriptor or describes clause, or UINT32_MAX when it has none. */
uint32_t wasm_type_descriptor(const wasm_module_t* mod, uint32_t type_idx);
uint32_t wasm_type_describes(const wasm_module_t* mod, uint32_t type_idx);
uint32_t wasm_func_count(const wasm_module_t* mod);
/* Names from the module's "name" custom section, or NULL when it has none. */
const char* wasm_func_name(const wasm_module_t* mod, uint32_t func_idx);
const char* wasm_module_name(const wasm_module_t* mod);
const wasm_functype_t* wasm_func_functype(const wasm_module_t* mod, uint32_t func_idx);
uint32_t wasm_func_param_count(const wasm_module_t* mod, uint32_t func_idx);
uint32_t wasm_func_result_count(const wasm_module_t* mod, uint32_t func_idx);
wasm_valtype_t wasm_func_param_type(const wasm_module_t* mod, uint32_t func_idx,
                                    uint32_t param_idx);
wasm_valtype_t wasm_func_result_type(const wasm_module_t* mod, uint32_t func_idx,
                                     uint32_t result_idx);
uint32_t wasm_tag_count(const wasm_module_t* mod);
const wasm_functype_t* wasm_tag_functype(const wasm_module_t* mod, uint32_t tag_idx);
wasm_error_t wasm_struct_new(wasm_module_t* mod, uint32_t type_idx,
                             const wasm_value_t* field_values, uint32_t num_fields,
                             wasm_value_t* out_ref);
/* type_idx must have a descriptor clause; descriptor must be a non-null reference to a struct of exactly
   the descriptor type. wasm_struct_new fails with WASM_ERR_TYPE_MISMATCH for such types. */
wasm_error_t wasm_struct_new_desc(wasm_module_t* mod, uint32_t type_idx,
                                  const wasm_value_t* field_values, uint32_t num_fields,
                                  wasm_value_t descriptor, wasm_value_t* out_ref);
wasm_error_t wasm_array_new(wasm_module_t* mod, uint32_t type_idx,
                            const wasm_value_t* elem_values, uint32_t num_elems,
                            wasm_value_t* out_ref);
wasm_error_t wasm_struct_get_field(const wasm_module_t* mod, wasm_value_t struct_ref,
                                   uint32_t field_idx, wasm_value_t* out_val);
wasm_error_t wasm_struct_set_field(wasm_module_t* mod, wasm_value_t struct_ref,
                                   uint32_t field_idx, wasm_value_t val);
/* Fails with WASM_ERR_TYPE_MISMATCH for a struct whose type has no descriptor. */
wasm_error_t wasm_struct_get_desc(const wasm_module_t* mod, wasm_value_t struct_ref, wasm_value_t* out_desc);
wasm_error_t wasm_array_length(const wasm_module_t* mod, wasm_value_t array_ref,
                               uint32_t* out_len);
wasm_error_t wasm_array_get_elem(const wasm_module_t* mod, wasm_value_t array_ref,
                                 uint32_t index, wasm_value_t* out_val);
wasm_error_t wasm_array_set_elem(wasm_module_t* mod, wasm_value_t array_ref,
                                 uint32_t index, wasm_value_t val);
void wasm_runtime_backtrace(const wasm_runtime_t* rt, char* buffer, size_t buffer_size);
uint32_t wasm_runtime_call_depth(const wasm_runtime_t* rt);
/* Describes the frame depth levels below the innermost one of the running or last trapped call:
   its module, function index, and byte offset within the function's body. Outputs may be NULL;
   the module stays valid only while it is not freed. */
wasm_error_t wasm_runtime_call_frame(const wasm_runtime_t* rt, uint32_t depth, wasm_module_t** out_module,
                                      uint32_t* out_func_idx, uint32_t* out_offset);
/* Sets the fuel rt's calls may use, UINT64_MAX at first; a call that needs more stops with
   WASM_ERR_OUT_OF_FUEL. Fails with WASM_ERR_MALFORMED unless wasm_config_t.meter_fuel was set. */
wasm_error_t wasm_runtime_set_fuel(wasm_runtime_t* rt, uint64_t fuel);
/* Returns the fuel left, or 0 if rt does not meter fuel. */
uint64_t wasm_runtime_fuel(const wasm_runtime_t* rt);
wasm_runtime_t* wasm_module_runtime(const wasm_module_t* mod);
void wasm_module_set_userdata(wasm_module_t* mod, void* userdata);
void* wasm_module_userdata(const wasm_module_t* mod);
const char* wasm_error_string(wasm_error_t err);

#ifdef __cplusplus
}
#endif


#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#endif /* WASM_H */
