/* Handlers of constants, moves, globals, and scalar computations. */

WASM__OP(mov) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = WASM__U(WASM__W1); WASM__NEXT(2); }
WASM__OP(mov2) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = WASM__U(WASM__W1);
    WASM__U(WASM__W2) = a = WASM__U(WASM__W3);
    WASM__NEXT(2);
}
WASM__OP(movn) {
    const uint64_t w = pc[1];
    memmove(fp + (uint32_t)w, fp + WASM__WU, (size_t)pc[2] * sizeof(*fp));
    fa = 0;
    sa = 0;
    WASM__CLEAR_VEC();
    WASM__NEXT(3);
}
/* Copies the v128 in slots src and src + 1 to dst and dst + 1, which may overlap them. */
#define WASM__MOVE_V128(dst, src) WASM__VS(dst, WASM__VL(src))
WASM__OP(mov_v) { const uint64_t w = pc[1]; WASM__MOVE_V128(WASM__W0, WASM__W1); WASM__NEXT(2); }
WASM__OP(select_v) {
    const uint64_t w = pc[1];
    WASM__MOVE_V128(WASM__W0, (uint32_t)WASM__U(WASM__W3) ? WASM__W1 : WASM__W2);
    WASM__NEXT(2);
}
WASM__OP(lda) { a = WASM__U(pc[1]); WASM__NEXT(2); }
WASM__OP(get_wide) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = WASM__U(WASM__WU); WASM__NEXT(2); }
WASM__OP(put_wide) { const uint64_t w = pc[1]; WASM__U(WASM__WU) = WASM__U(WASM__W0); WASM__NEXT(2); }
WASM__OP(const32) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = (uint64_t)WASM__WI; WASM__NEXT(2); }
WASM__OP(const64) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = pc[2]; WASM__NEXT(3); }

WASM__OP(select_s) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = (uint32_t)WASM__U(WASM__W3) ? WASM__U(WASM__W1) : WASM__U(WASM__W2);
    WASM__NEXT(2);
}
WASM__OP(select_a) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = (uint32_t)a ? WASM__U(WASM__W1) : WASM__U(WASM__W2);
    WASM__NEXT(2);
}

#define WASM__CELL32 (*(uint32_t*)(uintptr_t)pc[2])
#define WASM__CELL64 (*(uint64_t*)(uintptr_t)pc[2])
WASM__OP(gget32) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = WASM__CELL32; WASM__NEXT(3); }
WASM__OP(gget64) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = WASM__CELL64; WASM__NEXT(3); }
WASM__OP(gget_func) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = (uint32_t)(WASM__CELL32 + 1u); WASM__NEXT(3); }
WASM__OP(gget32_add) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = (uint32_t)(WASM__CELL32 + WASM__WU); WASM__NEXT(3); }
WASM__OP(gget64_add) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = WASM__CELL64 + (uint64_t)WASM__WI; WASM__NEXT(3); }
/* The global += WI, and W0 = the sum. */
WASM__OP(gadd32) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = WASM__CELL32 += WASM__WU; WASM__NEXT(3); }
WASM__OP(gadd64) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = WASM__CELL64 += (uint64_t)WASM__WI; WASM__NEXT(3); }
/* The global = W0 + WI. */
WASM__OP(gset32_sum) { const uint64_t w = pc[1]; WASM__CELL32 = (uint32_t)WASM__U(WASM__W0) + WASM__WU; WASM__NEXT(3); }
WASM__OP(gset64_sum) { const uint64_t w = pc[1]; WASM__CELL64 = WASM__U(WASM__W0) + (uint64_t)WASM__WI; WASM__NEXT(3); }
WASM__OP(gset32_s) { const uint64_t w = pc[1]; WASM__CELL32 = (uint32_t)WASM__U(WASM__W0); WASM__NEXT(3); }
WASM__OP(gset64_s) { const uint64_t w = pc[1]; WASM__CELL64 = WASM__U(WASM__W0); WASM__NEXT(3); }
WASM__OP(gset32_a) { WASM__CELL32 = (uint32_t)a; WASM__NEXT(3); }
WASM__OP(gset64_a) { WASM__CELL64 = a; WASM__NEXT(3); }
WASM__OP(gget_v) {
    const uint64_t w = pc[1];
    WASM__VS(WASM__W0, wasm__vec_load((const uint8_t*)(uintptr_t)pc[2]));
    WASM__NEXT(3);
}
WASM__OP(gset_v) {
    const uint64_t w = pc[1];
    wasm__vec_store((uint8_t*)(uintptr_t)pc[2], WASM__VL(WASM__W0));
    WASM__NEXT(3);
}
#undef WASM__CELL32
#undef WASM__CELL64
WASM__OP(gset_ref) {
    const uint64_t w = pc[1];
    wasm__run_set_global(rt, (wasm_global_t*)(uintptr_t)pc[2], &fp[WASM__W0]);
    fa = 0;
    sa = 0;
    WASM__CLEAR_VEC();
    WASM__NEXT(3);
}
WASM__C_OP(ref_func, wasm__run_ref_func, 2)

