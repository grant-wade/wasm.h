#ifndef WASM_SRC_EXEC_OPS_GC_H
#define WASM_SRC_EXEC_OPS_GC_H

/* Ops of the struct, array, i31, cast, and reference instructions, in the format of ops.h. */

/* Loads from a field or element: name, its type, result class, value of its bits v_. */
#define WASM__R_FIELD_GETS(X)                        \
    X(u8, uint8_t, i, v_)                            \
    X(s8, uint8_t, i, (uint32_t)(int32_t)(int8_t)v_) \
    X(u16, uint16_t, i, v_)                          \
    X(s16, uint16_t, i, (uint32_t)(int32_t)(int16_t)v_) \
    X(u32, uint32_t, i, v_)                          \
    X(u64, uint64_t, i, v_)                          \
    X(f32, uint32_t, b32, v_)                        \
    X(f64, uint64_t, b64, v_)
/* Stores of an integer or reference to a field or element: name, its type. */
#define WASM__R_FIELD_SETS(X) X(8, uint8_t) X(16, uint16_t) X(32, uint32_t) X(64, uint64_t)

/* struct.get: result W0, object W1, byte offset WU. struct.set: object W0, value W1 or, for _i, a 16-bit immediate,
 * byte offset WU; the f32 and f64 ops store that accumulator. */
