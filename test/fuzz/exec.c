#include "exec.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WASM_PLAIN_TRANSLATION
#define WASM_IMPL
#include "../../wasm.h"

#define MAX_CALLS 64u
#define MAX_VALUES 32u
#define FUEL UINT64_C(20000)
#define MAX_STOPS 1000000u
#define MAX_MEMORY_BYTES (1024u * 1024u)
#define MAX_TABLE_ELEMENTS 4096u
#define SHARED_MODULE "m" /* a second instance takes its imports from here from the first */

typedef struct text_t {
    char* data;
    size_t len;
    size_t cap;
} text_t;

/* An import's stub, or the host object behind it. */
typedef struct stub_t {
    struct run_t* run;
    const char* name;
    const wasm_functype_t* type;
    wasm_memory_t* memory;
    wasm_table_t* table;
    wasm_value_t* global;
} stub_t;

/* One way to run a module, and what came of it. */
typedef struct run_t {
    const char* name;
    int is_plain;
    int is_metered;
    int is_stepped;
    int is_generated;
    uint64_t traits; /* random bits that vary how the runtime is set up */
    uint64_t random; /* state of the choices of a stepped run */
    wasm_runtime_t* rt;
    wasm_module_t* compiled;
    wasm_module_t* instances[2];
    stub_t* stubs;
    uint32_t num_stubs;
    text_t log;
    size_t starts[MAX_CALLS + 1u]; /* where each call's part of log starts */
    uint64_t fuel[MAX_CALLS];      /* what each call used, or UINT64_MAX if it trapped */
    uint32_t num_calls;
    uint32_t num_traps;
    int is_cut_short;
    int is_unclean; /* a call left frames, slots, or exceptions behind */
    uint32_t host_calls;
    uint32_t depth;                    /* host functions calling back */
    uint64_t nested_fuel;              /* what calls from host functions used */
    wasm_value_t* pending[MAX_VALUES]; /* results of the host function that yielded */
    uint32_t num_pending;
} run_t;

/* ── Text ─────────────────────────────────────────────────────────── */

static void add_bytes(text_t* text, const char* bytes, size_t n) {
    if (text->len + n + 1u > text->cap) {
        text->cap = (text->len + n + 1u) * 2u;
        text->data = (char*)realloc(text->data, text->cap);
        if (!text->data) abort();
    }
    memcpy(text->data + text->len, bytes, n);
    text->len += n;
    text->data[text->len] = '\0';
}

static void add_text(text_t* text, const char* s) {
    add_bytes(text, s, strlen(s));
}

static void add_hex(text_t* text, const char* prefix, uint64_t v) {
    char digits[16];
    size_t n = sizeof(digits);

    add_text(text, prefix);
    do {
        digits[--n] = "0123456789abcdef"[v & 15u];
        v >>= 4;
    } while (v != 0);
    add_bytes(text, digits + n, sizeof(digits) - n);
}

static void add_format(text_t* text, const char* format, ...) {
    char line[512];
    va_list args;

    va_start(args, format);
    (void)vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    add_text(text, line);
}

static uint64_t mix(uint64_t h, uint64_t v) {
    h = (h ^ v) * UINT64_C(0x9E3779B97F4A7C15);
    return h ^ (h >> 29);
}

static uint64_t hash_bytes(uint64_t h, const uint8_t* bytes, size_t n) {
    size_t i;

    for (i = 0; i + 8u <= n; i += 8u) h = mix(h, wasm__load_le64(bytes + i));
    for (; i < n; i++) h = mix(h, bytes[i]);
    return mix(h, n);
}

/* The run the others are compared with. */
static int is_reference(const run_t* run) {
    return run->is_metered && !run->is_plain && !run->is_stepped;
}

static uint32_t next_choice(run_t* run, uint32_t n) {
    run->random = mix(run->random + UINT64_C(0x632BE59BD9B4E019), 1);
    return (uint32_t)(run->random >> 32) % n;
}

/* ── Values ───────────────────────────────────────────────────────── */

static void add_value(run_t* run, text_t* text, wasm_value_t v, int depth);

