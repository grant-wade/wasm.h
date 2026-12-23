#include "../support.h"

#ifdef WASM_TEST_MODULAR
#include "../../../src/exec/ops.h"
#include "../../../src/exec/translate.h"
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
    uint64_t ops[64];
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

/* Loads a module whose function "f", of type params -> result, has body after its count of locals; function 0 returns 7. */
static wasm_module_t* wasm_test_run_load_body(test_ctx* t, wasm_runtime_t* rt, wasm_valtype_t param, uint32_t num_params,
                                              wasm_valtype_t result, const wasm_builder_t* body) {
    static const uint8_t seven[] = { 4, 0, 0x41, 7, 0x0B };
    static const uint8_t functions[] = { 2, 0, 1 };
    wasm_builder_t mod = { 0 };
    wasm_builder_t sec = { 0 };
    wasm_module_t* m;
    uint32_t i;

    emit_header(&mod);
    emit_bytes(&sec, (const uint8_t*)"\x02\x60\x00\x01\x7F\x60", 6);
    emit_leb128_u32(&sec, num_params);
    for (i = 0; i < num_params; i++) emit(&sec, (uint8_t)param);
    emit(&sec, 1);
    emit(&sec, (uint8_t)result);
    emit_section(&mod, 1, sec.buf, sec.len);
    emit_section(&mod, 3, functions, sizeof(functions));
    sec.len = 0;
    emit(&sec, 1);
    emit_export_func(&sec, "f", 1);
    emit_section(&mod, 7, sec.buf, sec.len);
    sec.len = 0;
    emit(&sec, 2);
    emit_bytes(&sec, seven, sizeof(seven));
    emit_leb128_u32(&sec, body->len);
    emit_bytes(&sec, body->buf, body->len);
    emit_section(&mod, 10, sec.buf, sec.len);
    m = wasm_load(rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
    return m;
}

TEST(test_run_a_call_result_is_used_above_many_pending_operands) {
    static const uint8_t call_and_popcnt[] = { 0x10, 0x00, 0x69, 0x21, 0x00 };
    uint32_t pending;

    for (pending = 0; pending < 80; pending++) {
        wasm_builder_t body = { 0 };
        wasm_value_t arg = wasm_i32(1);
        wasm_value_t result = wasm_i32(0);
        wasm_module_t* m;
        wasm_runtime_t rt;
        uint32_t i;

        emit(&body, 0);
        for (i = 0; i < pending; i++) emit_bytes(&body, (const uint8_t*)"\x20\x00", 2);
        emit_bytes(&body, call_and_popcnt, sizeof(call_and_popcnt));
        for (i = 0; i < pending; i++) emit(&body, 0x1A);
        emit_bytes(&body, (const uint8_t*)"\x20\x00\x0B", 3);
        wasm_init(&rt);
        m = wasm_test_run_load_body(t, &rt, WASM_TYPE_I32, 1, WASM_TYPE_I32, &body);
        if (m) {
            WASM_CHECK_OK(t, wasm_call(m, "f", &arg, 1, &result, 1));
            CHECK_MSG(t, result.of.i32 == 3, "%d with %u operands pending", (int)result.of.i32, (unsigned)pending);
            wasm_module_free(m);
        }
        wasm_destroy(&rt);
    }
}

TEST(test_run_a_dropped_v128_constant_leaves_the_operands_below) {
    static const uint8_t subtract[] = { 0xFD, 0x71, 0x0B };
    uint32_t pending;

    for (pending = 0; pending < 80; pending++) {
        wasm_builder_t body = { 0 };
        uint8_t bytes[2][16];
        wasm_value_t args[2];
        wasm_value_t result = wasm_v128_zero();
        wasm_module_t* m;
        wasm_runtime_t rt;
        uint32_t i;

        memset(bytes[0], 9, 16);
        memset(bytes[1], 4, 16);
        args[0] = wasm_v128(bytes[0]);
        args[1] = wasm_v128(bytes[1]);
        emit(&body, 0);
        emit_bytes(&body, (const uint8_t*)"\x20\x00\x20\x01", 4);
        for (i = 0; i < pending; i++) emit_bytes(&body, (const uint8_t*)"\x20\x00", 2);
        emit_bytes(&body, (const uint8_t*)"\xFD\x0C", 2);
        for (i = 0; i < 16; i++) emit(&body, 1);
        for (i = 0; i <= pending; i++) emit(&body, 0x1A);
        emit_bytes(&body, subtract, sizeof(subtract));
        wasm_init(&rt);
        m = wasm_test_run_load_body(t, &rt, WASM_TYPE_V128, 2, WASM_TYPE_V128, &body);
        if (m) {
            WASM_CHECK_OK(t, wasm_call(m, "f", args, 2, &result, 1));
            CHECK_MSG(t, result.of.v128[0] == 5 && result.of.v128[15] == 5, "%u with %u operands pending",
                      (unsigned)result.of.v128[0], (unsigned)pending);
            wasm_module_free(m);
        }
        wasm_destroy(&rt);
    }
}

TEST(test_add) {
    /*
     * Module with one function: (func (param i32 i32) (result i32)
     *   local.get 0
     *   local.get 1
     *   i32.add)
     */
    wasm_builder_t mod = { 0 };
    emit_header(&mod);

    /* Type section: one func type (i32, i32) -> i32 */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1); /* 1 type */
        emit(&sec, 0x60);         /* func */
        emit_leb128_u32(&sec, 2); /* 2 params */
        emit(&sec, 0x7F);         /* i32 */
        emit(&sec, 0x7F);         /* i32 */
        emit_leb128_u32(&sec, 1); /* 1 result */
        emit(&sec, 0x7F);         /* i32 */
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    /* Function section: one function using type 0 */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1); /* 1 func */
        emit_leb128_u32(&sec, 0); /* type index 0 */
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    /* Export section: export func 0 as "add" */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1); /* 1 export */
        emit_leb128_u32(&sec, 3); /* name len */
        emit(&sec, 'a');
        emit(&sec, 'd');
        emit(&sec, 'd');
        emit(&sec, 0x00);         /* func kind */
        emit_leb128_u32(&sec, 0); /* func index */
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    /* Code section */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1); /* 1 body */

        /* Function body */
        wasm_builder_t body = { 0 };
        emit_leb128_u32(&body, 0); /* 0 local declarations */
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0); /* local.get 0 */
        emit(&body, 0x20);
        emit_leb128_u32(&body, 1); /* local.get 1 */
        emit(&body, 0x6A);         /* i32.add */
        emit(&body, 0x0B);         /* end */

        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t args[] = { wasm_i32(3), wasm_i32(7) };
    wasm_value_t result;
    wasm_error_t err;
    wasm_test_alloc_stats alloc_before = wasm_test_alloc_snapshot();
    wasm_test_alloc_stats alloc_after;
    size_t alloc_delta;
    size_t free_delta;

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (m == NULL) {
        wasm_destroy(&rt);
        return;
    }

    err = wasm_call(m, "add", args, 2, &result, 1);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        WASM_CHECK_I32(t, result.of.i32, 10);
    }

    args[0] = wasm_f32(1.0f);
    result = wasm_i32(99);
    err = wasm_call(m, "add", args, 2, &result, 1);
    CHECK_MSG(t, err == WASM_ERR_TYPE_MISMATCH, "%s", "expected argument type mismatch rejection");
    WASM_CHECK_I32(t, result.of.i32, 99);

    args[0] = wasm_i32(3);
    args[1] = wasm_i64(7);
    err = wasm_call_index(m, 0, args, 2, &result, 1);
    CHECK_MSG(t, err == WASM_ERR_TYPE_MISMATCH, "%s", "expected indexed argument type mismatch rejection");

    args[1] = wasm_i32(7);
    err = wasm_call_index(m, 0, args, 2, &result, 1);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) WASM_CHECK_I32(t, result.of.i32, 10);

    wasm_module_free(m);
    wasm_destroy(&rt);

    alloc_after = wasm_test_alloc_snapshot();
    alloc_delta = (alloc_after.alloc_calls - alloc_before.alloc_calls) +
                  (alloc_after.resize_calls - alloc_before.resize_calls);
    free_delta = alloc_after.free_calls - alloc_before.free_calls;
    CHECK_MSG(t, alloc_delta > 0, "%s", "expected custom wasm allocators to be exercised");
    CHECK_MSG(t, free_delta > 0, "%s", "expected custom wasm allocator frees during cleanup");
}

