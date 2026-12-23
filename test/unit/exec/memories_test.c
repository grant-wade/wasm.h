#include "../support.h"

#ifdef WASM_TEST_MODULAR
#include "../../../src/memory_internal.h"
#include "../../../src/simd/vector.h"
#endif

/* Locals that make a frame larger than what an op of the register VM can name. */
#define WIDE_LOCALS 70000u

/* A module with one function, "f", whose locals after its parameters are filler i64s and num_locals of types. */
typedef struct wasm_test_function_t {
    const wasm_valtype_t* params;
    uint32_t num_params;
    wasm_valtype_t result; /* WASM_TYPE_VOID if it has none */
    uint32_t filler;
    const wasm_valtype_t* locals;
    uint32_t num_locals;
    const wasm_builder_t* body; /* without the end */
} wasm_test_function_t;

/* Memories of the modules below: 0 and 1 have one page, 2 has 1000 pages of one byte and is not shared, and 3 is
 * shared. */
#define NUM_MEMORIES 4u
#define BYTE_PAGES 1000u

static wasm_module_t* wasm_test_memories_load(test_ctx* t, wasm_runtime_t* rt, const wasm_test_function_t* f,
                                              int is_64) {
    uint8_t limits = is_64 ? 0x04 : 0x00;
    wasm_builder_t mod = { 0 };
    wasm_builder_t sec = { 0 };
    wasm_builder_t code = { 0 };
    wasm_module_t* m;
    uint32_t i;

    emit_header(&mod);
    emit_leb128_u32(&sec, 1);
    emit(&sec, 0x60);
    emit_leb128_u32(&sec, f->num_params);
    for (i = 0; i < f->num_params; i++) emit(&sec, (uint8_t)f->params[i]);
    emit_leb128_u32(&sec, f->result != WASM_TYPE_VOID);
    if (f->result != WASM_TYPE_VOID) emit(&sec, (uint8_t)f->result);
    emit_section(&mod, 1, sec.buf, sec.len);

    sec.len = 0;
    emit_leb128_u32(&sec, 1);
    emit_leb128_u32(&sec, 0);
    emit_section(&mod, 3, sec.buf, sec.len);

    sec.len = 0;
    emit_leb128_u32(&sec, NUM_MEMORIES);
    for (i = 0; i < 2; i++) {
        emit(&sec, limits);
        emit_leb128_u32(&sec, 1);
    }
    emit(&sec, limits | 0x08);
    emit_leb128_u32(&sec, BYTE_PAGES);
    emit_leb128_u32(&sec, 0);
    emit(&sec, limits | 0x03);
    emit_leb128_u32(&sec, 1);
    emit_leb128_u32(&sec, 2);
    emit_section(&mod, 5, sec.buf, sec.len);

    sec.len = 0;
    emit_leb128_u32(&sec, 1);
    emit_export_func(&sec, "f", 0);
    emit_section(&mod, 7, sec.buf, sec.len);

    emit_leb128_u32(&code, 1u + f->num_locals);
    emit_leb128_u32(&code, f->filler);
    emit(&code, 0x7E);
    for (i = 0; i < f->num_locals; i++) {
        emit_leb128_u32(&code, 1);
        emit(&code, (uint8_t)f->locals[i]);
    }
    emit_bytes(&code, f->body->buf, f->body->len);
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

static wasm_runtime_t* wasm_test_memories_runtime(int meter_fuel) {
    wasm_runtime_t* rt;
    wasm_config_t cfg;

    wasm_config_default(&cfg);
    cfg.max_function_locals = 0;
    cfg.max_stack_values = 1u << 20;
    cfg.meter_fuel = meter_fuel;
    rt = wasm_runtime_new(&wasm_test_allocator, &cfg);
    if (!rt) abort();
    return rt;
}

static void emit_local(wasm_builder_t* b, uint8_t op, uint32_t index) {
    emit(b, op);
    emit_leb128_u32(b, index);
}

static void emit_index_const(wasm_builder_t* b, int is_64, uint32_t value) {
    emit(b, is_64 ? 0x42 : 0x41);
    if (is_64)
        emit_leb128_i64(b, (int64_t)value);
    else
        emit_leb128_i32(b, (int32_t)value);
}

/* Forms of an address that is the sum of two locals. */
enum { FORM_LOCAL, FORM_OFFSET, FORM_INDEXED, FORM_SCALED, NUM_FORMS };

/* Pushes the address of locals p and q, of which only FORM_INDEXED and FORM_SCALED read q; returns what those add to
 * the value of p, where q holds 5. */
static uint32_t emit_address(wasm_builder_t* b, int form, int is_64, uint32_t p, uint32_t q) {
    uint8_t add = is_64 ? 0x7C : 0x6A;

    emit_local(b, 0x20, p);
    if (form == FORM_LOCAL) return 0;
    if (form == FORM_OFFSET) {
        emit_index_const(b, is_64, 24);
        emit(b, add);
        return 24;
    }
    emit_local(b, 0x20, q);
    if (form == FORM_SCALED) {
        emit_index_const(b, is_64, 8);
        emit(b, is_64 ? 0x7E : 0x6C);
    }
    emit(b, add);
    return form == FORM_SCALED ? 40 : 5;
}

typedef struct wasm_test_access_t {
    uint16_t op; /* a scalar opcode, or 0xFD00 + the subopcode */
    uint8_t width;
    wasm_valtype_t type;
} wasm_test_access_t;

static const wasm_test_access_t wasm_test_accesses[] = {
    { 0x28, 4, WASM_TYPE_I32 },    { 0x29, 8, WASM_TYPE_I64 },    { 0x2A, 4, WASM_TYPE_F32 },
    { 0x2B, 8, WASM_TYPE_F64 },    { 0x2C, 1, WASM_TYPE_I32 },    { 0x2D, 1, WASM_TYPE_I32 },
    { 0x2E, 2, WASM_TYPE_I32 },    { 0x2F, 2, WASM_TYPE_I32 },    { 0x30, 1, WASM_TYPE_I64 },
    { 0x31, 1, WASM_TYPE_I64 },    { 0x32, 2, WASM_TYPE_I64 },    { 0x33, 2, WASM_TYPE_I64 },
    { 0x34, 4, WASM_TYPE_I64 },    { 0x35, 4, WASM_TYPE_I64 },    { 0x36, 4, WASM_TYPE_I32 },
    { 0x37, 8, WASM_TYPE_I64 },    { 0x38, 4, WASM_TYPE_F32 },    { 0x39, 8, WASM_TYPE_F64 },
    { 0x3A, 1, WASM_TYPE_I32 },    { 0x3B, 2, WASM_TYPE_I32 },    { 0x3C, 1, WASM_TYPE_I64 },
    { 0x3D, 2, WASM_TYPE_I64 },    { 0x3E, 4, WASM_TYPE_I64 },    { 0xFD00, 16, WASM_TYPE_V128 },
    { 0xFD01, 8, WASM_TYPE_V128 }, { 0xFD02, 8, WASM_TYPE_V128 }, { 0xFD03, 8, WASM_TYPE_V128 },
    { 0xFD04, 8, WASM_TYPE_V128 }, { 0xFD05, 8, WASM_TYPE_V128 }, { 0xFD06, 8, WASM_TYPE_V128 },
    { 0xFD07, 1, WASM_TYPE_V128 }, { 0xFD08, 2, WASM_TYPE_V128 }, { 0xFD09, 4, WASM_TYPE_V128 },
    { 0xFD0A, 8, WASM_TYPE_V128 }, { 0xFD0B, 16, WASM_TYPE_V128 }, { 0xFD54, 1, WASM_TYPE_V128 },
    { 0xFD55, 2, WASM_TYPE_V128 }, { 0xFD56, 4, WASM_TYPE_V128 }, { 0xFD57, 8, WASM_TYPE_V128 },
    { 0xFD58, 1, WASM_TYPE_V128 }, { 0xFD59, 2, WASM_TYPE_V128 }, { 0xFD5A, 4, WASM_TYPE_V128 },
    { 0xFD5B, 8, WASM_TYPE_V128 }, { 0xFD5C, 4, WASM_TYPE_V128 }, { 0xFD5D, 8, WASM_TYPE_V128 },
};

static int wasm_test_is_lane_access(const wasm_test_access_t* access) {
    return access->op >= 0xFD54 && access->op <= 0xFD5B;
}

static int wasm_test_is_store(const wasm_test_access_t* access) {
    return (access->op >= 0x36 && access->op <= 0x3E) || access->op == 0xFD0B ||
           (access->op >= 0xFD58 && access->op <= 0xFD5B);
}

/* Sets expected to the value a load of access gives for the bytes at p, or what a lane load makes of vector. */
static void wasm_test_expected_load(const wasm_test_access_t* access, const uint8_t* p, uint32_t lane,
                                    const wasm_value_t* vector, wasm_value_t* expected) {
    uint64_t bits = 0;
    uint32_t i;

    memset(expected, 0, sizeof(*expected));
    expected->type = access->type;
    if (access->type == WASM_TYPE_V128) {
        wasm__v128_t value;

        if (wasm_test_is_lane_access(access)) {
            memcpy(value.bytes, vector->of.v128, 16);
            memcpy(value.bytes + lane * access->width, p, access->width);
        } else {
            value = wasm__simd_load(access->op & 0xFFu, p);
        }
        memcpy(expected->of.v128, value.bytes, 16);
        return;
    }
    for (i = 0; i < access->width; i++) bits |= (uint64_t)p[i] << (8u * i);
    if ((access->op >= 0x2C && access->op <= 0x34 && access->op % 2u == 0) && access->width < 8 &&
        (bits >> (8u * access->width - 1u)) != 0)
        bits |= UINT64_MAX << (8u * access->width);
    if (access->type == WASM_TYPE_I32 || access->type == WASM_TYPE_F32)
        expected->of.i32 = (int32_t)(uint32_t)bits;
    else
        expected->of.i64 = (int64_t)bits;
}

static int wasm_test_same_value(const wasm_value_t* a, const wasm_value_t* b, wasm_valtype_t type) {
    if (type == WASM_TYPE_V128) return memcmp(a->of.v128, b->of.v128, 16) == 0;
    if (type == WASM_TYPE_I32 || type == WASM_TYPE_F32) return a->of.i32 == b->of.i32;
    return a->of.i64 == b->of.i64;
}

/* Checks access through memory at p + 5 * k + offset, in the address form given, for p in and out of bounds. */
static void wasm_test_check_access(test_ctx* t, wasm_runtime_t* rt, const wasm_test_access_t* access, uint32_t memory,
                                   int is_64, int form, uint32_t filler) {
    wasm_valtype_t index = is_64 ? WASM_TYPE_I64 : WASM_TYPE_I32;
    wasm_valtype_t types[3];
    wasm_value_t args[3];
    wasm_value_t result;
    wasm_test_function_t f;
    wasm_builder_t body = { 0 };
    uint32_t lane = access->op % 2u ? 16u / access->width - 1u : 0u;
    uint32_t offset = 3;
    uint32_t local = 3u + filler; /* copies of the parameters */
    uint32_t added;
    uint32_t size;
    uint8_t before[64];
    uint8_t* data;
    wasm_module_t* m;
    uint32_t i;

    types[0] = types[1] = index;
    types[2] = access->type;
    for (i = 0; i < 3; i++) {
        emit_local(&body, 0x20, i);
        emit_local(&body, 0x21, local + i);
    }
    added = emit_address(&body, form, is_64, local, local + 1u) + offset;
    if (wasm_test_is_store(access) || wasm_test_is_lane_access(access)) emit_local(&body, 0x20, local + 2u);
    if (access->op >= 0xFD00) emit(&body, 0xFD);
    emit(&body, (uint8_t)access->op);
    emit_memarg(&body, 0, memory != 0, memory, offset);
    if (wasm_test_is_lane_access(access)) emit(&body, (uint8_t)lane);
    if (wasm_test_is_store(access)) emit_local(&body, 0x20, local + 2u);

    memset(&f, 0, sizeof(f));
    f.params = types;
    f.num_params = 3;
    f.result = access->type;
    f.filler = filler;
    f.locals = types;
    f.num_locals = 3;
    f.body = &body;
    m = wasm_test_memories_load(t, rt, &f, is_64);
    if (!m) return;
    data = wasm_memory_data(m, memory);
    size = (uint32_t)wasm_memory_size(m, memory);
    for (i = 0; i < size; i++) data[i] = (uint8_t)(i * 37u + (i >> 8) + 129u);

    memset(args, 0, sizeof(args));
    args[2].type = access->type;
    for (i = 0; i < 16; i++) args[2].of.v128[i] = (uint8_t)(0xF1u - i * 13u);
    for (i = 0; i < 4; i++) {
        /* the last is out of bounds */
        uint32_t at = i == 0 ? added : i == 1 ? added + 77u : size - access->width + (i - 2u);
        uint32_t first = at < 24u ? 0u : at - 24u;
        uint32_t kept = first + 64u <= size ? 64u : size - first;
        wasm_error_t err;

        args[0] = is_64 ? wasm_i64((int64_t)at - (int64_t)added) : wasm_i32((int32_t)(at - added));
        args[1] = is_64 ? wasm_i64(5) : wasm_i32(5);
        memcpy(before, data + first, kept);
        memset(&result, 0, sizeof(result));
        err = wasm_call(m, "f", args, 3, &result, 1);
        if (i == 3) {
            CHECK_MSG(t, err == WASM_ERR_OUT_OF_BOUNDS, "op %x memory %u form %d: %s", (unsigned)access->op,
                      (unsigned)memory, form, wasm_error_string(err));
        } else if (err != WASM_OK) {
            CHECK_MSG(t, 0, "op %x memory %u form %d: %s", (unsigned)access->op, (unsigned)memory, form,
                      wasm_error_string(err));
        } else if (wasm_test_is_store(access)) {
            uint32_t from = wasm_test_is_lane_access(access) ? lane * access->width : 0u;

            memcpy(before + (at - first), args[2].of.v128 + from, access->width);
        } else {
            wasm_value_t expected;

            wasm_test_expected_load(access, data + at, lane, &args[2], &expected);
            CHECK_MSG(t, wasm_test_same_value(&result, &expected, access->type), "op %x memory %u form %d address %u",
                      (unsigned)access->op, (unsigned)memory, form, (unsigned)at);
        }
        CHECK_MSG(t, memcmp(before, data + first, kept) == 0, "op %x memory %u form %d changes the wrong bytes",
                  (unsigned)access->op, (unsigned)memory, form);
    }
    wasm_module_free(m);
}

TEST(test_memories_every_access_reaches_its_bytes) {
    wasm_runtime_t* rt = wasm_test_memories_runtime(0);
    size_t i;
    uint32_t memory;
    int is_64;
    int form;

    for (i = 0; i < COUNTOF(wasm_test_accesses); i++) {
        for (is_64 = 0; is_64 < 2; is_64++) {
            for (memory = 0; memory < NUM_MEMORIES; memory++) {
                for (form = 0; form < NUM_FORMS; form++)
                    wasm_test_check_access(t, rt, &wasm_test_accesses[i], memory, is_64, form, 1);
            }
            wasm_test_check_access(t, rt, &wasm_test_accesses[i], (uint32_t)is_64, is_64, FORM_SCALED, WIDE_LOCALS);
        }
    }
    wasm_runtime_free(rt);
}

/* Returns what the read-modify-write with subopcode group kind stores over old; cmpxchg compares with 7. */
static uint64_t wasm_test_atomic_model(uint32_t kind, uint64_t old, uint64_t value, uint64_t mask) {
    switch (kind) {
        case 2:
            return (old + value) & mask;
        case 3:
            return (old - value) & mask;
        case 4:
            return old & value;
        case 5:
            return (old | value) & mask;
        case 6:
            return (old ^ value) & mask;
        case 7:
            return value & mask;
        default:
            return old == 7 ? value & mask : old;
    }
}

static uint64_t wasm_test_read_le(const uint8_t* p, uint32_t size) {
    uint64_t v = 0;
    uint32_t i;

    for (i = 0; i < size; i++) v |= (uint64_t)p[i] << (8u * i);
    return v;
}

/* kind is the group of seven subopcodes: 0 loads, 1 stores, 2 to 7 read-modify-writes, 8 cmpxchg. */
static void wasm_test_check_atomic(test_ctx* t, wasm_runtime_t* rt, uint32_t kind, uint32_t which, uint32_t memory,
                                   int is_64, uint32_t filler) {
    static const uint8_t sizes[7] = { 4, 8, 1, 2, 1, 2, 4 };
    static const uint64_t olds[] = { 0, 7, UINT64_C(0x8182838485868788), UINT64_MAX };
    int is_i64 = which == 1 || which >= 4;
    uint32_t size = sizes[which];
    uint32_t align_log2 = size == 1 ? 0u : size == 2 ? 1u : size == 4 ? 2u : 3u;
    uint64_t mask = size == 8 ? UINT64_MAX : (UINT64_C(1) << (8u * size)) - 1u;
    uint64_t value = UINT64_C(0xF0E1D2C3B4A59687);
    wasm_valtype_t types[2];
    wasm_value_t args[2];
    wasm_value_t result;
    wasm_test_function_t f;
    wasm_builder_t body = { 0 };
    uint32_t local = 2u + filler;
    uint8_t* data;
    wasm_module_t* m;
    size_t i;

    types[0] = is_64 ? WASM_TYPE_I64 : WASM_TYPE_I32;
    types[1] = is_i64 ? WASM_TYPE_I64 : WASM_TYPE_I32;
    for (i = 0; i < 2; i++) {
        emit_local(&body, 0x20, (uint32_t)i);
        emit_local(&body, 0x21, local + (uint32_t)i);
    }
    emit_local(&body, 0x20, local);
    if (kind == 8) emit_index_const(&body, is_i64, 7);
    if (kind > 0) emit_local(&body, 0x20, local + 1u);
    emit(&body, 0xFE);
    emit(&body, (uint8_t)(0x10u + 7u * kind + which));
    emit_memarg(&body, align_log2, memory != 0, memory, 16);
    if (kind == 1) emit_local(&body, 0x20, local + 1u);
    memset(&f, 0, sizeof(f));
    f.params = types;
    f.num_params = 2;
    f.result = types[1];
    f.filler = filler;
    f.locals = types;
    f.num_locals = 2;
    f.body = &body;
    m = wasm_test_memories_load(t, rt, &f, is_64);
    if (!m) return;
    data = wasm_memory_data(m, memory);
    memset(args, 0, sizeof(args));
    args[1] = is_i64 ? wasm_i64((int64_t)value) : wasm_i32((int32_t)(uint32_t)value);
    if (!is_i64) value &= UINT32_MAX;
    for (i = 0; i < COUNTOF(olds); i++) {
        uint64_t old = olds[i] & mask;
        uint64_t stored = kind == 0 ? old : kind == 1 ? value & mask : wasm_test_atomic_model(kind, old, value, mask);
        uint64_t got;
        uint32_t k;

        for (k = 0; k < 8; k++) data[24 + k] = (uint8_t)(k < size ? old >> (8u * k) : 0xA5u);
        args[0] = is_64 ? wasm_i64(8) : wasm_i32(8);
        memset(&result, 0, sizeof(result));
        WASM_CHECK_OK(t, wasm_call(m, "f", args, 2, &result, 1));
        got = is_i64 ? (uint64_t)result.of.i64 : (uint32_t)result.of.i32;
        CHECK_MSG(t, got == (kind == 1 ? value : old), "atomic %u.%u of %llx gives %llx", (unsigned)kind,
                  (unsigned)which, (unsigned long long)old, (unsigned long long)got);
        CHECK_MSG(t, wasm_test_read_le(data + 24, size) == stored && (size == 8 || data[24 + size] == 0xA5),
                  "atomic %u.%u of %llx stores %llx", (unsigned)kind, (unsigned)which, (unsigned long long)old,
                  (unsigned long long)wasm_test_read_le(data + 24, 8));
    }
    if (size > 1) {
        int64_t end = (int64_t)wasm_memory_size(m, memory) - 16;

        args[0] = is_64 ? wasm_i64(1) : wasm_i32(1);
        CHECK(t, wasm_call(m, "f", args, 2, &result, 1) == WASM_ERR_TRAP);
        CHECK_MSG(t, strcmp(wasm_runtime_error_message(rt), "unaligned atomic") == 0, "%s",
                  wasm_runtime_error_message(rt));
        args[0] = is_64 ? wasm_i64(end - 1) : wasm_i32((int32_t)(end - 1)); /* out of bounds and unaligned */
        CHECK(t, wasm_call(m, "f", args, 2, &result, 1) == WASM_ERR_OUT_OF_BOUNDS);
    }
    wasm_module_free(m);
}

TEST(test_memories_every_atomic_reads_and_writes_its_bytes) {
    wasm_runtime_t* rt = wasm_test_memories_runtime(0);
    uint32_t kind;
    uint32_t which;
    uint32_t memory;
    int is_64;

    for (kind = 0; kind <= 8; kind++) {
        for (which = 0; which < 7; which++) {
            for (memory = 0; memory < NUM_MEMORIES; memory++) {
                for (is_64 = 0; is_64 < 2; is_64++) wasm_test_check_atomic(t, rt, kind, which, memory, is_64, 1);
            }
            wasm_test_check_atomic(t, rt, kind, which, 3, 0, WIDE_LOCALS);
        }
    }
    wasm_runtime_free(rt);
}

TEST(test_memories_wide_arithmetic_carries) {
    static const uint64_t values[] = { 0, 1, 2, UINT64_MAX, UINT64_MAX - 1u, UINT64_C(1) << 63,
                                       UINT64_C(0x123456789ABCDEF0), UINT32_MAX, UINT64_C(1) << 32 };
    static const wasm_valtype_t types[] = { WASM_TYPE_I64, WASM_TYPE_I64, WASM_TYPE_I64, WASM_TYPE_I64, WASM_TYPE_I32 };
    wasm_runtime_t* rt = wasm_test_memories_runtime(0);
    uint32_t op;
    int wide;

    for (op = 0x13; op <= 0x16; op++) {
        for (wide = 0; wide < 2; wide++) {
            uint32_t filler = wide ? WIDE_LOCALS : 1u;
            uint32_t local = 5u + filler;
            uint32_t count = op <= 0x14 ? 4u : 2u;
            wasm_builder_t body = { 0 };
            wasm_test_function_t f;
            wasm_module_t* m;
            size_t i;
            size_t k;

            for (i = 0; i < 4; i++) {
                emit_local(&body, 0x20, (uint32_t)i);
                emit_local(&body, 0x21, local + (uint32_t)i);
            }
            for (i = 0; i < count; i++) emit_local(&body, 0x20, local + (uint32_t)i);
            emit(&body, 0xFC);
            emit(&body, (uint8_t)op);
            emit_local(&body, 0x21, local + 1u);
            emit_local(&body, 0x21, local);
            emit_local(&body, 0x20, local + 1u);
            emit_local(&body, 0x20, local);
            emit_local(&body, 0x20, 4);
            emit(&body, 0x1B); /* the high half if the last parameter is set */
            memset(&f, 0, sizeof(f));
            f.params = types;
            f.num_params = 5;
            f.result = WASM_TYPE_I64;
            f.filler = filler;
            f.locals = types;
            f.num_locals = 4;
            f.body = &body;
            m = wasm_test_memories_load(t, rt, &f, 0);
            for (i = 0; m && i < COUNTOF(values); i++) {
                for (k = 0; k < COUNTOF(values); k++) {
                    uint64_t x = values[i];
                    uint64_t y = values[k];
                    wasm_value_t args[5];
                    wasm_value_t lo;
                    wasm_value_t hi;

                    args[0] = wasm_i64((int64_t)x);
                    args[1] = wasm_i64((int64_t)y);
                    args[2] = wasm_i64((int64_t)y);
                    args[3] = wasm_i64((int64_t)x);
                    args[4] = wasm_i32(0);
                    WASM_CHECK_OK(t, wasm_call(m, "f", args, 5, &lo, 1));
                    args[4] = wasm_i32(1);
                    WASM_CHECK_OK(t, wasm_call(m, "f", args, 5, &hi, 1));
                    if (op == 0x13) {
                        CHECK(t, (uint64_t)lo.of.i64 == x + y);
                        CHECK(t, (uint64_t)hi.of.i64 == y + x + (x + y < x));
                    } else if (op == 0x14) {
                        CHECK(t, (uint64_t)lo.of.i64 == x - y);
                        CHECK(t, (uint64_t)hi.of.i64 == y - x - (x < y));
                    } else {
                        uint64_t cross = (x >> 32) * (y & UINT32_MAX) + (((x & UINT32_MAX) * (y & UINT32_MAX)) >> 32);
                        uint64_t middle = (x & UINT32_MAX) * (y >> 32) + (cross & UINT32_MAX);
                        uint64_t high = (x >> 32) * (y >> 32) + (cross >> 32) + (middle >> 32);

                        if (op == 0x15) high -= ((x >> 63) ? y : 0u) + ((y >> 63) ? x : 0u);
                        CHECK(t, (uint64_t)lo.of.i64 == x * y);
                        CHECK(t, (uint64_t)hi.of.i64 == high);
                    }
                }
            }
            wasm_module_free(m);
        }
    }
    wasm_runtime_free(rt);
}

#if defined(WASM_TEST_THREADS)
static wasm_error_t wasm_test_memories_interrupt(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                                 wasm_value_t* results, uint32_t num_results, void* userdata) {
    (void)args;
    (void)num_args;
    (void)results;
    (void)num_results;
    if (*(const int*)userdata) wasm_runtime_interrupt(wasm_module_runtime(mod));
    return WASM_OK;
}

/* (module
     (type $f (func (param i32) (result i64)))
     (import "h" "interrupt" (func $interrupt))
     (memory $a 1 4) (memory $b i64 1 4) (memory $s 1 4 shared)
     (func (export "f") (type $f) (local $v v128) (local $w v128) (local $r externref) (local $lo i64) (local $hi i64)
       (local i64) (; more of them in a wide frame ;)
       (local.set $lo (i64.const 0x123456789ABCDEF))
       (loop $l
         (local.get $r)
         (i32.add (local.get 0) (i32.const 5))
         (local.get $v)
         (f64.const 1.5)
         (memory.fill $b (i64.extend_i32_u (local.get 0)) (local.get 0) (i64.const 200))
         (memory.copy $a $b (i32.const 300) (i64.extend_i32_u (local.get 0)) (i32.const 130))
         (memory.copy $s $a (i32.shl (local.get 0) (i32.const 6)) (i32.const 290) (i32.const 64))
         (drop (memory.grow $b (i64.const 0)))
         (drop (memory.grow $s (i32.const 9)))
         (local.set $w (i32x4.add (v128.load $b offset=8 (i64.const 3))
           (i32x4.mul (local.get $v) (v128.const i32x4 3 5 7 9))))
         (v128.store32_lane $s offset=4 2 (i32.const 0) (local.get $w))
         (local.set $w (i8x16.shuffle 0 17 2 19 4 21 6 23 8 25 10 27 12 29 14 31
           (local.get $w) (v128.load8x8_s $a (i32.const 301))))
         (i64.store $b (i64.const 40) (i64.atomic.rmw.add $s offset=8 (i32.const 8) (local.get $lo)))
         (drop (i32.atomic.rmw8.cmpxchg_u $s (i32.const 3) (i32.const 1) (local.get 0)))
         (call $interrupt)
         (i64.store $a (i32.const 600) (i64.extend_i32_u
           (memory.atomic.wait32 $s (i32.const 1000) (i32.const 0) (i64.const 1000))))
         (i64.store $a (i32.const 608) (i64.extend_i32_u
           (memory.atomic.wait64 $s (i32.const 1000) (i64.const 7) (i64.const -1))))
         (drop (memory.atomic.notify $s (i32.const 1000) (i32.const 1)))
         (i64.add128 (local.get $lo) (local.get $hi) (i64x2.extract_lane 1 (local.get $w))
           (i64.load $a (i32.const 600)))
         (local.set $hi) (local.set $lo)
         (i64.mul_wide_s (local.get $lo) (i64.add (local.get $hi) (i64.const 11)))
         (local.set $hi) (local.set $lo)
         f64.const 0.5 f64.add i32.trunc_f64_s i32x4.replace_lane 1 local.set $v
         (drop (i32.add (memory.size $a) (i32x4.extract_lane 0 (local.get $v))))
         i64.extend_i32_u local.get $lo i64.add local.set $lo
         ref.is_null drop
         (local.set $v (v128.xor (local.get $v) (local.get $w)))
         (br_if $l (local.tee 0 (i32.sub (local.get 0) (i32.const 1)))))
       (i64.xor (i64.xor (local.get $lo) (local.get $hi)) (i64x2.extract_lane 0 (local.get $v))))) */
static const uint8_t wasm_test_mix_sections[] = {
    0x01, 0x09, 0x02, 0x60, 0x01, 0x7F, 0x01, 0x7E, 0x60, 0x00, 0x00, 0x02, 0x0F, 0x01, 0x01, 0x68, 0x09, 0x69,
    0x6E, 0x74, 0x65, 0x72, 0x72, 0x75, 0x70, 0x74, 0x00, 0x01, 0x03, 0x02, 0x01, 0x00, 0x05, 0x0A, 0x03, 0x01,
    0x01, 0x04, 0x05, 0x01, 0x04, 0x03, 0x01, 0x04, 0x07, 0x05, 0x01, 0x01, 0x66, 0x00, 0x01,
};
/* The body of f, without its locals. */
static const uint8_t wasm_test_mix_body[] = {
    0x42, 0xEF, 0x9B, 0xAF, 0xCD, 0xF8, 0xAC, 0xD1, 0x91, 0x01, 0x21, 0x04, 0x03, 0x40, 0x20, 0x03, 0x20, 0x00,
    0x41, 0x05, 0x6A, 0x20, 0x01, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF8, 0x3F, 0x20, 0x00, 0xAD, 0x20,
    0x00, 0x42, 0xC8, 0x01, 0xFC, 0x0B, 0x01, 0x41, 0xAC, 0x02, 0x20, 0x00, 0xAD, 0x41, 0x82, 0x01, 0xFC, 0x0A,
    0x00, 0x01, 0x20, 0x00, 0x41, 0x06, 0x74, 0x41, 0xA2, 0x02, 0x41, 0xC0, 0x00, 0xFC, 0x0A, 0x02, 0x00, 0x42,
    0x00, 0x40, 0x01, 0x1A, 0x41, 0x09, 0x40, 0x02, 0x1A, 0x42, 0x03, 0xFD, 0x00, 0x44, 0x01, 0x08, 0x20, 0x01,
    0xFD, 0x0C, 0x03, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00,
    0xFD, 0xB5, 0x01, 0xFD, 0xAE, 0x01, 0x21, 0x02, 0x41, 0x00, 0x20, 0x02, 0xFD, 0x5A, 0x42, 0x02, 0x04, 0x02,
    0x20, 0x02, 0x41, 0xAD, 0x02, 0xFD, 0x01, 0x03, 0x00, 0xFD, 0x0D, 0x00, 0x11, 0x02, 0x13, 0x04, 0x15, 0x06,
    0x17, 0x08, 0x19, 0x0A, 0x1B, 0x0C, 0x1D, 0x0E, 0x1F, 0x21, 0x02, 0x42, 0x28, 0x41, 0x08, 0x20, 0x04, 0xFE,
    0x1F, 0x43, 0x02, 0x08, 0x37, 0x43, 0x01, 0x00, 0x41, 0x03, 0x41, 0x01, 0x20, 0x00, 0xFE, 0x4A, 0x40, 0x02,
    0x00, 0x1A, 0x10, 0x00, 0x41, 0xD8, 0x04, 0x41, 0xE8, 0x07, 0x41, 0x00, 0x42, 0xE8, 0x07, 0xFE, 0x01, 0x42,
    0x02, 0x00, 0xAD, 0x37, 0x03, 0x00, 0x41, 0xE0, 0x04, 0x41, 0xE8, 0x07, 0x42, 0x07, 0x42, 0x7F, 0xFE, 0x02,
    0x43, 0x02, 0x00, 0xAD, 0x37, 0x03, 0x00, 0x41, 0xE8, 0x07, 0x41, 0x01, 0xFE, 0x00, 0x42, 0x02, 0x00, 0x1A,
    0x20, 0x04, 0x20, 0x05, 0x20, 0x02, 0xFD, 0x1D, 0x01, 0x41, 0xD8, 0x04, 0x29, 0x03, 0x00, 0xFC, 0x13, 0x21,
    0x05, 0x21, 0x04, 0x20, 0x04, 0x20, 0x05, 0x42, 0x0B, 0x7C, 0xFC, 0x15, 0x21, 0x05, 0x21, 0x04, 0x44, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0xE0, 0x3F, 0xA0, 0xAA, 0xFD, 0x1C, 0x01, 0x21, 0x01, 0x3F, 0x00, 0x20, 0x01,
    0xFD, 0x1B, 0x00, 0x6A, 0x1A, 0xAD, 0x20, 0x04, 0x7C, 0x21, 0x04, 0xD1, 0x1A, 0x20, 0x01, 0x20, 0x02, 0xFD,
    0x51, 0x21, 0x01, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x22, 0x00, 0x0D, 0x00, 0x0B, 0x20, 0x04, 0x20, 0x05, 0x85,
    0x20, 0x01, 0xFD, 0x1D, 0x00, 0x85, 0x0B,
};

/* Calls f with step units of fuel at a time, collecting garbage at every stop; returns the fuel used. */
static uint64_t wasm_test_mix_run(test_ctx* t, wasm_module_t* m, uint64_t step, uint32_t* fuel_stops,
                                  uint32_t* interrupts, int64_t* out) {
    wasm_runtime_t* rt = wasm_module_runtime(m);
    wasm_value_t arg = wasm_i32(5);
    wasm_value_t result = wasm_i64(0);
    uint64_t used = 0;
    wasm_error_t err;

    *fuel_stops = 0;
    *interrupts = 0;
    WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, step));
    err = wasm_call(m, "f", &arg, 1, &result, 1);
    while (wasm_runtime_suspended(rt) != WASM_OK && *fuel_stops < 100000u) {
        *fuel_stops += err == WASM_ERR_OUT_OF_FUEL;
        *interrupts += err == WASM_ERR_INTERRUPTED;
        wasm_gc_collect(rt);
        used += step - wasm_runtime_fuel(rt);
        WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, step));
        err = wasm_runtime_resume(rt, NULL, 0, &result, 1);
    }
    CHECK_MSG(t, err == WASM_OK, "in steps of %u: %s", (unsigned)step, wasm_runtime_error_message(rt));
    *out = result.of.i64;
    return used + (step - wasm_runtime_fuel(rt));
}