static void add_object(run_t* run, text_t* text, const wasm_gc_header_t* object, int depth) {
    const wasm_comptype_t* type = object->type;
    uint32_t i;
    uint32_t n;

    add_hex(text, type->kind == WASM_COMP_STRUCT ? "s" : "a", object->type_index);
    if (type->kind == WASM_COMP_STRUCT) {
        n = type->of.struct_.num_fields;
    } else {
        n = ((const wasm_gc_array_t*)object)->length;
        add_hex(text, "#", n);
        if (n > (depth > 2 ? 100u : 6u)) n = depth > 2 ? 100u : 6u;
    }
    if (depth <= 0) return;
    add_text(text, "{");
    for (i = 0; i < n; i++) {
        wasm_value_t v;

        if ((type->kind == WASM_COMP_STRUCT
                 ? wasm__gc_struct_get_field((const wasm_gc_struct_t*)object, &type->of.struct_, i, 0, &v)
                 : wasm__gc_array_get((const wasm_gc_array_t*)object, &type->of.array, i, 0, &v)) != WASM_OK)
            abort();
        add_value(run, text, v, depth - 1);
    }
    add_text(text, " }");
}

/* Appends what v, as the runtime holds it, is, whatever addresses it goes by. */
static void add_value(run_t* run, text_t* text, wasm_value_t v, int depth) {
    wasm_runtime_t* rt = run->rt;
    uint64_t x[2] = { 0, 0 };

    if (v.type == WASM_TYPE_I32 || v.type == WASM_TYPE_F32) {
        uint32_t bits;

        memcpy(&bits, &v.of, sizeof(bits));
        add_hex(text, " ", bits);
    } else if (v.type == WASM_TYPE_I64 || v.type == WASM_TYPE_F64) {
        memcpy(x, &v.of, 8);
        add_hex(text, " ", x[0]);
    } else if (v.type == WASM_TYPE_V128) {
        add_hex(text, " ", wasm__load_le64(v.of.v128));
        add_hex(text, ":", wasm__load_le64(v.of.v128 + 8));
    } else if (wasm__is_null_ref(&v)) {
        add_text(text, " null");
    } else if (wasm__uses_funcref_storage(v.type)) {
        wasm_module_t* mod = NULL;
        uint32_t index = 0;

        v.type = WASM_TYPE_FUNCREF;
        (void)wasm_func_ref_target(rt, v, &mod, &index);
        add_hex(text, mod == run->instances[1] ? " F" : " f", index);
    } else if (v.type == WASM_TYPE_EXNREF || v.type == WASM_TYPE_NOEXN) {
        add_text(text, " exn");
    } else if (v.type == WASM_TYPE_CONTREF || v.type == WASM_TYPE_NOCONT) {
        add_text(text, " cont");
    } else if (wasm__uses_externref_storage(v.type)) {
        const void* box = (const void*)v.of.externref;

        if (wasm__handle_set_contains(&rt->externref_boxes, box)) {
            add_text(text, " extern");
            v = ((const wasm__externref_box_t*)box)->value;
            if (!wasm__uses_externref_storage(v.type)) add_value(run, text, v, depth);
        } else {
            add_hex(text, " x", v.of.externref);
        }
    } else if (v.of.gc_ref & WASM__GC_I31_TAG) {
        add_hex(text, " i", v.of.gc_ref >> 1);
    } else if (wasm__gc_ptr_in_heap(rt, (const void*)v.of.gc_ref)) {
        add_text(text, " ");
        add_object(run, text, v.of.gc_obj, depth);
    } else {
        v.type = WASM_TYPE_ANYREF;
        add_hex(text, " h", wasm__anyref_to_host(rt, v).of.gc_ref);
    }
}

/* As add_value, for a value the runtime gave the host. */
static void add_host_value(run_t* run, text_t* text, wasm_value_t v, int depth) {
    if (wasm__anyref_from_host(run->rt, &v) != WASM_OK) abort();
    add_value(run, text, v, depth);
}

