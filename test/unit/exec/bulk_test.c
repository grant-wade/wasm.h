#include "../support.h"

TEST(test_bulk_memory_ops) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t result;
    wasm_error_t err;
    uint8_t* memory;

    emit_header(&mod);

    /* Type: () -> (i32) */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    /* Functions: run, reuse */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    /* Memory: 1 page min */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 1);
        emit_section(&mod, 5, sec.buf, sec.len);
    }

    /* Exports */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&sec, 3);
        emit(&sec, 'r');
        emit(&sec, 'u');
        emit(&sec, 'n');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);

        emit_leb128_u32(&sec, 5);
        emit(&sec, 'r');
        emit(&sec, 'e');
        emit(&sec, 'u');
        emit(&sec, 's');
        emit(&sec, 'e');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 1);

        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_section(&mod, 12, sec.buf, sec.len);
    }

    /* Code */
    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t run_body = { 0 };
        wasm_builder_t reuse_body = { 0 };

        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&run_body, 0);

        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 0);
        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 0);
        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 5);
        emit(&run_body, 0xFC);
        emit_leb128_u32(&run_body, 0x08);
        emit_leb128_u32(&run_body, 0);
        emit_leb128_u32(&run_body, 0);

        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 1);
        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 0);
        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 5);
        emit(&run_body, 0xFC);
        emit_leb128_u32(&run_body, 0x0A);
        emit_leb128_u32(&run_body, 0);
        emit_leb128_u32(&run_body, 0);

        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 5);
        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, '!');
        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 1);
        emit(&run_body, 0xFC);
        emit_leb128_u32(&run_body, 0x0B);
        emit_leb128_u32(&run_body, 0);

        emit(&run_body, 0xFC);
        emit_leb128_u32(&run_body, 0x09);
        emit_leb128_u32(&run_body, 0);

        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 1);
        emit(&run_body, 0x2D);
        emit_leb128_u32(&run_body, 0);
        emit_leb128_u32(&run_body, 0);

        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 4);
        emit(&run_body, 0x2D);
        emit_leb128_u32(&run_body, 0);
        emit_leb128_u32(&run_body, 0);
        emit(&run_body, 0x6A);

        emit(&run_body, 0x41);
        emit_leb128_i32(&run_body, 5);
        emit(&run_body, 0x2D);
        emit_leb128_u32(&run_body, 0);
        emit_leb128_u32(&run_body, 0);
        emit(&run_body, 0x6A);
        emit(&run_body, 0x0B);

        emit_leb128_u32(&sec, run_body.len);
        emit_bytes(&sec, run_body.buf, run_body.len);

        emit_leb128_u32(&reuse_body, 0);
        emit(&reuse_body, 0x41);
        emit_leb128_i32(&reuse_body, 0);
        emit(&reuse_body, 0x41);
        emit_leb128_i32(&reuse_body, 0);
        emit(&reuse_body, 0x41);
        emit_leb128_i32(&reuse_body, 1);
        emit(&reuse_body, 0xFC);
        emit_leb128_u32(&reuse_body, 0x08);
        emit_leb128_u32(&reuse_body, 0);
        emit_leb128_u32(&reuse_body, 0);
        emit(&reuse_body, 0x41);
        emit_leb128_i32(&reuse_body, 0);
        emit(&reuse_body, 0x0B);

        emit_leb128_u32(&sec, reuse_body.len);
        emit_bytes(&sec, reuse_body.buf, reuse_body.len);

        emit_section(&mod, 10, sec.buf, sec.len);
    }

    /* Data: one passive segment containing "ABCDE" */
    {
        static const uint8_t data_bytes[] = { 'A', 'B', 'C', 'D', 'E' };
        wasm_builder_t sec = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, (uint32_t)sizeof(data_bytes));
        emit_bytes(&sec, data_bytes, (uint32_t)sizeof(data_bytes));
        emit_section(&mod, 11, sec.buf, sec.len);
    }

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (m == NULL) {
        wasm_destroy(&rt);
        return;
    }

    err = wasm_call(m, "run", NULL, 0, &result, 1);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        WASM_CHECK_I32(t, result.of.i32, 166);

        memory = wasm_memory_data(m, 0);
        CHECK_MSG(t, memory != NULL, "%s", "expected linear memory allocation");
        if (memory) {
            WASM_CHECK_I32(t, memory[0], 'A');
            WASM_CHECK_I32(t, memory[1], 'A');
            WASM_CHECK_I32(t, memory[4], 'D');
            WASM_CHECK_I32(t, memory[5], '!');
        }
    }

    err = wasm_call(m, "reuse", NULL, 0, &result, 1);
    CHECK_MSG(t, err == WASM_ERR_OUT_OF_BOUNDS,
              "%s", "expected dropped passive segment to behave like an empty segment on memory.init");

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_bulk_memory_table_ops) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t result;
    wasm_error_t err;

    emit_header(&mod);

    /* Type: () -> (i32) */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    /* Functions: eleven, twenty_nine, run, reuse */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 4);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    /* Table: 4 funcref slots */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x70);
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 4);
        emit_section(&mod, 4, sec.buf, sec.len);
    }

    /* Exports */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&sec, 3);
        emit(&sec, 'r');
        emit(&sec, 'u');
        emit(&sec, 'n');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&sec, 5);
        emit(&sec, 'r');
        emit(&sec, 'e');
        emit(&sec, 'u');
        emit(&sec, 's');
        emit(&sec, 'e');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 3);

        emit_section(&mod, 7, sec.buf, sec.len);
    }

    /* Element segments:
     *   0: active, implicit table 0, offset 0 => [func 0]
     *   1: active, explicit table 0, offset 3 => [func 1]
     *   2: passive => [func 1, func 0]
     *   3: declarative => [func 0]
     */
    {
        wasm_builder_t sec = { 0 };

        emit_leb128_u32(&sec, 4);

        emit_leb128_u32(&sec, 0);
        emit(&sec, 0x41);
        emit_leb128_i32(&sec, 0);
        emit(&sec, 0x0B);
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);

        emit_leb128_u32(&sec, 2);
        emit_leb128_u32(&sec, 0);
        emit(&sec, 0x41);
        emit_leb128_i32(&sec, 3);
        emit(&sec, 0x0B);
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 1);

        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 2);
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);

        emit_leb128_u32(&sec, 3);
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);

        emit_section(&mod, 9, sec.buf, sec.len);
    }

    /* Code */
    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 4);

        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 11);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 29);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x11);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x00);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 3);
        emit(&body, 0x11);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x00);
        emit(&body, 0x6A);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x0C);
        emit_leb128_u32(&body, 2);
        emit_leb128_u32(&body, 0);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x0E);
        emit_leb128_u32(&body, 0);
        emit_leb128_u32(&body, 0);

        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x0D);
        emit_leb128_u32(&body, 2);

        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x0D);
        emit_leb128_u32(&body, 3);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0x11);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x00);
        emit(&body, 0x6A);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 3);
        emit(&body, 0x11);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x00);
        emit(&body, 0x6A);

        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x0C);
        emit_leb128_u32(&body, 2);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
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

    err = wasm_call(m, "run", NULL, 0, &result, 1);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        WASM_CHECK_I32(t, result.of.i32, 80);
    }

    err = wasm_call(m, "reuse", NULL, 0, &result, 1);
    CHECK_MSG(t, err == WASM_ERR_OUT_OF_BOUNDS,
              "%s", "expected dropped passive element segment to behave like an empty segment on table.init");

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_bulk_memory_oob_traps) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t result;
    wasm_error_t err;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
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
        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&sec, 8);
        emit(&sec, 'b');
        emit(&sec, 'a');
        emit(&sec, 'd');
        emit(&sec, '_');
        emit(&sec, 'i');
        emit(&sec, 'n');
        emit(&sec, 'i');
        emit(&sec, 't');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);

        emit_leb128_u32(&sec, 8);
        emit(&sec, 'b');
        emit(&sec, 'a');
        emit(&sec, 'd');
        emit(&sec, '_');
        emit(&sec, 'c');
        emit(&sec, 'o');
        emit(&sec, 'p');
        emit(&sec, 'y');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 1);

        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_section(&mod, 12, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 65535);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x08);
        emit_leb128_u32(&body, 0);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 65535);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x0A);
        emit_leb128_u32(&body, 0);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        emit_section(&mod, 10, sec.buf, sec.len);
    }

    {
        static const uint8_t data_bytes[] = { 'X', 'Y' };
        wasm_builder_t sec = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, (uint32_t)sizeof(data_bytes));
        emit_bytes(&sec, data_bytes, (uint32_t)sizeof(data_bytes));
        emit_section(&mod, 11, sec.buf, sec.len);
    }

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (m == NULL) {
        wasm_destroy(&rt);
        return;
    }

    err = wasm_call(m, "bad_init", NULL, 0, &result, 1);
    CHECK_MSG(t, err == WASM_ERR_OUT_OF_BOUNDS, "%s", "expected memory.init out-of-bounds trap");

    err = wasm_call(m, "bad_copy", NULL, 0, &result, 1);
    CHECK_MSG(t, err == WASM_ERR_OUT_OF_BOUNDS, "%s", "expected memory.copy out-of-bounds trap");

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_bulk_memory_table_oob_traps) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t result;
    wasm_error_t err;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 4);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x70);
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 2);
        emit_section(&mod, 4, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&sec, 8);
        emit(&sec, 'b');
        emit(&sec, 'a');
        emit(&sec, 'd');
        emit(&sec, '_');
        emit(&sec, 'i');
        emit(&sec, 'n');
        emit(&sec, 'i');
        emit(&sec, 't');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&sec, 8);
        emit(&sec, 'b');
        emit(&sec, 'a');
        emit(&sec, 'd');
        emit(&sec, '_');
        emit(&sec, 'c');
        emit(&sec, 'o');
        emit(&sec, 'p');
        emit(&sec, 'y');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 3);

        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 2);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 1);

        emit_section(&mod, 9, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 4);

        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 5);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 9);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x0C);
        emit_leb128_u32(&body, 0);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x0E);
        emit_leb128_u32(&body, 0);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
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

    err = wasm_call(m, "bad_init", NULL, 0, &result, 1);
    CHECK_MSG(t, err == WASM_ERR_OUT_OF_BOUNDS, "%s", "expected table.init out-of-bounds trap");

    err = wasm_call(m, "bad_copy", NULL, 0, &result, 1);
    CHECK_MSG(t, err == WASM_ERR_OUT_OF_BOUNDS, "%s", "expected table.copy out-of-bounds trap");

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_reference_types_table_ops) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t result;
    wasm_error_t err;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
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
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);

        emit(&sec, 0x70);
        emit(&sec, 0x01);
        emit_leb128_u32(&sec, 2);
        emit_leb128_u32(&sec, 5);

        emit(&sec, 0x6F);
        emit(&sec, 0x01);
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 4);

        emit_section(&mod, 4, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 3);
        emit(&sec, 'r');
        emit(&sec, 'u');
        emit(&sec, 'n');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 2);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&sec, 4);
        emit(&sec, 0x41);
        emit_leb128_i32(&sec, 0);
        emit(&sec, 0x0B);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 0xD2);
        emit_leb128_u32(&sec, 0);
        emit(&sec, 0x0B);
        emit(&sec, 0xD2);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x0B);

        emit_leb128_u32(&sec, 6);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x41);
        emit_leb128_i32(&sec, 0);
        emit(&sec, 0x0B);
        emit(&sec, 0x6F);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0xD0);
        emit(&sec, 0x6F);
        emit(&sec, 0x0B);

        emit_section(&mod, 9, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 3);

        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 11);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 29);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 1);
        emit_leb128_u32(&body, 1);
        emit(&body, 0x7F);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);

        emit(&body, 0xD0);
        emit(&body, 0x70);
        emit(&body, 0xD1);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x6A);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0xD2);
        emit_leb128_u32(&body, 1);
        emit(&body, 0x26);
        emit_leb128_u32(&body, 0);

        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x10);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x6A);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);

        emit(&body, 0xD2);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x0F);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x6A);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);

        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x10);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x6A);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 3);
        emit(&body, 0x11);
        emit_leb128_u32(&body, 0);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x6A);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0xD2);
        emit_leb128_u32(&body, 1);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x11);
        emit_leb128_u32(&body, 0);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x11);
        emit_leb128_u32(&body, 0);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x6A);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x11);
        emit_leb128_u32(&body, 0);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x6A);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);

        emit(&body, 0xD0);
        emit(&body, 0x6F);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x0F);
        emit_leb128_u32(&body, 1);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x6A);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);

        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x10);
        emit_leb128_u32(&body, 1);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x6A);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0xD0);
        emit(&body, 0x6F);
        emit(&body, 0x26);
        emit_leb128_u32(&body, 1);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0x25);
        emit_leb128_u32(&body, 1);
        emit(&body, 0xD1);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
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

    err = wasm_call(m, "run", NULL, 0, &result, 1);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        WASM_CHECK_I32(t, result.of.i32, 83);
    }

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_bulk_fuel_and_array_new_rooting) {
    /* fill(n) runs memory.fill over n bytes; churn(n) builds n arrays of 64 copies of a new
     * struct holding the loop counter and sums each array's last element's field. A struct kept
     * alive across the loop makes every collection copy the heap and free the old one. */
    static const uint8_t module_bytes[] = {
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x12, 0x04, 0x5f, 0x01, 0x7f, 0x00, 0x5e, 0x63, 0x00,
        0x00, 0x60, 0x01, 0x7f, 0x00, 0x60, 0x01, 0x7f, 0x01, 0x7f, 0x03, 0x03, 0x02, 0x02, 0x03, 0x05, 0x03, 0x01,
        0x00, 0x01, 0x07, 0x10, 0x02, 0x04, 0x66, 0x69, 0x6c, 0x6c, 0x00, 0x00, 0x05, 0x63, 0x68, 0x75, 0x72, 0x6e,
        0x00, 0x01, 0x0a, 0x4a, 0x02, 0x0b, 0x00, 0x41, 0x00, 0x41, 0x00, 0x20, 0x00, 0xfc, 0x0b, 0x00, 0x0b, 0x3c,
        0x02, 0x01, 0x7f, 0x01, 0x63, 0x00, 0x41, 0x00, 0xfb, 0x00, 0x00, 0x21, 0x02, 0x03, 0x40, 0x20, 0x01, 0x20,
        0x00, 0xfb, 0x00, 0x00, 0x41, 0xc0, 0x00, 0xfb, 0x06, 0x01, 0x41, 0x3f, 0xfb, 0x0b, 0x01, 0xfb, 0x02, 0x00,
        0x00, 0x6a, 0x21, 0x01, 0x20, 0x00, 0x41, 0x01, 0x6b, 0x22, 0x00, 0x0d, 0x00, 0x0b, 0x20, 0x01, 0x20, 0x02,
        0xfb, 0x02, 0x00, 0x00, 0x6a, 0x0b,
    };
    wasm_config_t config;
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t arg;
    wasm_value_t result = wasm_i32(0);

    wasm_config_default(&config);
    config.meter_fuel = 1;
    config.initial_gc_heap_size = 8192;
    wasm_init_config(&rt, &config);
    m = wasm_load(&rt, module_bytes, sizeof(module_bytes));
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }

    wasm_runtime_set_fuel(&rt, 100);
    arg = wasm_i32(64 * 50);
    WASM_CHECK_OK(t, wasm_call(m, "fill", &arg, 1, NULL, 0));
    CHECK_MSG(t, wasm_runtime_fuel(&rt) < 50u, "expected 3200 bytes to cost 50 units, %u left",
              (unsigned)wasm_runtime_fuel(&rt));
    wasm_runtime_set_fuel(&rt, 100);
    arg = wasm_i32(65536);
    CHECK(t, wasm_call(m, "fill", &arg, 1, NULL, 0) == WASM_ERR_OUT_OF_FUEL);
    wasm_runtime_cancel(&rt);
    wasm_runtime_set_fuel(&rt, UINT64_MAX);

    /* A held struct survives the collections below and follows the object as it moves. */
    {
        wasm_value_t field = wasm_i32(99);
        wasm_value_t point;
        wasm_value_t original;
        wasm_value_t* held;

        WASM_CHECK_OK(t, wasm_struct_new(m, 0, &field, 1, &point));
        original = point;
        held = wasm_ref_hold(&rt, point);
        CHECK(t, held != NULL);

        /* Each array needs about 1.5 KB, so the heap is collected every few iterations. */
        arg = wasm_i32(200);
        WASM_CHECK_OK(t, wasm_call(m, "churn", &arg, 1, &result, 1));
        CHECK_MSG(t, result.of.i32 == 200 * 201 / 2, "expected each array to hold its struct, got %d",
                  (int)result.of.i32);

        if (held) {
            CHECK(t, held->of.gc_obj != original.of.gc_obj);
            WASM_CHECK_OK(t, wasm_struct_get_field(m, *held, 0, &field));
            CHECK(t, field.of.i32 == 99);
            wasm_ref_release(&rt, held);
        }
        wasm_ref_release(&rt, NULL);
        CHECK(t, wasm_ref_hold(NULL, point) == NULL);
    }

    wasm_module_free(m);
    wasm_destroy(&rt);
}

