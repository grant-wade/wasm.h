#include "../support.h"

#if defined(WASM_TEST_MODULAR) && WASM_REGISTER_VM
#include "../../../src/exec/lower.h"
#endif

/* (module
     (type $rec_t (func (param i32 i32) (result i32)))
     (import "host" "again" (func $again (type $rec_t)))
     (memory 1)
     (table 2 funcref)
     (elem (i32.const 0) $rec $div)
     (global $g (mut i32) (i32.const 40))
     (func $rec (export "rec") (type $rec_t) (param $n i32) (param $how i32) (result i32) (local $a i32) (local $b i64) (local $c f64)
       (if (i32.eqz (local.get $n)) (then (return (i32.const 0))))
       (local.set $a (i32.mul (local.get $n) (i32.const 3)))
       (local.set $b (i64.mul (i64.extend_i32_u (local.get $n)) (i64.const 5)))
       (local.set $c (f64.convert_i32_u (local.get $n)))
       (local.get $n)
       (block $done (result i32)
         (block $host (block $ref (block $ind (block $direct
           (br_table $direct $ind $ref $host (local.get $how)))
           (br $done (call $rec (i32.sub (local.get $n) (i32.const 1)) (local.get $how))))
           (br $done (call_indirect (type $rec_t) (i32.sub (local.get $n) (i32.const 1)) (local.get $how) (i32.const 0))))
           (br $done (call_ref $rec_t (i32.sub (local.get $n) (i32.const 1)) (local.get $how) (ref.func $rec))))
         (call $again (i32.sub (local.get $n) (i32.const 1)) (local.get $how)))
       (i32.add)
       (i32.add (local.get $a))
       (i32.add (i32.wrap_i64 (local.get $b)))
       (i32.add (i32.trunc_f64_u (local.get $c))))
     (func $div (param $x i32) (param $y i32) (result i32)
       (nop) (i32.div_s (i32.add (local.get $x) (i32.const 1)) (local.get $y)))
     (func $middle (param $x i32) (param $y i32) (result i32)
       (i32.add (i32.const 1) (call_indirect (type $rec_t) (local.get $x) (local.get $y) (i32.const 1))))
     (func (export "trap") (param $x i32) (param $y i32) (result i32)
       (loop (if (i32.gt_s (local.get $x) (i32.const 5)) (then (local.set $x (i32.sub (local.get $x) (i32.const 1))) (br 1))))
       (call $middle (local.get $x) (local.get $y)))
     (func (export "count") (result i32)
       (i32.store (i32.const 8) (i32.add (i32.load (i32.const 8)) (i32.const 1)))
       (global.set $g (i32.add (global.get $g) (i32.load (i32.const 8))))
       (i32.add (call $middle (global.get $g) (i32.const 1)) (memory.size)))
     (func (export "spin") (param $x i32) (loop (br_table 0 1 (local.get $x))))
     (elem declare func $rec)) */
static const uint8_t wasm_test_run_sections[] = {
    0x01, 0x0F, 0x03, 0x60, 0x02, 0x7F, 0x7F, 0x01, 0x7F, 0x60, 0x00, 0x01, 0x7F, 0x60, 0x01, 0x7F, 0x00,
    0x02, 0x0E, 0x01, 0x04, 0x68, 0x6F, 0x73, 0x74, 0x05, 0x61, 0x67, 0x61, 0x69, 0x6E, 0x00, 0x00, 0x03,
    0x07, 0x06, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x04, 0x04, 0x01, 0x70, 0x00, 0x02, 0x05, 0x03, 0x01,
    0x00, 0x01, 0x06, 0x06, 0x01, 0x7F, 0x01, 0x41, 0x28, 0x0B, 0x07, 0x1D, 0x04, 0x03, 0x72, 0x65, 0x63,
    0x00, 0x01, 0x04, 0x74, 0x72, 0x61, 0x70, 0x00, 0x04, 0x05, 0x63, 0x6F, 0x75, 0x6E, 0x74, 0x00, 0x05,
    0x04, 0x73, 0x70, 0x69, 0x6E, 0x00, 0x06, 0x09, 0x0C, 0x02, 0x00, 0x41, 0x00, 0x0B, 0x02, 0x01, 0x02,
    0x03, 0x00, 0x01, 0x01, 0x0A, 0xE2, 0x01, 0x06, 0x79, 0x03, 0x01, 0x7F, 0x01, 0x7E, 0x01, 0x7C, 0x20,
    0x00, 0x45, 0x04, 0x40, 0x41, 0x00, 0x0F, 0x0B, 0x20, 0x00, 0x41, 0x03, 0x6C, 0x21, 0x02, 0x20, 0x00,
    0xAD, 0x42, 0x05, 0x7E, 0x21, 0x03, 0x20, 0x00, 0xB8, 0x21, 0x04, 0x20, 0x00, 0x02, 0x7F, 0x02, 0x40,
    0x02, 0x40, 0x02, 0x40, 0x02, 0x40, 0x20, 0x01, 0x0E, 0x03, 0x00, 0x01, 0x02, 0x03, 0x0B, 0x20, 0x00,
    0x41, 0x01, 0x6B, 0x20, 0x01, 0x10, 0x01, 0x0C, 0x03, 0x0B, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x20, 0x01,
    0x41, 0x00, 0x11, 0x00, 0x00, 0x0C, 0x02, 0x0B, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x20, 0x01, 0xD2, 0x01,
    0x14, 0x00, 0x0C, 0x01, 0x0B, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x20, 0x01, 0x10, 0x00, 0x0B, 0x6A, 0x20,
    0x02, 0x6A, 0x20, 0x03, 0xA7, 0x6A, 0x20, 0x04, 0xAB, 0x6A, 0x0B, 0x0B, 0x00, 0x01, 0x20, 0x00, 0x41,
    0x01, 0x6A, 0x20, 0x01, 0x6D, 0x0B, 0x0E, 0x00, 0x41, 0x01, 0x20, 0x00, 0x20, 0x01, 0x41, 0x01, 0x11,
    0x00, 0x00, 0x6A, 0x0B, 0x1C, 0x00, 0x03, 0x40, 0x20, 0x00, 0x41, 0x05, 0x4A, 0x04, 0x40, 0x20, 0x00,
    0x41, 0x01, 0x6B, 0x21, 0x00, 0x0C, 0x01, 0x0B, 0x0B, 0x20, 0x00, 0x20, 0x01, 0x10, 0x03, 0x0B, 0x22,
    0x00, 0x41, 0x08, 0x41, 0x08, 0x28, 0x02, 0x00, 0x41, 0x01, 0x6A, 0x36, 0x02, 0x00, 0x23, 0x00, 0x41,
    0x08, 0x28, 0x02, 0x00, 0x6A, 0x24, 0x00, 0x23, 0x00, 0x41, 0x01, 0x10, 0x03, 0x3F, 0x00, 0x6A, 0x0B,
    0x0B, 0x00, 0x03, 0x40, 0x20, 0x00, 0x0E, 0x01, 0x00, 0x01, 0x0B, 0x0B,
};

/* The frames a host function saw. */
typedef struct wasm_test_run_frames_t {
    uint32_t depth;
    uint32_t func_idx;
    uint32_t offset;
} wasm_test_run_frames_t;

static wasm_error_t wasm_test_run_again(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                        wasm_value_t* results, uint32_t num_results, void* userdata) {
    wasm_test_run_frames_t* frames = (wasm_test_run_frames_t*)userdata;

    if (frames) {
        const wasm_runtime_t* rt = wasm_module_runtime(mod);

        frames->depth = wasm_runtime_call_depth(rt);
        if (wasm_runtime_call_frame(rt, 0, NULL, &frames->func_idx, &frames->offset) != WASM_OK) frames->depth = 0;
        return WASM_OK;
    }
    return wasm_call(mod, "rec", args, num_args, results, num_results);
}

static wasm_module_t* wasm_test_run_load(test_ctx* t, wasm_runtime_t* rt, wasm_test_run_frames_t* frames) {
    wasm_module_t* m;

    WASM_CHECK_OK(t, wasm_bind_host_func(rt, "host", "again", "ii(i)", wasm_test_run_again, frames));
    m = wasm_test_load_sections(rt, wasm_test_run_sections, sizeof(wasm_test_run_sections));
    CHECK_MSG(t, m != NULL, "%s", rt->error_msg);
    return m;
}

/* rec(n, how) is 5n(n + 1). */
static wasm_error_t wasm_test_run_rec(wasm_module_t* m, int32_t n, int32_t how, int32_t* out) {
    wasm_value_t args[2];
    wasm_value_t result = wasm_i32(-1);
    wasm_error_t err;

    args[0] = wasm_i32(n);
    args[1] = wasm_i32(how);
    err = wasm_call(m, "rec", args, 2, &result, 1);
    *out = result.of.i32;
    return err;
}