/* Sets *out to a value of type made from the random bits x; returns 0 if there is none. */
static int make_value(wasm_module_t* mod, wasm_valtype_t type, const wasm_reftype_t* reftype, uint64_t x,
                      wasm_value_t* out) {
    static const uint64_t numbers[] = { 0,
                                        1,
                                        2,
                                        7,
                                        8,
                                        100,
                                        0xFF,
                                        0x7FFFFFFF,
                                        0x80000000,
                                        0xFFFFFFFF,
                                        0x3F800000,
                                        0x7FC00000,
                                        UINT64_C(0x3FF0000000000000),
                                        UINT64_C(0x7FF8000000000000),
                                        UINT64_C(0x7FFFFFFFFFFFFFFF),
                                        UINT64_C(0xFFFFFFFFFFFFFFFF) };
    uint64_t bits = x % 3u ? numbers[(x >> 8) % 16u] : mix(x, 3);
    uint32_t low = (uint32_t)bits;
    wasm_value_t field;

    *out = wasm__default_value(type);
    switch (type) {
        case WASM_TYPE_I32:
        case WASM_TYPE_F32:
            memcpy(&out->of, &low, sizeof(low));
            return 1;
        case WASM_TYPE_I64:
        case WASM_TYPE_F64:
            memcpy(&out->of, &bits, sizeof(bits));
            return 1;
        case WASM_TYPE_V128:
            wasm__store_le64(out->of.v128, bits);
            wasm__store_le64(out->of.v128 + 8, mix(bits, 5));
            return 1;
        default:
            break;
    }
    if (x % 4u != 0 && (!reftype || !reftype->has_type_index)) {
        if (type == WASM_TYPE_EXTERNREF) {
            *out = wasm_externref((uintptr_t)(low & 0xFFFF0u) | 16u);
            return 1;
        }
        if (type == WASM_TYPE_FUNCREF && mod->num_tables > 0 && mod->num_funcs > 0 &&
            wasm_table_get(mod, 0, (x >> 8) % mod->num_funcs, out) == WASM_OK && out->type == type)
            return 1;
        if (type == WASM_TYPE_ANYREF || type == WASM_TYPE_EQREF || type == WASM_TYPE_I31REF) {
            field = wasm_i32((int32_t)low);
            if (x % 4u == 1u && type != WASM_TYPE_I31REF && wasm_type_count(mod) > 0 &&
                wasm_type_kind(mod, 0) == WASM_COMP_STRUCT && wasm_struct_type_field_count(mod, 0) == 1u &&
                wasm_struct_new(mod, 0, &field, 1, out) == WASM_OK)
                return 1;
            wasm_runtime_clear_error(mod->rt);
            *out = wasm_i31ref((int32_t)low);
            return 1;
        }
        *out = wasm__default_value(type);
    }
    return !wasm__is_ref_type(type) || !reftype || !wasm__has_reftype_info(reftype) || reftype->nullable;
}

/* Fills values, of the parameters or results of type, from the random bits x, some with those of args. Held references
 * to them go to held if it is not NULL. Returns 0 if one has no value. */
static int make_values(wasm_module_t* mod, uint32_t count, const wasm_valtype_t* types, const wasm_reftype_t* reftypes,
                       uint64_t x, const wasm_value_t* args, uint32_t num_args, wasm_value_t* values,
                       wasm_value_t** kept) {
    wasm_value_t* held[MAX_VALUES];
    uint32_t made;
    uint32_t i;
    int is_ok = 1;

    if (count > MAX_VALUES) return 0;
    for (made = 0; made < count && is_ok; made++) {
        wasm_value_t v;

        x = mix(x, made);
        is_ok = make_value(mod, types[made], reftypes ? &reftypes[made] : NULL, x, &v);
        for (i = 0; is_ok && i < num_args && x % 5u < 2u; i++) {
            if (args[i].type == types[made] && !(reftypes && reftypes[made].has_type_index)) v = args[i];
        }
        held[made] = wasm_ref_hold(mod->rt, v);
        if (!held[made]) abort();
    }
    for (i = 0; i < made; i++) {
        if (values) values[i] = *held[i];
        if (kept && is_ok)
            kept[i] = held[i];
        else
            wasm_ref_release(mod->rt, held[i]);
    }
    return is_ok;
}

/* ── Host functions ───────────────────────────────────────────────── */