#define WASM__R_STRUCT_GET(X, n) X(sget_##n##_s) X(sget_##n##_a)
#define WASM__R_STRUCT_SET(X, n) \
    X(sset_##n##_ss) X(sset_##n##_as) X(sset_##n##_sa) X(sset_##n##_si) X(sset_##n##_ai)
/* array.get: result W0, array W1, index W2 or, for _i, WU. array.set: array W0, index W1, value W2 or, for _i, a
 * signed immediate WI; the suffix says where each of the three is. */
#define WASM__R_ARRAY_GET(X, n) \
    X(aget_##n##_ss) X(aget_##n##_as) X(aget_##n##_sa) X(aget_##n##_si) X(aget_##n##_ai)
#define WASM__R_ARRAY_SET(X, n)                                                            \
    X(aset_##n##_sss) X(aset_##n##_ass) X(aset_##n##_sas) X(aset_##n##_ssa) X(aset_##n##_ssi) \
    X(aset_##n##_asi) X(aset_##n##_sai)
#define WASM__R_ARRAY_SET_F(X, n) X(aset_##n##_ss) X(aset_##n##_as) X(aset_##n##_sa)

/* What a cast's op requires of a reference that is not null; each has an _s and an _a variant but WASM__TEST_OTHER. */
enum {
    WASM__TEST_OBJ = 0,   /* a type with the canonical id in the next word at some depth of its display */
    WASM__TEST_ANY = 2,   /* the same, of an operand that may be an i31 or a host reference */
    WASM__TEST_I31 = 4,   /* an i31 */
    WASM__TEST_OTHER = 6, /* what wasm__cast_matches says of the target and type index in the next word's halves */
    WASM__TEST_DESC       /* a given descriptor */
};
/* Flags next to the depth. */
#define WASM__TEST_NULLABLE 0x4000u /* null passes */
#define WASM__TEST_INVERT 0x8000u   /* the outcome is reversed */
#define WASM__R_REF_TESTS(X, p) X(p##_obj_s) X(p##_obj_a) X(p##_any_s) X(p##_any_a) X(p##_i31_s) X(p##_i31_a) X(p##_other)
/* test: result W0, reference W1, depth and flags W2. cast: the same, with the reference as the result.
 * b_ref: reference W0, depth and flags W1, distance WI; polls if it goes back. */
#define WASM__R_CAST_TESTS(X) WASM__R_REF_TESTS(X, test) WASM__R_REF_TESTS(X, cast) WASM__R_REF_TESTS(X, b_ref)
/* As cast and b_ref, with a descriptor in W2 or W1 and the flags in the next word. */
#define WASM__R_DESC_TESTS(X) X(cast_desc) X(b_desc)

/* Allocations, with a word that points at the type, one that holds its index, and their result in W0. A _slow op runs
 * in place of the op it is named for when the heap has no room. */
#define WASM__R_NEWS(X) WASM__R_FILLED_NEWS(X) WASM__R_ZEROED_NEWS(X) WASM__R_ARRAY_NEWS(X)
/* Of W2 bytes, from W3 slots, whose own places start at W1. Each half of the words that follow is a slot and, in its
 * upper half, the byte offset it goes to. The upper half of new_fixed's index word is the array's length. */
#define WASM__R_FILLED_NEWS(X) \
    X(new_2_slow) X(new_4_slow) X(new_n_slow) X(new_fixed_slow) X(new_2) X(new_4) X(new_n) X(new_fixed)
/* Of W2 bytes. */
#define WASM__R_ZEROED_NEWS(X) X(new_0_slow) X(new_0)
/* Arrays of W2 elements that are zero or the value in W1, whose own slot is W3. The upper half of the index word is a
 * WASM__ELEM_WORD; array_new has another word, which times a value is 8 bytes of it. */
#define WASM__R_ARRAY_NEWS(X) X(array_new_slow) X(array_new0_slow) X(array_new) X(array_new0)
#define WASM__ELEM_WORD(elem_size, data_offset) \
    ((uint32_t)(elem_size) | (uint32_t)(data_offset) << 8 | (64u - 8u * (uint32_t)(elem_size)) << 24)
#define WASM__ELEM_SIZE(word) ((word) & 0xFFu)
#define WASM__ELEM_OFFSET(word) (((word) >> 8) & 0xFFFFu)
#define WASM__ELEM_SHIFT(word) ((word) >> 24)
/* Largest number of bytes an allocation clears or fills in its handler. */
#define WASM__NEW_INLINE_BYTES 256u

/* Ops that call C on operands from the slot in the lower half up; the upper half is the type index. */
#define WASM__R_GC_C_OPS(X) WASM__R_NEW_C_OPS(X) WASM__R_SEGMENT_C_OPS(X) WASM__R_PLAIN_C_OPS(X)
/* The next word is 0 for zeros; else nonzero (struct_new), 1 + twice the slots of the fields (struct_new_desc), or the
 * slots of the value (array_newc). For array_new_fixed it is the length. */
#define WASM__R_NEW_C_OPS(X) X(struct_new) X(struct_new_desc) X(array_newc) X(array_new_fixed)
/* The next word is the segment index. */
#define WASM__R_SEGMENT_C_OPS(X) X(array_new_data) X(array_new_elem) X(array_init_data) X(array_init_elem)
#define WASM__R_PLAIN_C_OPS(X) X(array_fill) X(array_copy) X(any_convert) X(extern_convert)

#define WASM__R_GC_OPS(X)                                                                         \
    WASM__R_STRUCT_GET(X, u8) WASM__R_STRUCT_GET(X, s8) WASM__R_STRUCT_GET(X, u16)                \
    WASM__R_STRUCT_GET(X, s16) WASM__R_STRUCT_GET(X, u32) WASM__R_STRUCT_GET(X, u64)              \
    WASM__R_STRUCT_GET(X, f32) WASM__R_STRUCT_GET(X, f64) X(sget_v)                               \
    WASM__R_STRUCT_SET(X, 8) WASM__R_STRUCT_SET(X, 16) WASM__R_STRUCT_SET(X, 32)                  \
    WASM__R_STRUCT_SET(X, 64) X(sset_f32_s) X(sset_f32_a) X(sset_f64_s) X(sset_f64_a) X(sset_v)   \
    WASM__R_ARRAY_GET(X, u8) WASM__R_ARRAY_GET(X, s8) WASM__R_ARRAY_GET(X, u16)                   \
    WASM__R_ARRAY_GET(X, s16) WASM__R_ARRAY_GET(X, u32) WASM__R_ARRAY_GET(X, u64)                 \
    WASM__R_ARRAY_GET(X, f32) WASM__R_ARRAY_GET(X, f64) X(aget_v)                                 \
    WASM__R_ARRAY_SET(X, 8) WASM__R_ARRAY_SET(X, 16) WASM__R_ARRAY_SET(X, 32)                     \
    WASM__R_ARRAY_SET(X, 64) WASM__R_ARRAY_SET_F(X, f32) WASM__R_ARRAY_SET_F(X, f64) X(aset_v)    \
    X(array_len_s) X(array_len_a) X(ref_i31_s) X(ref_i31_a) X(i31_get_s_s) X(i31_get_s_a)         \
    X(i31_get_u_s) X(i31_get_u_a) X(nonnull_s) X(nonnull_a) X(get_desc)                           \
    WASM__R_CAST_TESTS(X) WASM__R_DESC_TESTS(X) WASM__R_NEWS(X) WASM__R_GC_C_OPS(X)

#endif /* WASM_SRC_EXEC_OPS_GC_H */