TEST(test_run_recursion_grows_both_stacks) {
    wasm_config_t cfg;
    wasm_runtime_t rt;
    wasm_module_t* m;
    int32_t how;

    wasm_config_default(&cfg);
    cfg.initial_stack_values = 1;
    cfg.initial_call_depth = 1;
    wasm_init_config(&rt, &cfg);
    m = wasm_test_run_load(t, &rt, NULL);
    for (how = 0; m && how < 4; how++) {
        int32_t n = how == 3 ? 6 : 200; /* calls through the host also nest on the C stack */
        int32_t sum = 0;

        WASM_CHECK_OK(t, wasm_test_run_rec(m, n, how, &sum));
        WASM_CHECK_I32(t, sum, 5 * n * (n + 1));
        CHECK(t, rt.exec->sp == 0 && rt.exec->call_frame_sp == 0);
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_run_recursion_stops_at_each_limit) {
    int32_t how;

    for (how = 0; how < 3; how++) {
        wasm_config_t cfg;
        wasm_runtime_t rt;
        wasm_module_t* m;
        int32_t sum = 0;
        int round;

        wasm_config_default(&cfg);
        cfg.max_call_depth = 50;
        wasm_init_config(&rt, &cfg);
        m = wasm_test_run_load(t, &rt, NULL);
        for (round = 0; m && round < 2; round++) {
            WASM_CHECK_OK(t, wasm_test_run_rec(m, 49, how, &sum));
            WASM_CHECK_I32(t, sum, 5 * 49 * 50);
            CHECK(t, wasm_test_run_rec(m, 50, how, &sum) == WASM_ERR_CALL_STACK_EXHAUSTED);
            CHECK(t, strstr(rt.error_msg, "call frame depth exceeded limit 50") != NULL);
            WASM_CHECK_I32(t, wasm_runtime_call_depth(&rt), 50);
        }
        wasm_module_free(m);
        wasm_destroy(&rt);

        wasm_config_default(&cfg);
        cfg.max_call_depth = 100000;
        cfg.max_stack_values = 64;
        wasm_init_config(&rt, &cfg);
        m = wasm_test_run_load(t, &rt, NULL);
        for (round = 0; m && round < 2; round++) {
            WASM_CHECK_OK(t, wasm_test_run_rec(m, 3, how, &sum));
            WASM_CHECK_I32(t, sum, 5 * 3 * 4);
            CHECK(t, wasm_test_run_rec(m, 1000, how, &sum) == WASM_ERR_STACK_OVERFLOW);
            CHECK(t, strstr(rt.error_msg, "operand stack limit 64 exceeded") != NULL);
            CHECK(t, rt.exec->sp == 0 && rt.exec->call_frame_sp == 0);
        }
        wasm_module_free(m);
        wasm_destroy(&rt);
    }
}

TEST(test_run_frames_report_the_instruction_they_are_at) {
    static const struct {
        uint32_t func_idx;
        uint32_t offset; /* of the division, then of each call */
    } expected[] = { { 2, 0x08 }, { 3, 0x08 }, { 4, 0x18 } };
    wasm_test_run_frames_t frames = { 0, 0, 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t args[2];
    wasm_value_t result;
    int32_t sum = 0;
    uint32_t i;

    wasm_init(&rt);
    m = wasm_test_run_load(t, &rt, &frames);
    if (m) {
        args[0] = wasm_i32(9);
        args[1] = wasm_i32(0);
        CHECK(t, wasm_call(m, "trap", args, 2, &result, 1) == WASM_ERR_DIV_BY_ZERO);
        WASM_CHECK_I32(t, wasm_runtime_call_depth(&rt), COUNTOF(expected));
        for (i = 0; i < COUNTOF(expected); i++) {
            wasm_module_t* module = NULL;
            uint32_t func_idx = 0;
            uint32_t offset = 0;

            WASM_CHECK_OK(t, wasm_runtime_call_frame(&rt, i, &module, &func_idx, &offset));
            CHECK_MSG(t, module == m && func_idx == expected[i].func_idx && offset == expected[i].offset,
                      "frame %u: function %u at 0x%X", (unsigned)i, (unsigned)func_idx, (unsigned)offset);
        }
        args[1] = wasm_i32(3);
        WASM_CHECK_OK(t, wasm_call(m, "trap", args, 2, &result, 1));
        WASM_CHECK_I32(t, result.of.i32, 3);

        WASM_CHECK_OK(t, wasm_test_run_rec(m, 1, 3, &sum));
        CHECK_MSG(t, frames.depth == 1 && frames.func_idx == 1 && frames.offset == 0x62,
                  "%u frames, function %u at 0x%X", (unsigned)frames.depth, (unsigned)frames.func_idx,
                  (unsigned)frames.offset);
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_run_instances_of_a_compiled_module_are_separate) {
    wasm_runtime_t rt;
    wasm_module_t* compiled;
    wasm_module_t* instances[2];
    wasm_value_t result = wasm_i32(0);
    wasm_builder_t mod = { 0 };
    int i;

    wasm_init(&rt);
    WASM_CHECK_OK(t, wasm_bind_host_func(&rt, "host", "again", "ii(i)", wasm_test_run_again, NULL));
    emit_header(&mod);
    emit_bytes(&mod, wasm_test_run_sections, sizeof(wasm_test_run_sections));
    compiled = wasm_compile(&rt, mod.buf, mod.len);
    CHECK_MSG(t, compiled != NULL, "%s", rt.error_msg);
    for (i = 0; i < 2; i++) {
        instances[i] = wasm_instantiate(&rt, compiled, NULL);
        CHECK_MSG(t, instances[i] != NULL, "%s", rt.error_msg);
    }
    wasm_module_free(compiled);
    if (instances[0] && instances[1]) {
        WASM_CHECK_OK(t, wasm_call(instances[0], "count", NULL, 0, &result, 1));
        WASM_CHECK_I32(t, result.of.i32, 44);
        WASM_CHECK_OK(t, wasm_call(instances[0], "count", NULL, 0, &result, 1));
        WASM_CHECK_I32(t, result.of.i32, 46);
        WASM_CHECK_OK(t, wasm_call(instances[1], "count", NULL, 0, &result, 1));
        WASM_CHECK_I32(t, result.of.i32, 44);
        wasm_module_free(instances[0]);
        instances[0] = NULL;
        WASM_CHECK_OK(t, wasm_call(instances[1], "count", NULL, 0, &result, 1));
        WASM_CHECK_I32(t, result.of.i32, 46);
    }
    wasm_module_free(instances[0]);
    wasm_module_free(instances[1]);
    wasm_destroy(&rt);
}

TEST(test_run_allocation_failures_unwind) {
    wasm_builder_t mod = { 0 };
    size_t fail_at;
    int completed = 0;

    emit_header(&mod);
    emit_bytes(&mod, wasm_test_run_sections, sizeof(wasm_test_run_sections));
    for (fail_at = 1; fail_at < 100000u && !completed; fail_at++) {
        wasm_config_t cfg;
        wasm_runtime_t* rt;
        wasm_module_t* compiled = NULL;
        wasm_module_t* m = NULL;
        int32_t sum = 0;
        wasm_error_t err = WASM_ERR_OOM;

        wasm_config_default(&cfg);
        cfg.initial_stack_values = 1;
        cfg.initial_call_depth = 1;
        g_wasm_test_alloc_fail_countdown = fail_at;
        rt = wasm_runtime_new(&wasm_test_allocator, &cfg);
        if (rt && wasm_bind_host_func(rt, "host", "again", "ii(i)", wasm_test_run_again, NULL) == WASM_OK) {
            compiled = wasm_compile(rt, mod.buf, mod.len);
            m = compiled ? wasm_instantiate(rt, compiled, NULL) : NULL;
            if (m) err = wasm_test_run_rec(m, 6, (int32_t)(fail_at % 4u), &sum);
        }
        if (g_wasm_test_alloc_fail_countdown != 0) {
            completed = 1;
            WASM_CHECK_OK(t, err);
        }
        if (err == WASM_OK)
            WASM_CHECK_I32(t, sum, 5 * 6 * 7);
        else
            CHECK_MSG(t, err == WASM_ERR_OOM, "allocation %zu: %s", fail_at, wasm_error_string(err));
        g_wasm_test_alloc_fail_countdown = 0;
        wasm_module_free(m);
        wasm_module_free(compiled);
        wasm_runtime_free(rt);
        CHECK_MSG(t, g_wasm_test_alloc_stats.live_blocks == 0, "%zu blocks leaked when allocation %zu failed",
                  g_wasm_test_alloc_stats.live_blocks, fail_at);
        if (g_wasm_test_alloc_stats.live_blocks != 0) break;
    }
    CHECK_MSG(t, completed, "%s", "expected the run to succeed once no allocation fails");
}

#if defined(WASM_TEST_THREADS)
TEST(test_run_interrupts_a_branch_to_itself) {
    wasm_runtime_t rt;
    wasm_module_t* m;

    wasm_init(&rt);
    m = wasm_test_run_load(t, &rt, NULL);
    if (m) {
        wasm_test_thread_t thread;
        wasm_test_thread_start_t start;
        wasm_value_t arg = wasm_i32(0);

        start.fn = wasm_test_interrupt_later;
        start.arg = &rt;
        if (wasm_test_thread_spawn(&thread, &start)) {
            CHECK(t, wasm_call(m, "spin", &arg, 1, NULL, 0) == WASM_ERR_INTERRUPTED);
            wasm_test_thread_join(thread);
            wasm_runtime_cancel(&rt);
        }
        arg = wasm_i32(1);
        WASM_CHECK_OK(t, wasm_call(m, "spin", &arg, 1, NULL, 0));
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_run_interrupts_a_reference_test_that_repeats) {
    /* (module
     *   (func (export "test") (param i32) (local $r anyref)
     *     (if (local.get 0) (then (local.set $r (ref.i31 (local.get 0)))))
     *     (loop (br_if 0 (ref.test (ref i31) (local.get $r)))))
     *   (func (export "cast") (param i32) (local $r anyref)
     *     (if (local.get 0) (then (local.set $r (ref.i31 (local.get 0)))))
     *     (loop $l
     *       (block $b (result (ref i31)) (drop (br_on_cast $b anyref (ref i31) (local.get $r))) (return))
     *       (drop) (br $l)))) */
    static const uint8_t bytes[] = {
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x05, 0x01, 0x60, 0x01, 0x7f, 0x00, 0x03, 0x03, 0x02,
        0x00, 0x00, 0x07, 0x0f, 0x02, 0x04, 0x74, 0x65, 0x73, 0x74, 0x00, 0x00, 0x04, 0x63, 0x61, 0x73, 0x74, 0x00,
        0x01, 0x0a, 0x3f, 0x02, 0x19, 0x01, 0x01, 0x6e, 0x20, 0x00, 0x04, 0x40, 0x20, 0x00, 0xfb, 0x1c, 0x21, 0x01,
        0x0b, 0x03, 0x40, 0x20, 0x01, 0xfb, 0x14, 0x6c, 0x0d, 0x00, 0x0b, 0x0b, 0x23, 0x01, 0x01, 0x6e, 0x20, 0x00,
        0x04, 0x40, 0x20, 0x00, 0xfb, 0x1c, 0x21, 0x01, 0x0b, 0x03, 0x40, 0x02, 0x64, 0x6c, 0x20, 0x01, 0xfb, 0x18,
        0x01, 0x00, 0x6e, 0x6c, 0x1a, 0x0f, 0x0b, 0x1a, 0x0c, 0x00, 0x0b, 0x0b,
    };
    static const char* const names[] = { "test", "cast" };
    wasm_runtime_t rt;
    wasm_module_t* m;
    size_t i;

    wasm_init(&rt);
    m = wasm_load(&rt, bytes, sizeof(bytes));
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    for (i = 0; m && i < COUNTOF(names); i++) {
        wasm_test_thread_t thread;
        wasm_test_thread_start_t start;
        wasm_value_t arg = wasm_i32(1);

        start.fn = wasm_test_interrupt_later;
        start.arg = &rt;
        if (wasm_test_thread_spawn(&thread, &start)) {
            CHECK(t, wasm_call(m, names[i], &arg, 1, NULL, 0) == WASM_ERR_INTERRUPTED);
            wasm_test_thread_join(thread);
            wasm_runtime_cancel(&rt);
        }
        arg = wasm_i32(0);
        WASM_CHECK_OK(t, wasm_call(m, names[i], &arg, 1, NULL, 0));
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
}
#endif

/* (module
     (type $f (func (param i32) (result i32)))
     (memory (export "memory") 1)
     (data (i32.const 0) "\0a")
     (table (export "table") 2 funcref)
     (func (export "peek") (type $f) (i32.load8_u (local.get 0)))
     (func (export "half") (param f64) (result f64) (f64.mul (local.get 0) (f64.const 0.5)))
     (func (export "grow") (type $f) (drop (memory.grow (local.get 0))) (i32.store8 (i32.const 65536) (i32.const 7)) (memory.size))
     (func (export "pong") (type $f)
       (if (i32.eqz (local.get 0)) (then (return (i32.load8_u (i32.const 0)))))
       (return_call_indirect (type $f) (i32.sub (local.get 0) (i32.const 1)) (i32.const 0)))
     (func (export "fail") (type $f) (i32.load8_u offset=1 (i32.const 65535)))
   ) */
static const uint8_t wasm_test_run_a_sections[] = {
    0x01, 0x0B, 0x02, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x60, 0x01, 0x7C, 0x01, 0x7C, 0x03, 0x06, 0x05, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x04, 0x04, 0x01, 0x70, 0x00, 0x02, 0x05, 0x03, 0x01, 0x00, 0x01, 0x07, 0x35,
    0x07, 0x06, 0x6D, 0x65, 0x6D, 0x6F, 0x72, 0x79, 0x02, 0x00, 0x05, 0x74, 0x61, 0x62, 0x6C, 0x65, 0x01,
    0x00, 0x04, 0x70, 0x65, 0x65, 0x6B, 0x00, 0x00, 0x04, 0x68, 0x61, 0x6C, 0x66, 0x00, 0x01, 0x04, 0x67,
    0x72, 0x6F, 0x77, 0x00, 0x02, 0x04, 0x70, 0x6F, 0x6E, 0x67, 0x00, 0x03, 0x04, 0x66, 0x61, 0x69, 0x6C,
    0x00, 0x04, 0x0A, 0x4E, 0x05, 0x07, 0x00, 0x20, 0x00, 0x2D, 0x00, 0x00, 0x0B, 0x0E, 0x00, 0x20, 0x00,
    0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xE0, 0x3F, 0xA2, 0x0B, 0x12, 0x00, 0x20, 0x00, 0x40, 0x00,
    0x1A, 0x41, 0x80, 0x80, 0x04, 0x41, 0x07, 0x3A, 0x00, 0x00, 0x3F, 0x00, 0x0B, 0x18, 0x00, 0x20, 0x00,
    0x45, 0x04, 0x40, 0x41, 0x00, 0x2D, 0x00, 0x00, 0x0F, 0x0B, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x41, 0x00,
    0x13, 0x00, 0x00, 0x0B, 0x09, 0x00, 0x41, 0xFF, 0xFF, 0x03, 0x2D, 0x00, 0x01, 0x0B, 0x0B, 0x07, 0x01,
    0x00, 0x41, 0x00, 0x0B, 0x01, 0x0A,
};

/* (module
     (type $f (func (param i32) (result i32)))
     (import "a" "table" (table 2 funcref))
     (import "a" "peek" (func $peek (type $f)))
     (import "a" "half" (func $half (param f64) (result f64)))
     (import "a" "grow" (func $grow (type $f)))
     (import "a" "pong" (func $pong (type $f)))
     (import "a" "fail" (func $fail (type $f)))
     (memory 1)
     (data (i32.const 0) "\14")
     (elem (i32.const 0) $ping $peek)
     (func $own (result i32) (i32.load8_u (i32.const 0)))
     (func $ping (type $f)
       (if (i32.eqz (local.get 0)) (then (return (call $own))))
       (return_call $pong (i32.sub (local.get 0) (i32.const 1))))
     (func (export "both") (type $f)
       (i32.add (i32.mul (call $own) (i32.const 10000)) (i32.add (i32.mul (call $peek (local.get 0)) (i32.const 100)) (call $own))))
     (func (export "both-indirect") (type $f)
       (i32.add (i32.mul (call_indirect (type $f) (local.get 0) (i32.const 1)) (i32.const 100)) (i32.load8_u (local.get 0))))
     (func (export "bounce") (type $f) (i32.add (i32.mul (call $ping (local.get 0)) (i32.const 100)) (call $own)))
     (func (export "halves") (type $f)
       (i32.trunc_f64_s (f64.add (call $half (f64.convert_i32_s (local.get 0))) (f64.mul (call $half (f64.const 8)) (f64.const 100)))))
     (func (export "grow") (type $f) (i32.add (i32.mul (call $grow (local.get 0)) (i32.const 100)) (memory.size)))
     (func (export "fail") (type $f) (i32.add (i32.const 1) (call $fail (local.get 0))))
   ) */
static const uint8_t wasm_test_run_b_sections[] = {
    0x01, 0x0F, 0x03, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x60, 0x01, 0x7C, 0x01, 0x7C, 0x60, 0x00, 0x01, 0x7F,
    0x02, 0x3A, 0x06, 0x01, 0x61, 0x05, 0x74, 0x61, 0x62, 0x6C, 0x65, 0x01, 0x70, 0x00, 0x02, 0x01, 0x61,
    0x04, 0x70, 0x65, 0x65, 0x6B, 0x00, 0x00, 0x01, 0x61, 0x04, 0x68, 0x61, 0x6C, 0x66, 0x00, 0x01, 0x01,
    0x61, 0x04, 0x67, 0x72, 0x6F, 0x77, 0x00, 0x00, 0x01, 0x61, 0x04, 0x70, 0x6F, 0x6E, 0x67, 0x00, 0x00,
    0x01, 0x61, 0x04, 0x66, 0x61, 0x69, 0x6C, 0x00, 0x00, 0x03, 0x09, 0x08, 0x02, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x05, 0x03, 0x01, 0x00, 0x01, 0x07, 0x38, 0x06, 0x04, 0x62, 0x6F, 0x74, 0x68, 0x00,
    0x07, 0x0D, 0x62, 0x6F, 0x74, 0x68, 0x2D, 0x69, 0x6E, 0x64, 0x69, 0x72, 0x65, 0x63, 0x74, 0x00, 0x08,
    0x06, 0x62, 0x6F, 0x75, 0x6E, 0x63, 0x65, 0x00, 0x09, 0x06, 0x68, 0x61, 0x6C, 0x76, 0x65, 0x73, 0x00,
    0x0A, 0x04, 0x67, 0x72, 0x6F, 0x77, 0x00, 0x0B, 0x04, 0x66, 0x61, 0x69, 0x6C, 0x00, 0x0C, 0x09, 0x08,
    0x01, 0x00, 0x41, 0x00, 0x0B, 0x02, 0x06, 0x00, 0x0A, 0x8B, 0x01, 0x08, 0x07, 0x00, 0x41, 0x00, 0x2D,
    0x00, 0x00, 0x0B, 0x12, 0x00, 0x20, 0x00, 0x45, 0x04, 0x40, 0x10, 0x05, 0x0F, 0x0B, 0x20, 0x00, 0x41,
    0x01, 0x6B, 0x12, 0x03, 0x0B, 0x15, 0x00, 0x10, 0x05, 0x41, 0x90, 0xCE, 0x00, 0x6C, 0x20, 0x00, 0x10,
    0x00, 0x41, 0xE4, 0x00, 0x6C, 0x10, 0x05, 0x6A, 0x6A, 0x0B, 0x13, 0x00, 0x20, 0x00, 0x41, 0x01, 0x11,
    0x00, 0x00, 0x41, 0xE4, 0x00, 0x6C, 0x20, 0x00, 0x2D, 0x00, 0x00, 0x6A, 0x0B, 0x0D, 0x00, 0x20, 0x00,
    0x10, 0x06, 0x41, 0xE4, 0x00, 0x6C, 0x10, 0x05, 0x6A, 0x0B, 0x1E, 0x00, 0x20, 0x00, 0xB7, 0x10, 0x01,
    0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x40, 0x10, 0x01, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x59, 0x40, 0xA2, 0xA0, 0xAA, 0x0B, 0x0D, 0x00, 0x20, 0x00, 0x10, 0x02, 0x41, 0xE4, 0x00, 0x6C,
    0x3F, 0x00, 0x6A, 0x0B, 0x09, 0x00, 0x41, 0x01, 0x20, 0x00, 0x10, 0x04, 0x6A, 0x0B, 0x0B, 0x07, 0x01,
    0x00, 0x41, 0x00, 0x0B, 0x01, 0x14,
};

TEST(test_run_calls_across_modules_switch_memories) {
    static const struct {
        const char* name;
        int32_t arg;
        wasm_error_t err;
        int32_t expected;
    } cases[] = {
        { "both", 0, WASM_OK, 201020 },     { "both-indirect", 0, WASM_OK, 1020 }, { "bounce", 0, WASM_OK, 2020 },
        { "bounce", 1, WASM_OK, 1020 },     { "bounce", 10000, WASM_OK, 2020 },    { "bounce", 10001, WASM_OK, 1020 },
        { "halves", 6, WASM_OK, 403 },      { "fail", 0, WASM_ERR_OUT_OF_BOUNDS, 0 }, { "grow", 2, WASM_OK, 301 },
        { "both", 0, WASM_OK, 201020 },     { "fail", 0, WASM_OK, 8 },
    };
    wasm_config_t cfg;
    wasm_runtime_t rt;
    wasm_module_t* a;
    wasm_module_t* b = NULL;
    size_t i;

    wasm_config_default(&cfg);
    cfg.max_call_depth = 8;
    wasm_init_config(&rt, &cfg);
    a = wasm_test_load_sections(&rt, wasm_test_run_a_sections, sizeof(wasm_test_run_a_sections));
    CHECK_MSG(t, a != NULL, "%s", rt.error_msg);
    if (a) {
        WASM_CHECK_OK(t, wasm_register_module(&rt, "a", a));
        b = wasm_test_load_sections(&rt, wasm_test_run_b_sections, sizeof(wasm_test_run_b_sections));
        CHECK_MSG(t, b != NULL, "%s", rt.error_msg);
    }
    for (i = 0; b && i < COUNTOF(cases); i++) {
        wasm_value_t arg = wasm_i32(cases[i].arg);
        wasm_value_t result = wasm_i32(0);
        wasm_error_t err = wasm_call(b, cases[i].name, &arg, 1, &result, 1);

        CHECK_MSG(t, err == cases[i].err && result.of.i32 == cases[i].expected, "%s(%d): got %d, %d: %s",
                  cases[i].name, (int)cases[i].arg, (int)err, (int)result.of.i32, rt.error_msg);
        if (err != WASM_OK) {
            wasm_module_t* module = NULL;

            WASM_CHECK_I32(t, wasm_runtime_call_depth(&rt), 2);
            WASM_CHECK_OK(t, wasm_runtime_call_frame(&rt, 0, &module, NULL, NULL));
            CHECK(t, module == a);
            WASM_CHECK_OK(t, wasm_runtime_call_frame(&rt, 1, &module, NULL, NULL));
            CHECK(t, module == b);
        }
    }
    if (b) {
        wasm_value_t arg = wasm_i32(0);
        wasm_value_t result;

        wasm_module_free(a);
        CHECK(t, wasm_call(b, "both", &arg, 1, &result, 1) == WASM_ERR_TRAP);
        CHECK(t, strstr(rt.error_msg, "freed module") != NULL);
        a = NULL;
    }
    wasm_module_free(b);
    wasm_module_free(a);
    wasm_destroy(&rt);
}

/* (module
     (type (struct (field i32)))
     (import "host" "make" (func $make (param i32) (result anyref)))
     (import "host" "collect" (func $collect))
     (import "host" "sum" (func $sum (param anyref anyref anyref anyref) (result i32)))
     (global $g (mut anyref) (ref.null any))
     (func $run (export "run") (param $depth i32) (result i32) (local $a anyref)
       (if (i32.eqz (local.get $depth)) (then (call $collect) (return (i32.const 0))))
       (local.set $a (call $make (i32.const 1)))
       (global.set $g (call $make (i32.const 20)))
       (local.get $a) (global.get $g) (call $make (i32.const 300)) (ref.null any)
       (local.set $a (ref.null any))
       (global.set $g (local.get $a))
       (drop (call $run (i32.sub (local.get $depth) (i32.const 1))))
       (call $collect)
       (call $sum))) */
static const uint8_t wasm_test_run_refs_sections[] = {
    0x01, 0x1A, 0x05, 0x5F, 0x01, 0x7F, 0x00, 0x60, 0x01, 0x7F, 0x01, 0x6E, 0x60, 0x00, 0x00, 0x60, 0x04,
    0x6E, 0x6E, 0x6E, 0x6E, 0x01, 0x7F, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x02, 0x27, 0x03, 0x04, 0x68, 0x6F,
    0x73, 0x74, 0x04, 0x6D, 0x61, 0x6B, 0x65, 0x00, 0x01, 0x04, 0x68, 0x6F, 0x73, 0x74, 0x07, 0x63, 0x6F,
    0x6C, 0x6C, 0x65, 0x63, 0x74, 0x00, 0x02, 0x04, 0x68, 0x6F, 0x73, 0x74, 0x03, 0x73, 0x75, 0x6D, 0x00,
    0x03, 0x03, 0x02, 0x01, 0x04, 0x06, 0x06, 0x01, 0x6E, 0x01, 0xD0, 0x6E, 0x0B, 0x07, 0x07, 0x01, 0x03,
    0x72, 0x75, 0x6E, 0x00, 0x03, 0x0A, 0x3C, 0x01, 0x3A, 0x01, 0x01, 0x6E, 0x20, 0x00, 0x45, 0x04, 0x40,
    0x10, 0x01, 0x41, 0x00, 0x0F, 0x0B, 0x41, 0x01, 0x10, 0x00, 0x21, 0x01, 0x41, 0x14, 0x10, 0x00, 0x24,
    0x00, 0x20, 0x01, 0x23, 0x00, 0x41, 0xAC, 0x02, 0x10, 0x00, 0xD0, 0x6E, 0xD0, 0x6E, 0x21, 0x01, 0x20,
    0x01, 0x24, 0x00, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x10, 0x03, 0x1A, 0x10, 0x01, 0x10, 0x02, 0x0B,
};

static wasm_error_t wasm_test_run_make(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                       wasm_value_t* results, uint32_t num_results, void* userdata) {
    (void)num_args;
    (void)num_results;
    (void)userdata;
    return wasm_struct_new(mod, 0, args, 1, results);
}

static wasm_error_t wasm_test_run_collect(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                          wasm_value_t* results, uint32_t num_results, void* userdata) {
    (void)args;
    (void)num_args;
    (void)results;
    (void)num_results;
    (void)userdata;
    wasm_gc_collect(wasm_module_runtime(mod));
    return WASM_OK;
}

static wasm_error_t wasm_test_run_sum(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                      wasm_value_t* results, uint32_t num_results, void* userdata) {
    uint32_t i;

    (void)num_results;
    (void)userdata;
    results[0] = wasm_i32(0);
    for (i = 0; i + 1u < num_args; i++) {
        wasm_value_t field;
        wasm_error_t err = wasm_struct_get_field(mod, args[i], 0, &field);

        if (err != WASM_OK) return err;
        results[0].of.i32 += field.of.i32;
    }
    return args[num_args - 1u].of.gc_ref == 0 ? WASM_OK : WASM_ERR_TRAP;
}

TEST(test_run_collections_find_references_in_frames) {
    static const wasm_valtype_t i32_type[1] = { WASM_TYPE_I32 };
    static const wasm_valtype_t refs[4] = { WASM_TYPE_ANYREF, WASM_TYPE_ANYREF, WASM_TYPE_ANYREF, WASM_TYPE_ANYREF };
    wasm_import_t imports[3];
    wasm_runtime_t rt;
    wasm_module_t* m;
    int32_t depth;
    size_t i;

    memset(imports, 0, sizeof(imports));
    imports[0].name = "make";
    imports[0].type.num_params = 1;
    imports[0].type.params = (wasm_valtype_t*)i32_type;
    imports[0].type.num_results = 1;
    imports[0].type.results = (wasm_valtype_t*)refs;
    imports[0].func = wasm_test_run_make;
    imports[1].name = "collect";
    imports[1].func = wasm_test_run_collect;
    imports[2].name = "sum";
    imports[2].type.num_params = 4;
    imports[2].type.params = (wasm_valtype_t*)refs;
    imports[2].type.num_results = 1;
    imports[2].type.results = (wasm_valtype_t*)i32_type;
    imports[2].func = wasm_test_run_sum;
    wasm_init(&rt);
    for (i = 0; i < COUNTOF(imports); i++) {
        imports[i].module = "host";
        WASM_CHECK_OK(t, wasm_register_import(&rt, &imports[i]));
    }
    m = wasm_test_load_sections(&rt, wasm_test_run_refs_sections, sizeof(wasm_test_run_refs_sections));
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    for (depth = 1; m && depth < 5; depth++) {
        wasm_value_t arg = wasm_i32(depth);
        wasm_value_t result = wasm_i32(0);

        WASM_CHECK_OK(t, wasm_call(m, "run", &arg, 1, &result, 1));
        WASM_CHECK_I32(t, result.of.i32, 321);
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
}

/* The host side of the modules below: yield(x) answers 3x + 1, by yielding if yields is set, and interrupt() asks
 * the runtime to stop if interrupts is. */
typedef struct wasm_test_stops_host_t {
    int yields;
    int interrupts;
    int32_t answer; /* what the call that yielded last gets */
} wasm_test_stops_host_t;

static wasm_error_t wasm_test_stops_yield(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                          wasm_value_t* results, uint32_t num_results, void* userdata) {
    wasm_test_stops_host_t* host = (wasm_test_stops_host_t*)userdata;

    (void)mod;
    (void)num_args;
    (void)num_results;
    host->answer = (int32_t)((uint32_t)args[0].of.i32 * 3u + 1u);
    results[0] = wasm_i32(host->answer);
    return host->yields ? WASM_YIELD : WASM_OK;
}

static wasm_error_t wasm_test_stops_interrupt(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                              wasm_value_t* results, uint32_t num_results, void* userdata) {
    const wasm_test_stops_host_t* host = (const wasm_test_stops_host_t*)userdata;

    (void)args;
    (void)num_args;
    (void)results;
    (void)num_results;
    if (host->interrupts) wasm_runtime_interrupt(wasm_module_runtime(mod));
    return WASM_OK;
}

static wasm_error_t wasm_test_stops_read(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                         wasm_value_t* results, uint32_t num_results, void* userdata) {
    (void)num_args;
    (void)num_results;
    (void)userdata;
    return wasm_struct_get_field(mod, args[0], 0, &results[0]);
}

static wasm_error_t wasm_test_stops_flip(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                         wasm_value_t* results, uint32_t num_results, void* userdata) {
    uint32_t i;

    (void)mod;
    (void)num_args;
    (void)num_results;
    (void)userdata;
    results[0].type = WASM_TYPE_V128;
    for (i = 0; i < 16; i++) results[0].of.v128[i] = args[0].of.v128[15u - i];
    return WASM_OK;
}

static void wasm_test_stops_bind(test_ctx* t, wasm_runtime_t* rt, const char* name, wasm_valtype_t param,
                                 wasm_valtype_t result, wasm_host_func_t func) {
    wasm_import_t imp;

    memset(&imp, 0, sizeof(imp));
    imp.module = "h";
    imp.name = name;
    imp.type.num_params = 1;
    imp.type.params = &param;
    imp.type.num_results = 1;
    imp.type.results = &result;
    imp.func = func;
    WASM_CHECK_OK(t, wasm_register_import(rt, &imp));
}

/* Returns a runtime with host's functions registered. */
static wasm_runtime_t* wasm_test_stops_runtime(test_ctx* t, wasm_test_stops_host_t* host, int meter_fuel) {
    wasm_runtime_t* rt;
    wasm_config_t cfg;

    memset(host, 0, sizeof(*host));
    wasm_config_default(&cfg);
    cfg.max_function_locals = 0;
    cfg.max_stack_values = 1u << 20;
    cfg.initial_gc_heap_size = 16384;
    cfg.meter_fuel = meter_fuel;
    rt = wasm_runtime_new(&wasm_test_allocator, &cfg);
    if (!rt) abort();
    wasm_test_stops_bind(t, rt, "make", WASM_TYPE_I32, WASM_TYPE_ANYREF, wasm_test_run_make);
    wasm_test_stops_bind(t, rt, "read", WASM_TYPE_ANYREF, WASM_TYPE_I32, wasm_test_stops_read);
    wasm_test_stops_bind(t, rt, "flip", WASM_TYPE_V128, WASM_TYPE_V128, wasm_test_stops_flip);
    WASM_CHECK_OK(t, wasm_bind_host_func(rt, "h", "yield", "i(i)", wasm_test_stops_yield, host));
    WASM_CHECK_OK(t, wasm_bind_host_func(rt, "h", "interrupt", "()", wasm_test_stops_interrupt, host));
    return rt;
}

/* How often a call stopped, for each reason. */
typedef struct wasm_test_stops_t {
    uint32_t fuel;
    uint32_t yields;
    uint32_t interrupts;
} wasm_test_stops_t;

/* Calls name with step units of fuel at a time, or without setting any if step is 0, and collects garbage at every
 * stop; returns the fuel the call used. */
static uint64_t wasm_test_stops_run(test_ctx* t, wasm_module_t* m, wasm_test_stops_host_t* host, const char* name,
                                    int32_t arg, uint64_t step, wasm_test_stops_t* stops, int32_t* out) {
    wasm_runtime_t* rt = wasm_module_runtime(m);
    wasm_value_t arg_value = wasm_i32(arg);
    wasm_value_t result = wasm_i32(-1);
    uint64_t used = 0;
    wasm_error_t err;

    memset(stops, 0, sizeof(*stops));
    if (step) WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, step));
    err = wasm_call(m, name, &arg_value, 1, &result, 1);
    while (wasm_runtime_suspended(rt) != WASM_OK) {
        wasm_value_t answer = wasm_i32(host->answer);
        int yielded = err == WASM_YIELD;

        if (wasm_runtime_suspended(rt) != err || stops->fuel > 1000000u) break;
        stops->fuel += err == WASM_ERR_OUT_OF_FUEL;
        stops->yields += yielded;
        stops->interrupts += err == WASM_ERR_INTERRUPTED;
        wasm_gc_collect(rt);
        if (step) {
            used += step - wasm_runtime_fuel(rt);
            WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, step));
        }
        err = wasm_runtime_resume(rt, yielded ? &answer : NULL, yielded ? 1 : 0, &result, 1);
    }
    CHECK_MSG(t, err == WASM_OK, "%s in steps of %u: %s", name, (unsigned)step, rt->error_msg);
    CHECK(t, wasm_runtime_suspended(rt) == WASM_OK && rt->exec->sp == 0 && rt->exec->call_frame_sp == 0);
    *out = result.of.i32;
    return used + (step ? step - wasm_runtime_fuel(rt) : 0u);
}

/* (module
     (type $s (struct (field i32)))
     (type $i (func (param i32) (result i32)))
     (import "h" "yield" (func $yield (type $i)))
     (import "h" "interrupt" (func $interrupt))
     (import "h" "make" (func $make (param i32) (result anyref)))
     (import "h" "read" (func $read (param anyref) (result i32)))
     (memory (export "memory") 1 200)
     (table 4 funcref)
     (elem (i32.const 0) $leaf $yield)
     (func $leaf (type $i) (i32.add (local.get 0) (i32.const 1)))
     (func (export "switch") (param $n i32) (result i32) (local $x i32)
       (loop $l
         (block $c
           (block $b
             (block $a (br_table $a $b $c (i32.rem_u (local.get $n) (i32.const 4))))
             (local.set $x (i32.add (local.get $x) (i32.const 1)))
             (br $c))
           (local.set $x (i32.mul (local.get $x) (i32.const 3))))
         (if (i32.and (local.get $n) (i32.const 8))
           (then (local.set $x (i32.xor (local.get $x) (local.get $n))))
           (else (nop)))
         (local.set $n (i32.sub (local.get $n) (i32.const 1)))
         (br_if $l (i32.gt_s (local.get $n) (i32.const 0))))
       (local.get $x))
     (func (export "calls") (param $n i32) (result i32) (local $x i32)
       (loop $l
         (local.set $x (i32.add (call $leaf (local.get $x)) (call_indirect (type $i) (local.get $n) (i32.const 0))))
         (br_if $l (local.tee $n (i32.sub (local.get $n) (i32.const 1)))))
       (local.get $x))
     (func $count (param i32 i32) (result i32)
       (if (result i32) (local.get 0)
         (then (return_call $count (i32.sub (local.get 0) (i32.const 1)) (i32.add (local.get 1) (local.get 0))))
         (else (local.get 1))))
     (func (export "tail") (param i32) (result i32) (i32.add (call $count (local.get 0) (i32.const 0)) (i32.const 1)))
     (func $tail-yield (type $i) (return_call $yield (i32.add (local.get 0) (i32.const 10))))
     (func $tail-yield-indirect (type $i) (return_call_indirect (type $i) (local.get 0) (i32.const 1)))
     (func (export "yields") (param $n i32) (result i32) (local $x i32)
       (loop $l
         (local.set $x
           (i32.add
             (i32.add (i32.mul (local.get $x) (i32.const 3)) (call $yield (local.get $n)))
             (i32.add (call $tail-yield (local.get $n)) (call $tail-yield-indirect (local.get $x)))))
         (br_if $l (local.tee $n (i32.sub (local.get $n) (i32.const 1)))))
       (local.get $x))
     (func (export "bulk") (param $n i32) (result i32)
       (memory.fill (i32.const 100) (i32.const 7) (local.get $n))
       (memory.copy (i32.const 20000) (i32.const 90) (local.get $n))
       (memory.fill (i32.const 0) (i32.const 0) (i32.const 64))
       (memory.copy (i32.const 64) (i32.const 20064) (i32.const 64))
       (memory.fill (i32.const 128) (i32.const 1) (i32.const 64))
       (drop (memory.grow (i32.const 1)))
       (i32.add (memory.grow (i32.const 100000))
         (i32.add (i32.load (i32.const 127)) (i32.load (i32.add (local.get $n) (i32.const 19990))))))
     (func (export "fill") (param $n i32) (result i32)
       (memory.fill (i32.const 0) (i32.const 9) (local.get $n)) (i32.load8_u (i32.const 5)))
     (func (export "refs") (param $n i32) (result i32) (local $a anyref) (local $e externref) (local $f funcref) (local $i i32)
       (local.set $a (call $make (local.get $n)))
       (local.set $f (ref.func $leaf))
       (call $make (i32.const 100))
       (call $make (i32.const 1000))
       (loop $l (param anyref) (result anyref)
         (local.set $a (select (result anyref) (local.get $a) (call $make (i32.const 5)) (ref.is_null (local.get $e))))
         (drop)
         (call $make (i32.add (local.get $i) (i32.const 2000)))
         (local.set $i (i32.add (local.get $i) (i32.const 1)))
         (call $interrupt)
         (drop (call $yield (i32.const 1)))
         (br_if $l (i32.lt_s (local.get $i) (local.get $n))))
       (call $read) (local.set $i)
       (call $read) (local.get $i) (i32.add) (local.set $i)
       (i32.add (local.get $i) (i32.add (call $read (local.get $a)) (ref.is_null (local.get $f)))))
) */
static const uint8_t wasm_test_stops_sections[] = {
    0x01, 0x22, 0x07, 0x5F, 0x01, 0x7F, 0x00, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x60, 0x00, 0x00, 0x60, 0x01,
    0x7F, 0x01, 0x6E, 0x60, 0x01, 0x6E, 0x01, 0x7F, 0x60, 0x02, 0x7F, 0x7F, 0x01, 0x7F, 0x60, 0x01, 0x6E,
    0x01, 0x6E, 0x02, 0x2B, 0x04, 0x01, 0x68, 0x05, 0x79, 0x69, 0x65, 0x6C, 0x64, 0x00, 0x01, 0x01, 0x68,
    0x09, 0x69, 0x6E, 0x74, 0x65, 0x72, 0x72, 0x75, 0x70, 0x74, 0x00, 0x02, 0x01, 0x68, 0x04, 0x6D, 0x61,
    0x6B, 0x65, 0x00, 0x03, 0x01, 0x68, 0x04, 0x72, 0x65, 0x61, 0x64, 0x00, 0x04, 0x03, 0x0C, 0x0B, 0x01,
    0x01, 0x01, 0x05, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x04, 0x04, 0x01, 0x70, 0x00, 0x04, 0x05,
    0x05, 0x01, 0x01, 0x01, 0xC8, 0x01, 0x07, 0x40, 0x08, 0x06, 0x6D, 0x65, 0x6D, 0x6F, 0x72, 0x79, 0x02,
    0x00, 0x06, 0x73, 0x77, 0x69, 0x74, 0x63, 0x68, 0x00, 0x05, 0x05, 0x63, 0x61, 0x6C, 0x6C, 0x73, 0x00,
    0x06, 0x04, 0x74, 0x61, 0x69, 0x6C, 0x00, 0x08, 0x06, 0x79, 0x69, 0x65, 0x6C, 0x64, 0x73, 0x00, 0x0B,
    0x04, 0x62, 0x75, 0x6C, 0x6B, 0x00, 0x0C, 0x04, 0x66, 0x69, 0x6C, 0x6C, 0x00, 0x0D, 0x04, 0x72, 0x65,
    0x66, 0x73, 0x00, 0x0E, 0x09, 0x08, 0x01, 0x00, 0x41, 0x00, 0x0B, 0x02, 0x04, 0x00, 0x0A, 0xA5, 0x03,
    0x0B, 0x07, 0x00, 0x20, 0x00, 0x41, 0x01, 0x6A, 0x0B, 0x4B, 0x01, 0x01, 0x7F, 0x03, 0x40, 0x02, 0x40,
    0x02, 0x40, 0x02, 0x40, 0x20, 0x00, 0x41, 0x04, 0x70, 0x0E, 0x02, 0x00, 0x01, 0x02, 0x0B, 0x20, 0x01,
    0x41, 0x01, 0x6A, 0x21, 0x01, 0x0C, 0x01, 0x0B, 0x20, 0x01, 0x41, 0x03, 0x6C, 0x21, 0x01, 0x0B, 0x20,
    0x00, 0x41, 0x08, 0x71, 0x04, 0x40, 0x20, 0x01, 0x20, 0x00, 0x73, 0x21, 0x01, 0x05, 0x01, 0x0B, 0x20,
    0x00, 0x41, 0x01, 0x6B, 0x21, 0x00, 0x20, 0x00, 0x41, 0x00, 0x4A, 0x0D, 0x00, 0x0B, 0x20, 0x01, 0x0B,
    0x20, 0x01, 0x01, 0x7F, 0x03, 0x40, 0x20, 0x01, 0x10, 0x04, 0x20, 0x00, 0x41, 0x00, 0x11, 0x01, 0x00,
    0x6A, 0x21, 0x01, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x22, 0x00, 0x0D, 0x00, 0x0B, 0x20, 0x01, 0x0B, 0x16,
    0x00, 0x20, 0x00, 0x04, 0x7F, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x20, 0x01, 0x20, 0x00, 0x6A, 0x12, 0x07,
    0x05, 0x20, 0x01, 0x0B, 0x0B, 0x0B, 0x00, 0x20, 0x00, 0x41, 0x00, 0x10, 0x07, 0x41, 0x01, 0x6A, 0x0B,
    0x09, 0x00, 0x20, 0x00, 0x41, 0x0A, 0x6A, 0x12, 0x00, 0x0B, 0x09, 0x00, 0x20, 0x00, 0x41, 0x01, 0x13,
    0x01, 0x00, 0x0B, 0x28, 0x01, 0x01, 0x7F, 0x03, 0x40, 0x20, 0x01, 0x41, 0x03, 0x6C, 0x20, 0x00, 0x10,
    0x00, 0x6A, 0x20, 0x00, 0x10, 0x09, 0x20, 0x01, 0x10, 0x0A, 0x6A, 0x6A, 0x21, 0x01, 0x20, 0x00, 0x41,
    0x01, 0x6B, 0x22, 0x00, 0x0D, 0x00, 0x0B, 0x20, 0x01, 0x0B, 0x59, 0x00, 0x41, 0xE4, 0x00, 0x41, 0x07,
    0x20, 0x00, 0xFC, 0x0B, 0x00, 0x41, 0xA0, 0x9C, 0x01, 0x41, 0xDA, 0x00, 0x20, 0x00, 0xFC, 0x0A, 0x00,
    0x00, 0x41, 0x00, 0x41, 0x00, 0x41, 0xC0, 0x00, 0xFC, 0x0B, 0x00, 0x41, 0xC0, 0x00, 0x41, 0xE0, 0x9C,
    0x01, 0x41, 0xC0, 0x00, 0xFC, 0x0A, 0x00, 0x00, 0x41, 0x80, 0x01, 0x41, 0x01, 0x41, 0xC0, 0x00, 0xFC,
    0x0B, 0x00, 0x41, 0x01, 0x40, 0x00, 0x1A, 0x41, 0xA0, 0x8D, 0x06, 0x40, 0x00, 0x41, 0xFF, 0x00, 0x28,
    0x02, 0x00, 0x20, 0x00, 0x41, 0x96, 0x9C, 0x01, 0x6A, 0x28, 0x02, 0x00, 0x6A, 0x6A, 0x0B, 0x10, 0x00,
    0x41, 0x00, 0x41, 0x09, 0x20, 0x00, 0xFC, 0x0B, 0x00, 0x41, 0x05, 0x2D, 0x00, 0x00, 0x0B, 0x63, 0x04,
    0x01, 0x6E, 0x01, 0x6F, 0x01, 0x70, 0x01, 0x7F, 0x20, 0x00, 0x10, 0x02, 0x21, 0x01, 0xD2, 0x04, 0x21,
    0x03, 0x41, 0xE4, 0x00, 0x10, 0x02, 0x41, 0xE8, 0x07, 0x10, 0x02, 0x03, 0x06, 0x20, 0x01, 0x41, 0x05,
    0x10, 0x02, 0x20, 0x02, 0xD1, 0x1C, 0x01, 0x6E, 0x21, 0x01, 0x1A, 0x20, 0x04, 0x41, 0xD0, 0x0F, 0x6A,
    0x10, 0x02, 0x20, 0x04, 0x41, 0x01, 0x6A, 0x21, 0x04, 0x10, 0x01, 0x41, 0x01, 0x10, 0x00, 0x1A, 0x20,
    0x04, 0x20, 0x00, 0x48, 0x0D, 0x00, 0x0B, 0x10, 0x03, 0x21, 0x04, 0x10, 0x03, 0x20, 0x04, 0x6A, 0x21,
    0x04, 0x20, 0x04, 0x20, 0x01, 0x10, 0x03, 0x20, 0x03, 0xD1, 0x6A, 0x6A, 0x0B,
};

/* Checks that calls of name on m, an instance in a runtime that meters fuel, return expected and use the same fuel
 * whether or not they are stopped, for any reason. */
static void wasm_test_stops_check(test_ctx* t, wasm_module_t* m, wasm_test_stops_host_t* host, const char* name,
                                  int32_t arg, int32_t expected) {
    static const uint64_t steps[] = { 1, 2, 3, 7, 1000 };
    wasm_test_stops_t stops;
    int32_t result;
    uint64_t used;
    size_t i;

    host->yields = 0;
    host->interrupts = 0;
    used = wasm_test_stops_run(t, m, host, name, arg, UINT64_C(1) << 40, &stops, &result);
    CHECK_MSG(t, result == expected, "%s(%d): expected %d, got %d", name, (int)arg, (int)expected, (int)result);
    CHECK(t, stops.fuel == 0 && stops.yields == 0 && stops.interrupts == 0);
    for (i = 0; i < 2 * COUNTOF(steps); i++) {
        uint64_t step = steps[i / 2u];
        uint64_t step_used;

        host->yields = (int)(i % 2u);
        host->interrupts = (int)(i % 2u);
        step_used = wasm_test_stops_run(t, m, host, name, arg, step, &stops, &result);
        CHECK_MSG(t, result == expected, "%s(%d) in steps of %u: expected %d, got %d", name, (int)arg, (unsigned)step,
                  (int)expected, (int)result);
        CHECK_MSG(t, step_used == used, "%s(%d) in steps of %u used %llu units, not %llu", name, (int)arg,
                  (unsigned)step, (unsigned long long)step_used, (unsigned long long)used);
        CHECK(t, step > 1 || stops.fuel > 0);
    }
    host->yields = 0;
    host->interrupts = 0;
}

TEST(test_run_stops_change_neither_results_nor_fuel) {
    static const struct {
        const char* name;
        int32_t arg;
    } cases[] = { { "switch", 30 }, { "calls", 1 }, { "calls", 40 },   { "tail", 50 }, { "yields", 6 },
                  { "bulk", 6000 }, { "bulk", 640 }, { "fill", 60000 }, { "refs", 1 },  { "refs", 12 } };
    int source;

    for (source = 0; source < 2; source++) { /* whether the runtime that compiled the module meters fuel */
        wasm_builder_t mod = { 0 };
        wasm_test_stops_host_t hosts[2];
        wasm_runtime_t* rts[2];
        wasm_module_t* instances[2];
        wasm_module_t* compiled;
        size_t i;
        int k;

        emit_header(&mod);
        emit_bytes(&mod, wasm_test_stops_sections, sizeof(wasm_test_stops_sections));
        for (k = 0; k < 2; k++) rts[k] = wasm_test_stops_runtime(t, &hosts[k], k);
        compiled = wasm_compile(rts[source], mod.buf, mod.len);
        CHECK_MSG(t, compiled != NULL, "%s", wasm_runtime_error_message(rts[source]));
        for (k = 0; k < 2; k++) {
            instances[k] = compiled ? wasm_instantiate(rts[k], compiled, NULL) : NULL;
            CHECK_MSG(t, instances[k] != NULL, "%s", wasm_runtime_error_message(rts[k]));
        }
        wasm_module_free(compiled);
        for (i = 0; instances[0] && instances[1] && i < COUNTOF(cases); i++) {
            wasm_test_stops_t stops;
            int32_t expected;
            int32_t result;

            wasm_test_stops_run(t, instances[0], &hosts[0], cases[i].name, cases[i].arg, 0, &stops, &expected);
            hosts[0].yields = 1;
            hosts[0].interrupts = 1;
            wasm_test_stops_run(t, instances[0], &hosts[0], cases[i].name, cases[i].arg, 0, &stops, &result);
            WASM_CHECK_I32(t, result, expected);
            hosts[0].yields = 0;
            hosts[0].interrupts = 0;
            wasm_test_stops_check(t, instances[1], &hosts[1], cases[i].name, cases[i].arg, expected);
        }
        for (k = 0; k < 2; k++) {
            wasm_module_free(instances[k]);
            wasm_runtime_free(rts[k]);
        }
    }
}

TEST(test_run_a_large_charge_is_paid_before_the_instruction_runs) {
    wasm_test_stops_host_t host;
    wasm_test_stops_t stops;
    wasm_runtime_t* rt = wasm_test_stops_runtime(t, &host, 1);
    wasm_module_t* m = wasm_test_load_sections(rt, wasm_test_stops_sections, sizeof(wasm_test_stops_sections));
    wasm_value_t arg = wasm_i32(60000);
    wasm_value_t result = wasm_i32(0);
    int32_t value;
    uint64_t whole;
    uint64_t tiny;

    CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
    if (m) {
        const uint8_t* data = wasm_memory_data(m, 0);

        whole = wasm_test_stops_run(t, m, &host, "fill", 60000, UINT64_C(1) << 40, &stops, &value);
        tiny = wasm_test_stops_run(t, m, &host, "fill", 1, UINT64_C(1) << 40, &stops, &value);
        WASM_CHECK_I64(t, (int64_t)(whole - tiny), 60000 / 64);
        wasm_memory_data(m, 0)[5] = 0;

        WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, 20));
        CHECK(t, wasm_call(m, "fill", &arg, 1, &result, 1) == WASM_ERR_OUT_OF_FUEL);
        CHECK(t, wasm_runtime_fuel(rt) == 0);
        CHECK(t, wasm_runtime_resume(rt, NULL, 0, &result, 1) == WASM_ERR_OUT_OF_FUEL);
        WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, 100));
        CHECK(t, wasm_runtime_resume(rt, NULL, 0, &result, 1) == WASM_ERR_OUT_OF_FUEL);
        CHECK(t, wasm_runtime_fuel(rt) == 0 && wasm_runtime_suspended(rt) == WASM_ERR_OUT_OF_FUEL);
        WASM_CHECK_I32(t, data[5], 0);
        WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, whole));
        WASM_CHECK_OK(t, wasm_runtime_resume(rt, NULL, 0, &result, 1));
        WASM_CHECK_I32(t, result.of.i32, 9);
        WASM_CHECK_I64(t, (int64_t)wasm_runtime_fuel(rt), 120);

        WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, 20));
        CHECK(t, wasm_call(m, "fill", &arg, 1, &result, 1) == WASM_ERR_OUT_OF_FUEL);
        wasm_runtime_cancel(rt);
        arg = wasm_i32(1);
        WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, tiny));
        WASM_CHECK_OK(t, wasm_call(m, "fill", &arg, 1, &result, 1));
        CHECK(t, wasm_runtime_fuel(rt) == 0);
    }
    wasm_module_free(m);
    wasm_runtime_free(rt);
}