/* (type $x (struct (field i64))) (type $s (struct (field i32))) (table (export "t") 2 (ref null $s)) */
static const uint8_t wasm_test_bulk_c1_bytes[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x09, 0x02, 0x5F, 0x01, 0x7E, 0x00, 0x5F,
    0x01, 0x7F, 0x00, 0x04, 0x05, 0x01, 0x63, 0x01, 0x00, 0x02, 0x07, 0x05, 0x01, 0x01, 0x74, 0x01,
    0x00,
};

/* (type $y (array i8)) (type $z (struct (field f32))) (type $s (struct (field i32)))
   (table (export "u") 3 (ref null $s)) */
static const uint8_t wasm_test_bulk_c2_bytes[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x0C, 0x03, 0x5E, 0x78, 0x00, 0x5F, 0x01,
    0x7D, 0x00, 0x5F, 0x01, 0x7F, 0x00, 0x04, 0x05, 0x01, 0x63, 0x02, 0x00, 0x03, 0x07, 0x05, 0x01,
    0x01, 0x75, 0x01, 0x00,
};

/* (type $s (struct (field i32)))
   (import "c1" "t" (table $t 2 (ref null $s))) (import "c2" "u" (table $u 3 (ref null $s)))
   (elem $e (ref null $s) (struct.new $s (i32.const 7)) (ref.null $s))
   init(d, s, n) is (table.init $t $e), copy(d, s, n) is (table.copy $u $t), and get(i) is
   (struct.get $s 0 (table.get $u i)). */