/* Calls an export of mod from a host function; may_throw makes it pass on an exception. */
static wasm_error_t call_back(run_t* run, wasm_module_t* mod, const char* name, const wasm_value_t* arg,
                              wasm_value_t* result, int may_throw) {
    wasm_runtime_t* rt = run->rt;
    uint64_t fuel = wasm_runtime_fuel(rt);
    size_t interrupt = rt->interrupt_requested;
    const wasm_functype_t* type;
    wasm_export_kind_t kind;
    uint32_t index;
    wasm_error_t err;

    if (run->depth >= 2u || !wasm_find_export(mod, name, &kind, &index) || kind != WASM_EXPORT_FUNC) return WASM_OK;
    type = wasm_func_functype(mod, index);
    if (type->num_params != 1 || type->params[0] != WASM_TYPE_I32 || type->num_results != (result ? 1u : 0u) ||
        (result && type->results[0] != WASM_TYPE_I32))
        return WASM_OK;
    rt->interrupt_requested = 0;
    if (run->is_metered) (void)wasm_runtime_set_fuel(rt, FUEL);
    run->depth++;
    err = may_throw ? wasm__interp(mod, index, (wasm_value_t*)arg, 1, result)
                    : wasm_call_index(mod, index, arg, 1, result, result ? 1u : 0u);
    run->depth--;
    if (run->is_metered) {
        if (err == WASM_OK) run->nested_fuel += FUEL - wasm_runtime_fuel(rt);
        (void)wasm_runtime_set_fuel(rt, fuel);
    }
    rt->interrupt_requested = interrupt;
    if (err == WASM_ERR_OUT_OF_FUEL || err == WASM_ERR_OOM) run->is_cut_short = 1;
    return err;
}

static int is_named(const stub_t* stub, const char* name) {
    return strncmp(stub->name, name, strlen(name)) == 0;
}

static wasm_error_t host_function(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                  wasm_value_t* results, uint32_t num_results, void* userdata) {
    const stub_t* stub = (const stub_t*)userdata;
    run_t* run = stub->run;
    wasm_runtime_t* rt = run->rt;
    int can_stop = run->is_stepped && rt->nonresumable_depth == 1u && wasm_runtime_call_depth(rt) > 0;
    int yields = can_stop && (!run->is_generated || is_named(stub, "yield")) && next_choice(run, 4) > 0;
    text_t text = { NULL, 0, 0 };
    uint64_t x;
    wasm_error_t err;
    uint32_t i;

    for (i = 0; i < num_args; i++) add_host_value(run, &text, args[i], 2);
    x = hash_bytes(run->host_calls++, (const uint8_t*)text.data, text.len);
    free(text.data);
    if (can_stop && next_choice(run, is_named(stub, "interrupt") ? 2u : 8u) == 0) wasm_runtime_interrupt(rt);
    if (is_named(stub, "collect")) wasm_gc_collect(rt);
    if (is_named(stub, "throw") && x % 3u == 0) {
        wasm_value_t arg = wasm_i32((int32_t)(x >> 32));

        err = call_back(run, mod, "throw", &arg, NULL, 1);
        if (err != WASM_OK) return err;
    }
    if (!make_values(mod, num_results, stub->type->results, stub->type->result_reftypes, x, args, num_args, results,
                     yields ? run->pending : NULL))
        return WASM_ERR_TRAP;
    if (is_named(stub, "call") && num_args == 1u && num_results == 1u && args[0].type == WASM_TYPE_I32 &&
        results[0].type == WASM_TYPE_I32) {
        err = call_back(run, mod, "call", args, results, x % 2u == 0);
        if (err != WASM_OK && err != WASM__ERR_EXCEPTION && x % 4u == 1u) {
            wasm_runtime_clear_error(rt);
            results[0] = wasm_i32((int32_t)err);
            return WASM_OK;
        }
        return err;
    }
    run->num_pending = yields ? num_results : 0u;
    return yields ? WASM_YIELD : WASM_OK;
}

/* ── Imports ──────────────────────────────────────────────────────── */

static wasm_memory_t* stub_memory(const wasm_memory_t* declared) {
    uint64_t page_size = declared->page_size ? declared->page_size : WASM_PAGE_SIZE;
    wasm_memory_t* memory;

    if (declared->pages > MAX_MEMORY_BYTES / page_size) return NULL;
    memory = (wasm_memory_t*)calloc(1, sizeof(*memory));
    if (!memory) abort();
    memory->allocator = *wasm_libc_allocator();
    memory->pages = declared->pages;
    memory->max_pages = declared->max_pages;
    memory->is_64 = declared->is_64;
    memory->page_size = declared->page_size;
    if (wasm__init_memory_storage(memory, 0) == WASM_OK) return memory;
    free(memory);
    return NULL;
}

