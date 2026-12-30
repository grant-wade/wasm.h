#include "../support.h"

TEST(test_memory64_rejects_i32_address_operands) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;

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
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_memory_type(&sec, 1, 0, 1, 0);
        emit_section(&mod, 5, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x28);
        emit_memarg(&body, 2, 0, 0, 0);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected Memory64 load to reject i32 address operands");
    if (m) wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_feature_gate_tail_call_disabled) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;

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
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x12);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_init_features(&rt, WASM_FEATURES_ALL & ~WASM_FEATURE_TAIL_CALL);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected disabled tail-call feature to reject module load");
    CHECK_MSG(t, strstr(rt.error_msg, "disabled") != NULL, "%s", rt.error_msg);
    wasm_destroy(&rt);
}

TEST(test_feature_gate_sign_extension_disabled) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;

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
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 255);
        emit(&body, 0xC0);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_init_features(&rt, WASM_FEATURES_ALL & ~WASM_FEATURE_SIGN_EXT);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected disabled sign-extension feature to reject module load");
    CHECK_MSG(t, strstr(rt.error_msg, "disabled") != NULL, "%s", rt.error_msg);
    wasm_destroy(&rt);
}

TEST(test_validation_rejects_stack_type_errors) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x6A);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected stack type error to fail validation");
    CHECK_MSG(t, strstr(rt.error_msg, "type mismatch") != NULL, "%s", rt.error_msg);
    wasm_destroy(&rt);
}

TEST(test_lazy_validation_defers_body_errors_until_first_call) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_config_t cfg;
    wasm_value_t result = { 0 };
    wasm_error_t err;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);

        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 1);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);
        emit_export_func(&sec, "good", 0);
        emit_export_func(&sec, "bad", 1);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t good = { 0 };
        wasm_builder_t bad = { 0 };

        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&good, 0);
        emit(&good, 0x41);
        emit_leb128_i32(&good, 7);
        emit(&good, 0x0B);
        emit_leb128_u32(&sec, good.len);
        emit_bytes(&sec, good.buf, good.len);

        emit_leb128_u32(&bad, 0);
        emit(&bad, 0x41);
        emit_leb128_i32(&bad, 1);
        emit(&bad, 0x6A);
        emit(&bad, 0x0B);
        emit_leb128_u32(&sec, bad.len);
        emit_bytes(&sec, bad.buf, bad.len);

        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_config_default(&cfg);
    cfg.lazy_validation = 1;
    wasm_init_config(&rt, &cfg);

    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }

    err = wasm_call(m, "good", NULL, 0, &result, 1);
    CHECK_MSG(t, err == WASM_OK, "expected good export to run, got %d (%s)", (int)err, rt.error_msg);
    CHECK_MSG(t, result.of.i32 == 7, "expected good export result 7, got %d", result.of.i32);

    err = wasm_call(m, "bad", NULL, 0, NULL, 0);
    CHECK_MSG(t, err != WASM_OK, "%s", "expected bad export to fail deferred validation");
    CHECK_MSG(t, strstr(rt.error_msg, "type mismatch") != NULL, "%s", rt.error_msg);

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_lazy_validation_still_runs_startup_bodies_at_load) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_config_t cfg;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 8, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x6A);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_config_default(&cfg);
    cfg.lazy_validation = 1;
    wasm_init_config(&rt, &cfg);

    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected invalid start body to fail during load under lazy validation");
    CHECK_MSG(t, strstr(rt.error_msg, "type mismatch") != NULL, "%s", rt.error_msg);
    wasm_destroy(&rt);
}

TEST(test_validation_requires_data_count_for_memory_init) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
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
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0xFC);
        emit_leb128_u32(&body, 0x08);
        emit_leb128_u32(&body, 0);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    {
        static const uint8_t data_bytes[] = { 1 };
        wasm_builder_t sec = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 1);
        emit_bytes(&sec, data_bytes, 1);
        emit_section(&mod, 11, sec.buf, sec.len);
    }

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected missing data count section to fail validation");
    CHECK_MSG(t, strstr(rt.error_msg, "data count section") != NULL, "%s", rt.error_msg);
    wasm_destroy(&rt);
}

TEST(test_validation_rejects_a_body_ending_before_its_blocktype) {
    static const uint8_t header[] = { 0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x04,
                                      0x01, 0x60, 0x00, 0x00, 0x03, 0x02, 0x01, 0x00, 0x0a };
    static const uint8_t bodies[][5] = { { 2, 0x00, 0x02 }, { 2, 0x00, 0x03 }, { 4, 0x00, 0x41, 0x00, 0x04 } };
    size_t i;

    for (i = 0; i < sizeof(bodies) / sizeof(bodies[0]); i++) {
        uint8_t bytes[32];
        size_t len = sizeof(header);
        wasm_runtime_t* rt = wasm_runtime_new(wasm_libc_allocator(), NULL);
        wasm_module_t* m;

        CHECK(t, rt != NULL);
        if (!rt) return;
        memcpy(bytes, header, sizeof(header));
        bytes[len++] = (uint8_t)(bodies[i][0] + 2u);
        bytes[len++] = 1;
        memcpy(bytes + len, bodies[i], bodies[i][0] + 1u);
        len += bodies[i][0] + 1u;
        m = wasm_load(rt, bytes, len);
        CHECK_MSG(t, m == NULL, "body %u loaded", (unsigned)i);
        wasm_module_free(m);
        wasm_runtime_free(rt);
    }
}