static const uint8_t wasm_test_bulk_imported_tables_bytes[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x10, 0x03, 0x5F, 0x01, 0x7F, 0x00, 0x60,
    0x03, 0x7F, 0x7F, 0x7F, 0x00, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x02, 0x15, 0x02, 0x02, 0x63, 0x31,
    0x01, 0x74, 0x01, 0x63, 0x00, 0x00, 0x02, 0x02, 0x63, 0x32, 0x01, 0x75, 0x01, 0x63, 0x00, 0x00,
    0x03, 0x03, 0x04, 0x03, 0x01, 0x01, 0x02, 0x07, 0x15, 0x03, 0x04, 0x69, 0x6E, 0x69, 0x74, 0x00,
    0x00, 0x04, 0x63, 0x6F, 0x70, 0x79, 0x00, 0x01, 0x03, 0x67, 0x65, 0x74, 0x00, 0x02, 0x09, 0x0E,
    0x01, 0x05, 0x63, 0x00, 0x02, 0x41, 0x07, 0xFB, 0x00, 0x00, 0x0B, 0xD0, 0x00, 0x0B, 0x0A, 0x26,
    0x03, 0x0C, 0x00, 0x20, 0x00, 0x20, 0x01, 0x20, 0x02, 0xFC, 0x0C, 0x00, 0x00, 0x0B, 0x0C, 0x00,
    0x20, 0x00, 0x20, 0x01, 0x20, 0x02, 0xFC, 0x0E, 0x01, 0x00, 0x0B, 0x0A, 0x00, 0x20, 0x00, 0x25,
    0x01, 0xFB, 0x02, 0x00, 0x00, 0x0B,
};