/* (module
     (type $s (struct (field i32)))
     (type $i (func (param i32) (result i32)))
     (import "h" "yield" (func $yield (type $i)))
     (import "h" "interrupt" (func $interrupt))
     (import "h" "make" (func $make (param i32) (result anyref)))
     (import "h" "read" (func $read (param anyref) (result i32)))
     (memory 1)
     (func (export "wide") (param $n i32) (result i32)
       (local $a anyref) (local $x i64) (local i64 x66000) (local $b anyref) (local $y i64) (local $i i32)
       (local.set $a (call $make (local.get $n)))
       (local.set $b (call $make (i32.const 50)))
       (local.set $x (i64.const 3)) (local.set $y (i64.const 4))
       (local.get $b)
       (call $make (i32.const 1000))
       (loop $l (param anyref) (result anyref)
         (drop)
         (call $make (i32.add (local.get $i) (i32.const 2000)))
         (local.set $i (i32.add (local.get $i) (i32.const 1)))
         (memory.fill (i32.const 0) (local.get $i) (i32.mul (local.get $i) (i32.const 100)))
         (call $interrupt)
         (local.set $y (i64.add (local.get $y) (i64.extend_i32_s (call $yield (local.get $i)))))
         (br_if $l (i32.lt_s (local.get $i) (local.get $n))))
       (call $read) (local.set $i)
       (call $read) (local.get $i) (i32.add) (local.set $i)
       (i32.add (i32.add (local.get $i) (i32.wrap_i64 (i64.add (local.get $x) (local.get $y))))
         (i32.add (call $read (local.get $a)) (call $read (local.get $b)))))
)
   with 66000 where the text has the locals. */
