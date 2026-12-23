#ifndef WASM_INTERNAL_CONFIG_H
#define WASM_INTERNAL_CONFIG_H

#include "../wasm.h"
#include "types.h"

#ifdef WASM_AMALGAMATION
#define WASM_PRIVATE static
#define WASM_PRIVATE_INLINE WASM_INLINE
#else
#define WASM_PRIVATE extern
#define WASM_PRIVATE_INLINE extern
#endif

#if defined(_MSC_VER)
/* With /O1, compiling the loops of exec/run.c takes ten times as long if these are calls. */
#include <string.h>
#pragma intrinsic(memcpy, memset)
#define WASM__ALIGNOF(type) __alignof(type)
#elif defined(__GNUC__) || defined(__clang__)
#define WASM__ALIGNOF(type) (__extension__ offsetof(struct { char c; type value; }, value))
#else
#define WASM__ALIGNOF(type) offsetof(struct { char c; type value; }, value)
#endif

/* Marks a function some configurations do not call. */
#if defined(__GNUC__) || defined(__clang__)
#define WASM__MAYBE_UNUSED __attribute__((unused))
#else
#define WASM__MAYBE_UNUSED
#endif

#if defined(__GNUC__) || defined(__clang__)
#define WASM__NOINLINE __attribute__((noinline))
#define WASM__COLD __attribute__((noinline, cold))
#elif defined(_MSC_VER)
#define WASM__NOINLINE __declspec(noinline)
#define WASM__COLD __declspec(noinline)
#else
#define WASM__NOINLINE
#define WASM__COLD
#endif

#endif /* WASM_INTERNAL_CONFIG_H */
