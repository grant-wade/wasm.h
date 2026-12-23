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

/* What a reference test requires of a reference that is not null: obj an object of a type that has the canonical id in
 * the next word at depth W2 in its display, for an operand that is an object or null; any the same for any operand;
 * i31 an i31; other what wasm__cast_matches says of the target and type index in the halves of the next word. */
#define WASM__R_REF_TESTS(X, p) X(p##_obj_s) X(p##_obj_a) X(p##_any_s) X(p##_any_a) X(p##_i31_s) X(p##_i31_a) X(p##_other)
enum { WASM__TEST_OBJ, WASM__TEST_ANY = 2, WASM__TEST_I31 = 4, WASM__TEST_OTHER = 6, WASM__TEST_DESC };
/* Flags next to the depth: null passes the test; the op does the opposite of what the test says. */
#define WASM__TEST_NULLABLE 0x4000u
#define WASM__TEST_INVERT 0x8000u

/* Tests that write a result to W0 (test) or keep the reference there and trap if it fails (cast) take it from W1, with
 * the depth and flags in W2. Branches (b) take it from W0, with the depth and flags in W1, and poll when they go back.
 * The _desc ops compare the reference's descriptor with the one in W2 (cast) or W1 (b), with the flags in the next
 * word. */
#define WASM__R_CASTS(X) \
    WASM__R_REF_TESTS(X, test) WASM__R_REF_TESTS(X, cast) WASM__R_REF_TESTS(X, b_ref) X(cast_desc) X(b_desc)

/* Allocations with their results in W0. The next word points at the type and the one after holds its index.
 * new_2, new_4, new_n, new_fixed: the W3 slots the following words name, two to a word, each with the byte offset it
 * goes to in its upper half, fill an object of W2 bytes; their own slots start at W1. new_fixed makes an array, whose
 * length is in the upper half of the index word. new_0 makes a struct of W2 zeroed bytes.
 * array_new, array_new0: length W2, value W1 with its own slot W3, or zeros. The upper half of the index word holds
 * WASM__ELEM_WORD of the elements, and for array_new another word 1 in each element of 8 bytes of them.
 * The _slow ops run when the heap has no room. */
#define WASM__R_NEWS(X)                                                                     \
    X(new_2_slow) X(new_4_slow) X(new_n_slow) X(new_fixed_slow) X(new_0_slow) X(new_2) X(new_4) X(new_n) \
    X(new_fixed) X(new_0) X(array_new_slow) X(array_new0_slow) X(array_new) X(array_new0)
#define WASM__ELEM_WORD(elem_size, data_offset) \
    ((uint32_t)(elem_size) | (uint32_t)(data_offset) << 8 | (64u - 8u * (uint32_t)(elem_size)) << 24)
#define WASM__ELEM_SIZE(word) ((word) & 0xFFu)
#define WASM__ELEM_OFFSET(word) (((word) >> 8) & 0xFFFFu)
#define WASM__ELEM_SHIFT(word) ((word) >> 24)
/* Largest number of bytes an allocation clears or fills in its handler. */
#define WASM__NEW_INLINE_BYTES 256u

/* Instructions that call C, by the slot of their first operand; the upper half of their operand word is the type
 * index, and the next word is: whether fields are given (struct_new); that plus twice the slots of the fields
 * (struct_new_desc); the slots of the value, or 0 (array_newc); the number of elements (array_new_fixed); or the segment
 * index. The conversions have neither. */
#define WASM__R_GC_C_OPS(X)                                                                        \
    X(struct_new) X(struct_new_desc) X(array_newc) X(array_new_fixed) X(array_new_data) X(array_new_elem) \
    X(array_fill) X(array_copy) X(array_init_data) X(array_init_elem) X(any_convert) X(extern_convert)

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
    WASM__R_CASTS(X) WASM__R_NEWS(X) WASM__R_GC_C_OPS(X)

#endif /* WASM_SRC_EXEC_OPS_GC_H */