TEST(test_factorial) {
    /*
     * (func $fac (param i32) (result i32)
     *   local.get 0
     *   i32.eqz
     *   if (result i32)
     *     i32.const 1
     *   else
     *     local.get 0
     *     local.get 0
     *     i32.const 1
     *     i32.sub
     *     call $fac
     *     i32.mul
     *   end)
     */
    wasm_builder_t mod = { 0 };
    emit_header(&mod);

    /* Type section */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    /* Function section */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    /* Export */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 3);
        emit(&sec, 'f');
        emit(&sec, 'a');
        emit(&sec, 'c');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    /* Code section */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);

        wasm_builder_t body = { 0 };
        emit_leb128_u32(&body, 0); /* no local decls */

        emit(&body, 0x20);
        emit_leb128_u32(&body, 0); /* local.get 0 */
        emit(&body, 0x45);         /* i32.eqz */
        emit(&body, 0x04);
        emit(&body, 0x7F); /* if (result i32) */
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1); /* i32.const 1 */
        emit(&body, 0x05);         /* else */
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0); /* local.get 0 */
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0); /* local.get 0 */
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1); /* i32.const 1 */
        emit(&body, 0x6B);         /* i32.sub */
        emit(&body, 0x10);
        emit_leb128_u32(&body, 0); /* call 0 (self) */
        emit(&body, 0x6C);         /* i32.mul */
        emit(&body, 0x0B);         /* end if */
        emit(&body, 0x0B);         /* end func */

        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t args[] = { wasm_i32(10) };
    wasm_value_t result;
    wasm_error_t err;

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (m == NULL) {
        wasm_destroy(&rt);
        return;
    }

    err = wasm_call(m, "fac", args, 1, &result, 1);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        WASM_CHECK_I32(t, result.of.i32, 3628800);
    }

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_loop) {
    /*
     * (func (result i32)
     *   (local $i i32) (local $sum i32)
     *   local.get $i   ;; i = 0
     *   block
     *     loop
     *       ;; i = i + 1
     *       local.get $i
     *       i32.const 1
     *       i32.add
     *       local.set $i
     *       ;; sum = sum + i
     *       local.get $sum
     *       local.get $i
     *       i32.add
     *       local.set $sum
     *       ;; br_if 1 if i >= 10 (exit block)
     *       local.get $i
     *       i32.const 10
     *       i32.ge_s
     *       br_if 1
     *       ;; else loop
     *       br 0
     *     end
     *   end
     *   local.get $sum)
     */
    wasm_builder_t mod = { 0 };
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

    /* Function */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    /* Export */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 3);
        emit(&sec, 's');
        emit(&sec, 'u');
        emit(&sec, 'm');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    /* Code */
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);

        wasm_builder_t body = { 0 };
        /* 2 locals: i32, i32 */
        emit_leb128_u32(&body, 1); /* 1 local declaration */
        emit_leb128_u32(&body, 2); /* 2 locals */
        emit(&body, 0x7F);         /* i32 */

        /* block (void) */
        emit(&body, 0x02);
        emit(&body, 0x40);
        /* loop (void) */
        emit(&body, 0x03);
        emit(&body, 0x40);

        /* i = i + 1 */
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0); /* local.get 0 ($i) */
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1); /* i32.const 1 */
        emit(&body, 0x6A);         /* i32.add */
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0); /* local.set 0 ($i) */

        /* sum = sum + i */
        emit(&body, 0x20);
        emit_leb128_u32(&body, 1); /* local.get 1 ($sum) */
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0); /* local.get 0 ($i) */
        emit(&body, 0x6A);         /* i32.add */
        emit(&body, 0x21);
        emit_leb128_u32(&body, 1); /* local.set 1 ($sum) */

        /* if i >= 10, break */
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0); /* local.get 0 ($i) */
        emit(&body, 0x41);
        emit_leb128_i32(&body, 10); /* i32.const 10 */
        emit(&body, 0x4E);          /* i32.ge_s */
        emit(&body, 0x0D);
        emit_leb128_u32(&body, 1); /* br_if 1 (break block) */

        /* continue loop */
        emit(&body, 0x0C);
        emit_leb128_u32(&body, 0); /* br 0 (loop) */

        emit(&body, 0x0B); /* end loop */
        emit(&body, 0x0B); /* end block */

        /* return sum */
        emit(&body, 0x20);
        emit_leb128_u32(&body, 1); /* local.get 1 ($sum) */
        emit(&body, 0x0B);         /* end func */

        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t result;
    wasm_error_t err;

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (m == NULL) {
        wasm_destroy(&rt);
        return;
    }

    err = wasm_call(m, "sum", NULL, 0, &result, 1);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        WASM_CHECK_I32(t, result.of.i32, 55);
    }

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_loop_type_index_block) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t result;
    wasm_error_t err;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 4);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 0x7F);
        emit(&sec, 0x7E);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 4);
        emit(&sec, 0x7F);
        emit(&sec, 0x7E);
        emit(&sec, 0x7F);
        emit(&sec, 0x7F);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 3);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 4);
        emit(&sec, 'l');
        emit(&sec, 'o');
        emit(&sec, 'o');
        emit(&sec, 'p');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);

        emit_leb128_u32(&body, 1);
        emit_leb128_u32(&body, 1);
        emit(&body, 0x7F);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x03);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x6A);
        emit(&body, 0x22);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 5);
        emit(&body, 0x48);
        emit(&body, 0x0D);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x0B);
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

    err = wasm_call(m, "loop", NULL, 0, &result, 1);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        WASM_CHECK_I32(t, result.of.i32, 5);
    }

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_sign_extension_ops) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t i32_result, i64_result;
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
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7E);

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

        emit_leb128_u32(&sec, 5);
        emit(&sec, 'e');
        emit(&sec, 'x');
        emit(&sec, 't');
        emit(&sec, '3');
        emit(&sec, '2');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);

        emit_leb128_u32(&sec, 5);
        emit(&sec, 'e');
        emit(&sec, 'x');
        emit(&sec, 't');
        emit(&sec, '6');
        emit(&sec, '4');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 1);

        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 2);

        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 65408);
        emit(&body, 0xC0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 32769);
        emit(&body, 0xC1);
        emit(&body, 0x6A);
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);

        body.len = 0;
        emit_leb128_u32(&body, 0);
        emit(&body, 0x42);
        emit_leb128_i64(&body, 128);
        emit(&body, 0xC2);
        emit(&body, 0x42);
        emit_leb128_i64(&body, 32769);
        emit(&body, 0xC3);
        emit(&body, 0x7C);
        emit(&body, 0x42);
        emit_leb128_i64(&body, 4294967295LL);
        emit(&body, 0xC4);
        emit(&body, 0x7C);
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

    err = wasm_call(m, "ext32", NULL, 0, &i32_result, 1);
    WASM_CHECK_OK(t, err);
    if (err != WASM_OK) {
        wasm_module_free(m);
        wasm_destroy(&rt);
        return;
    }

    err = wasm_call(m, "ext64", NULL, 0, &i64_result, 1);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        WASM_CHECK_I32(t, i32_result.of.i32, -32895);
        WASM_CHECK_I64(t, i64_result.of.i64, -32896);
    }

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_multivalue_if_block) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t args[1];
    wasm_value_t results[2];
    wasm_error_t err;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 0x7F);
        emit(&sec, 0x7F);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 0x7F);
        emit(&sec, 0x7F);

        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 1);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 'm');
        emit(&sec, 'v');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);

        emit_leb128_u32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x04);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 11);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 22);
        emit(&body, 0x05);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 33);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 44);
        emit(&body, 0x0B);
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

    args[0] = wasm_i32(1);
    err = wasm_call(m, "mv", args, 1, results, 2);
    WASM_CHECK_OK(t, err);
    if (err != WASM_OK) {
        wasm_module_free(m);
        wasm_destroy(&rt);
        return;
    }
    if (!(results[0].of.i32 == 11 && results[1].of.i32 == 22)) {
        CHECK_MSG(t, false, "%s", "unexpected true-branch multivalue results");
        wasm_module_free(m);
        wasm_destroy(&rt);
        return;
    }

    args[0] = wasm_i32(0);
    err = wasm_call(m, "mv", args, 1, results, 2);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        CHECK_MSG(
            t,
            results[0].of.i32 == 33 && results[1].of.i32 == 44,
            "%s",
            "unexpected false-branch multivalue results");
    }

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_multivalue_branch_block) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t results[2];
    wasm_error_t err;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 0x7F);
        emit(&sec, 0x7F);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 0x7F);
        emit(&sec, 0x7F);

        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 1);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 'b');
        emit(&sec, 'r');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);

        emit_leb128_u32(&body, 0);
        emit(&body, 0x02);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 7);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 9);
        emit(&body, 0x0C);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 2);
        emit(&body, 0x0B);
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

    err = wasm_call(m, "br", NULL, 0, results, 2);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        CHECK_MSG(
            t,
            results[0].of.i32 == 7 && results[1].of.i32 == 9,
            "%s",
            "unexpected multivalue branch results");
    }

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_multivalue_loop_params) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t results[2];
    wasm_error_t err;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 3);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 0x7F);
        emit(&sec, 0x7F);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 0x7F);
        emit(&sec, 0x7F);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 2);
        emit(&sec, 0x7F);
        emit(&sec, 0x7F);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 0);
        emit_leb128_u32(&sec, 0);

        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 1);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, 4);
        emit(&sec, 'l');
        emit(&sec, 'o');
        emit(&sec, 'o');
        emit(&sec, 'p');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        wasm_builder_t body = { 0 };

        emit_leb128_u32(&sec, 1);

        emit_leb128_u32(&body, 1);
        emit_leb128_u32(&body, 1);
        emit(&body, 0x7F);

        emit(&body, 0x41);
        emit_leb128_i32(&body, 4);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 9);
        emit(&body, 0x03);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x20);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x0D);
        emit_leb128_u32(&body, 1);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 1);
        emit(&body, 0x21);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x0C);
        emit_leb128_u32(&body, 0);
        emit(&body, 0x0B);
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

    err = wasm_call(m, "loop", NULL, 0, results, 2);
    WASM_CHECK_OK(t, err);
    if (err == WASM_OK) {
        CHECK_MSG(
            t,
            results[0].of.i32 == 4 && results[1].of.i32 == 9,
            "%s",
            "unexpected multivalue loop results");
    }

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_f64_arithmetic_propagates_the_first_nan_operand) {
    static const char* const names[] = { "add", "sub", "mul", "div" };
    static const uint64_t cases[][3] = {
        { UINT64_C(0x7FF0000000000001), UINT64_C(0x7FF8000000000002), UINT64_C(0x7FF8000000000001) },
        { UINT64_C(0x7FF8000000000002), UINT64_C(0x7FF0000000000001), UINT64_C(0x7FF8000000000002) },
        { UINT64_C(0x3FF0000000000000), UINT64_C(0xFFF0000000000003), UINT64_C(0xFFF8000000000003) },
        { UINT64_C(0xFFF800000000000A), UINT64_C(0x3FF0000000000000), UINT64_C(0xFFF800000000000A) },
        { UINT64_C(0x7FF800000000000A), UINT64_C(0xFFF800000000000B), UINT64_C(0x7FF800000000000A) },
    };
    wasm_builder_t mod = { 0 };
    wasm_builder_t sec = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    uint32_t i;
    uint32_t k;

    emit_header(&mod);
    emit(&sec, 1);
    emit(&sec, 0x60);
    emit(&sec, 2);
    emit(&sec, 0x7E);
    emit(&sec, 0x7E);
    emit(&sec, 1);
    emit(&sec, 0x7E);
    emit_section(&mod, 1, sec.buf, sec.len);
    sec.len = 0;
    emit(&sec, 4);
    for (i = 0; i < 4; i++) emit(&sec, 0);
    emit_section(&mod, 3, sec.buf, sec.len);
    sec.len = 0;
    emit(&sec, 4);
    for (i = 0; i < 4; i++) emit_export_func(&sec, names[i], i);
    emit_section(&mod, 7, sec.buf, sec.len);
    sec.len = 0;
    emit(&sec, 4);
    for (i = 0; i < 4; i++) {
        static const uint8_t body[] = { 10, 0, 0x20, 0, 0xBF, 0x20, 1, 0xBF, 0, 0xBD, 0x0B };
        uint8_t code[sizeof(body)];

        memcpy(code, body, sizeof(body));
        code[8] = (uint8_t)(0xA0 + i);
        emit_bytes(&sec, code, sizeof(code));
    }
    emit_section(&mod, 10, sec.buf, sec.len);

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    for (i = 0; i < 4; i++) {
        for (k = 0; k < sizeof(cases) / sizeof(cases[0]); k++) {
            wasm_value_t args[2];
            wasm_value_t result = wasm_i64(0);

            args[0] = wasm_i64((int64_t)cases[k][0]);
            args[1] = wasm_i64((int64_t)cases[k][1]);
            WASM_CHECK_OK(t, wasm_call(m, names[i], args, 2, &result, 1));
            CHECK_MSG(t, (uint64_t)result.of.i64 == cases[k][2], "f64.%s of %llx and %llx gave %llx", names[i],
                      (unsigned long long)cases[k][0], (unsigned long long)cases[k][1],
                      (unsigned long long)result.of.i64);
        }
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
}

typedef struct wasm_test_float_op {
    const char* name;
    uint8_t opcode;
    uint8_t is_f64;  /* operands are f64, else f32 */
    uint8_t arity;   /* 1 or 2; conversions take one operand of the other width */
    uint8_t convert; /* f32.demote_f64 or f64.promote_f32 */
} wasm_test_float_op;

static int wasm_test_is_nan_bits(uint64_t bits, int is_f64) {
    return is_f64 ? (bits & UINT64_C(0x7FFFFFFFFFFFFFFF)) > UINT64_C(0x7FF0000000000000)
                  : (bits & 0x7FFFFFFFu) > 0x7F800000u;
}

static uint64_t wasm_test_quiet_bits(uint64_t bits, int is_f64) {
    return bits | (is_f64 ? UINT64_C(0x0008000000000000) : 0x00400000u);
}

/* Returns whether op gives a NaN for operands a and b, computed on the host. */
static int wasm_test_host_gives_nan(const wasm_test_float_op* op, uint64_t a, uint64_t b) {
    if (op->is_f64) {
        double x, y;
        volatile double r;

        memcpy(&x, &a, sizeof(x));
        memcpy(&y, &b, sizeof(y));
        switch (op->opcode) {
            case 0xA0: r = x + y; break;
            case 0xA1: r = x - y; break;
            case 0xA2: r = x * y; break;
            case 0xA3: r = x / y; break;
            case 0x9F: r = sqrt(x); break;
            default: r = x != x || y != y ? x + y : 0.0; break;
        }
        return r != r;
    } else {
        float x, y;
        volatile float r;
        uint32_t a32 = (uint32_t)a;
        uint32_t b32 = (uint32_t)b;

        memcpy(&x, &a32, sizeof(x));
        memcpy(&y, &b32, sizeof(y));
        switch (op->opcode) {
            case 0x92: r = x + y; break;
            case 0x93: r = x - y; break;
            case 0x94: r = x * y; break;
            case 0x95: r = x / y; break;
            case 0x91: r = sqrtf(x); break;
            default: r = x != x || y != y ? x + y : 0.0f; break;
        }
        return r != r;
    }
}

TEST(test_float_nan_results_follow_one_model) {
    static const wasm_test_float_op ops[] = {
        { "f32.ceil", 0x8D, 0, 1, 0 },  { "f32.floor", 0x8E, 0, 1, 0 }, { "f32.trunc", 0x8F, 0, 1, 0 },
        { "f32.nearest", 0x90, 0, 1, 0 }, { "f32.sqrt", 0x91, 0, 1, 0 }, { "f32.add", 0x92, 0, 2, 0 },
        { "f32.sub", 0x93, 0, 2, 0 },   { "f32.mul", 0x94, 0, 2, 0 },   { "f32.div", 0x95, 0, 2, 0 },
        { "f32.min", 0x96, 0, 2, 0 },   { "f32.max", 0x97, 0, 2, 0 },   { "f64.ceil", 0x9B, 1, 1, 0 },
        { "f64.floor", 0x9C, 1, 1, 0 }, { "f64.trunc", 0x9D, 1, 1, 0 }, { "f64.nearest", 0x9E, 1, 1, 0 },
        { "f64.sqrt", 0x9F, 1, 1, 0 },  { "f64.add", 0xA0, 1, 2, 0 },   { "f64.sub", 0xA1, 1, 2, 0 },
        { "f64.mul", 0xA2, 1, 2, 0 },   { "f64.div", 0xA3, 1, 2, 0 },   { "f64.min", 0xA4, 1, 2, 0 },
        { "f64.max", 0xA5, 1, 2, 0 },   { "f32.demote_f64", 0xB6, 1, 1, 1 }, { "f64.promote_f32", 0xBB, 0, 1, 1 },
    };
    static const uint32_t f32_inputs[] = {
        0x7FC00000u, 0xFFC00000u, 0x7FC00001u, 0xFFC12345u, 0x7FA00003u, 0xFF800004u,
        0x3F800000u, 0xBF800000u, 0x7F800000u, 0xFF800000u, 0x00000000u, 0x80000000u,
    };
    static const uint64_t f64_inputs[] = {
        UINT64_C(0x7FF8000000000000), UINT64_C(0xFFF8000000000000), UINT64_C(0x7FF8000000000001),
        UINT64_C(0xFFF8123456789ABC), UINT64_C(0x7FF4000000000003), UINT64_C(0xFFF0000020000000),
        UINT64_C(0x3FF0000000000000), UINT64_C(0xBFF0000000000000), UINT64_C(0x7FF0000000000000),
        UINT64_C(0xFFF0000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x8000000000000000),
    };
    uint32_t op_count = (uint32_t)(sizeof(ops) / sizeof(ops[0]));
    uint32_t input_count = (uint32_t)(sizeof(f32_inputs) / sizeof(f32_inputs[0]));
    wasm_builder_t mod = { 0 };
    wasm_builder_t sec = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    uint32_t i;
    uint32_t j;
    uint32_t k;

    emit_header(&mod);
    emit(&sec, 1);
    emit(&sec, 0x60);
    emit(&sec, 2);
    emit(&sec, 0x7E);
    emit(&sec, 0x7E);
    emit(&sec, 1);
    emit(&sec, 0x7E);
    emit_section(&mod, 1, sec.buf, sec.len);
    sec.len = 0;
    emit_leb128_u32(&sec, op_count);
    for (i = 0; i < op_count; i++) emit(&sec, 0);
    emit_section(&mod, 3, sec.buf, sec.len);
    sec.len = 0;
    emit_leb128_u32(&sec, op_count);
    for (i = 0; i < op_count; i++) emit_export_func(&sec, ops[i].name, i);
    emit_section(&mod, 7, sec.buf, sec.len);
    sec.len = 0;
    emit_leb128_u32(&sec, op_count);
    for (i = 0; i < op_count; i++) {
        wasm_builder_t body = { 0 };
        uint32_t operand;
        int result_f64 = ops[i].convert ? !ops[i].is_f64 : ops[i].is_f64;

        emit(&body, 0);
        for (operand = 0; operand < ops[i].arity; operand++) {
            emit(&body, 0x20);
            emit(&body, (uint8_t)operand);
            if (ops[i].is_f64) {
                emit(&body, 0xBF);
            } else {
                emit(&body, 0xA7);
                emit(&body, 0xBE);
            }
        }
        emit(&body, ops[i].opcode);
        if (result_f64) {
            emit(&body, 0xBD);
        } else {
            emit(&body, 0xBC);
            emit(&body, 0xAD);
        }
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
    }
    emit_section(&mod, 10, sec.buf, sec.len);

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    for (i = 0; i < op_count; i++) {
        const wasm_test_float_op* op = &ops[i];
        int is_f64 = op->is_f64;

        for (j = 0; j < input_count; j++) {
            for (k = 0; k < (op->arity == 2 ? input_count : 1u); k++) {
                uint64_t a = is_f64 ? f64_inputs[j] : f32_inputs[j];
                uint64_t b = is_f64 ? f64_inputs[k] : f32_inputs[k];
                uint64_t expected;
                wasm_value_t args[2];
                wasm_value_t result = wasm_i64(0);

                if (op->arity == 1) b = 0u;
                if (op->convert) {
                    if (!wasm_test_is_nan_bits(a, is_f64)) continue;
                    expected = is_f64 ? (((a >> 32) & 0x80000000u) | 0x7FC00000u | ((a >> 29) & 0x003FFFFFu))
                                      : (((a & 0x80000000u) << 32) | UINT64_C(0x7FF8000000000000) |
                                         ((a & 0x003FFFFFu) << 29));
                } else if (wasm_test_is_nan_bits(a, is_f64)) {
                    expected = wasm_test_quiet_bits(a, is_f64);
                } else if (op->arity == 2 && wasm_test_is_nan_bits(b, is_f64)) {
                    expected = wasm_test_quiet_bits(b, is_f64);
                } else if (wasm_test_host_gives_nan(op, a, b)) {
                    expected = is_f64 ? UINT64_C(0x7FF8000000000000) : 0x7FC00000u;
                } else {
                    continue;
                }
                args[0] = wasm_i64((int64_t)a);
                args[1] = wasm_i64((int64_t)b);
                WASM_CHECK_OK(t, wasm_call(m, op->name, args, 2, &result, 1));
                CHECK_MSG(t, (uint64_t)result.of.i64 == expected, "%s of %llx and %llx gave %llx, expected %llx",
                          op->name, (unsigned long long)a, (unsigned long long)b,
                          (unsigned long long)result.of.i64, (unsigned long long)expected);
            }
        }
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_div_by_zero) {
    wasm_builder_t mod = { 0 };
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
        emit_leb128_u32(&sec, 1);
        emit(&sec, 'f');
        emit(&sec, 0x00);
        emit_leb128_u32(&sec, 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }
    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 1);
        wasm_builder_t body = { 0 };
        emit_leb128_u32(&body, 0);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 10);
        emit(&body, 0x41);
        emit_leb128_i32(&body, 0);
        emit(&body, 0x6D); /* i32.div_s */
        emit(&body, 0x0B);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
    }

    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t result;
    wasm_error_t err;

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (m == NULL) {
        wasm_destroy(&rt);
        return;
    }

    err = wasm_call(m, "f", NULL, 0, &result, 1);
    CHECK_MSG(t, err == WASM_ERR_DIV_BY_ZERO, "%s", "expected div by zero trap");

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_float_signaling_nan_bits) {
    static const uint8_t code[][16] = {
        { 0x43, 0x10, 0x32, 0xA0, 0xFF, 0xBC },
        { 0x43, 0x10, 0x32, 0xA0, 0xFF, 0x8B, 0xBC },
        { 0x43, 0x10, 0x32, 0xA0, 0x7F, 0x8C, 0xBC },
        { 0x43, 0x10, 0x32, 0xA0, 0xFF, 0xFD, 0x13, 0xFD, 0x1F, 0, 0xBC },
        { 0x43, 0x10, 0x32, 0xA0, 0xFF, 0xFD, 0x13, 0xFD, 0xE0, 1, 0xFD, 0x1F, 0, 0xBC }
    };
    static const uint32_t lengths[] = { 6, 7, 7, 11, 14 };
    static const uint32_t expected[] = { 0xFFA03210u, 0x7FA03210u, 0xFFA03210u, 0xFFA03210u, 0x7FA03210u };
    uint32_t i;
    for (i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
        wasm_builder_t mod = { 0 }, sec = { 0 }, body = { 0 };
        wasm_runtime_t rt;
        wasm_module_t* m;
        wasm_value_t result;
        wasm_error_t err;
        static const uint8_t type[] = { 1, 0x60, 0, 1, 0x7F };
        static const uint8_t funcs[] = { 1, 0 };
        emit_header(&mod);
        emit_section(&mod, 1, type, sizeof(type));
        emit_section(&mod, 3, funcs, sizeof(funcs));
        emit(&sec, 1);
        emit_export_func(&sec, "bits", 0);
        emit_section(&mod, 7, sec.buf, sec.len);
        sec.len = 0;
        emit(&body, 0);
        emit_bytes(&body, code[i], lengths[i]);
        emit(&body, 0x0B);
        emit(&sec, 1);
        emit_leb128_u32(&sec, body.len);
        emit_bytes(&sec, body.buf, body.len);
        emit_section(&mod, 10, sec.buf, sec.len);
        wasm_init(&rt);
        m = wasm_load(&rt, mod.buf, mod.len);
        CHECK_MSG(t, m != NULL, "case %u: %s", i, rt.error_msg);
        if (m) {
            err = wasm_call(m, "bits", NULL, 0, &result, 1);
            WASM_CHECK_OK(t, err);
            if (err == WASM_OK) {
                CHECK_MSG(t, (uint32_t)result.of.i32 == expected[i],
                          "case %u: signaling NaN bits changed", i);
            }
            wasm_module_free(m);
        }
        wasm_destroy(&rt);
    }
}

