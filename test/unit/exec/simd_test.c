#include "../support.h"

#ifdef WASM_TEST_MODULAR
#include "../../../src/simd/vector.h"
#endif

static void emit_simd_op(wasm_builder_t* b, uint32_t subop) {
    emit(b, 0xFD);
    emit_leb128_u32(b, subop);
}

static void emit_v128_const_bytes(wasm_builder_t* b, const uint8_t bytes[16]) {
    emit_simd_op(b, 0x0C);
    emit_bytes(b, bytes, 16);
}

TEST(test_simd_execution_and_feature_gate) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_error_t err;
    wasm_value_t result;
    static const uint8_t add_lhs[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 250, 251, 252, 253, 254, 255, 9, 10 };
    static const uint8_t add_rhs[16] = { 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    static const uint8_t memory_bytes[16] = { 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 255, 254, 253, 252, 251, 250 };

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 3);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 0x7B);
        emit(&sec, 0x7B);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7B);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 3);
        emit(&sec, 0x7B);
        emit(&sec, 0x7B);
        emit(&sec, 0x7F);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7B);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);

        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 3);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 2);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 1);
        emit_section(&mod, 5, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 3);
        emit_export_func(&sec, "addv", 0);
        emit_export_func(&sec, "pickv", 1);
        emit_export_func(&sec, "memlane", 2);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 3);

        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 1);
        emit_simd_op(&body, 0x6E);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 1);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 2);
        emit(&body, 0x1B);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit_v128_const_bytes(&body, memory_bytes);
        emit_simd_op(&body, 0x0B);
        emit_memarg(&body, 4, 0, 0, 0);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit_v128_const_bytes(&body, memory_bytes);
        emit_simd_op(&body, 0x58);
        emit_memarg(&body, 0, 0, 0, 0);
        emit(&body, 15);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x2D);
        emit_memarg(&body, 0, 0, 0, 0);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit_simd_op(&body, 0x00);
        emit_memarg(&body, 4, 0, 0, 0);
        emit_simd_op(&body, 0x16);
        emit(&body, 0);
        emit(&body, 0x6A);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (m == NULL) {
        wasm_destroy(&rt);
        return;
    }

    {
        uint8_t expected[16];
        wasm_value_t args[] = { wasm_v128(add_lhs), wasm_v128(add_rhs) };
        uint32_t lane;

        err = wasm_call(m, "addv", args, 2, &result, 1);
        WASM_CHECK_OK(t, err);
        for (lane = 0; lane < 16; lane++) expected[lane] = (uint8_t)(add_lhs[lane] + add_rhs[lane]);
        if (err == WASM_OK) wasm_test_expect_u8x16(t, &result, expected, "simd addv");
    }

    {
        wasm_value_t args[] = { wasm_v128(add_lhs), wasm_v128(add_rhs), wasm_i32(1) };
        err = wasm_call(m, "pickv", args, 3, &result, 1);
        WASM_CHECK_OK(t, err);
        if (err == WASM_OK) wasm_test_expect_u8x16(t, &result, add_lhs, "simd select true");

        args[2] = wasm_i32(0);
        err = wasm_call(m, "pickv", args, 3, &result, 1);
        WASM_CHECK_OK(t, err);
        if (err == WASM_OK) wasm_test_expect_u8x16(t, &result, add_rhs, "simd select false");
    }

    err = wasm_call(m, "memlane", NULL, 0, &result, 1);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) WASM_CHECK_I32(t, result.of.i32, (int32_t)memory_bytes[0] + (int32_t)memory_bytes[15]);

    wasm_module_free(m);
    wasm_destroy(&rt);

    wasm_init_features(&rt, WASM_FEATURES_ALL & ~WASM_FEATURE_SIMD);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected SIMD-disabled runtime to reject v128 module");
    CHECK_MSG(t, rt.last_error == WASM_ERR_MALFORMED, "%s", "expected malformed error for disabled SIMD feature");
    CHECK_MSG(t, strstr(rt.error_msg, "SIMD") != NULL, "%s", "expected SIMD feature error message");
    wasm_module_free(m);
    wasm_destroy(&rt);
}