static wasm_table_t* stub_table(const wasm_table_t* declared) {
    wasm_table_t* table;

    if (declared->size > MAX_TABLE_ELEMENTS || !declared->reftype_info.nullable) return NULL;
    table = (wasm_table_t*)calloc(1, sizeof(*table));
    if (!table) abort();
    table->allocator = *wasm_libc_allocator();
    table->reftype = declared->reftype;
    table->reftype_info = declared->reftype_info;
    table->default_value = wasm__default_value(declared->reftype);
    table->size = declared->size;
    table->max_size = declared->max_size;
    table->is_64 = declared->is_64;
    if (wasm__init_table_storage(table) == WASM_OK) return table;
    free(table);
    return NULL;
}

/* Registers something for each import of run->compiled, if it can. */
static void stub_imports(run_t* run) {
    wasm_runtime_t* rt = run->rt;
    wasm_module_t* mod = run->compiled;
    uint32_t i;

    run->num_stubs = wasm_import_count(mod);
    run->stubs = (stub_t*)calloc(run->num_stubs + 1u, sizeof(*run->stubs));
    if (!run->stubs) abort();
    for (i = 0; i < run->num_stubs; i++) {
        const wasm_import_info_t* info = wasm_import_info(mod, i);
        stub_t* stub = &run->stubs[i];

        stub->run = run;
        stub->name = info->name;
        if (info->kind == WASM_IMPORT_FUNC) {
            wasm_import_t imp;

            stub->type = wasm_func_functype(mod, info->index);
            memset(&imp, 0, sizeof(imp));
            imp.module = info->module;
            imp.name = info->name;
            imp.type = *stub->type;
            imp.type_module = mod;
            imp.type_index = info->type_index;
            imp.has_type_context = 1;
            imp.func = host_function;
            imp.userdata = stub;
            (void)wasm_register_import(rt, &imp);
        } else if (info->kind == WASM_IMPORT_MEM) {
            wasm_memory_import_t imp;

            imp.module = info->module;
            imp.name = info->name;
            imp.memory = stub->memory = stub_memory(&mod->memories[info->index]);
            if (imp.memory) (void)wasm_register_memory_import(rt, &imp);
        } else if (info->kind == WASM_IMPORT_TABLE) {
            wasm_table_import_t imp;

            imp.module = info->module;
            imp.name = info->name;
            imp.table = stub->table = stub_table(&mod->tables[info->index]);
            if (imp.table) (void)wasm_register_table_import(rt, &imp);
        } else if (info->kind == WASM_IMPORT_GLOBAL) {
            wasm_global_import_t imp;

            if (wasm__is_ref_type(info->type) && wasm__has_reftype_info(&info->ref_type) && !info->ref_type.nullable)
                continue;
            stub->global = (wasm_value_t*)malloc(sizeof(*stub->global));
            if (!stub->global) abort();
            *stub->global = wasm__default_value(info->type);
            memset(&imp, 0, sizeof(imp));
            imp.module = info->module;
            imp.name = info->name;
            imp.type = info->type;
            imp.ref_type = info->ref_type;
            imp.type_module = mod;
            imp.is_mutable = info->is_mutable;
            imp.value = stub->global;
            (void)wasm_register_global_import(rt, &imp);
        } else if (info->kind == WASM_IMPORT_TAG) {
            wasm_tag_import_t imp;

            memset(&imp, 0, sizeof(imp));
            imp.module = info->module;
            imp.name = info->name;
            imp.type = *wasm_tag_functype(mod, info->index);
            imp.type_module = mod;
            imp.type_index = info->type_index;
            imp.has_type_context = 1;
            (void)wasm_register_tag_import(rt, &imp);
        }
    }
}

/* ── Runs ─────────────────────────────────────────────────────────── */

static wasm_module_t* instantiate(run_t* run, const uint8_t* bytes, size_t size) {
    if (run->is_metered) (void)wasm_runtime_set_fuel(run->rt, FUEL);
    return run->traits & 1u ? wasm_instantiate(run->rt, run->compiled, NULL) : wasm_load(run->rt, bytes, size);
}