static const uint8_t wasm_test_stops_wide_sections[] = {
    0x01, 0x1C, 0x06, 0x5F, 0x01, 0x7F, 0x00, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x60, 0x00, 0x00, 0x60, 0x01,
    0x7F, 0x01, 0x6E, 0x60, 0x01, 0x6E, 0x01, 0x7F, 0x60, 0x01, 0x6E, 0x01, 0x6E, 0x02, 0x2B, 0x04, 0x01,
    0x68, 0x05, 0x79, 0x69, 0x65, 0x6C, 0x64, 0x00, 0x01, 0x01, 0x68, 0x09, 0x69, 0x6E, 0x74, 0x65, 0x72,
    0x72, 0x75, 0x70, 0x74, 0x00, 0x02, 0x01, 0x68, 0x04, 0x6D, 0x61, 0x6B, 0x65, 0x00, 0x03, 0x01, 0x68,
    0x04, 0x72, 0x65, 0x61, 0x64, 0x00, 0x04, 0x03, 0x02, 0x01, 0x01, 0x05, 0x03, 0x01, 0x00, 0x01, 0x07,
    0x08, 0x01, 0x04, 0x77, 0x69, 0x64, 0x65, 0x00, 0x04, 0x0A, 0xA1, 0x01, 0x01, 0x9E, 0x01, 0x05, 0x01,
    0x6E, 0xD1, 0x83, 0x04, 0x7E, 0x01, 0x6E, 0x01, 0x7E, 0x01, 0x7F, 0x20, 0x00, 0x10, 0x02, 0x21, 0x01,
    0x41, 0x32, 0x10, 0x02, 0x21, 0xD3, 0x83, 0x04, 0x42, 0x03, 0x21, 0x02, 0x42, 0x04, 0x21, 0xD4, 0x83,
    0x04, 0x20, 0xD3, 0x83, 0x04, 0x41, 0xE8, 0x07, 0x10, 0x02, 0x03, 0x05, 0x1A, 0x20, 0xD5, 0x83, 0x04,
    0x41, 0xD0, 0x0F, 0x6A, 0x10, 0x02, 0x20, 0xD5, 0x83, 0x04, 0x41, 0x01, 0x6A, 0x21, 0xD5, 0x83, 0x04,
    0x41, 0x00, 0x20, 0xD5, 0x83, 0x04, 0x20, 0xD5, 0x83, 0x04, 0x41, 0xE4, 0x00, 0x6C, 0xFC, 0x0B, 0x00,
    0x10, 0x01, 0x20, 0xD4, 0x83, 0x04, 0x20, 0xD5, 0x83, 0x04, 0x10, 0x00, 0xAC, 0x7C, 0x21, 0xD4, 0x83,
    0x04, 0x20, 0xD5, 0x83, 0x04, 0x20, 0x00, 0x48, 0x0D, 0x00, 0x0B, 0x10, 0x03, 0x21, 0xD5, 0x83, 0x04,
    0x10, 0x03, 0x20, 0xD5, 0x83, 0x04, 0x6A, 0x21, 0xD5, 0x83, 0x04, 0x20, 0xD5, 0x83, 0x04, 0x20, 0x02,
    0x20, 0xD4, 0x83, 0x04, 0x7C, 0xA7, 0x6A, 0x20, 0x01, 0x10, 0x03, 0x20, 0xD3, 0x83, 0x04, 0x10, 0x03,
    0x6A, 0x6A, 0x0B,
};