/* What an instruction takes: v128s, for a shift then an i32 count; a test returns an i32. */
typedef enum { SHAPE_UNARY, SHAPE_BINARY, SHAPE_TERNARY, SHAPE_SHIFT, SHAPE_TEST } wasm_test_simd_shape_t;

typedef struct wasm_test_simd_range_t {
    uint16_t first;
    uint16_t last;
    wasm_test_simd_shape_t shape;
} wasm_test_simd_range_t;

static const wasm_test_simd_range_t wasm_test_simd_ranges[] = {
    { 0x0E, 0x0E, SHAPE_BINARY },    { 0x23, 0x4C, SHAPE_BINARY },    { 0x4D, 0x4D, SHAPE_UNARY },
    { 0x4E, 0x51, SHAPE_BINARY },    { 0x52, 0x52, SHAPE_TERNARY },   { 0x53, 0x53, SHAPE_TEST },
    { 0x5E, 0x62, SHAPE_UNARY },     { 0x63, 0x64, SHAPE_TEST },      { 0x65, 0x66, SHAPE_BINARY },
    { 0x67, 0x6A, SHAPE_UNARY },     { 0x6B, 0x6D, SHAPE_SHIFT },     { 0x6E, 0x73, SHAPE_BINARY },
    { 0x74, 0x75, SHAPE_UNARY },     { 0x76, 0x79, SHAPE_BINARY },    { 0x7A, 0x7A, SHAPE_UNARY },
    { 0x7B, 0x7B, SHAPE_BINARY },    { 0x7C, 0x81, SHAPE_UNARY },     { 0x82, 0x82, SHAPE_BINARY },
    { 0x83, 0x84, SHAPE_TEST },      { 0x85, 0x86, SHAPE_BINARY },    { 0x87, 0x8A, SHAPE_UNARY },
    { 0x8B, 0x8D, SHAPE_SHIFT },     { 0x8E, 0x93, SHAPE_BINARY },    { 0x94, 0x94, SHAPE_UNARY },
    { 0x95, 0x99, SHAPE_BINARY },    { 0x9B, 0x9F, SHAPE_BINARY },    { 0xA0, 0xA1, SHAPE_UNARY },
    { 0xA3, 0xA4, SHAPE_TEST },      { 0xA7, 0xAA, SHAPE_UNARY },     { 0xAB, 0xAD, SHAPE_SHIFT },
    { 0xAE, 0xAE, SHAPE_BINARY },    { 0xB1, 0xB1, SHAPE_BINARY },    { 0xB5, 0xBA, SHAPE_BINARY },
    { 0xBC, 0xBF, SHAPE_BINARY },    { 0xC0, 0xC1, SHAPE_UNARY },     { 0xC3, 0xC4, SHAPE_TEST },
    { 0xC7, 0xCA, SHAPE_UNARY },     { 0xCB, 0xCD, SHAPE_SHIFT },     { 0xCE, 0xCE, SHAPE_BINARY },
    { 0xD1, 0xD1, SHAPE_BINARY },    { 0xD5, 0xDF, SHAPE_BINARY },    { 0xE0, 0xE1, SHAPE_UNARY },
    { 0xE3, 0xE3, SHAPE_UNARY },     { 0xE4, 0xEB, SHAPE_BINARY },    { 0xEC, 0xED, SHAPE_UNARY },
    { 0xEF, 0xEF, SHAPE_UNARY },     { 0xF0, 0xF7, SHAPE_BINARY },    { 0xF8, 0xFF, SHAPE_UNARY },
    { 0x100, 0x100, SHAPE_BINARY },  { 0x101, 0x104, SHAPE_UNARY },   { 0x105, 0x10C, SHAPE_TERNARY },
    { 0x10D, 0x112, SHAPE_BINARY },  { 0x113, 0x113, SHAPE_TERNARY },
};

