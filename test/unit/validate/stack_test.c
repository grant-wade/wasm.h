#include "../support.h"

TEST(test_runtime_config_limits_operand_stack_validation) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_config_t cfg;
    uint32_t i;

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
        emit_export_func(&sec, "run", 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        for (i = 0; i < 9; i++) {
            emit(&body, 0x41);
            emit_leb128_i32(&body, (int32_t)i);
        }
        for (i = 0; i < 8; i++) emit(&body, 0x1A);
        emit(&body, 0x0B);

        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_config_default(&cfg);
    cfg.max_stack_values = 8;
    wasm_init_config(&rt, &cfg);

    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected load to fail when validator stack exceeds configured limit");
    CHECK_MSG(t, strstr(rt.error_msg, "operand stack overflow") != NULL, "%s", rt.error_msg);
    wasm_destroy(&rt);
}

TEST(test_runtime_config_limits_label_depth_validation) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_config_t cfg;
    uint32_t i;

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
        emit_export_func(&sec, "run", 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&body, 0);
        for (i = 0; i < 4; i++) {
            emit(&body, 0x02);
            emit(&body, 0x40);
        }
        for (i = 0; i < 4; i++) emit(&body, 0x0B);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 7);
        emit(&body, 0x0B);

        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_config_default(&cfg);
    cfg.max_labels = 4;
    wasm_init_config(&rt, &cfg);

    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected load to fail when control depth exceeds configured limit");
    CHECK_MSG(t, strstr(rt.error_msg, "control stack overflow") != NULL, "%s", rt.error_msg);
    wasm_destroy(&rt);
}

static void* wasm_test_capped_alloc(void* ctx, size_t size, size_t align) {
    return size > *(const size_t*)ctx ? NULL : wasm_test_alloc(NULL, size, align);
}

static void* wasm_test_capped_resize(void* ctx, void* p, size_t old_size, size_t new_size, size_t align) {
    return new_size > *(const size_t*)ctx ? NULL : wasm_test_resize(NULL, p, old_size, new_size, align);
}

static void wasm_test_capped_free(void* ctx, void* p, size_t size, size_t align) {
    (void)ctx;
    wasm_test_free(NULL, p, size, align);
}

TEST(test_validation_memory_follows_the_body_not_the_label_limit) {
    static size_t cap = 4u << 20;
    const wasm_allocator_t allocator = { &cap, wasm_test_capped_alloc, wasm_test_capped_resize, wasm_test_capped_free };
    wasm_builder_t mod = { 0 };
    wasm_builder_t sec = { 0 };
    wasm_builder_t body = { 0 };
    wasm_runtime_t* rt;
    wasm_module_t* m;
    wasm_config_t cfg;
    wasm_value_t result = wasm_i32(0);
    uint32_t i;

    emit_header(&mod);
    emit_leb128_u32(&sec, 1);
    emit(&sec, 0x60);
    emit_leb128_u32(&sec, 0);
    emit_leb128_u32(&sec, 1);
    emit(&sec, 0x7F);
    emit_section(&mod, 1, sec.buf, sec.len);
    sec.len = 0;
    emit_leb128_u32(&sec, 1);
    emit_leb128_u32(&sec, 0);
    emit_section(&mod, 3, sec.buf, sec.len);
    sec.len = 0;
    emit_leb128_u32(&sec, 1);
    emit_export_func(&sec, "run", 0);
    emit_section(&mod, 7, sec.buf, sec.len);
    sec.len = 0;
    emit_leb128_u32(&sec, 1);
    emit_leb128_u32(&body, 0);
    for (i = 0; i < 8; i++) {
        emit(&body, 0x02);
        emit(&body, 0x40);
    }
    for (i = 0; i < 8; i++) emit(&body, 0x0B);
    emit(&body, 0x41);
    emit_leb128_i32(&body, 7);
    emit(&body, 0x0B);
    emit_leb128_u32(&sec, body.len);
    emit_bytes(&sec, body.buf, body.len);
    emit_section(&mod, 10, sec.buf, sec.len);

    wasm_config_default(&cfg);
    cfg.max_labels = 1u << 20;
    cfg.initial_gc_heap_size = 64u * 1024u;
    rt = wasm_runtime_new(&allocator, &cfg);
    CHECK_MSG(t, rt != NULL, "%s", "runtime creation failed");
    if (!rt) return;
    m = wasm_load(rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
    if (m) {
        WASM_CHECK_OK(t, wasm_call(m, "run", NULL, 0, &result, 1));
        WASM_CHECK_I32(t, result.of.i32, 7);
        wasm_module_free(m);
    }
    wasm_runtime_free(rt);
}

static const test_case validate_stack_cases[] = {
    { "runtime config: validator stack limit is enforced at load", test_runtime_config_limits_operand_stack_validation },
    { "runtime config: validator label limit is enforced at load", test_runtime_config_limits_label_depth_validation },
    { "validation allocates frames for the body, not for the label limit",
      test_validation_memory_follows_the_body_not_the_label_limit },
};
const test_suite validate_stack_suite = { "validate.stack", validate_stack_cases, COUNTOF(validate_stack_cases) };
