#ifndef WASM_PORTABLE_H
#define WASM_PORTABLE_H

#include "internal/config.h"
#include <string.h>

#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__)
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define WASM__BIG_ENDIAN 1
#else
#define WASM__BIG_ENDIAN 0
#endif
#elif defined(_BIG_ENDIAN) || defined(__BIG_ENDIAN__) || \
    defined(__ARMEB__) || defined(__MIPSEB__)
#define WASM__BIG_ENDIAN 1
#else
#define WASM__BIG_ENDIAN 0
#endif


#if defined(__GNUC__) || defined(__clang__)
WASM_INLINE uint32_t wasm__clz32(uint32_t v) {
    return v ? (uint32_t)__builtin_clz(v) : 32u;
}

WASM_INLINE uint32_t wasm__ctz32(uint32_t v) {
    return v ? (uint32_t)__builtin_ctz(v) : 32u;
}

WASM_INLINE uint32_t wasm__popcnt32(uint32_t v) {
    return (uint32_t)__builtin_popcount(v);
}

WASM_INLINE uint32_t wasm__clz64(uint64_t v) {
    return v ? (uint32_t)__builtin_clzll(v) : 64u;
}

WASM_INLINE uint32_t wasm__ctz64(uint64_t v) {
    return v ? (uint32_t)__builtin_ctzll(v) : 64u;
}

WASM_INLINE uint32_t wasm__popcnt64(uint64_t v) {
    return (uint32_t)__builtin_popcountll(v);
}
#else
WASM_INLINE uint32_t wasm__clz32(uint32_t v) {
    uint32_t n = 0;
    if (v == 0) return 32;
    if ((v & 0xFFFF0000u) == 0) {
        n += 16;
        v <<= 16;
    }
    if ((v & 0xFF000000u) == 0) {
        n += 8;
        v <<= 8;
    }
    if ((v & 0xF0000000u) == 0) {
        n += 4;
        v <<= 4;
    }
    if ((v & 0xC0000000u) == 0) {
        n += 2;
        v <<= 2;
    }
    if ((v & 0x80000000u) == 0) {
        n += 1;
    }
    return n;
}

WASM_INLINE uint32_t wasm__ctz32(uint32_t v) {
    uint32_t n = 0;
    if (v == 0) return 32;
    if ((v & 0x0000FFFFu) == 0) {
        n += 16;
        v >>= 16;
    }
    if ((v & 0x000000FFu) == 0) {
        n += 8;
        v >>= 8;
    }
    if ((v & 0x0000000Fu) == 0) {
        n += 4;
        v >>= 4;
    }
    if ((v & 0x00000003u) == 0) {
        n += 2;
        v >>= 2;
    }
    if ((v & 0x00000001u) == 0) {
        n += 1;
    }
    return n;
}

WASM_INLINE uint32_t wasm__popcnt32(uint32_t v) {
    v = v - ((v >> 1) & 0x55555555u);
    v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
    return (((v + (v >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24;
}

WASM_INLINE uint32_t wasm__clz64(uint64_t v) {
    uint32_t hi = (uint32_t)(v >> 32);
    return hi ? wasm__clz32(hi) : 32 + wasm__clz32((uint32_t)v);
}

WASM_INLINE uint32_t wasm__ctz64(uint64_t v) {
    uint32_t lo = (uint32_t)v;
    return lo ? wasm__ctz32(lo) : 32 + wasm__ctz32((uint32_t)(v >> 32));
}

WASM_INLINE uint32_t wasm__popcnt64(uint64_t v) {
    return wasm__popcnt32((uint32_t)v) + wasm__popcnt32((uint32_t)(v >> 32));
}
#endif

#if WASM__BIG_ENDIAN
WASM_INLINE uint16_t wasm__bswap16(uint16_t v) {
    return (uint16_t)((v >> 8) | (v << 8));
}

WASM_INLINE uint32_t wasm__bswap32(uint32_t v) {
    return ((v >> 24) & 0x000000FFu) | ((v >> 8) & 0x0000FF00u) |
           ((v << 8) & 0x00FF0000u) | ((v << 24) & 0xFF000000u);
}

WASM_INLINE uint64_t wasm__bswap64(uint64_t v) {
    uint32_t lo = (uint32_t)v, hi = (uint32_t)(v >> 32);
    return ((uint64_t)wasm__bswap32(lo) << 32) | (uint64_t)wasm__bswap32(hi);
}
#endif

/* Load from and store to p, of any alignment, in little-endian byte order. */
WASM_INLINE uint16_t wasm__load_le16(const void* p) {
    uint16_t v;
    memcpy(&v, p, 2);
#if WASM__BIG_ENDIAN
    v = wasm__bswap16(v);
#endif
    return v;
}

WASM_INLINE uint32_t wasm__load_le32(const void* p) {
    uint32_t v;
    memcpy(&v, p, 4);
#if WASM__BIG_ENDIAN
    v = wasm__bswap32(v);
#endif
    return v;
}

WASM_INLINE uint64_t wasm__load_le64(const void* p) {
    uint64_t v;
    memcpy(&v, p, 8);
#if WASM__BIG_ENDIAN
    v = wasm__bswap64(v);
#endif
    return v;
}

WASM_INLINE void wasm__store_le16(void* p, uint16_t v) {
#if WASM__BIG_ENDIAN
    v = wasm__bswap16(v);
#endif
    memcpy(p, &v, 2);
}

WASM_INLINE void wasm__store_le32(void* p, uint32_t v) {
#if WASM__BIG_ENDIAN
    v = wasm__bswap32(v);
#endif
    memcpy(p, &v, 4);
}

WASM_INLINE void wasm__store_le64(void* p, uint64_t v) {
#if WASM__BIG_ENDIAN
    v = wasm__bswap64(v);
#endif
    memcpy(p, &v, 8);
}

WASM_PRIVATE wasm_error_t wasm__require_feature(wasm_module_t* mod, uint64_t flag);

/* Returns whether tag types may declare results, recording the requirement when they may. */
WASM_PRIVATE int wasm__allow_tag_results(wasm_module_t* mod);

WASM_PRIVATE wasm_error_t wasm__require_multi_memory(wasm_module_t* mod);

/* A single funcref table is MVP; further tables need reference types. */
WASM_PRIVATE wasm_error_t wasm__require_multi_table(wasm_module_t* mod);

#endif /* WASM_PORTABLE_H */