/* Operands with the extremes, NaNs, infinities, and signs of every lane type; the first three have no NaN. */
static const uint8_t wasm_test_simd_operands[][16] = {
    { 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x20, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF8, 0x3F },
    { 0x01, 0x02, 0x03, 0x40, 0x10, 0x0F, 0x0E, 0x41, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0xC0 },
    { 0xFF, 0xFF, 0x7F, 0x4B, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xE0, 0x41 },
    { 0x00, 0x00, 0xC0, 0x7F, 0x00, 0x00, 0x80, 0xFF, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF4, 0x7F },
    { 0x23, 0x01, 0xA0, 0x7F, 0x00, 0x00, 0x80, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF0, 0xFF },
    { 0x80, 0x7F, 0x00, 0xFF, 0x01, 0x81, 0x7E, 0x10, 0x00, 0x80, 0xFF, 0x7F, 0x01, 0x80, 0xFE, 0x7F },
    { 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x80, 0xFF, 0xFF, 0xFF, 0x7F, 0x00, 0x00, 0x00, 0x00 },
    { 0x0F, 0x1F, 0x03, 0x00, 0xF0, 0x0B, 0x10, 0x07, 0xFF, 0x02, 0x80, 0x0D, 0x05, 0x09, 0x11, 0x0E },
};

static wasm_runtime_t* wasm_test_simd_runtime(void) {
    wasm_runtime_t* rt;
    wasm_config_t cfg;

    wasm_config_default(&cfg);
    cfg.max_function_locals = 0;
    cfg.max_stack_values = 1u << 20;
    rt = wasm_runtime_new(&wasm_test_allocator, &cfg);
    if (!rt) abort();
    return rt;
}

/* Loads a module that exports as "f" a function with body, whose locals are filler i64s and copies of the num_params
 * parameters, which body finds from index num_params + filler on. */