/* (type $s (struct (field i32))) (type $x (struct (field i64))) (import "c1" "t" (table $t 2 (ref null $s)))
   (elem $e (ref null $x) (ref.null $x)) (func (table.init $t $e (i32.const 0) (i32.const 0) (i32.const 1))) */
static const uint8_t wasm_test_bulk_bad_init_bytes[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x0C, 0x03, 0x5F, 0x01, 0x7F, 0x00, 0x5F,
    0x01, 0x7E, 0x00, 0x60, 0x00, 0x00, 0x02, 0x0B, 0x01, 0x02, 0x63, 0x31, 0x01, 0x74, 0x01, 0x63,
    0x00, 0x00, 0x02, 0x03, 0x02, 0x01, 0x02, 0x09, 0x08, 0x01, 0x05, 0x63, 0x01, 0x01, 0xD0, 0x01,
    0x0B, 0x0A, 0x0E, 0x01, 0x0C, 0x00, 0x41, 0x00, 0x41, 0x00, 0x41, 0x01, 0xFC, 0x0C, 0x00, 0x00,
    0x0B,
};

/* (type $s (struct (field i32))) (type $x (struct (field i64))) (import "c1" "t" (table $t 2 (ref null $s)))
   (table $v 1 (ref null $x)) (func (table.copy $v $t (i32.const 0) (i32.const 0) (i32.const 1))) */