TEST(test_memories_stops_change_nothing) {
    static const uint64_t steps[] = { 1, 2, 5, 1000 };
    int wide;

    for (wide = 0; wide < 2; wide++) {
        wasm_runtime_t* rt = wasm_test_memories_runtime(1);
        wasm_builder_t mod = { 0 };
        wasm_builder_t code = { 0 };
        wasm_builder_t sec = { 0 };
        int interrupts_on = 0;
        uint32_t fuel_stops;
        uint32_t interrupts;
        int64_t expected = 0;
        uint64_t used = 0;
        size_t i;

        emit_leb128_u32(&code, 3);
        emit_leb128_u32(&code, 2);
        emit(&code, 0x7B);
        emit_leb128_u32(&code, 1);
        emit(&code, 0x6F);
        emit_leb128_u32(&code, 2u + (wide ? WIDE_LOCALS : 1u));
        emit(&code, 0x7E);
        emit_bytes(&code, wasm_test_mix_body, sizeof(wasm_test_mix_body));
        emit_leb128_u32(&sec, 1);
        emit_leb128_u32(&sec, code.len);
        emit_bytes(&sec, code.buf, code.len);
        emit_header(&mod);
        emit_bytes(&mod, wasm_test_mix_sections, sizeof(wasm_test_mix_sections));
        emit_section(&mod, 10, sec.buf, sec.len);
        WASM_CHECK_OK(t, wasm_bind_host_func(rt, "h", "interrupt", "()", wasm_test_memories_interrupt, &interrupts_on));
        for (i = 0; i <= 2u * COUNTOF(steps); i++) {
            wasm_module_t* m = wasm_load(rt, mod.buf, mod.len);
            uint64_t step = i == 0 ? UINT64_C(1) << 40 : steps[(i - 1u) / 2u];
            uint64_t step_used;
            int64_t result = 0;

            CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
            if (!m) break;
            interrupts_on = i > 0 && i % 2u == 0;
            step_used = wasm_test_mix_run(t, m, step, &fuel_stops, &interrupts, &result);
            if (i == 0) {
                expected = result;
                used = step_used;
                CHECK(t, fuel_stops == 0 && interrupts == 0);
            }
#if !WASM_REGISTER_VM
            step_used -= interrupts; /* the interpreter charges again for a wait it repeats */
#endif
            CHECK_MSG(t, result == expected && step_used == used, "in steps of %u: %llx, %llu units, not %llx, %llu",
                      (unsigned)step, (unsigned long long)result, (unsigned long long)step_used,
                      (unsigned long long)expected, (unsigned long long)used);
            /* a stop for fuel clears the request */
            CHECK(t, interrupts_on && step == 1000 ? interrupts > 0 : interrupts_on || interrupts == 0);
            CHECK(t, step > 1 || fuel_stops > 0);
            wasm_module_free(m);
        }
        wasm_runtime_free(rt);
    }
}
#endif