/* Integer operations whose operands X and Y come from the places the op's suffix names. */
#define WASM__INT_OP(name, T, S, X, Y, stmt) \
    WASM__OP(name) {                         \
        typedef T ut;                        \
        typedef S st;                        \
        enum { sh = sizeof(ut) * 8 - 1 };    \
        const uint64_t w = pc[1];            \
        ut x = (ut)(X), y = (ut)(Y), r;      \
        (void)sizeof(st);                    \
        (void)sh;                            \
        stmt;                                \
        WASM__U(WASM__W0) = a = (uint64_t)r; \
        WASM__NEXT(2);                       \
    }
#define WASM__INT_BIN(n, stmt, p, T, S)                                      \
    WASM__INT_OP(p##n##_ss, T, S, WASM__U(WASM__W1), WASM__U(WASM__W2), stmt) \
    WASM__INT_OP(p##n##_as, T, S, a, WASM__U(WASM__W2), stmt)                \
    WASM__INT_OP(p##n##_sa, T, S, WASM__U(WASM__W1), a, stmt)                \
    WASM__INT_OP(p##n##_si, T, S, WASM__U(WASM__W1), WASM__WI, stmt)         \
    WASM__INT_OP(p##n##_ai, T, S, a, WASM__WI, stmt)                         \
    WASM__INT_OP(p##n##_is, T, S, WASM__WI, WASM__U(WASM__W1), stmt)
#define WASM__INT_CMP(n, e, p, T, S) WASM__INT_BIN(n, r = (e), p, T, S)
WASM__OP_INT_CMPS(WASM__INT_CMP, i32_, uint32_t, int32_t)
WASM__OP_INT_CMPS(WASM__INT_CMP, i64_, uint64_t, int64_t)
WASM__OP_INT_BINS(WASM__INT_BIN, i32_, uint32_t, int32_t)
WASM__OP_INT_BINS(WASM__INT_BIN, i64_, uint64_t, int64_t)
#undef WASM__INT_CMP
#undef WASM__INT_BIN
#undef WASM__INT_OP

#define WASM__TYPE_i32 uint32_t
#define WASM__TYPE_i64 uint64_t
#define WASM__TYPE_i uint64_t
#define WASM__TYPE_f32 float
#define WASM__TYPE_f64 double
#define WASM__TYPE_b32 uint32_t
#define WASM__TYPE_b64 uint64_t
/* Read a slot, the accumulator, or the immediate into v; WASM__LEN_* is the length of an op with one. */
#define WASM__SLOT_i32(v, i) v = (uint32_t)WASM__U(i)
#define WASM__SLOT_i64(v, i) v = WASM__U(i)
#define WASM__SLOT_f32(v, i) v = wasm__slot_f32(&fp[i])
#define WASM__SLOT_f64(v, i) v = fp[i].f64
#define WASM__SLOT_b32(v, i) v = (uint32_t)WASM__U(i)
#define WASM__SLOT_b64(v, i) v = WASM__U(i)
#define WASM__ACC_i32(v, i) v = (uint32_t)a
#define WASM__ACC_i64(v, i) v = a
#define WASM__ACC_f32(v, i) v = sa
#define WASM__ACC_f64(v, i) v = fa
#define WASM__ACC_b32(v, i) memcpy(&(v), &sa, 4)
#define WASM__ACC_b64(v, i) memcpy(&(v), &fa, 8)
#define WASM__IMM_f32(v, i) do { uint32_t bits_ = WASM__WU; memcpy(&(v), &bits_, 4); } while (0)
#define WASM__IMM_f64(v, i) memcpy(&(v), &pc[2], 8)
#define WASM__IMM_b32(v, i) v = WASM__WU
#define WASM__IMM_b64(v, i) v = pc[2]
#define WASM__LEN_f32 2
#define WASM__LEN_f64 3
#define WASM__LEN_b32 2
#define WASM__LEN_b64 3

#define WASM__FLT_OP(name, c, dc, X, xi, Y, yi, len, stmt) \
    WASM__OP(name) {                                       \
        const uint64_t w = pc[1];                          \
        WASM__TYPE_##c x, y;                               \
        WASM__TYPE_##dc r;                                 \
        X##c(x, xi);                                       \
        Y##c(y, yi);                                       \
        stmt;                                              \
        WASM__SET_##dc(WASM__W0, r);                       \
        WASM__NEXT(len);                                   \
    }
#define WASM__FLT_OPS(n, c, dc, stmt)                                                                       \
    WASM__FLT_OP(n##_ss, c, dc, WASM__SLOT_, WASM__W1, WASM__SLOT_, WASM__W2, 2, stmt)                      \
    WASM__FLT_OP(n##_as, c, dc, WASM__ACC_, 0, WASM__SLOT_, WASM__W2, 2, stmt)                              \
    WASM__FLT_OP(n##_sa, c, dc, WASM__SLOT_, WASM__W1, WASM__ACC_, 0, 2, stmt)                              \
    WASM__FLT_OP(n##_si, c, dc, WASM__SLOT_, WASM__W1, WASM__IMM_, 0, WASM__LEN_##c, stmt)                  \
    WASM__FLT_OP(n##_ai, c, dc, WASM__ACC_, 0, WASM__IMM_, 0, WASM__LEN_##c, stmt)                          \
    WASM__FLT_OP(n##_is, c, dc, WASM__IMM_, 0, WASM__SLOT_, WASM__W1, WASM__LEN_##c, stmt)
#define WASM__FLT_BIN(n, c, stmt) WASM__FLT_OPS(n, c, c, stmt)
#define WASM__FLT_CMP(n, e, c) WASM__FLT_OPS(c##_##n, c, i, r = (e))
WASM__OP_FLT_CMPS(WASM__FLT_CMP, f32)
WASM__OP_FLT_CMPS(WASM__FLT_CMP, f64)
WASM__OP_F32_BINS(WASM__FLT_BIN)
WASM__OP_F64_BINS(WASM__FLT_BIN)
#undef WASM__FLT_CMP
#undef WASM__FLT_BIN
#undef WASM__FLT_OPS
#undef WASM__FLT_OP

#define WASM__UN_OP(name, X, xi, c, dc, stmt) \
    WASM__OP(name) {                          \
        const uint64_t w = pc[1];             \
        WASM__TYPE_##c x;                     \
        WASM__TYPE_##dc r;                    \
        X##c(x, xi);                          \
        stmt;                                 \
        WASM__SET_##dc(WASM__W0, r);          \
        WASM__NEXT(2);                        \
    }
#define WASM__UN(n, c, dc, stmt)                              \
    WASM__UN_OP(n##_s, WASM__SLOT_, WASM__W1, c, dc, stmt)    \
    WASM__UN_OP(n##_a, WASM__ACC_, 0, c, dc, stmt)
WASM__OP_UNS(WASM__UN)
#undef WASM__UN
#undef WASM__UN_OP

#define WASM__WIDE_SUM(name, lo_stmt, hi_stmt)                                                     \
    WASM__OP(name) {                                                                                  \
        const uint64_t w = pc[1];                                                                     \
        const uint64_t x_lo = WASM__U(WASM__W1), x_hi = WASM__U(WASM__W2), y_lo = WASM__U(WASM__W3);  \
        const uint64_t y_hi = WASM__U(pc[2]);                                                         \
        const uint64_t lo = lo_stmt;                                                                  \
        const uint64_t hi = hi_stmt;                                                                  \
        WASM__U(WASM__W0) = lo;                                                                       \
        WASM__U(WASM__W0 + 1u) = hi;                                                                  \
        WASM__NEXT(3);                                                                                \
    }
WASM__WIDE_SUM(add128, x_lo + y_lo, x_hi + y_hi + (lo < x_lo))
WASM__WIDE_SUM(sub128, x_lo - y_lo, x_hi - y_hi - (x_lo < y_lo))
#undef WASM__WIDE_SUM
#define WASM__WIDE_PRODUCT(name, is_signed)                                                       \
    WASM__OP(name) {                                                                                  \
        const uint64_t w = pc[1];                                                                     \
        uint64_t lo, hi;                                                                              \
        wasm__op_mul_wide(WASM__U(WASM__W1), WASM__U(WASM__W2), is_signed, &lo, &hi);                 \
        WASM__U(WASM__W0) = lo;                                                                       \
        WASM__U(WASM__W0 + 1u) = hi;                                                                  \
        WASM__NEXT(2);                                                                                \
    }
WASM__WIDE_PRODUCT(mul_wide_s, 1)
WASM__WIDE_PRODUCT(mul_wide_u, 0)
#undef WASM__WIDE_PRODUCT

#define WASM__MADD_OP(name, T, B, I, len, addend)                                             \
    WASM__OP(name) {                                                                          \
        const uint64_t w = pc[1];                                                             \
        WASM__U(WASM__W0) = a = (T)((T)(B) + (T)(I) * (T)WASM__W3 + (T)(addend));             \
        WASM__NEXT(len);                                                                      \
    }
#define WASM__MADD(n, T, len, addend)                                                         \
    WASM__MADD_OP(n##_ss, T, WASM__U(WASM__W1), WASM__U(WASM__W2), len, addend)               \
    WASM__MADD_OP(n##_as, T, a, WASM__U(WASM__W2), len, addend)                               \
    WASM__MADD_OP(n##_sa, T, WASM__U(WASM__W1), a, len, addend)
WASM__MADD(madd32, uint32_t, 2, 0)
WASM__MADD(madd64, uint64_t, 2, 0)
WASM__MADD(maddd32, uint32_t, 3, pc[2])
WASM__MADD(maddd64, uint64_t, 3, pc[2])
#undef WASM__MADD
#undef WASM__MADD_OP

/* W0 = W1 times the next word + WI. */
#define WASM__MUL_ADD(name, T, I)                                                 \
    WASM__OP(name) {                                                              \
        const uint64_t w = pc[1];                                                 \
        WASM__U(WASM__W0) = a = (T)((T)(I) * (T)pc[2] + (T)(uint64_t)WASM__WI);   \
        WASM__NEXT(3);                                                            \
    }
WASM__MUL_ADD(mul_add32_s, uint32_t, WASM__U(WASM__W1))
WASM__MUL_ADD(mul_add32_a, uint32_t, a)
WASM__MUL_ADD(mul_add64_s, uint64_t, WASM__U(WASM__W1))
WASM__MUL_ADD(mul_add64_a, uint64_t, a)
#undef WASM__MUL_ADD

/* W0 = W1 ^ W2 rotated left by W3, which is above 0 and below the width. */
#define WASM__XOR_ROTL(name, T, X)                                                                \
    WASM__OP(name) {                                                                              \
        const uint64_t w = pc[1];                                                                 \
        const T x = (T)WASM__U(WASM__W2);                                                         \
        const uint32_t by = WASM__W3;                                                             \
        WASM__U(WASM__W0) = a = (T)((T)(X) ^ ((x << by) | (x >> (sizeof(T) * 8u - by))));         \
        WASM__NEXT(2);                                                                            \
    }
WASM__XOR_ROTL(i32_xor_rotl_ss, uint32_t, WASM__U(WASM__W1))
WASM__XOR_ROTL(i32_xor_rotl_as, uint32_t, a)
WASM__XOR_ROTL(i64_xor_rotl_ss, uint64_t, WASM__U(WASM__W1))
WASM__XOR_ROTL(i64_xor_rotl_as, uint64_t, a)
#undef WASM__XOR_ROTL

/* W0 = W1, which WI is then added to. */
WASM__OP(step32) {
    const uint64_t w = pc[1];
    const uint64_t x = WASM__U(WASM__W1);
    WASM__U(WASM__W0) = x;
    WASM__U(WASM__W1) = a = (uint32_t)(x + (uint64_t)WASM__WI);
    WASM__NEXT(2);
}
WASM__OP(step64) {
    const uint64_t w = pc[1];
    const uint64_t x = WASM__U(WASM__W1);
    WASM__U(WASM__W0) = x;
    WASM__U(WASM__W1) = a = x + (uint64_t)WASM__WI;
    WASM__NEXT(2);
}