static const uint8_t wasm_test_bulk_bad_copy_bytes[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x0C, 0x03, 0x5F, 0x01, 0x7F, 0x00, 0x5F,
    0x01, 0x7E, 0x00, 0x60, 0x00, 0x00, 0x02, 0x0B, 0x01, 0x02, 0x63, 0x31, 0x01, 0x74, 0x01, 0x63,
    0x00, 0x00, 0x02, 0x03, 0x02, 0x01, 0x02, 0x04, 0x05, 0x01, 0x63, 0x01, 0x00, 0x01, 0x0A, 0x0E,
    0x01, 0x0C, 0x00, 0x41, 0x00, 0x41, 0x00, 0x41, 0x01, 0xFC, 0x0E, 0x01, 0x00, 0x0B,
};

static wasm_error_t wasm_test_bulk_call3(wasm_module_t* m, const char* name, int32_t a, int32_t b, int32_t c) {
    wasm_value_t args[3];

    args[0] = wasm_i32(a);
    args[1] = wasm_i32(b);
    args[2] = wasm_i32(c);
    return wasm_call(m, name, args, 3, NULL, 0);
}

static void wasm_test_bulk_imported_tables(test_ctx* t, wasm_runtime_t* rt, wasm_module_t* c1, wasm_module_t* c2) {
    wasm_module_t* d =
        wasm_load(rt, wasm_test_bulk_imported_tables_bytes, sizeof(wasm_test_bulk_imported_tables_bytes));
    wasm_module_t* bad;
    wasm_value_t value;
    wasm_value_t arg;
    wasm_value_t result = wasm_i32(-1);

    CHECK_MSG(t, d != NULL, "%s", rt->error_msg);
    if (d) {
        WASM_CHECK_OK(t, wasm_test_bulk_call3(d, "init", 0, 0, 2));
        WASM_CHECK_OK(t, wasm_table_get(c1, 0, 0, &value));
        WASM_CHECK_OK(t, wasm_struct_get_field(c1, value, 0, &value));
        WASM_CHECK_I32(t, value.of.i32, 7);
        WASM_CHECK_OK(t, wasm_table_get(c1, 0, 1, &value));
        CHECK(t, value.of.gc_ref == 0);
        CHECK(t, wasm_test_bulk_call3(d, "init", 1, 0, 2) == WASM_ERR_OUT_OF_BOUNDS);

        WASM_CHECK_OK(t, wasm_test_bulk_call3(d, "copy", 1, 0, 2));
        arg = wasm_i32(1);
        WASM_CHECK_OK(t, wasm_call(d, "get", &arg, 1, &result, 1));
        WASM_CHECK_I32(t, result.of.i32, 7);
        WASM_CHECK_OK(t, wasm_table_get(c2, 0, 2, &value));
        CHECK(t, value.of.gc_ref == 0);
        CHECK(t, wasm_test_bulk_call3(d, "copy", 2, 0, 2) == WASM_ERR_OUT_OF_BOUNDS);
        wasm_module_free(d);
    }

    bad = wasm_load(rt, wasm_test_bulk_bad_init_bytes, sizeof(wasm_test_bulk_bad_init_bytes));
    CHECK_MSG(t, bad == NULL, "%s", "expected table.init of a mismatched segment into an imported table to be invalid");
    if (bad) wasm_module_free(bad);
    bad = wasm_load(rt, wasm_test_bulk_bad_copy_bytes, sizeof(wasm_test_bulk_bad_copy_bytes));
    CHECK_MSG(t, bad == NULL, "%s", "expected table.copy from an imported table into a mismatched table to be invalid");
    if (bad) wasm_module_free(bad);
}