TEST(test_run_wide_frames_stop_and_resume) {
    int32_t expected = 0;
    int meter;

    for (meter = 0; meter < 2; meter++) {
        wasm_test_stops_host_t host;
        wasm_test_stops_t stops;
        wasm_runtime_t* rt = wasm_test_stops_runtime(t, &host, meter);
        wasm_module_t* m = wasm_test_load_sections(rt, wasm_test_stops_wide_sections,
                                                   sizeof(wasm_test_stops_wide_sections));
        int32_t result;

        CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
        if (m && !meter) {
            wasm_test_stops_run(t, m, &host, "wide", 4, 0, &stops, &expected);
            host.yields = 1;
            host.interrupts = 1;
            wasm_test_stops_run(t, m, &host, "wide", 4, 0, &stops, &result);
            WASM_CHECK_I32(t, result, expected);
            CHECK(t, stops.yields == 4);
        } else if (m) {
            wasm_test_stops_check(t, m, &host, "wide", 4, expected);
        }
        wasm_module_free(m);
        wasm_runtime_free(rt);
    }
}

/* Bytes of a module built in heap memory. */
typedef struct wasm_test_bytes_t {
    uint8_t* data;
    uint32_t len;
    uint32_t cap;
} wasm_test_bytes_t;

static void wasm_test_put(wasm_test_bytes_t* b, const void* bytes, uint32_t len) {
    if (b->cap - b->len < len) {
        b->cap = (b->cap + len) * 2u;
        b->data = (uint8_t*)realloc(b->data, b->cap);
        if (!b->data) abort();
    }
    if (len > 0) memcpy(b->data + b->len, bytes, len);
    b->len += len;
}