static wasm_module_t* wasm_test_simd_load(test_ctx* t, wasm_runtime_t* rt, const wasm_valtype_t* params,
                                          uint32_t num_params, const wasm_valtype_t* results, uint32_t num_results,
                                          uint32_t filler, const wasm_builder_t* body) {
    wasm_builder_t mod = { 0 };
    wasm_builder_t sec = { 0 };
    wasm_builder_t code = { 0 };
    wasm_module_t* m;
    uint32_t i;

    emit_header(&mod);
    emit_leb128_u32(&sec, 1);
    emit(&sec, 0x60);
    emit_leb128_u32(&sec, num_params);
    for (i = 0; i < num_params; i++) emit(&sec, (uint8_t)params[i]);
    emit_leb128_u32(&sec, num_results);
    for (i = 0; i < num_results; i++) emit(&sec, (uint8_t)results[i]);
    emit_section(&mod, 1, sec.buf, sec.len);
    sec.len = 0;
    emit_leb128_u32(&sec, 1);
    emit_leb128_u32(&sec, 0);
    emit_section(&mod, 3, sec.buf, sec.len);
    sec.len = 0;
    emit_leb128_u32(&sec, 1);
    emit_export_func(&sec, "f", 0);
    emit_section(&mod, 7, sec.buf, sec.len);
    emit_leb128_u32(&code, 1u + num_params);
    emit_leb128_u32(&code, filler);
    emit(&code, 0x7E);
    for (i = 0; i < num_params; i++) {
        emit_leb128_u32(&code, 1);
        emit(&code, (uint8_t)params[i]);
    }
    for (i = 0; i < num_params; i++) {
        emit(&code, 0x20);
        emit_leb128_u32(&code, i);
        emit(&code, 0x21);
        emit_leb128_u32(&code, num_params + filler + i);
    }
    emit_bytes(&code, body->buf, body->len);
    emit(&code, 0x0B);
    sec.len = 0;
    emit_leb128_u32(&sec, 1);
    emit_leb128_u32(&sec, code.len);
    emit_bytes(&sec, code.buf, code.len);
    emit_section(&mod, 10, sec.buf, sec.len);
    m = wasm_load(rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
    return m;
}

/* Where an operand of the instruction under test comes from. */
enum { FROM_LOCAL, FROM_STACK, FROM_CONST };

static void wasm_test_simd_push(wasm_builder_t* b, int from, uint32_t local, const uint8_t* value) {
    if (from == FROM_CONST) {
        emit_v128_const_bytes(b, value);
        return;
    }
    emit(b, 0x20);
    emit_leb128_u32(b, local);
    if (from == FROM_STACK) {
        emit_simd_op(b, 0x4D);
        emit_simd_op(b, 0x4D);
    }
}

static wasm__v128_t wasm_test_simd_expected(wasm_test_simd_shape_t shape, uint32_t subop,
                                            const uint8_t* const* operands, uint32_t count) {
    wasm__v128_t v[3];
    uint32_t i;

    for (i = 0; i < 3; i++) memcpy(v[i].bytes, operands[i], 16);
    if (shape == SHAPE_UNARY) return wasm__simd_unary(subop, &v[0]);
    if (shape == SHAPE_BINARY) return wasm__simd_binary(subop, &v[0], &v[1]);
    if (shape == SHAPE_TERNARY) return wasm__simd_ternary(subop, &v[0], &v[1], &v[2]);
    if (shape == SHAPE_SHIFT) return wasm__simd_shift(subop, &v[0], count);
    i = wasm__simd_test(subop, &v[0]);
    v[0] = wasm__v128_zero();
    wasm__v128_set_u32(&v[0], 0, i);
    return v[0];
}

/* Checks that subop gives the same result wherever its operands are, and with a pending operand below them. */
static void wasm_test_simd_check(test_ctx* t, wasm_runtime_t* rt, wasm_test_simd_shape_t shape, uint32_t subop,
                                 const uint8_t* const* operands, uint32_t count, uint32_t filler) {
    /* From where the first operand and the last come, the count of a shift counting as one; the others are locals. */
    static const uint8_t places[][2] = {
        { FROM_LOCAL, FROM_LOCAL }, { FROM_STACK, FROM_STACK }, { FROM_LOCAL, FROM_STACK }, { FROM_STACK, FROM_LOCAL },
        { FROM_LOCAL, FROM_CONST }, { FROM_CONST, FROM_LOCAL }, { FROM_CONST, FROM_CONST }, { FROM_STACK, FROM_CONST }
    };
    static const wasm_valtype_t params[] = { WASM_TYPE_V128, WASM_TYPE_V128, WASM_TYPE_V128, WASM_TYPE_I32 };
    wasm_valtype_t result = shape == SHAPE_TEST ? WASM_TYPE_I32 : WASM_TYPE_V128;
    wasm_valtype_t types[COUNTOF(places) + 2];
    wasm_value_t results[COUNTOF(places) + 2];
    wasm_value_t args[4];
    wasm__v128_t expected = wasm_test_simd_expected(shape, subop, operands, count);
    uint32_t inputs = shape == SHAPE_BINARY ? 2u : shape == SHAPE_TERNARY ? 3u : 1u;
    uint32_t local = 4u + filler;
    wasm_builder_t body = { 0 };
    wasm_module_t* m;
    size_t i;
    uint32_t k;

    emit(&body, 0x20);
    emit_leb128_u32(&body, local + 3u);
    emit(&body, 0x41);
    emit_leb128_i32(&body, 3);
    emit(&body, 0x6A);
    types[0] = WASM_TYPE_I32;
    for (i = 0; i <= COUNTOF(places); i++) {
        const uint8_t* place = places[i % COUNTOF(places)];

        for (k = 0; k < inputs; k++) {
            int from = k == 0 ? place[0] : k + 1u == inputs ? place[1] : FROM_LOCAL;

            wasm_test_simd_push(&body, from, local + k, operands[k]);
        }
        if (shape == SHAPE_SHIFT && place[1] == FROM_CONST) {
            emit(&body, 0x41);
            emit_leb128_i32(&body, (int32_t)count);
        } else if (shape == SHAPE_SHIFT) {
            emit(&body, 0x20);
            emit_leb128_u32(&body, local + 3u);
        }
        emit_simd_op(&body, subop);
        if (i == COUNTOF(places) && shape != SHAPE_TEST) { /* over the first operand */
            emit(&body, 0x21);
            emit_leb128_u32(&body, local);
            emit(&body, 0x20);
            emit_leb128_u32(&body, local);
        }
        types[i + 1u] = result;
    }
    m = wasm_test_simd_load(t, rt, params, 4, types, COUNTOF(types), filler, &body);
    if (!m) return;
    for (i = 0; i < 3; i++) args[i] = wasm_v128(operands[i]);
    args[3] = wasm_i32((int32_t)count);
    memset(results, 0, sizeof(results));
    WASM_CHECK_OK(t, wasm_call(m, "f", args, 4, results, COUNTOF(results)));
    WASM_CHECK_I32(t, results[0].of.i32, (int32_t)(count + 3u));
    for (i = 1; i < COUNTOF(results); i++) {
        int same = shape == SHAPE_TEST ? (uint32_t)results[i].of.i32 == wasm__v128_get_u32(&expected, 0)
                                       : memcmp(results[i].of.v128, expected.bytes, 16) == 0;

        CHECK_MSG(t, same, "instruction 0xFD 0x%02X with operands in places %u", (unsigned)subop, (unsigned)(i - 1u));
    }
    wasm_module_free(m);
}

TEST(test_simd_operands_come_from_every_place) {
    static const uint32_t counts[] = { 3, 0, 65, 31, 0xFFFFFFFFu, 8, 16, 7 };
    wasm_runtime_t* rt = wasm_test_simd_runtime();
    size_t i;
    uint32_t k;

    for (i = 0; i < COUNTOF(wasm_test_simd_ranges); i++) {
        const wasm_test_simd_range_t* range = &wasm_test_simd_ranges[i];
        uint32_t subop;

        for (subop = range->first; subop <= range->last; subop++) {
            /* The NaNs of the relaxed multiply-adds are up to the compiler. */
            uint32_t limit = subop >= 0x105 && subop <= 0x108 ? 3u : (uint32_t)COUNTOF(wasm_test_simd_operands);

            for (k = 0; k < limit; k++) {
                const uint8_t* operands[3];

                operands[0] = wasm_test_simd_operands[k];
                operands[1] = wasm_test_simd_operands[(k + 1u) % limit];
                operands[2] = wasm_test_simd_operands[(k + 2u) % limit];
                wasm_test_simd_check(t, rt, range->shape, subop, operands, counts[k], 1);
                if (k == 1) wasm_test_simd_check(t, rt, range->shape, subop, operands, counts[k], 70000);
            }
        }
    }
    wasm_runtime_free(rt);
}

/* Checks splat, and extraction and replacement of every lane, for lanes of size bytes of the scalar type. */
static void wasm_test_simd_check_lanes(test_ctx* t, wasm_runtime_t* rt, wasm_valtype_t type, uint32_t size,
                                       uint32_t splat, uint32_t extract, uint32_t replace, int is_signed,
                                       uint32_t filler) {
    static const wasm_valtype_t results[] = { WASM_TYPE_V128, WASM_TYPE_V128, WASM_TYPE_V128, WASM_TYPE_V128 };
    int is_float = type == WASM_TYPE_F32 || type == WASM_TYPE_F64;
    uint32_t lane;

    for (lane = 0; lane < 16u / size; lane++) {
        wasm_valtype_t params[3];
        wasm_value_t args[3];
        wasm_value_t out[4];
        uint8_t expected[4][16];
        wasm_builder_t body = { 0 };
        uint32_t local = 3u + filler;
        wasm_module_t* m;
        uint32_t i;

        params[0] = WASM_TYPE_V128;
        params[1] = type;
        params[2] = WASM_TYPE_V128;
        emit(&body, 0x20);
        emit_leb128_u32(&body, local + 1u);
        emit_simd_op(&body, splat);
        emit(&body, 0x20); /* replace lane of the first with the scalar */
        emit_leb128_u32(&body, local);
        emit(&body, 0x20);
        emit_leb128_u32(&body, local + 1u);
        emit_simd_op(&body, replace);
        emit(&body, (uint8_t)lane);
        emit(&body, 0x20); /* splat that lane of the third, through a computation of its type */
        emit_leb128_u32(&body, local + 2u);
        emit_simd_op(&body, extract);
        emit(&body, (uint8_t)lane);
        if (is_float) {
            emit(&body, type == WASM_TYPE_F32 ? 0x8C : 0x9A);
            emit(&body, type == WASM_TYPE_F32 ? 0x8C : 0x9A);
        }
        emit_simd_op(&body, splat);
        emit(&body, 0x20); /* the lane as the instruction extends it, in the first lane of zero */
        emit_leb128_u32(&body, local + 2u);
        emit_simd_op(&body, 0x4D);
        emit_simd_op(&body, extract);
        emit(&body, (uint8_t)lane);
        emit(&body, 0x21);
        emit_leb128_u32(&body, local + 1u);
        emit_v128_const_bytes(&body, (const uint8_t[16]){ 0 });
        emit(&body, 0x20);
        emit_leb128_u32(&body, local + 1u);
        emit_simd_op(&body, type == WASM_TYPE_I32 ? 0x1C : type == WASM_TYPE_I64 ? 0x1E : replace);
        emit(&body, 0);
        m = wasm_test_simd_load(t, rt, params, 3, results, 4, filler, &body);
        if (!m) return;
        args[0] = wasm_v128(wasm_test_simd_operands[5]);
        memset(&args[1], 0, sizeof(args[1]));
        args[1].type = type;
        memcpy(args[1].of.v128, wasm_test_simd_operands[7], type == WASM_TYPE_I32 || type == WASM_TYPE_F32 ? 4u : 8u);
        args[2] = wasm_v128(wasm_test_simd_operands[1]);
        for (i = 0; i < 16; i++) {
            expected[0][i] = args[1].of.v128[i % size];
            expected[1][i] = i / size == lane ? args[1].of.v128[i % size] : args[0].of.v128[i];
            expected[2][i] = args[2].of.v128[lane * size + i % size];
            expected[3][i] = i < size ? (uint8_t)~args[2].of.v128[lane * size + i] : 0u;
        }
        if (is_signed && (expected[3][size - 1u] & 0x80u)) memset(expected[3] + size, 0xFF, 4u - size);
        WASM_CHECK_OK(t, wasm_call(m, "f", args, 3, out, 4));
        for (i = 0; i < 4; i++) {
            CHECK_MSG(t, memcmp(out[i].of.v128, expected[i], 16) == 0, "lane %u of instruction 0xFD 0x%02X, result %u",
                      (unsigned)lane, (unsigned)extract, (unsigned)i);
        }
        wasm_module_free(m);
    }
}

TEST(test_simd_lanes_move_to_and_from_scalars) {
    wasm_runtime_t* rt = wasm_test_simd_runtime();
    uint32_t wide;

    for (wide = 0; wide < 2; wide++) {
        uint32_t filler = wide ? 70000u : 1u;

        wasm_test_simd_check_lanes(t, rt, WASM_TYPE_I32, 1, 0x0F, 0x15, 0x17, 1, filler);
        wasm_test_simd_check_lanes(t, rt, WASM_TYPE_I32, 1, 0x0F, 0x16, 0x17, 0, filler);
        wasm_test_simd_check_lanes(t, rt, WASM_TYPE_I32, 2, 0x10, 0x18, 0x1A, 1, filler);
        wasm_test_simd_check_lanes(t, rt, WASM_TYPE_I32, 2, 0x10, 0x19, 0x1A, 0, filler);
        wasm_test_simd_check_lanes(t, rt, WASM_TYPE_I32, 4, 0x11, 0x1B, 0x1C, 0, filler);
        wasm_test_simd_check_lanes(t, rt, WASM_TYPE_I64, 8, 0x12, 0x1D, 0x1E, 0, filler);
        wasm_test_simd_check_lanes(t, rt, WASM_TYPE_F32, 4, 0x13, 0x1F, 0x20, 0, filler);
        wasm_test_simd_check_lanes(t, rt, WASM_TYPE_F64, 8, 0x14, 0x21, 0x22, 0, filler);
    }
    wasm_runtime_free(rt);
}

TEST(test_simd_shuffles_pick_the_bytes_they_name) {
    static const uint8_t lanes[][16] = {
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 },
        { 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31 },
        { 12, 13, 14, 15, 0, 1, 2, 3, 28, 29, 30, 31, 16, 17, 18, 19 },
        { 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23 },
        { 8, 9, 24, 25, 10, 11, 26, 27, 12, 13, 28, 29, 14, 15, 30, 31 },
        { 31, 0, 30, 1, 5, 5, 5, 5, 17, 9, 2, 26, 11, 3, 20, 8 },
        { 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18 },
    };
    static const wasm_valtype_t types[] = { WASM_TYPE_V128, WASM_TYPE_V128, WASM_TYPE_V128, WASM_TYPE_V128 };
    wasm_runtime_t* rt = wasm_test_simd_runtime();
    size_t i;
    uint32_t wide;

    for (i = 0; i < COUNTOF(lanes); i++) {
        for (wide = 0; wide < 2; wide++) {
            uint32_t filler = wide ? 70000u : 1u;
            wasm_builder_t body = { 0 };
            wasm_value_t args[2];
            wasm_value_t out[4];
            wasm_module_t* m;
            uint32_t k;
            uint32_t j;

            for (k = 0; k < 4; k++) { /* the first from the stack if k is odd, the second if it is 2 or 3 */
                wasm_test_simd_push(&body, k & 1u ? FROM_STACK : FROM_LOCAL, 2u + filler, NULL);
                wasm_test_simd_push(&body, k & 2u ? FROM_STACK : FROM_LOCAL, 3u + filler, NULL);
                emit_simd_op(&body, 0x0D);
                emit_bytes(&body, lanes[i], 16);
            }
            m = wasm_test_simd_load(t, rt, types, 2, types, 4, filler, &body);
            if (!m) continue;
            args[0] = wasm_v128(wasm_test_simd_operands[5]);
            args[1] = wasm_v128(wasm_test_simd_operands[7]);
            WASM_CHECK_OK(t, wasm_call(m, "f", args, 2, out, 4));
            for (k = 0; k < 4; k++) {
                for (j = 0; j < 16; j++)
                    CHECK(t, out[k].of.v128[j] == args[lanes[i][j] / 16u].of.v128[lanes[i][j] % 16u]);
            }
            wasm_module_free(m);
        }
    }
    wasm_runtime_free(rt);
}

static const test_case exec_simd_cases[] = {
    { "SIMD: execution path, memory ops, select, and feature gate", test_simd_execution_and_feature_gate },
    { "SIMD: results do not depend on where the operands are", test_simd_operands_come_from_every_place },
    { "SIMD: splats and lane extraction and replacement", test_simd_lanes_move_to_and_from_scalars },
    { "SIMD: shuffles pick the bytes they name", test_simd_shuffles_pick_the_bytes_they_name },
};
const test_suite exec_simd_suite = { "exec.simd", exec_simd_cases, COUNTOF(exec_simd_cases) };