static void open_run(run_t* run, const uint8_t* bytes, size_t size) {
    static const size_t heap_sizes[] = { 256, 1024, 4096, 65536 };
    wasm_config_t config;

    wasm_config_default(&config);
    config.max_stack_values = run->is_generated ? 1u << 20 : 4096u;
    config.max_call_depth = 128u;
    config.max_labels = 1024u;
    config.initial_gc_heap_size = heap_sizes[(run->traits >> 1) & 3u];
    config.max_function_locals = run->is_generated ? 0u : 4096u;
    config.max_memory_bytes = MAX_MEMORY_BYTES;
    config.max_table_elements = MAX_TABLE_ELEMENTS;
    config.max_gc_heap_bytes = 16u * 1024u * 1024u;
    config.cont_stack_values = run->is_generated ? 1u << 18 : 4096u;
    config.cont_call_depth = 64u;
    config.max_cont_stacks = 256u;
    config.features = WASM_FEATURES_ALL;
    if (!run->is_generated) config.features &= ~WASM_FEATURE_THREADS;
    config.meter_fuel = run->is_metered;
    config.lazy_validation = run->is_generated && !is_reference(run) && (run->traits & 24u) == 0;
    run->rt = wasm_runtime_new(wasm_libc_allocator(), &config);
    if (!run->rt || wasm_runtime_last_error(run->rt) != WASM_OK) abort();
    run->rt->translates_plainly = run->is_plain;
    run->compiled = wasm_compile(run->rt, bytes, size);
    if (!run->compiled) return;
    stub_imports(run);
    run->instances[0] = instantiate(run, bytes, size);
}

static void close_run(run_t* run) {
    uint32_t i;

    if (run->instances[1]) wasm_module_free(run->instances[1]);
    if (run->instances[0]) {
        wasm_gc_collect(run->rt);
        wasm_module_free(run->instances[0]);
    }
    wasm_module_free(run->compiled);
    wasm_runtime_free(run->rt);
    for (i = 0; i < run->num_stubs; i++) {
        if (run->stubs[i].memory) wasm__free_memory(run->stubs[i].memory);
        if (run->stubs[i].table) wasm__free_table(run->stubs[i].table);
        free(run->stubs[i].memory);
        free(run->stubs[i].table);
        free(run->stubs[i].global);
    }
    free(run->stubs);
    free(run->log.data);
}

/* Appends the memories, globals, and tables of mod. */
static void add_state(run_t* run, wasm_module_t* mod) {
    uint32_t i;
    uint32_t k;

    for (i = 0; i < mod->num_memories; i++) {
        size_t size = (size_t)wasm_memory_size(mod, i);

        add_hex(&run->log, "\n  memory ", size);
        add_hex(&run->log, " ", hash_bytes(0, wasm_memory_data(mod, i), size));
    }
    add_text(&run->log, "\n  globals");
    for (i = 0; i < mod->num_globals; i++) add_value(run, &run->log, wasm__global_get_value(&mod->globals[i]), 3);
    for (i = 0; i < mod->num_tables; i++) {
        const wasm_table_t* table = wasm__table_at(mod, i);

        add_hex(&run->log, "\n  table ", table->size);
        for (k = 0; k < table->size && k < 64u; k++) add_value(run, &run->log, table->elems[k], 1);
    }
}

/* Resumes a stepped call until it is done, collecting garbage at some stops. */
static wasm_error_t finish_steps(run_t* run, wasm_error_t err, uint64_t step, uint64_t set, wasm_value_t* results,
                                 uint32_t num_results, uint64_t* used) {
    wasm_runtime_t* rt = run->rt;
    uint32_t stops = 0;

    while (wasm_runtime_suspended(rt) != WASM_OK) {
        wasm_value_t values[MAX_VALUES];
        uint32_t count = 0;
        uint32_t i;

        if (wasm_runtime_suspended(rt) != err || ++stops > MAX_STOPS) abort();
        if (stops < 100u || next_choice(run, 16) == 0) wasm_gc_collect(rt);
        *used += set - wasm_runtime_fuel(rt);
        set = rt->fuel_debt > 64u ? rt->fuel_debt / 2u + 1u : next_choice(run, 50) == 0 ? 0u : step;
        (void)wasm_runtime_set_fuel(rt, set);
        if (err == WASM_YIELD) {
            count = run->num_pending;
            for (i = 0; i < count; i++) {
                values[i] = *run->pending[i];
                wasm_ref_release(rt, run->pending[i]);
            }
        }
        err = wasm_runtime_resume(rt, values, count, results, num_results);
    }
    *used += set - wasm_runtime_fuel(rt);
    return err;
}

