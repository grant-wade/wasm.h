#include "../support.h"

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
        int32_t n = how == 3 ? 20 : 200; /* calls through the host also nest on the C stack */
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
            if (m) err = wasm_test_run_rec(m, 20, (int32_t)(fail_at % 4u), &sum);
        }
        if (g_wasm_test_alloc_fail_countdown != 0) {
            completed = 1;
            WASM_CHECK_OK(t, err);
        }
        if (err == WASM_OK)
            WASM_CHECK_I32(t, sum, 5 * 20 * 21);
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

#if WASM_REGISTER_VM
TEST(test_run_names_unsupported_instructions) {
    /* (func (export "f") (atomic.fence)) (func (export "g") (result i32) (return (i32.const 3)) (atomic.fence)) */
    static const uint8_t sections[] = {
        0x01, 0x08, 0x02, 0x60, 0x00, 0x00, 0x60, 0x00, 0x01, 0x7F, 0x03, 0x03, 0x02, 0x00, 0x01, 0x07, 0x09, 0x02,
        0x01, 0x66, 0x00, 0x00, 0x01, 0x67, 0x00, 0x01, 0x0A, 0x10, 0x02, 0x05, 0x00, 0xFE, 0x03, 0x00, 0x0B, 0x08,
        0x00, 0x41, 0x03, 0x0F, 0xFE, 0x03, 0x00, 0x0B,
    };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_value_t result = wasm_i32(0);

    wasm_init(&rt);
    m = wasm_test_load_sections(&rt, sections, sizeof(sections));
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (m) {
        CHECK(t, wasm_call(m, "f", NULL, 0, NULL, 0) == WASM_ERR_TRAP);
        CHECK_MSG(t, strstr(rt.error_msg, "instruction 0xFE 0x03") != NULL, "%s", rt.error_msg);
        WASM_CHECK_OK(t, wasm_call(m, "g", NULL, 0, &result, 1));
        WASM_CHECK_I32(t, result.of.i32, 3);
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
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
#endif
    { "calls: other modules run on their own memory, also through tail calls and tables", test_run_calls_across_modules_switch_memories },
    { "gc: collections find and move the references locals and operands of running frames hold", test_run_collections_find_references_in_frames },
#if WASM_REGISTER_VM
    { "unsupported instructions: their functions load and trap with their name when called", test_run_names_unsupported_instructions },
#endif
};
const test_suite exec_run_suite = { "exec.run", exec_run_cases, COUNTOF(exec_run_cases) };