#if defined(WASM_TEST_THREADS)
/* (module
     (rec (type $p (struct (field (mut v128)) (field i32)))
       (type $a (array (mut v128)))
       (type $ft (func (param v128) (result v128)))
       (type $ct (cont $ft)))
     (import "h" "interrupt" (func $interrupt))
     (memory $s 1 1 shared)
     (tag $e (param v128 i32))
     (tag $y (param v128) (result v128))
     (global $g (mut v128) (v128.const i32x4 1 2 3 4))
     (elem declare func $gen)
     (func $wait (param i64) (result i32)
       (call $interrupt)
       (memory.atomic.wait32 $s (i32.const 0) (i32.const 0) (local.get 0)))
     (func $gen (type $ft)
       (i32x4.mul (suspend $y (i32x4.add (local.get 0) (v128.const i32x4 1 1 1 1))) (v128.const i32x4 3 5 7 9))
       (i32x4.splat (call $wait (i64.const 1000)))
       i32x4.add)
     (func (export "f") (param $n i32) (result i64) (local $v v128) (local $o (ref null $p)) (local $l (ref null $a))
       (local $k (ref null $ct))
       (loop $again
         (local.set $o (struct.new $p (i32x4.add (local.get $v) (i32x4.splat (local.get $n))) (local.get $n)))
         (struct.set $p 0 (local.get $o) (v128.xor (struct.get $p 0 (local.get $o)) (v128.not (local.get $v))))
         (local.set $l (array.new $a (i16x8.add (struct.get $p 0 (local.get $o)) (local.get $v)) (i32.const 3)))
         (array.set $a (local.get $l) (i32.const 1)
           (i32x4.add (array.get $a (local.get $l) (i32.const 2)) (global.get $g)))
         (global.set $g (i8x16.add (array.get $a (local.get $l) (i32.const 1)) (global.get $g)))
         (block $caught (result v128 i32)
           (try_table (catch $e $caught)
             (i32x4.mul (global.get $g) (v128.const i32x4 5 5 5 5))
             (i32.add (call $wait (i64.const 1000)) (struct.get $p 1 (local.get $o)))
             (throw $e))
           (unreachable))
         i32x4.splat
         (local.set $v (v128.xor))
         (block $done (result v128)
           (block $yielded (result v128 (ref $ct))
             (resume $ct (on $y $yielded) (local.get $v) (cont.new $ct (ref.func $gen)))
             (br $done))
           (local.set $k)
           (local.set $v (i32x4.sub (v128.const i32x4 9 8 7 6)))
           (resume $ct (local.get $v) (local.get $k)))
         (local.set $v (v128.xor (local.get $v)))
         (br_if $again (local.tee $n (i32.sub (local.get $n) (i32.const 1)))))
       (i64.xor (i64x2.extract_lane 0 (local.get $v)) (i64x2.extract_lane 1 (global.get $g))))) */