TEST(test_validation_gives_blocks_their_declared_parameter_types) {
    static const uint8_t header[] = { 0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x0c, 0x03, 0x60, 0x00, 0x00, 0x60,
                                      0x01, 0x7f, 0x00, 0x60, 0x01, 0x6e, 0x00, 0x03, 0x02, 0x01, 0x00, 0x0a };
    static const uint8_t opcodes[] = { 0x02, 0x03, 0x04, 0x06, 0x1F };
    size_t i;
    int narrows;

    for (i = 0; i < COUNTOF(opcodes); i++) {
        for (narrows = 0; narrows < 2; narrows++) {
            static const uint8_t unreachable_or_i31[2][5] = { { 0x00, 0x01, 0x01, 0x01, 0x01 }, { 0x41, 0x00, 0xfb, 0x1c, 0x01 } };
            static const uint8_t drop_or_i31_get[2][3] = { { 0x01, 0x01, 0x1a }, { 0xfb, 0x1d, 0x1a } };
            uint8_t body[32];
            uint8_t bytes[64];
            uint8_t len = 0;
            wasm_runtime_t* rt = wasm_runtime_new(wasm_libc_allocator(), NULL);
            wasm_module_t* m;

            body[len++] = 0;
            memcpy(body + len, unreachable_or_i31[narrows], sizeof(unreachable_or_i31[0]));
            len += (uint8_t)sizeof(unreachable_or_i31[0]);
            if (opcodes[i] == 0x04) {
                body[len++] = 0x41;
                body[len++] = 0x00;
            }
            body[len++] = opcodes[i];
            body[len++] = (uint8_t)(1 + narrows);
            if (opcodes[i] == 0x1F) body[len++] = 0;
            memcpy(body + len, drop_or_i31_get[narrows], sizeof(drop_or_i31_get[0]));
            len += (uint8_t)sizeof(drop_or_i31_get[0]);
            if (opcodes[i] == 0x04) {
                body[len++] = 0x05;
                body[len++] = 0x1A;
            }
            body[len++] = 0x0B;
            body[len++] = 0x0B;
            memcpy(bytes, header, sizeof(header));
            bytes[sizeof(header)] = (uint8_t)(len + 2u);
            bytes[sizeof(header) + 1u] = 1;
            bytes[sizeof(header) + 2u] = len;
            memcpy(bytes + sizeof(header) + 3u, body, len);
            m = wasm_load(rt, bytes, sizeof(header) + 3u + len);
            CHECK_MSG(t, (m == NULL) == narrows, "opcode %02x: %s", opcodes[i], wasm_runtime_error_message(rt));
            wasm_module_free(m);
            wasm_runtime_free(rt);
        }
    }
}

TEST(test_validation_of_huge_immediate_counts_stays_bounded) {
    static const uint8_t array_new_fixed_bytes[] = {
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x07, 0x02, 0x5e, 0x7f, 0x00, 0x60,
        0x00, 0x00, 0x03, 0x02, 0x01, 0x01, 0x07, 0x05, 0x01, 0x01, 0x66, 0x00, 0x00, 0x0a, 0x0e,
        0x01, 0x0c, 0x00, 0x00, 0xfb, 0x08, 0x00, 0x80, 0xd0, 0xac, 0xf3, 0x0e, 0x1a, 0x0b,
    };
    static const uint8_t br_table_bytes[] = {
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x04, 0x01, 0x60, 0x00, 0x00, 0x03, 0x02,
        0x01, 0x00, 0x0a, 0x0d, 0x01, 0x0b, 0x00, 0x41, 0x00, 0x0e, 0xff, 0xff, 0xff, 0xff, 0x07, 0x00, 0x0b,
    };
    wasm_runtime_t rt;
    wasm_module_t* m;

    wasm_init(&rt);
    m = wasm_load(&rt, array_new_fixed_bytes, sizeof(array_new_fixed_bytes));
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    wasm_module_free(m);
    m = wasm_load(&rt, br_table_bytes, sizeof(br_table_bytes));
    CHECK(t, m == NULL);
    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_validation_rejects_call_indirect_on_externref_table) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x6F);
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 1);
        emit_section(&mod, 4, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x11);
        emit_leb128_u32(&body, 0);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected call_indirect on externref table to fail validation");
    CHECK_MSG(t, strstr(rt.error_msg, "funcref table") != NULL, "%s", rt.error_msg);
    wasm_destroy(&rt);
}

TEST(test_validation_rejects_invalid_load_alignment) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;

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
        emit_leb128_u32(&sec, 1);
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
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x28);
        emit_leb128_u32(&body, 3);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected invalid load alignment to fail validation");
    CHECK_MSG(t, strstr(rt.error_msg, "alignment") != NULL, "%s", rt.error_msg);
    wasm_destroy(&rt);
}