TEST(test_rotate_by_zero) {
    static const char* export_names[] = { "rotl32", "rotr32", "rotl64", "rotr64" };
    static const uint8_t type_indices[] = { 0, 0, 1, 1 };
    static const uint8_t ops[] = { 0x77, 0x78, 0x89, 0x8A };
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t result;
    wasm_error_t err;
    uint32_t i;

    emit_header(&mod);

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 2);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7F);

        emit(&sec, 0x60);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7E);
        emit_leb128_u32(&sec, 1);
        emit(&sec, 0x7E);

        emit_section(&mod, 1, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 4);
        for (i = 0; i < 4; i++) emit_leb128_u32(&sec, type_indices[i]);
        emit_section(&mod, 3, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 4);
        for (i = 0; i < 4; i++) emit_export_func(&sec, export_names[i], i);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    {
        wasm_builder_t sec = { 0 };
        emit_leb128_u32(&sec, 4);
        for (i = 0; i < 4; i++) {
            wasm_builder_t body = { 0 };
            emit_leb128_u32(&body, 0);
            emit(&body, 0x20);
            emit_leb128_u32(&body, 0);
            if (i < 2) {
                emit(&body, 0x41);
                emit_leb128_i32(&body, 0);
            } else {
                emit(&body, 0x42);
                emit_leb128_i64(&body, 0);
            }
            emit(&body, ops[i]);
            emit(&body, 0x0B);
            emit_leb128_u32(&sec, body.len);
            emit_bytes(&sec, body.buf, body.len);
        }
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
        wasm_value_t args[] = { wasm_i32((int32_t)0x81234567u) };
        err = wasm_call(m, "rotl32", args, 1, &result, 1);
        WASM_CHECK_OK(t, err);
        if (err == WASM_OK) WASM_CHECK_I32(t, result.of.i32, (int32_t)0x81234567u);

        err = wasm_call(m, "rotr32", args, 1, &result, 1);
        WASM_CHECK_OK(t, err);
        if (err == WASM_OK) WASM_CHECK_I32(t, result.of.i32, (int32_t)0x81234567u);
    }

    {
        wasm_value_t args[] = { wasm_i64((int64_t)0x8123456789ABCDEFull) };
        err = wasm_call(m, "rotl64", args, 1, &result, 1);
        WASM_CHECK_OK(t, err);
        if (err == WASM_OK) WASM_CHECK_I64(t, result.of.i64, (int64_t)0x8123456789ABCDEFull);

        err = wasm_call(m, "rotr64", args, 1, &result, 1);
        WASM_CHECK_OK(t, err);
        if (err == WASM_OK) WASM_CHECK_I64(t, result.of.i64, (int64_t)0x8123456789ABCDEFull);
    }

    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_wide_arithmetic_feature_gate) {
    static const uint8_t sections[] = {
        0x01, 0x08, 0x01, 0x60, 0x02, 0x7E, 0x7E, 0x02, 0x7E, 0x7E,
        0x03, 0x02, 0x01, 0x00,
        0x07, 0x07, 0x01, 0x03, 'm', 'u', 'l', 0x00, 0x00,
        0x0A, 0x0A, 0x01, 0x08, 0x00, 0x20, 0x00, 0x20, 0x01, 0xFC, 0x15, 0x0B,
    };
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t args[2];
    wasm_value_t results[2];
    wasm_error_t err;

    emit_header(&mod);
    emit_bytes(&mod, sections, sizeof(sections));

    wasm_init_features(&rt, WASM_FEATURES_STANDARD);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m == NULL, "%s", "expected wide arithmetic to be disabled");
    CHECK_MSG(t, strstr(rt.error_msg, "wide arithmetic") != NULL, "%s", rt.error_msg);
    if (m != NULL) wasm_module_free(m);
    wasm_destroy(&rt);

    wasm_init(&rt);
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (m != NULL) {
        args[0] = wasm_i64(-3);
        args[1] = wasm_i64(5);
        err = wasm_call(m, "mul", args, 2, results, 2);
        CHECK_MSG(t, err == WASM_OK, "%s", rt.error_msg);
        WASM_CHECK_I64(t, results[0].of.i64, -15);
        WASM_CHECK_I64(t, results[1].of.i64, -1);

        args[0] = wasm_i64(INT64_MIN);
        args[1] = wasm_i64(INT64_MIN);
        err = wasm_call(m, "mul", args, 2, results, 2);
        CHECK_MSG(t, err == WASM_OK, "%s", rt.error_msg);
        WASM_CHECK_I64(t, results[0].of.i64, 0);
        WASM_CHECK_I64(t, results[1].of.i64, INT64_C(0x4000000000000000));
        wasm_module_free(m);
    }
    wasm_destroy(&rt);
}