/* Calls function index of mod and logs what happens. expected is the fuel the call is known to use, if stepping. */
static void run_call(run_t* run, wasm_module_t* mod, uint32_t index, uint64_t expected) {
    wasm_runtime_t* rt = run->rt;
    const wasm_functype_t* type = wasm_func_functype(mod, index);
    wasm_value_t args[MAX_VALUES];
    wasm_value_t results[MAX_VALUES];
    text_t* log = &run->log;
    uint64_t used = 0;
    uint64_t step = FUEL;
    wasm_error_t err;
    uint32_t i;

    if (type->num_results > MAX_VALUES) return;
    run->host_calls = 0;
    run->nested_fuel = 0;
    if (!make_values(mod, type->num_params, type->params, type->param_reftypes, mix(run->num_calls, 7), NULL, 0, args,
                     NULL))
        return;
    if (run->is_stepped)
        step =
            next_choice(run, 4) == 0 ? FUEL : 1u + (expected < FUEL ? expected : FUEL) / (1u + next_choice(run, 200));
    if (run->is_metered) (void)wasm_runtime_set_fuel(rt, step);
    memset(results, 0, sizeof(results));
    err = wasm_call_index(mod, index, args, type->num_params, results, type->num_results);
    if (run->is_stepped) {
        err = finish_steps(run, err, step, step, results, type->num_results, &used);
    } else if (wasm_runtime_suspended(rt) != WASM_OK) {
        wasm_runtime_cancel(rt);
        run->is_cut_short = 1;
    } else if (run->is_metered) {
        used = FUEL - wasm_runtime_fuel(rt);
    }
    if (err == WASM_ERR_OOM) run->is_cut_short = 1;
    if (run->is_cut_short) return;
    rt->interrupt_requested = 0;
    run->starts[run->num_calls] = log->len;
    add_format(log, "call %u of %s, function %u:", (unsigned)run->num_calls,
               mod == run->instances[0] ? "the instance" : "the second instance", (unsigned)index);
    if (err != WASM_OK) {
        run->num_traps++;
        add_format(log, " error %d, %s", (int)err, wasm_runtime_error_message(rt));
        for (i = 0; i < 8u; i++) {
            wasm_module_t* frame_mod;
            uint32_t func;
            uint32_t offset;

            if (wasm_runtime_call_frame(rt, i, &frame_mod, &func, &offset) != WASM_OK) break;
            add_format(log, "\n  in %s %u at %u", frame_mod == run->instances[1] ? "second" : "function",
                       (unsigned)func, (unsigned)offset);
        }
    }
    for (i = 0; err == WASM_OK && i < type->num_results; i++) add_host_value(run, log, results[i], 4);
    add_state(run, mod);
    if (rt->num_cont_stacks > 0) wasm_gc_collect(rt);
    if (rt->exec != &rt->main_stack || rt->exec->call_frame_sp != 0 || rt->exec->sp != 0 ||
        rt->pending_exception.is_pending || (rt->held_exns.live > 0 && rt->num_cont_stacks == 0))
        run->is_unclean = 1;
    add_text(log, "\n");
    run->fuel[run->num_calls++] = err == WASM_OK ? used + run->nested_fuel : UINT64_MAX;
}

static void call_exports(run_t* run, wasm_module_t* mod, uint32_t max_calls, const run_t* reference) {
    uint32_t i;

    for (i = 0; i < wasm_export_count(mod) && !run->is_cut_short && run->num_calls < max_calls; i++) {
        if (wasm_export_kind(mod, i) == WASM_EXPORT_FUNC && strcmp(wasm_export_name(mod, i), "throw") != 0)
            run_call(run, mod, wasm_export_index(mod, i), reference ? reference->fuel[run->num_calls] : 0u);
    }
}

/* Calls the exports of the module, and if it imports from SHARED_MODULE those of a second instance bound to the first,
 * until max_calls are done. */