TEST(test_bulk_table_ops_on_imported_tables) {
    wasm_runtime_t rt;
    wasm_module_t* c1;
    wasm_module_t* c2;

    wasm_init(&rt);
    c1 = wasm_load(&rt, wasm_test_bulk_c1_bytes, sizeof(wasm_test_bulk_c1_bytes));
    c2 = wasm_load(&rt, wasm_test_bulk_c2_bytes, sizeof(wasm_test_bulk_c2_bytes));
    CHECK_MSG(t, c1 != NULL && c2 != NULL, "%s", rt.error_msg);
    if (c1 && c2) {
        WASM_CHECK_OK(t, wasm_register_module(&rt, "c1", c1));
        WASM_CHECK_OK(t, wasm_register_module(&rt, "c2", c2));
        wasm_test_bulk_imported_tables(t, &rt, c1, c2);
    }
    if (c2) wasm_module_free(c2);
    if (c1) wasm_module_free(c1);
    wasm_destroy(&rt);
}

/* (module
       (type $ints (array (mut i32)))
       (table $t 64 anyref)
       (table $u 64 200 anyref)
       (elem $e anyref (ref.i31 (i32.const 9)) x64)
       (memory (export "memory") 1)
       (func (export "run") (param $n i32) (result i32) (local $a (ref null $ints))
         (table.fill $t (i32.const 0) (ref.i31 (i32.const 1)) (i32.const 64))
         (table.copy $u $t (i32.const 0) (i32.const 0) (i32.const 64))
         (table.init $t $e (i32.const 0) (i32.const 0) (i32.const 64))
         (memory.init $d (i32.const 0) (i32.const 0) (i32.const 200))
         (drop (table.grow $u (ref.i31 (i32.const 3)) (i32.const 40)))
         (drop (table.grow $u (ref.i31 (i32.const 3)) (i32.const 1000)))
         (local.set $a (array.new $ints (local.get $n) (i32.const 90)))
         (array.fill $ints (local.get $a) (i32.const 0) (i32.const 2) (i32.const 80))
         (array.copy $ints $ints (local.get $a) (i32.const 80) (local.get $a) (i32.const 0) (i32.const 10))
         (i32.add (array.get $ints (local.get $a) (i32.const 85))
           (i32.add (array.len (array.new_default $ints (i32.const 100)))
             (array.len (array.new_fixed $ints 17 (i32.const 0) (i32.const 1) (i32.const 2) (i32.const 3) (i32.const 4) (i32.const 5) (i32.const 6) (i32.const 7) (i32.const 8) (i32.const 9) (i32.const 10) (i32.const 11) (i32.const 12) (i32.const 13) (i32.const 14) (i32.const 15) (i32.const 16))))))
       (data $d "a" x200))
   with 64 elements and 200 bytes where the text has one. */