static const uint8_t wasm_test_cross_sections[] = {
    0x01, 0x35, 0x08, 0x4E, 0x04, 0x5F, 0x02, 0x7B, 0x01, 0x7F, 0x00, 0x5E, 0x7B, 0x01, 0x60, 0x01, 0x7B, 0x01,
    0x7B, 0x5D, 0x02, 0x60, 0x00, 0x00, 0x60, 0x02, 0x7B, 0x7F, 0x00, 0x60, 0x01, 0x7B, 0x01, 0x7B, 0x60, 0x01,
    0x7E, 0x01, 0x7F, 0x60, 0x01, 0x7F, 0x01, 0x7E, 0x60, 0x00, 0x02, 0x7B, 0x7F, 0x60, 0x00, 0x02, 0x7B, 0x64,
    0x03, 0x02, 0x0F, 0x01, 0x01, 0x68, 0x09, 0x69, 0x6E, 0x74, 0x65, 0x72, 0x72, 0x75, 0x70, 0x74, 0x00, 0x04,
    0x03, 0x04, 0x03, 0x07, 0x02, 0x08, 0x05, 0x04, 0x01, 0x03, 0x01, 0x01, 0x0D, 0x05, 0x02, 0x00, 0x05, 0x00,
    0x06, 0x06, 0x16, 0x01, 0x7B, 0x01, 0xFD, 0x0C, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00,
    0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x0B, 0x07, 0x05, 0x01, 0x01, 0x66, 0x00, 0x03, 0x09, 0x05, 0x01, 0x03,
    0x00, 0x01, 0x02, 0x0A, 0xB5, 0x02, 0x03, 0x0E, 0x00, 0x10, 0x00, 0x41, 0x00, 0x41, 0x00, 0x20, 0x00, 0xFE,
    0x01, 0x02, 0x00, 0x0B, 0x3A, 0x00, 0x20, 0x00, 0xFD, 0x0C, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0xFD, 0xAE, 0x01, 0xE2, 0x01, 0xFD, 0x0C, 0x03, 0x00, 0x00,
    0x00, 0x05, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0xFD, 0xB5, 0x01, 0x42, 0xE8,
    0x07, 0x10, 0x01, 0xFD, 0x11, 0xFD, 0xAE, 0x01, 0x0B, 0xE8, 0x01, 0x04, 0x01, 0x7B, 0x01, 0x63, 0x00, 0x01,
    0x63, 0x01, 0x01, 0x63, 0x03, 0x03, 0x40, 0x20, 0x01, 0x20, 0x00, 0xFD, 0x11, 0xFD, 0xAE, 0x01, 0x20, 0x00,
    0xFB, 0x00, 0x00, 0x21, 0x02, 0x20, 0x02, 0x20, 0x02, 0xFB, 0x02, 0x00, 0x00, 0x20, 0x01, 0xFD, 0x4D, 0xFD,
    0x51, 0xFB, 0x05, 0x00, 0x00, 0x20, 0x02, 0xFB, 0x02, 0x00, 0x00, 0x20, 0x01, 0xFD, 0x8E, 0x01, 0x41, 0x03,
    0xFB, 0x06, 0x01, 0x21, 0x03, 0x20, 0x03, 0x41, 0x01, 0x20, 0x03, 0x41, 0x02, 0xFB, 0x0B, 0x01, 0x23, 0x00,
    0xFD, 0xAE, 0x01, 0xFB, 0x0E, 0x01, 0x20, 0x03, 0x41, 0x01, 0xFB, 0x0B, 0x01, 0x23, 0x00, 0xFD, 0x6E, 0x24,
    0x00, 0x02, 0x09, 0x1F, 0x40, 0x01, 0x00, 0x00, 0x00, 0x23, 0x00, 0xFD, 0x0C, 0x05, 0x00, 0x00, 0x00, 0x05,
    0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0xFD, 0xB5, 0x01, 0x42, 0xE8, 0x07, 0x10,
    0x01, 0x20, 0x02, 0xFB, 0x02, 0x00, 0x01, 0x6A, 0x08, 0x00, 0x0B, 0x00, 0x0B, 0xFD, 0x11, 0xFD, 0x51, 0x21,
    0x01, 0x02, 0x7B, 0x02, 0x0A, 0x20, 0x01, 0xD2, 0x02, 0xE0, 0x03, 0xE3, 0x03, 0x01, 0x00, 0x01, 0x00, 0x0C,
    0x01, 0x0B, 0x21, 0x04, 0xFD, 0x0C, 0x09, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00,
    0x06, 0x00, 0x00, 0x00, 0xFD, 0xB1, 0x01, 0x21, 0x01, 0x20, 0x01, 0x20, 0x04, 0xE3, 0x03, 0x00, 0x0B, 0x20,
    0x01, 0xFD, 0x51, 0x21, 0x01, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x22, 0x00, 0x0D, 0x00, 0x0B, 0x20, 0x01, 0xFD,
    0x1D, 0x00, 0x23, 0x00, 0xFD, 0x1D, 0x01, 0x85, 0x0B,
};