static void call_all(run_t* run, const uint8_t* bytes, size_t size, uint32_t max_calls, const run_t* reference) {
    int is_shared = 0;
    uint32_t i;

    if (!run->instances[0]) return;
    for (i = 0; i < wasm_import_count(run->compiled); i++) {
        if (strcmp(wasm_import_info(run->compiled, i)->module, SHARED_MODULE) == 0) is_shared = 1;
    }
    call_exports(run, run->instances[0], max_calls, reference);
    call_exports(run, run->instances[0], max_calls, reference);
    if (!is_shared || run->is_cut_short || run->num_calls >= max_calls) return;
    if (wasm_register_module(run->rt, SHARED_MODULE, run->instances[0]) != WASM_OK) abort();
    run->instances[1] = instantiate(run, bytes, size);
    if (!run->instances[1]) return;
    call_exports(run, run->instances[1], max_calls, reference);
    call_exports(run, run->instances[0], max_calls, reference);
}

/* Appends to report how what run did differs from what reference did, if it does. */
static void compare(const run_t* reference, const run_t* run, text_t* report) {
    uint32_t i;

    if (!reference->compiled != !run->compiled || !reference->instances[0] != !run->instances[0]) {
        add_format(report, "loading differs: %s\n", run->name);
        return;
    }
    for (i = 0; i < reference->num_calls; i++) {
        size_t start = reference->starts[i];
        size_t end = i + 1u < reference->num_calls ? reference->starts[i + 1u] : reference->log.len;
        size_t other_end = i + 1u < run->num_calls ? run->starts[i + 1u] : run->log.len;

        if (i >= run->num_calls) {
            add_format(report, "only %s: call %u\n", reference->name, (unsigned)i);
            return;
        }
        if (end - start != other_end - run->starts[i] ||
            memcmp(reference->log.data + start, run->log.data + run->starts[i], end - start) != 0) {
            add_format(report, "%s:\n", reference->name);
            add_bytes(report, reference->log.data + start, end - start);
            add_format(report, "%s:\n", run->name);
            add_bytes(report, run->log.data + run->starts[i], other_end - run->starts[i]);
            return;
        }
        if (run->is_metered && reference->fuel[i] != run->fuel[i]) {
            add_format(report, "fuel of call %u: %s %lu, %s %lu\n", (unsigned)i, reference->name,
                       (unsigned long)reference->fuel[i], run->name, (unsigned long)run->fuel[i]);
            return;
        }
    }
}

void fuzz_check(const uint8_t* bytes, size_t size, int is_generated, fuzz_result_t* out) {
    static const struct {
        const char* name;
        int is_plain;
        int is_metered;
        int is_stepped;
    } ways[] = { { "normal", 0, 1, 0 }, { "plain", 1, 1, 0 }, { "unmetered", 0, 0, 0 }, { "stepped", 0, 1, 1 } };
    uint64_t traits = hash_bytes(0, bytes, size);
    text_t report = { NULL, 0, 0 };
    run_t* runs = (run_t*)calloc(2, sizeof(*runs));
    run_t* reference = runs;
    uint32_t i;

    if (!runs) abort();
    memset(out, 0, sizeof(*out));
    for (i = 0; i < sizeof(ways) / sizeof(ways[0]) && report.len == 0; i++) {
        run_t* run = &runs[i > 0];

        if (i > 0 && !reference->instances[0] && !ways[i].is_metered) continue;
        memset(run, 0, sizeof(*run));
        run->name = ways[i].name;
        run->is_plain = ways[i].is_plain;
        run->is_metered = ways[i].is_metered;
        run->is_stepped = ways[i].is_stepped;
        run->is_generated = is_generated;
        run->traits = mix(traits, i);
        run->random = traits;
        open_run(run, bytes, size);
        if (is_generated && !run->instances[0])
            add_format(&report, "%s: the module does not load: %s\n", run->name, wasm_runtime_error_message(run->rt));
        else
            call_all(run, bytes, size, i > 0 ? reference->num_calls : MAX_CALLS, i > 0 ? reference : NULL);
        if (i > 0 && report.len == 0) compare(reference, run, &report);
        if (run->is_unclean) add_format(&report, "%s: a call left something behind\n", run->name);
        if (i > 0) close_run(run);
    }
    out->report = report.data;
    out->digest = hash_bytes(hash_bytes(0, (const uint8_t*)reference->log.data, reference->log.len),
                             (const uint8_t*)reference->fuel, reference->num_calls * sizeof(reference->fuel[0]));
    out->num_calls = reference->num_calls;
    out->num_traps = reference->num_traps;
    out->is_cut_short = reference->is_cut_short;
    close_run(reference);
    free(runs);
}