/* Emits op and its u32 immediate. */
static void wasm_test_put_op(wasm_test_bytes_t* b, uint8_t op, uint32_t imm) {
    wasm_builder_t bytes = { 0 };

    emit(&bytes, op);
    emit_leb128_u32(&bytes, imm);
    wasm_test_put(b, bytes.buf, bytes.len);
}

static void wasm_test_put_section(wasm_test_bytes_t* b, uint8_t id, const wasm_test_bytes_t* body) {
    wasm_test_put_op(b, id, body->len);
    wasm_test_put(b, body->data, body->len);
}

TEST(test_run_parameters_past_the_scratch_slots_survive_stops) {
    /* (type (struct (field i32))) (type (func (param i32) (result anyref))) (type (func (param anyref) (result i32)))
     * (type (func)), and the type of wide follows */
    static const uint8_t types[] = { 0x05, 0x5F, 0x01, 0x7F, 0x00, 0x60, 0x01, 0x7F, 0x01, 0x6E,
                                     0x60, 0x01, 0x6E, 0x01, 0x7F, 0x60, 0x00, 0x00, 0x60 };
    static const uint8_t imports[] = { 0x03, 0x01, 'h', 0x04, 'm', 'a', 'k', 'e', 0x00, 0x01, 0x01, 'h',
                                       0x04, 'r', 'e', 'a', 'd', 0x00, 0x02, 0x01, 'h', 0x09, 'i', 'n',
                                       't', 'e', 'r', 'r', 'u', 'p', 't', 0x00, 0x03 };
    static const uint8_t funcs[] = { 0x02, 0x04, 0x04 };
    static const uint8_t exports[] = { 0x01, 0x04, 'w', 'i', 'd', 'e', 0x00, 0x03 };
    enum { NUM_I64 = 65540 };
    wasm_test_bytes_t mod = { NULL, 0, 0 };
    wasm_test_bytes_t sec = { NULL, 0, 0 };
    wasm_test_bytes_t body = { NULL, 0, 0 };
    wasm_value_t* args = (wasm_value_t*)calloc(NUM_I64 + 1u, sizeof(*args));
    wasm_test_stops_host_t host;
    wasm_runtime_t* rt = wasm_test_stops_runtime(t, &host, 1);
    wasm_module_t* m;
    uint32_t i;

    if (!args) abort();
    wasm_test_put(&mod, "\0asm\1\0\0\0", 8);
    wasm_test_put(&sec, types, sizeof(types));
    {
        wasm_builder_t count = { 0 };

        emit_leb128_u32(&count, NUM_I64 + 1u);
        wasm_test_put(&sec, count.buf, count.len);
    }
    for (i = 0; i < NUM_I64; i++) wasm_test_put(&sec, "\x7E", 1);
    wasm_test_put(&sec, "\x6E\x01\x7F", 3);
    wasm_test_put_section(&mod, 1, &sec);
    sec.len = 0;
    wasm_test_put(&sec, imports, sizeof(imports));
    wasm_test_put_section(&mod, 2, &sec);
    sec.len = 0;
    wasm_test_put(&sec, funcs, sizeof(funcs));
    wasm_test_put_section(&mod, 3, &sec);
    sec.len = 0;
    wasm_test_put(&sec, exports, sizeof(exports));
    wasm_test_put_section(&mod, 7, &sec);

    /* wide: (call $interrupt), its parameters, and (call $sum); sum: parameters 1 and NUM_I64 - 1 and the field of the
     * last, added up */
    wasm_test_put(&body, "\0", 1);
    wasm_test_put_op(&body, 0x10, 2);
    for (i = 0; i <= NUM_I64; i++) wasm_test_put_op(&body, 0x20, i);
    wasm_test_put_op(&body, 0x10, 4);
    wasm_test_put(&body, "\x0B", 1);
    sec.len = 0;
    wasm_test_put(&sec, "\2", 1);
    {
        wasm_builder_t size = { 0 };

        emit_leb128_u32(&size, body.len);
        wasm_test_put(&sec, size.buf, size.len);
    }
    wasm_test_put(&sec, body.data, body.len);
    body.len = 0;
    wasm_test_put(&body, "\0", 1);
    wasm_test_put_op(&body, 0x20, 1);
    wasm_test_put(&body, "\xA7", 1);
    wasm_test_put_op(&body, 0x20, NUM_I64 - 1u);
    wasm_test_put(&body, "\xA7\x6A", 2);
    wasm_test_put_op(&body, 0x20, NUM_I64);
    wasm_test_put_op(&body, 0x10, 1);
    wasm_test_put(&body, "\x6A\x0B", 2);
    {
        wasm_builder_t size = { 0 };

        emit_leb128_u32(&size, body.len);
        wasm_test_put(&sec, size.buf, size.len);
    }
    wasm_test_put(&sec, body.data, body.len);
    wasm_test_put_section(&mod, 10, &sec);

    m = wasm_load(rt, mod.data, mod.len);
    CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
    for (i = 0; i < NUM_I64; i++) args[i] = wasm_i64(0);
    args[1] = wasm_i64(100);
    args[NUM_I64 - 1] = wasm_i64(20);
    host.interrupts = 1;
    for (i = 0; m && i < 2; i++) {
        wasm_value_t field = wasm_i32(3);
        wasm_value_t result = wasm_i32(0);
        uint64_t step = i ? 40000 : UINT64_MAX;
        wasm_error_t err;
        uint32_t stops = 0;

        WASM_CHECK_OK(t, wasm_struct_new(m, 0, &field, 1, &args[NUM_I64]));
        WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, step));
        err = wasm_call(m, "wide", args, NUM_I64 + 1u, &result, 1);
        while (wasm_runtime_suspended(rt) != WASM_OK && stops++ < 100u) {
            wasm_gc_collect(rt);
            WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, step));
            err = wasm_runtime_resume(rt, NULL, 0, &result, 1);
        }
        WASM_CHECK_OK(t, err);
        CHECK(t, stops > 0);
        WASM_CHECK_I32(t, result.of.i32, 123);
    }
    wasm_module_free(m);
    wasm_runtime_free(rt);
    free(args);
    free(mod.data);
    free(sec.data);
    free(body.data);
}