TEST(test_set_immutable_global_rejected) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit(&sec, 0x00);
        emit(&sec, 0x41);
        emit_leb128_i32(&sec, 7);
        emit(&sec, 0x0B);
        emit_section(&mod, 6, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 'f');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 9);
        emit(&body, 0x24);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected immutable global write rejection during load");
    CHECK_MSG(t, strstr(rt.error_msg, "immutable") != NULL, "%s", rt.error_msg);

    wasm_destroy(&rt);
}

TEST(test_validation_reports_failed_allocations_as_out_of_memory) {
    static const uint8_t br_table[] = { 0x02, 0x70, 0xD0, 0x70, 0x41, 0x00, 0x0E, 0x00, 0x00, 0x0B, 0x1A };
    wasm_builder_t mod = { 0 };
    wasm_builder_t types = { 0 };
    wasm_builder_t funcs = { 0 };
    wasm_builder_t code = { 0 };
    wasm_builder_t body = { 0 };
    size_t fail_at;
    uint32_t i;
    int completed = 0;

    /* Grows the operand stack and the stack maps, and has a local without a default value. */
    emit_leb128_u32(&body, 1);
    emit_leb128_u32(&body, 1);
    emit(&body, 0x64);
    emit(&body, 0x70);
    emit_bytes(&body, br_table, sizeof(br_table));
    for (i = 0; i < 600; i++) {
        emit(&body, 0xD0);
        emit(&body, 0x70);
    }
    for (i = 0; i < 600; i++) emit(&body, 0x1A);
    emit(&body, 0x0B);

    emit_leb128_u32(&types, 1);
    emit(&types, 0x60);
    emit_leb128_u32(&types, 0);
    emit_leb128_u32(&types, 0);
    emit_leb128_u32(&funcs, 1);
    emit_leb128_u32(&funcs, 0);
    emit_leb128_u32(&code, 1);
    emit_leb128_u32(&code, body.len);
    emit_bytes(&code, body.buf, body.len);
    emit_header(&mod);
    emit_section(&mod, 1, types.buf, types.len);
    emit_section(&mod, 3, funcs.buf, funcs.len);
    emit_section(&mod, 10, code.buf, code.len);

    for (fail_at = 1; fail_at < 10000u && !completed; fail_at++) {
        wasm_runtime_t* rt = wasm_runtime_new(&wasm_test_allocator, NULL);
        wasm_module_t* m;

        CHECK_MSG(t, rt != NULL, "%s", "expected a runtime");
        if (!rt) break;
        g_wasm_test_alloc_fail_countdown = fail_at;
        m = wasm_compile(rt, mod.buf, mod.len);
        if (g_wasm_test_alloc_fail_countdown != 0) {
            completed = 1;
            CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
        } else if (!m) {
            CHECK_MSG(t, wasm_runtime_last_error(rt) == WASM_ERR_OOM, "allocation %zu: %s: %s", fail_at,
                      wasm_error_string(wasm_runtime_last_error(rt)), wasm_runtime_error_message(rt));
        }
        g_wasm_test_alloc_fail_countdown = 0;
        wasm_module_free(m);
        wasm_runtime_free(rt);
    }
    CHECK_MSG(t, completed, "%s", "expected the module to compile once no allocation fails");
}

static const test_case validate_function_cases[] = {
    { "memory64: validator rejects i32 memory addresses", test_memory64_rejects_i32_address_operands },
    { "feature gate: disabled tail calls reject module load", test_feature_gate_tail_call_disabled },
    { "feature gate: disabled sign-extension rejects module load", test_feature_gate_sign_extension_disabled },
    { "runtime config: lazy validation defers body checks until first call", test_lazy_validation_defers_body_errors_until_first_call },
    { "runtime config: lazy validation still validates startup bodies at load", test_lazy_validation_still_runs_startup_bodies_at_load },
    { "validation: stack type errors are rejected at load", test_validation_rejects_stack_type_errors },
    { "validation: memory.init requires a data count section", test_validation_requires_data_count_for_memory_init },
    { "validation: a body that ends before a blocktype is rejected", test_validation_rejects_a_body_ending_before_its_blocktype },
    { "validation: parameters of a block have their declared types in it", test_validation_gives_blocks_their_declared_parameter_types },
    { "validation: huge array.new_fixed and br_table counts validate in bounded time", test_validation_of_huge_immediate_counts_stays_bounded },
    { "validation: call_indirect requires a funcref table", test_validation_rejects_call_indirect_on_externref_table },
    { "validation: invalid load alignment is rejected at load", test_validation_rejects_invalid_load_alignment },
    { "validation: a failed allocation is out of memory and no validation error", test_validation_reports_failed_allocations_as_out_of_memory },
    { "reject global.set on immutable global", test_set_immutable_global_rejected },
};
const test_suite validate_function_suite = { "validate.function", validate_function_cases, COUNTOF(validate_function_cases) };