static wasm_error_t wasm_test_host_set_payload_only(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                                    wasm_value_t* results, uint32_t num_results, void* userdata) {
    (void)mod;
    (void)args;
    (void)num_args;
    (void)num_results;
    (void)userdata;
    results[0].of.i32 = 7;
    return WASM_OK;
}

static wasm_error_t wasm_test_host_return_i32(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                              wasm_value_t* results, uint32_t num_results, void* userdata) {
    (void)mod;
    (void)args;
    (void)num_args;
    (void)num_results;
    (void)userdata;
    results[0] = wasm_i32(0x1234);
    return WASM_OK;
}

TEST(test_host_results_must_match_the_import_type) {
    /* get() returns env.get(), declared () -> i32; ref() returns ref.is_null(env.ref()), declared () -> anyref. */
    static const uint8_t module_bytes[] = {
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x09, 0x02, 0x60, 0x00, 0x01, 0x7f, 0x60, 0x00, 0x01,
        0x6e, 0x02, 0x15, 0x02, 0x03, 0x65, 0x6e, 0x76, 0x03, 0x67, 0x65, 0x74, 0x00, 0x00, 0x03, 0x65, 0x6e, 0x76,
        0x03, 0x72, 0x65, 0x66, 0x00, 0x01, 0x03, 0x03, 0x02, 0x00, 0x00, 0x07, 0x0d, 0x02, 0x03, 0x67, 0x65, 0x74,
        0x00, 0x02, 0x03, 0x72, 0x65, 0x66, 0x00, 0x03, 0x0a, 0x0c, 0x02, 0x04, 0x00, 0x10, 0x00, 0x0b, 0x05, 0x00,
        0x10, 0x01, 0xd1, 0x0b,
    };
    wasm_valtype_t anyref_result = WASM_TYPE_ANYREF;
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_import_t imp;
    wasm_value_t result = wasm_i32(0);

    wasm_init(&rt);
    WASM_CHECK_OK(t, wasm_bind_host_func(&rt, "env", "get", "(i)", wasm_test_host_set_payload_only, NULL));
    memset(&imp, 0, sizeof(imp));
    imp.module = "env";
    imp.name = "ref";
    imp.type.num_results = 1;
    imp.type.results = &anyref_result;
    imp.func = wasm_test_host_return_i32;
    WASM_CHECK_OK(t, wasm_register_import(&rt, &imp));
    m = wasm_load(&rt, module_bytes, sizeof(module_bytes));
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }

    WASM_CHECK_OK(t, wasm_call(m, "get", NULL, 0, &result, 1));
    CHECK(t, result.type == WASM_TYPE_I32 && result.of.i32 == 7);
    CHECK(t, wasm_call(m, "ref", NULL, 0, &result, 1) == WASM_ERR_TYPE_MISMATCH);
    CHECK_MSG(t, strstr(rt.error_msg, "host function result 0") != NULL, "%s", rt.error_msg);

    wasm_module_free(m);
    wasm_destroy(&rt);
}