TEST(test_run_collections_find_references_in_deep_stacks) {
    /* As in wasm_test_stops_sections up to the functions, whose only one is (func (export "deep") (param i32) (result i32)
     * (local anyref i32)): it pushes a new struct, null, or i64 HEIGHT times, yields, and adds up the fields. */
    static const uint8_t head[] = { 0x01, 0x14, 0x04, 0x5F, 0x01, 0x7F, 0x00, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x60, 0x01,
                                    0x7F, 0x01, 0x6E, 0x60, 0x01, 0x6E, 0x01, 0x7F, 0x02, 0x1D, 0x03, 0x01, 'h', 0x05,
                                    'y', 'i', 'e', 'l', 'd', 0x00, 0x01, 0x01, 'h', 0x04, 'm', 'a', 'k', 'e', 0x00, 0x02,
                                    0x01, 'h', 0x04, 'r', 'e', 'a', 'd', 0x00, 0x03, 0x03, 0x02, 0x01, 0x01, 0x07, 0x08,
                                    0x01, 0x04, 'd', 'e', 'e', 'p', 0x00, 0x03 };
    enum { HEIGHT = 3000 };
    wasm_test_bytes_t mod = { NULL, 0, 0 };
    wasm_test_bytes_t sec = { NULL, 0, 0 };
    wasm_test_bytes_t body = { NULL, 0, 0 };
    wasm_builder_t size = { 0 };
    wasm_test_stops_host_t host;
    wasm_test_stops_t stops;
    wasm_runtime_t* rt = wasm_test_stops_runtime(t, &host, 0);
    wasm_module_t* m;
    int32_t expected = 0;
    int32_t result = 0;
    uint32_t i;

    wasm_test_put(&mod, "\0asm\1\0\0\0", 8);
    wasm_test_put(&mod, head, sizeof(head));
    wasm_test_put(&body, "\2\1\x6E\1\x7F", 5);
    for (i = 0; i < HEIGHT; i++) {
        if (i % 3u == 0) {
            wasm_test_put(&body, "\x42\7", 2);
        } else if (i % 7u == 0) {
            wasm_test_put(&body, "\xD0\x6E", 2);
        } else {
            wasm_test_put_op(&body, 0x41, i % 60u);
            wasm_test_put_op(&body, 0x10, 1);
            expected += (int32_t)(i % 60u);
        }
        if (i % 1000u == 999u) wasm_test_put(&body, "\x41\0\x10\0\x1A", 5);
    }
    for (i = HEIGHT; i-- > 0;) {
        if (i % 3u == 0 || i % 7u == 0)
            wasm_test_put(&body, "\x1A", 1);
        else
            wasm_test_put(&body, "\x10\2\x20\2\x6A\x21\2", 7);
        if (i % 1000u == 1u) wasm_test_put(&body, "\x41\0\x10\0\x1A", 5);
    }
    wasm_test_put(&body, "\x20\2\x0B", 3);
    wasm_test_put(&sec, "\1", 1);
    emit_leb128_u32(&size, body.len);
    wasm_test_put(&sec, size.buf, size.len);
    wasm_test_put(&sec, body.data, body.len);
    wasm_test_put_section(&mod, 10, &sec);

    m = wasm_load(rt, mod.data, mod.len);
    CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
    if (m) {
        host.yields = 1;
        wasm_test_stops_run(t, m, &host, "deep", 0, 0, &stops, &result);
        WASM_CHECK_I32(t, result, expected);
        CHECK(t, stops.yields == 6);
    }
    wasm_module_free(m);
    wasm_runtime_free(rt);
    free(mod.data);
    free(sec.data);
    free(body.data);
}

/* (module
     (import "m" "yields" (func $yields (param i32) (result i32)))
     (import "m" "bulk" (func $bulk (param i32) (result i32)))
     (memory 1)
     (data (i32.const 0) "\05")
     (func (export "outer") (param i32) (result i32)
       (i32.add (call $yields (local.get 0)) (i32.load8_u (i32.const 0))))
     (func (export "outer-tail") (param i32) (result i32) (return_call $yields (local.get 0)))
     (func (export "outer-bulk") (param i32) (result i32)
       (i32.add (call $bulk (local.get 0)) (i32.load8_u (i32.const 0))))) */
static const uint8_t wasm_test_stops_outer_sections[] = {
    0x01, 0x06, 0x01, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x02, 0x15, 0x02, 0x01, 0x6D, 0x06, 0x79, 0x69, 0x65,
    0x6C, 0x64, 0x73, 0x00, 0x00, 0x01, 0x6D, 0x04, 0x62, 0x75, 0x6C, 0x6B, 0x00, 0x00, 0x03, 0x04, 0x03,
    0x00, 0x00, 0x00, 0x05, 0x03, 0x01, 0x00, 0x01, 0x07, 0x23, 0x03, 0x05, 0x6F, 0x75, 0x74, 0x65, 0x72,
    0x00, 0x02, 0x0A, 0x6F, 0x75, 0x74, 0x65, 0x72, 0x2D, 0x74, 0x61, 0x69, 0x6C, 0x00, 0x03, 0x0A, 0x6F,
    0x75, 0x74, 0x65, 0x72, 0x2D, 0x62, 0x75, 0x6C, 0x6B, 0x00, 0x04, 0x0A, 0x22, 0x03, 0x0C, 0x00, 0x20,
    0x00, 0x10, 0x00, 0x41, 0x00, 0x2D, 0x00, 0x00, 0x6A, 0x0B, 0x06, 0x00, 0x20, 0x00, 0x12, 0x00, 0x0B,
    0x0C, 0x00, 0x20, 0x00, 0x10, 0x01, 0x41, 0x00, 0x2D, 0x00, 0x00, 0x6A, 0x0B, 0x0B, 0x07, 0x01, 0x00,
    0x41, 0x00, 0x0B, 0x01, 0x05,
};

TEST(test_run_calls_stopped_in_other_modules_resume_or_end_with_them) {
    int free_inner;

    for (free_inner = 0; free_inner < 2; free_inner++) {
        static const char* const names[] = { "outer", "outer-tail", "outer-bulk" };
        wasm_test_stops_host_t host;
        wasm_test_stops_t stops;
        wasm_runtime_t* rt = wasm_test_stops_runtime(t, &host, 1);
        wasm_module_t* modules[2];
        wasm_value_t arg = wasm_i32(3);
        wasm_value_t result;
        size_t i;

        modules[1] = wasm_test_load_sections(rt, wasm_test_stops_sections, sizeof(wasm_test_stops_sections));
        CHECK(t, modules[1] && wasm_register_module(rt, "m", modules[1]) == WASM_OK);
        modules[0] = wasm_test_load_sections(rt, wasm_test_stops_outer_sections, sizeof(wasm_test_stops_outer_sections));
        CHECK_MSG(t, modules[0] != NULL, "%s", wasm_runtime_error_message(rt));
        if (modules[0] && modules[1]) {
            for (i = 0; i < COUNTOF(names); i++) {
                int32_t expected;

                wasm_test_stops_run(t, modules[1], &host, i == 2 ? "bulk" : "yields", 100, UINT64_C(1) << 40, &stops,
                                    &expected);
                wasm_test_stops_check(t, modules[0], &host, names[i], 100, i == 1 ? expected : expected + 5);
            }
            host.yields = 1;
            WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, UINT64_MAX));
            CHECK(t, wasm_call(modules[0], "outer", &arg, 1, &result, 1) == WASM_YIELD);
            WASM_CHECK_I32(t, (int32_t)wasm_runtime_call_depth(rt), 2);
            wasm_module_free(modules[free_inner]);
            modules[free_inner] = NULL;
            CHECK(t, wasm_runtime_suspended(rt) == WASM_OK);
            WASM_CHECK_I32(t, (int32_t)wasm_runtime_call_depth(rt), 0);
        }
        wasm_module_free(modules[0]);
        wasm_module_free(modules[1]);
        wasm_runtime_free(rt);
    }
}