TEST(test_memories_v128_values_pass_through_objects_exceptions_and_continuations) {
    static const uint64_t steps[] = { UINT64_C(1) << 40, 1, 2, 7, 1000 };
    int64_t expected = 0;
    uint64_t used = 0;
    size_t i;

    for (i = 0; i < 2u * COUNTOF(steps); i++) {
        wasm_runtime_t* rt = wasm_test_memories_runtime(1);
        int interrupts_on = (int)(i % 2u);
        uint32_t fuel_stops;
        uint32_t interrupts = 0;
        uint64_t step_used;
        int64_t result = 0;
        wasm_module_t* m;

        WASM_CHECK_OK(t, wasm_bind_host_func(rt, "h", "interrupt", "()", wasm_test_memories_interrupt, &interrupts_on));
        m = wasm_test_load_sections(rt, wasm_test_cross_sections, sizeof(wasm_test_cross_sections));
        CHECK_MSG(t, m != NULL, "%s", wasm_runtime_error_message(rt));
        if (m) {
            step_used = wasm_test_mix_run(t, m, steps[i / 2u], &fuel_stops, &interrupts, &result);
#if !WASM_REGISTER_VM
            step_used -= interrupts; /* the interpreter charges again for a wait it repeats */
#endif
            if (i == 0) {
                expected = result;
                used = step_used;
            }
            CHECK_MSG(t, result == expected && step_used == used, "in steps of %u: %llx, %llu units, not %llx, %llu",
                      (unsigned)steps[i / 2u], (unsigned long long)result, (unsigned long long)step_used,
                      (unsigned long long)expected, (unsigned long long)used);
            CHECK(t, i == 1 ? interrupts > 0 : interrupts_on || interrupts == 0);
        }
        wasm_module_free(m);
        wasm_runtime_free(rt);
    }
}
#endif

static const test_case exec_memories_cases[] = {
    { "memories: every load and store reaches its bytes in every memory", test_memories_every_access_reaches_its_bytes },
    { "atomics: every load, store, and read-modify-write in every memory",
      test_memories_every_atomic_reads_and_writes_its_bytes },
    { "wide arithmetic: sums carry and products are whole", test_memories_wide_arithmetic_carries },
#if defined(WASM_TEST_THREADS)
    { "stops: memory, atomic, and v128 instructions go on where they stopped, and waits wait again",
      test_memories_stops_change_nothing },
    { "v128: values pass through objects, exceptions, and continuations, and waits run in both",
      test_memories_v128_values_pass_through_objects_exceptions_and_continuations },
#endif
};
const test_suite exec_memories_suite = { "exec.memories", exec_memories_cases, COUNTOF(exec_memories_cases) };