static const uint8_t wasm_test_bulk_stops_sections[] = {
    0x01, 0x09, 0x02, 0x5E, 0x7F, 0x01, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x03, 0x02, 0x01, 0x01, 0x04, 0x09,
    0x02, 0x6E, 0x00, 0x40, 0x6E, 0x01, 0x40, 0xC8, 0x01, 0x05, 0x03, 0x01, 0x00, 0x01, 0x07, 0x10, 0x02,
    0x06, 0x6D, 0x65, 0x6D, 0x6F, 0x72, 0x79, 0x02, 0x00, 0x03, 0x72, 0x75, 0x6E, 0x00, 0x00, 0x09, 0xC4,
    0x02, 0x01, 0x05, 0x6E, 0x40, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09,
    0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C,
    0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41,
    0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB,
    0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B,
    0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09,
    0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C,
    0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41,
    0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB,
    0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B,
    0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09,
    0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C,
    0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41,
    0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB,
    0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B,
    0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09,
    0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C,
    0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41,
    0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB, 0x1C, 0x0B, 0x41, 0x09, 0xFB,
    0x1C, 0x0B, 0x0C, 0x01, 0x01, 0x0A, 0xA9, 0x01, 0x01, 0xA6, 0x01, 0x01, 0x01, 0x63, 0x00, 0x41, 0x00,
    0x41, 0x01, 0xFB, 0x1C, 0x41, 0xC0, 0x00, 0xFC, 0x11, 0x00, 0x41, 0x00, 0x41, 0x00, 0x41, 0xC0, 0x00,
    0xFC, 0x0E, 0x01, 0x00, 0x41, 0x00, 0x41, 0x00, 0x41, 0xC0, 0x00, 0xFC, 0x0C, 0x00, 0x00, 0x41, 0x00,
    0x41, 0x00, 0x41, 0xC8, 0x01, 0xFC, 0x08, 0x00, 0x00, 0x41, 0x03, 0xFB, 0x1C, 0x41, 0x28, 0xFC, 0x0F,
    0x01, 0x1A, 0x41, 0x03, 0xFB, 0x1C, 0x41, 0xE8, 0x07, 0xFC, 0x0F, 0x01, 0x1A, 0x20, 0x00, 0x41, 0xDA,
    0x00, 0xFB, 0x06, 0x00, 0x21, 0x01, 0x20, 0x01, 0x41, 0x00, 0x41, 0x02, 0x41, 0xD0, 0x00, 0xFB, 0x10,
    0x00, 0x20, 0x01, 0x41, 0xD0, 0x00, 0x20, 0x01, 0x41, 0x00, 0x41, 0x0A, 0xFB, 0x11, 0x00, 0x00, 0x20,
    0x01, 0x41, 0xD5, 0x00, 0xFB, 0x0B, 0x00, 0x41, 0xE4, 0x00, 0xFB, 0x07, 0x00, 0xFB, 0x0F, 0x41, 0x00,
    0x41, 0x01, 0x41, 0x02, 0x41, 0x03, 0x41, 0x04, 0x41, 0x05, 0x41, 0x06, 0x41, 0x07, 0x41, 0x08, 0x41,
    0x09, 0x41, 0x0A, 0x41, 0x0B, 0x41, 0x0C, 0x41, 0x0D, 0x41, 0x0E, 0x41, 0x0F, 0x41, 0x10, 0xFB, 0x08,
    0x00, 0x11, 0xFB, 0x0F, 0x6A, 0x6A, 0x0B, 0x0B, 0xCC, 0x01, 0x01, 0x01, 0xC8, 0x01, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61,
};