/* (module
     (import "h" "flip" (func $flip (param v128) (result v128)))
     (global $g (mut v128) (v128.const i64x2 5 6))
     (global $n (mut i32) (i32.const 0))
     (type $p (func (param v128 v128) (result v128 i32 v128)))
     (func $swap (type $p) (local.get 1) (i32.const 7) (local.get 0))
     (func (export "pick") (param $c i32) (param $a v128) (param $b v128) (result v128)
       (select (result v128) (local.get $a) (local.get $b) (local.get $c)))
     (func (export "pick-untyped") (param $c i32) (param $a v128) (param $b v128) (result v128)
       (select (local.get $a) (local.get $b) (local.get $c)))
     (func (export "unset") (param $c i32) (param $a v128) (param $b v128) (result v128) (local $x i32) (local $z v128) (local $y i64)
       (if (local.get $c) (then (local.set $z (local.get $b))))
       (local.get $z))
     (func (export "swap") (param $c i32) (param $a v128) (param $b v128) (result v128) (local $x v128) (local $k i64)
       (call $swap (local.get $a) (local.get $b))
       (local.set $x) (global.set $n) (drop)
       (local.get $x))
     (func (export "blocks") (param $c i32) (param $a v128) (param $b v128) (result v128) (local $s i32)
       (local.set $s (i32.const 1))
       (block $o (result i32 v128 i64)
         (i32.const 11) (i64.const 12) (i32.const 1) (local.get $a) (i64.const 13)
         (br_if $o (local.get $c))
         (drop) (drop) (drop) (drop) (drop)
         (i32.const 2) (local.get $b) (i64.const 14))
       (drop) (global.set $g) (drop)
       (loop $l (param) (local.set $s (i32.sub (local.get $s) (i32.const 1))) (br_if $l (local.get $s)))
       (global.get $g))
     (func (export "loop") (param $c i32) (param $a v128) (param $b v128) (result v128)
       (local.get $a) (local.get $b)
       (loop $l (param v128 v128) (result v128)
         (local.set $a) (local.set $b)
         (local.get $a) (local.get $b)
         (local.set $c (i32.sub (local.get $c) (i32.const 1)))
         (br_if $l (i32.gt_s (local.get $c) (i32.const 0)))
         (drop)))
     (func (export "host") (param $c i32) (param $a v128) (param $b v128) (result v128)
       (if (result v128) (local.get $c) (then (return_call $flip (local.get $b))) (else (call $flip (local.tee $b (local.get $a))))))
     (func (export "tee") (param $c i32) (param $a v128) (param $b v128) (result v128) (local $x v128)
       (local.get $a) (drop (local.tee $a (local.get $b))) (local.set $x) (drop (global.get $g)) (local.get $x))
     (func (export "many") (param $c i32) (param $a v128) (param $b v128) (result v128)
       (block $o (result v128 v128 v128 v128 v128)
         (i64.const 1) (local.get $a) (local.get $b) (local.get $a) (local.get $b) (local.get $a)
         (br $o))
       (local.set $a) (drop) (drop) (local.set $b) (drop) (local.get $b))
) */
static const uint8_t wasm_test_v128_sections[] = {
    0x01, 0x29, 0x06, 0x60, 0x02, 0x7B, 0x7B, 0x03, 0x7B, 0x7F, 0x7B, 0x60, 0x01, 0x7B, 0x01, 0x7B, 0x60,
    0x03, 0x7F, 0x7B, 0x7B, 0x01, 0x7B, 0x60, 0x00, 0x03, 0x7F, 0x7B, 0x7E, 0x60, 0x02, 0x7B, 0x7B, 0x01,
    0x7B, 0x60, 0x00, 0x05, 0x7B, 0x7B, 0x7B, 0x7B, 0x7B, 0x02, 0x0A, 0x01, 0x01, 0x68, 0x04, 0x66, 0x6C,
    0x69, 0x70, 0x00, 0x01, 0x03, 0x0B, 0x0A, 0x00, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02,
    0x06, 0x1B, 0x02, 0x7B, 0x01, 0xFD, 0x0C, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0B, 0x7F, 0x01, 0x41, 0x00, 0x0B, 0x07, 0x4A, 0x09, 0x04, 0x70,
    0x69, 0x63, 0x6B, 0x00, 0x02, 0x0C, 0x70, 0x69, 0x63, 0x6B, 0x2D, 0x75, 0x6E, 0x74, 0x79, 0x70, 0x65,
    0x64, 0x00, 0x03, 0x05, 0x75, 0x6E, 0x73, 0x65, 0x74, 0x00, 0x04, 0x04, 0x73, 0x77, 0x61, 0x70, 0x00,
    0x05, 0x06, 0x62, 0x6C, 0x6F, 0x63, 0x6B, 0x73, 0x00, 0x06, 0x04, 0x6C, 0x6F, 0x6F, 0x70, 0x00, 0x07,
    0x04, 0x68, 0x6F, 0x73, 0x74, 0x00, 0x08, 0x03, 0x74, 0x65, 0x65, 0x00, 0x09, 0x04, 0x6D, 0x61, 0x6E,
    0x79, 0x00, 0x0A, 0x0A, 0xE5, 0x01, 0x0A, 0x08, 0x00, 0x20, 0x01, 0x41, 0x07, 0x20, 0x00, 0x0B, 0x0B,
    0x00, 0x20, 0x01, 0x20, 0x02, 0x20, 0x00, 0x1C, 0x01, 0x7B, 0x0B, 0x09, 0x00, 0x20, 0x01, 0x20, 0x02,
    0x20, 0x00, 0x1B, 0x0B, 0x13, 0x03, 0x01, 0x7F, 0x01, 0x7B, 0x01, 0x7E, 0x20, 0x00, 0x04, 0x40, 0x20,
    0x02, 0x21, 0x04, 0x0B, 0x20, 0x04, 0x0B, 0x13, 0x02, 0x01, 0x7B, 0x01, 0x7E, 0x20, 0x01, 0x20, 0x02,
    0x10, 0x01, 0x21, 0x03, 0x24, 0x01, 0x1A, 0x20, 0x03, 0x0B, 0x38, 0x01, 0x01, 0x7F, 0x41, 0x01, 0x21,
    0x03, 0x02, 0x03, 0x41, 0x0B, 0x42, 0x0C, 0x41, 0x01, 0x20, 0x01, 0x42, 0x0D, 0x20, 0x00, 0x0D, 0x00,
    0x1A, 0x1A, 0x1A, 0x1A, 0x1A, 0x41, 0x02, 0x20, 0x02, 0x42, 0x0E, 0x0B, 0x1A, 0x24, 0x00, 0x1A, 0x03,
    0x40, 0x20, 0x03, 0x41, 0x01, 0x6B, 0x21, 0x03, 0x20, 0x03, 0x0D, 0x00, 0x0B, 0x23, 0x00, 0x0B, 0x20,
    0x00, 0x20, 0x01, 0x20, 0x02, 0x03, 0x04, 0x21, 0x01, 0x21, 0x02, 0x20, 0x01, 0x20, 0x02, 0x20, 0x00,
    0x41, 0x01, 0x6B, 0x21, 0x00, 0x20, 0x00, 0x41, 0x00, 0x4A, 0x0D, 0x00, 0x1A, 0x0B, 0x0B, 0x12, 0x00,
    0x20, 0x00, 0x04, 0x7B, 0x20, 0x02, 0x12, 0x00, 0x05, 0x20, 0x01, 0x22, 0x02, 0x10, 0x00, 0x0B, 0x0B,
    0x12, 0x01, 0x01, 0x7B, 0x20, 0x01, 0x20, 0x02, 0x22, 0x01, 0x1A, 0x21, 0x03, 0x23, 0x00, 0x1A, 0x20,
    0x03, 0x0B, 0x1C, 0x00, 0x02, 0x05, 0x42, 0x01, 0x20, 0x01, 0x20, 0x02, 0x20, 0x01, 0x20, 0x02, 0x20,
    0x01, 0x0C, 0x00, 0x0B, 0x21, 0x01, 0x1A, 0x1A, 0x21, 0x02, 0x1A, 0x20, 0x02, 0x0B,
};

TEST(test_run_moves_v128_values_through_every_place) {
    /* Whether each export returns a, b, a reversed, b reversed, or zero for a parameter of 0, 1, and 2. */
    static const struct {
        const char* name;
        char expected[4];
    } cases[] = { { "pick", "baa" }, { "pick-untyped", "baa" }, { "unset", "0bb" }, { "swap", "aaa" }, { "blocks", "baa" },
                  { "loop", "bba" }, { "host", "ABB" },         { "tee", "aaa" },   { "many", "bbb" } };
    wasm_test_stops_host_t host;
    wasm_runtime_t* rt = wasm_test_stops_runtime(t, &host, 1);
    wasm_module_t* m = wasm_test_load_sections(rt, wasm_test_v128_sections, sizeof(wasm_test_v128_sections));
    size_t i;

    CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
    for (i = 0; m && i < COUNTOF(cases) * 6u; i++) {
        const char* name = cases[i / 6u].name;
        int32_t c = (int32_t)(i % 3u);
        char which = cases[i / 6u].expected[c];
        uint64_t step = i % 6u < 3u ? 1u : UINT64_C(1) << 40;
        wasm_value_t args[3];
        wasm_value_t result;
        uint8_t expected[16] = { 0 };
        wasm_error_t err;
        uint32_t j;

        memset(args, 0, sizeof(args));
        args[0] = wasm_i32(c);
        args[1].type = args[2].type = WASM_TYPE_V128;
        for (j = 0; j < 16; j++) {
            args[1].of.v128[j] = (uint8_t)(j + 1u);
            args[2].of.v128[j] = (uint8_t)(0xF0u - j);
        }
        for (j = 0; which != '0' && j < 16; j++) {
            uint32_t at = which == 'A' || which == 'B' ? 15u - j : j;

            expected[j] = args[which == 'a' || which == 'A' ? 1 : 2].of.v128[at];
        }
        memset(&result, 0, sizeof(result));
        WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, step));
        err = wasm_call(m, name, args, 3, &result, 1);
        for (j = 0; err == WASM_ERR_OUT_OF_FUEL && j < 1000u; j++) {
            WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, step));
            err = wasm_runtime_resume(rt, NULL, 0, &result, 1);
        }
        WASM_CHECK_OK(t, err);
        CHECK_MSG(t, result.type == WASM_TYPE_V128 && memcmp(result.of.v128, expected, 16) == 0,
                  "%s(%d): expected %c", name, (int)c, which);
    }
    wasm_module_free(m);
    wasm_runtime_free(rt);
}

#if WASM_REGISTER_VM
TEST(test_run_finds_the_clauses_that_cover_an_instruction) {
    /* The try blocks of words 10 to 20 and, around it, 5 to 30, the first of which delegates past 8 to 25. */
    static const wasm__catch_t catches[] = {
        { 10, 14, WASM__CATCH_TAG, 1, 0, 40, 1 },      { 10, 14, WASM__CATCH_ALL, 0, 0, 50, 2 },
        { 10, 20, WASM__CATCH_DELEGATE, 0, 0, 4, 3 },  { 8, 25, WASM__CATCH_ALL_REF, 0, 0, 60, 4 },
        { 5, 30, WASM__CATCH_TAG_REF, 2, 0, 70, 5 },
    };
    static const struct {
        uint32_t at; /* word an op starts at */
        uint32_t from;
        uint32_t clause;
    } cases[] = { { 4, 0, 5 },  { 5, 0, 4 },  { 8, 0, 3 },  { 10, 0, 0 }, { 10, 1, 1 }, { 13, 0, 0 },
                  { 10, 2, 4 }, { 14, 0, 4 }, { 19, 0, 4 }, { 20, 0, 3 }, { 20, 4, 4 }, { 25, 0, 4 },
                  { 29, 0, 4 }, { 30, 0, 5 }, { 10, 5, 5 } };
    wasm__code_t ops[64];
    wasm_func_t func;
    size_t i;

    memset(&func, 0, sizeof(func));
    func.ops = ops;
    func.catches = (wasm__catch_t*)catches;
    func.num_catches = COUNTOF(catches);
    for (i = 0; i < COUNTOF(cases); i++) {
        uint32_t clause = wasm__find_catch(&func, ops + cases[i].at + 1, cases[i].from);

        CHECK_MSG(t, clause == cases[i].clause, "word %u from %u: expected clause %u, got %u", (unsigned)cases[i].at,
                  (unsigned)cases[i].from, (unsigned)cases[i].clause, (unsigned)clause);
    }
}
#endif

static const test_case exec_run_cases[] = {
    { "calls: every kind of call grows both stacks under running frames", test_run_recursion_grows_both_stacks },
    { "calls: recursion stops at the call depth and slot limits and runs again", test_run_recursion_stops_at_each_limit },
    { "backtrace: frames report the instruction they are at", test_run_frames_report_the_instruction_they_are_at },
    { "instances: copies of compiled code use their own globals, memories, and tables", test_run_instances_of_a_compiled_module_are_separate },
    { "allocator: failing allocations in translation and calls unwind without leaks", test_run_allocation_failures_unwind },
#if defined(WASM_TEST_THREADS)
    { "interrupt: stops a br_table that branches to itself", test_run_interrupts_a_branch_to_itself },
    { "interrupt: stops a test of a reference that repeats", test_run_interrupts_a_reference_test_that_repeats },
#endif
    { "calls: other modules run on their own memory, also through tail calls and tables", test_run_calls_across_modules_switch_memories },
    { "gc: collections find and move the references locals and operands of running frames hold", test_run_collections_find_references_in_frames },
    { "stops: calls stopped by fuel, yields, and interrupts return and cost the same as others", test_run_stops_change_neither_results_nor_fuel },
    { "stops: an instruction runs once the fuel for its size is paid", test_run_a_large_charge_is_paid_before_the_instruction_runs },
    { "stops: frames of more than 65536 slots resume with their references", test_run_wide_frames_stop_and_resume },
    { "stops: more than 65536 parameters survive stops at the call", test_run_parameters_past_the_scratch_slots_survive_stops },
    { "stops: collections find each of thousands of references on the operand stack", test_run_collections_find_references_in_deep_stacks },
    { "stops: calls into other modules resume there, and freeing either module cancels them", test_run_calls_stopped_in_other_modules_resume_or_end_with_them },
    { "v128: locals, operands, globals, blocks, and calls keep both halves", test_run_moves_v128_values_through_every_place },
#if WASM_REGISTER_VM
    { "exceptions: the search for a clause goes from inner to outer blocks and follows delegates", test_run_finds_the_clauses_that_cover_an_instruction },
#endif
};
const test_suite exec_run_suite = { "exec.run", exec_run_cases, COUNTOF(exec_run_cases) };