/* Exports i32_f32_s, i32_f32_u, i32_f64_s, i32_f64_u, i64_f32_s, i64_f32_u, i64_f64_s, and i64_f64_u, which run
 * each saturating truncation on the float whose bits they take. */
static const uint8_t wasm_test_trunc_sat_sections[] = {
    0x01, 0x15, 0x04, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x60, 0x01, 0x7E, 0x01, 0x7F, 0x60, 0x01, 0x7F,
    0x01, 0x7E, 0x60, 0x01, 0x7E, 0x01, 0x7E, 0x03, 0x09, 0x08, 0x00, 0x00, 0x01, 0x01, 0x02, 0x02,
    0x03, 0x03, 0x07, 0x61, 0x08, 0x09, 0x69, 0x33, 0x32, 0x5F, 0x66, 0x33, 0x32, 0x5F, 0x73, 0x00,
    0x00, 0x09, 0x69, 0x33, 0x32, 0x5F, 0x66, 0x33, 0x32, 0x5F, 0x75, 0x00, 0x01, 0x09, 0x69, 0x33,
    0x32, 0x5F, 0x66, 0x36, 0x34, 0x5F, 0x73, 0x00, 0x02, 0x09, 0x69, 0x33, 0x32, 0x5F, 0x66, 0x36,
    0x34, 0x5F, 0x75, 0x00, 0x03, 0x09, 0x69, 0x36, 0x34, 0x5F, 0x66, 0x33, 0x32, 0x5F, 0x73, 0x00,
    0x04, 0x09, 0x69, 0x36, 0x34, 0x5F, 0x66, 0x33, 0x32, 0x5F, 0x75, 0x00, 0x05, 0x09, 0x69, 0x36,
    0x34, 0x5F, 0x66, 0x36, 0x34, 0x5F, 0x73, 0x00, 0x06, 0x09, 0x69, 0x36, 0x34, 0x5F, 0x66, 0x36,
    0x34, 0x5F, 0x75, 0x00, 0x07, 0x0A, 0x41, 0x08, 0x07, 0x00, 0x20, 0x00, 0xBE, 0xFC, 0x00, 0x0B,
    0x07, 0x00, 0x20, 0x00, 0xBE, 0xFC, 0x01, 0x0B, 0x07, 0x00, 0x20, 0x00, 0xBF, 0xFC, 0x02, 0x0B,
    0x07, 0x00, 0x20, 0x00, 0xBF, 0xFC, 0x03, 0x0B, 0x07, 0x00, 0x20, 0x00, 0xBE, 0xFC, 0x04, 0x0B,
    0x07, 0x00, 0x20, 0x00, 0xBE, 0xFC, 0x05, 0x0B, 0x07, 0x00, 0x20, 0x00, 0xBF, 0xFC, 0x06, 0x0B,
    0x07, 0x00, 0x20, 0x00, 0xBF, 0xFC, 0x07, 0x0B,
};