/* Checks that the first count elements of table index of m are the same. */
static void wasm_test_bulk_check_uniform(test_ctx* t, const wasm_module_t* m, uint32_t index, uint32_t count) {
    const wasm_table_t* table = &m->tables[index];
    uint32_t i;

    for (i = 1; i < count; i++) {
        if (table->elems[i].of.gc_ref != table->elems[0].of.gc_ref) break;
    }
    CHECK_MSG(t, i == count, "table %u changes at element %u", (unsigned)index, (unsigned)i);
}

TEST(test_bulk_stops_for_fuel_have_no_partial_effect) {
    uint64_t total = 0;
    uint32_t step;

    for (step = 1000; step > 0; step = step == 1000 ? 9 : step - 1) {
        wasm_config_t cfg;
        wasm_runtime_t rt;
        wasm_module_t* m;
        wasm_value_t arg = wasm_i32(7);
        wasm_value_t result = wasm_i32(0);
        uint64_t used = 0;
        uint32_t stops = 0;

        wasm_config_default(&cfg);
        cfg.meter_fuel = 1;
        wasm_init_config(&rt, &cfg);
        m = wasm_test_load_sections(&rt, wasm_test_bulk_stops_sections, sizeof(wasm_test_bulk_stops_sections));
        CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
        if (m) {
            wasm_error_t err;

            WASM_CHECK_OK(t, wasm_runtime_set_fuel(&rt, step));
            err = wasm_call(m, "run", &arg, 1, &result, 1);
            while (err == WASM_ERR_OUT_OF_FUEL && wasm_runtime_suspended(&rt) == err) {
                const uint8_t* memory = wasm_memory_data(m, 0);

                stops++;
                wasm_test_bulk_check_uniform(t, m, 0, 64);
                wasm_test_bulk_check_uniform(t, m, 1, 64);
                CHECK(t, m->tables[1].size == 64 || m->tables[1].size == 104);
                CHECK(t, (memory[0] == 0 || memory[0] == 'a') && memcmp(memory, memory + 1, 199) == 0);
                used += step - wasm_runtime_fuel(&rt);
                WASM_CHECK_OK(t, wasm_runtime_set_fuel(&rt, step));
                err = wasm_runtime_resume(&rt, NULL, 0, &result, 1);
            }
            used += step - wasm_runtime_fuel(&rt);
            WASM_CHECK_OK(t, err);
            WASM_CHECK_I32(t, result.of.i32, 2 + 100 + 17);
            if (total == 0) total = used;
            CHECK_MSG(t, used == total, "%u units in steps of %u, not %u", (unsigned)used, (unsigned)step, (unsigned)total);
            CHECK(t, step == 1000 || stops > 0);
        }
        wasm_module_free(m);
        wasm_destroy(&rt);
    }
}

static const test_case exec_bulk_cases[] = {
    { "bulk memory: passive data, copy/fill/drop semantics", test_bulk_memory_ops },
    { "bulk memory: table init/copy/drop and element segment forms", test_bulk_memory_table_ops },
    { "bulk memory: memory.init/copy out-of-bounds traps", test_bulk_memory_oob_traps },
    { "bulk memory: table.init/copy out-of-bounds traps", test_bulk_memory_table_oob_traps },
    { "reference types: ref ops plus typed table get/set/grow/fill", test_reference_types_table_ops },
    { "gc: table.init and table.copy into and between imported tables use the importer's type indices",
      test_bulk_table_ops_on_imported_tables },
    { "gc: bulk instructions that stop for fuel have not started", test_bulk_stops_for_fuel_have_no_partial_effect },
    { "gc: bulk instructions pay fuel for their size; array.new and held values stay rooted", test_bulk_fuel_and_array_new_rooting },
};
const test_suite exec_bulk_suite = { "exec.bulk", exec_bulk_cases, COUNTOF(exec_bulk_cases) };