/* Returns the saturating truncation of value to a 32- or 64-bit integer, as bits zero-extended from its width. */
static uint64_t wasm_test_trunc_sat(double value, int is_signed, int is_64) {
    double t;

    if (value != value) return 0;
    t = trunc(value);
    if (is_signed) {
        if (t < (is_64 ? -9223372036854775808.0 : -2147483648.0))
            return is_64 ? UINT64_C(0x8000000000000000) : UINT64_C(0x80000000);
        if (t >= (is_64 ? 9223372036854775808.0 : 2147483648.0))
            return is_64 ? UINT64_C(0x7FFFFFFFFFFFFFFF) : UINT64_C(0x7FFFFFFF);
        return is_64 ? (uint64_t)(int64_t)t : (uint64_t)(uint32_t)(int32_t)t;
    }
    if (t < 0.0) return 0;
    if (t >= (is_64 ? 18446744073709551616.0 : 4294967296.0)) return is_64 ? UINT64_MAX : UINT64_C(0xFFFFFFFF);
    return (uint64_t)t;
}

TEST(test_trunc_sat_saturates_every_edge_value) {
    static const uint32_t f32_bits[] = {
        0x7FC00000u, 0xFFC00001u, 0x7FA00000u, 0x7F800000u, 0xFF800000u, 0x00000000u,
        0x80000000u, 0x00000001u, 0x3F000000u, 0xBF000000u, 0xBF7FFFFFu, 0x3FC00000u,
        0xC2F70000u, 0x4EFFFFFFu, 0x4F000000u, 0xCF000000u, 0xCF000001u, 0x4F7FFFFFu,
        0x4F800000u, 0x5EFFFFFFu, 0x5F000000u, 0xDF000000u, 0xDF000001u, 0x5F7FFFFFu,
        0x5F800000u, 0x7F7FFFFFu, 0xFF7FFFFFu,
    };
    static const uint64_t f64_bits[] = {
        UINT64_C(0x7FF8000000000000), UINT64_C(0xFFF0000000000001), UINT64_C(0x7FF0000000000000),
        UINT64_C(0xFFF0000000000000), UINT64_C(0x0000000000000000), UINT64_C(0x8000000000000000),
        UINT64_C(0x41DFFFFFFFC00000), UINT64_C(0x41DFFFFFFFE00000), UINT64_C(0x41E0000000000000),
        UINT64_C(0xC1E0000000000000), UINT64_C(0xC1E0000000100000), UINT64_C(0xC1E0000000200000),
        UINT64_C(0x41EFFFFFFFE00000), UINT64_C(0x41EFFFFFFFF00000), UINT64_C(0x41F0000000000000),
        UINT64_C(0x43DFFFFFFFFFFFFF), UINT64_C(0x43E0000000000000), UINT64_C(0xC3E0000000000000),
        UINT64_C(0xC3E0000000000001), UINT64_C(0x43EFFFFFFFFFFFFF), UINT64_C(0x43F0000000000000),
        UINT64_C(0x7E37E43C8800759C), UINT64_C(0xFE37E43C8800759C), UINT64_C(0x0000000000000001),
        UINT64_C(0xBFE0000000000000), UINT64_C(0xBFEFFFFFFFF24190), UINT64_C(0x3FE0000000000000),
        UINT64_C(0xC05EF00000000000),
    };
    static const char* const names[] = { "i32_f32_s", "i32_f32_u", "i32_f64_s", "i32_f64_u",
                                         "i64_f32_s", "i64_f32_u", "i64_f64_s", "i64_f64_u" };
    wasm_runtime_t rt;
    wasm_module_t* m;
    uint32_t op;
    uint32_t i;

    wasm_init(&rt);
    m = wasm_test_load_sections(&rt, wasm_test_trunc_sat_sections, sizeof(wasm_test_trunc_sat_sections));
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    for (op = 0; op < COUNTOF(names); op++) {
        int is_64 = op >= 4;
        int is_signed = (op & 1u) == 0;
        int from_f64 = (op & 2u) != 0;
        uint32_t count = from_f64 ? (uint32_t)COUNTOF(f64_bits) : (uint32_t)COUNTOF(f32_bits);

        for (i = 0; i < count; i++) {
            wasm_value_t arg;
            wasm_value_t result;
            uint64_t expected;
            uint64_t actual;
            double value;

            if (from_f64) {
                memcpy(&value, &f64_bits[i], sizeof(value));
                arg = wasm_i64((int64_t)f64_bits[i]);
            } else {
                float narrow;

                memcpy(&narrow, &f32_bits[i], sizeof(narrow));
                value = (double)narrow;
                arg = wasm_i32((int32_t)f32_bits[i]);
            }
            expected = wasm_test_trunc_sat(value, is_signed, is_64);
            memset(&result, 0, sizeof(result));
            WASM_CHECK_OK(t, wasm_call(m, names[op], &arg, 1, &result, 1));
            actual = is_64 ? (uint64_t)result.of.i64 : (uint64_t)(uint32_t)result.of.i32;
            CHECK_MSG(t, actual == expected, "%s(%u) returned 0x%llx, not 0x%llx", names[op], (unsigned)i,
                      (unsigned long long)actual, (unsigned long long)expected);
        }
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
}

/* Exports inc, twice, and table, which return ref.func of a function in a table, ref.func of the import
 * host.twice, and the table's element, and loop(n), which calls through both references n times. */
static const uint8_t wasm_test_ref_func_sections[] = {
    0x01, 0x0A, 0x02, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x60, 0x00, 0x01, 0x70, 0x02, 0x0E, 0x01, 0x04,
    0x68, 0x6F, 0x73, 0x74, 0x05, 0x74, 0x77, 0x69, 0x63, 0x65, 0x00, 0x00, 0x03, 0x06, 0x05, 0x00,
    0x01, 0x01, 0x01, 0x00, 0x04, 0x04, 0x01, 0x70, 0x00, 0x01, 0x07, 0x1E, 0x04, 0x03, 0x69, 0x6E,
    0x63, 0x00, 0x02, 0x05, 0x74, 0x77, 0x69, 0x63, 0x65, 0x00, 0x03, 0x05, 0x74, 0x61, 0x62, 0x6C,
    0x65, 0x00, 0x04, 0x04, 0x6C, 0x6F, 0x6F, 0x70, 0x00, 0x05, 0x09, 0x0D, 0x02, 0x02, 0x00, 0x41,
    0x00, 0x0B, 0x00, 0x01, 0x01, 0x03, 0x00, 0x01, 0x00, 0x0A, 0x40, 0x05, 0x07, 0x00, 0x20, 0x00,
    0x41, 0x01, 0x6A, 0x0B, 0x04, 0x00, 0xD2, 0x01, 0x0B, 0x04, 0x00, 0xD2, 0x00, 0x0B, 0x06, 0x00,
    0x41, 0x00, 0x25, 0x00, 0x0B, 0x25, 0x01, 0x02, 0x7F, 0x03, 0x40, 0x20, 0x02, 0xD2, 0x01, 0x14,
    0x00, 0x21, 0x02, 0x20, 0x02, 0xD2, 0x00, 0x14, 0x00, 0x21, 0x02, 0x20, 0x01, 0x41, 0x01, 0x6A,
    0x22, 0x01, 0x20, 0x00, 0x49, 0x0D, 0x00, 0x0B, 0x20, 0x02, 0x0B,
};

static wasm_error_t wasm_test_twice(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                    wasm_value_t* results, uint32_t num_results, void* userdata) {
    (void)mod;
    (void)num_args;
    (void)num_results;
    (void)userdata;
    results[0] = wasm_i32((int32_t)((uint32_t)args[0].of.i32 * 2u));
    return WASM_OK;
}

TEST(test_ref_func_returns_one_reference_per_function) {
    static const char* const names[] = { "inc", "twice", "table" };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_module_t* target = NULL;
    wasm_value_t refs[3];
    wasm_value_t again;
    wasm_value_t arg;
    wasm_value_t result;
    uint32_t func_idx = UINT32_MAX;
    uint32_t i;

    wasm_init_metered(&rt);
    WASM_CHECK_OK(t, wasm_bind_host_func(&rt, "host", "twice", "i(i)", wasm_test_twice, NULL));
    m = wasm_test_load_sections(&rt, wasm_test_ref_func_sections, sizeof(wasm_test_ref_func_sections));
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    for (i = 0; i < COUNTOF(names); i++) {
        WASM_CHECK_OK(t, wasm_call(m, names[i], NULL, 0, &refs[i], 1));
        WASM_CHECK_OK(t, wasm_call(m, names[i], NULL, 0, &again, 1));
        CHECK_MSG(t, refs[i].of.funcref != UINT32_MAX && again.of.funcref == refs[i].of.funcref,
                  "%s returned references %u and %u", names[i], (unsigned)refs[i].of.funcref, (unsigned)again.of.funcref);
    }
    CHECK(t, refs[0].of.funcref == refs[2].of.funcref && refs[0].of.funcref != refs[1].of.funcref);
    WASM_CHECK_OK(t, wasm_func_ref_target(&rt, refs[0], &target, &func_idx));
    CHECK(t, target == m && func_idx == 1);
    WASM_CHECK_OK(t, wasm_func_ref_target(&rt, refs[1], &target, &func_idx));
    CHECK(t, target == m && func_idx == 0);
    arg = wasm_i32(5);
    WASM_CHECK_OK(t, wasm_call(m, "loop", &arg, 1, &result, 1));
    WASM_CHECK_I32(t, result.of.i32, 62);
    result = wasm_i32(0);
    wasm_test_run_in_fuel_steps(t, m, "loop", &arg, 1, 1, 0, &result);
    WASM_CHECK_I32(t, result.of.i32, 62);
    wasm_module_free(m);
    wasm_destroy(&rt);
}

static const test_case exec_run_cases[] = {
    { "i32.add(3, 7) == 10", test_add },
    { "factorial(10) == 3628800", test_factorial },
    { "loop: sum(1..10) == 55", test_loop },
    { "loop type index preserves block params on br_if", test_loop_type_index_block },
    { "sign-extension ops: i32/i64 extend*_s", test_sign_extension_ops },
    { "multivalue if: type-index block returns two values", test_multivalue_if_block },
    { "multivalue br: block branch preserves two results", test_multivalue_branch_block },
    { "multivalue loop: br 0 preserves loop params", test_multivalue_loop_params },
    { "float copies/sign: signaling NaN payloads", test_float_signaling_nan_bits },
    { "rotates: zero-count paths avoid shift-width UB", test_rotate_by_zero },
    { "wide arithmetic: rejected when disabled, 128-bit products when enabled", test_wide_arithmetic_feature_gate },
    { "host import: results must match the declared type", test_host_results_must_match_the_import_type },
    { "f64 arithmetic: a NaN result takes the first NaN operand's payload", test_f64_arithmetic_propagates_the_first_nan_operand },
    { "float NaN results: the first NaN operand made quiet, else the positive canonical NaN",
      test_float_nan_results_follow_one_model },
    { "trap on i32.div_s by zero", test_div_by_zero },
    { "saturating truncations: NaNs, infinities, and out-of-range values saturate", test_trunc_sat_saturates_every_edge_value },
    { "ref.func: returns one reference per function, cached or not", test_ref_func_returns_one_reference_per_function },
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
    { "operands: a call's result is used above any number of pending operands", test_run_a_call_result_is_used_above_many_pending_operands },
    { "operands: a dropped v128 constant leaves those below as they were", test_run_a_dropped_v128_constant_leaves_the_operands_below },
    { "exceptions: the search for a clause goes from inner to outer blocks and follows delegates", test_run_finds_the_clauses_that_cover_an_instruction },
};
const test_suite exec_run_suite = { "exec.run", exec_run_cases, COUNTOF(exec_run_cases) };
