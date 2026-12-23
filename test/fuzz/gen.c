#include "gen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TYPES 512u
#define MAX_ITEMS 72u
#define MAX_SEQ 16u
#define MAX_FUNCS 48u
#define MAX_LOCALS 128u
#define MAX_LABELS 128u
#define NUM_TAGS 8u
#define NUM_LOOPS 3u
#define SWITCH_TAG (NUM_TAGS - 1u)
#define SWITCH_FUNC_TYPE 1u
#define SWITCH_CONT_TYPE 2u
#define FUNC_THROW 0u /* defined functions the host calls */
#define FUNC_CALLBACK 1u
#define GLOBAL_HASH 0u   /* an i64 the values of locals are mixed into */
#define GLOBAL_TICKS 1u  /* an i32 that counts down the calls that may recur */
#define POINTER_MASK 127 /* what locals of ROLE_POINTER are below or equal to */

/* Value types, field types, and from DEFINED up nullable references to the type of the index above it. */
enum { I32, I64, F32, F64, V128, FUNC, EXTERN, ANY, EQ, I31, STRUCT, ARRAY, EXN, I8, I16, DEFINED, NONE = 0xFF };

enum { KIND_FUNC, KIND_STRUCT, KIND_ARRAY, KIND_CONT };

/* Parts of the language a module may use. */
enum {
    USE_ALL = 0,
    USE_SIMD = 1,
    USE_REFS = 2,
    USE_GC = 4,
    USE_EXN = 8,
    USE_CONT = 16,
    USE_ATOMICS = 32,
    USE_HOST = 64,
    USE_WIDE = 128
};

typedef struct buf_t {
    uint8_t* data;
    size_t len;
    size_t cap;
} buf_t;

typedef struct seq_t {
    uint32_t n;
    uint16_t t[MAX_SEQ];
} seq_t;

/* An entry of the type section. */
typedef struct deftype_t {
    uint8_t kind;
    uint8_t is_open;
    int super;  /* type index, or -1 */
    uint32_t n; /* fields, or parameters */
    uint32_t num_results;
    uint16_t items[MAX_ITEMS]; /* types of the fields, or of the parameters and results */
    uint8_t fixed[MAX_ITEMS];  /* whether each field is immutable */
    uint32_t func;             /* function type of a continuation type */
    uint32_t descriptor;       /* type index, or 0 */
    uint32_t describes;        /* type index, or 0 */
} deftype_t;

typedef struct func_t {
    uint32_t type;
    char module; /* first letter of the module it is imported from, or 0 */
    char name[12];
    uint8_t is_coroutine; /* it suspends often */
} func_t;

typedef struct memory_t {
    uint8_t is_64;
    uint8_t is_shared;
    uint8_t has_byte_pages;
    uint32_t min;
    uint32_t max;
    uint32_t size; /* bytes at the start */
} memory_t;

typedef struct table_t {
    uint32_t type;
    uint8_t is_64;
    uint32_t min;
} table_t;

typedef struct global_t {
    uint32_t type;
    uint8_t is_mutable;
} global_t;

enum {
    ROLE_VALUE,
    ROLE_COUNTER,
    ROLE_POINTER,
    ROLE_HIDDEN,
    ROLE_NAMED, /* set once, and read until the arm it is set in closes */
    ROLE_CLOSED /* one whose arm is closed */
};

typedef struct local_t {
    uint16_t type;
    uint8_t role;
    uint8_t is_pointer; /* of ROLE_NAMED: an address little above a pointer */
    uint32_t depth;     /* of ROLE_NAMED: the labels at its set */
    uint32_t source;    /* of ROLE_NAMED: the local it was made from, or MAX_LOCALS */
} local_t;

enum {
    LABEL_OPEN,    /* any branch may go to it */
    LABEL_CATCH,   /* likewise, and rethrow may name it */
    LABEL_COUNTED, /* a loop: branches must count down local counter */
    LABEL_CLOSED
};

typedef struct label_t {
    uint8_t kind;
    uint32_t counter;
    seq_t types;
} label_t;

typedef struct gen_t {
    const fuzz_source_t* source;
    size_t at;
    uint64_t state;
    const uint8_t* drops;
    uint32_t num_drops;
    uint32_t num_sites;
    uint32_t uses;
    uint16_t pool[32]; /* value types, each as often as it is wanted */
    uint32_t pool_size;
    deftype_t types[MAX_TYPES];
    uint32_t num_types;
    uint32_t num_gc; /* end of the types of objects */
    func_t funcs[MAX_FUNCS];
    uint32_t num_funcs;
    uint32_t num_imports;
    uint32_t switchers[2]; /* function indices */
    memory_t memories[4];
    uint32_t num_memories;
    table_t tables[4];
    uint32_t num_tables;
    global_t globals[24];
    uint32_t num_globals;
    seq_t tag_params[NUM_TAGS];
    seq_t tag_results[NUM_TAGS];
    uint32_t segment_types[4]; /* passive element segments */
    uint32_t num_segments;
    uint32_t segment_sizes[4];
    int has_shared_state; /* the first memory, table, tag, and global are imported */
    /* The function being generated. */
    uint32_t func;
    buf_t code;
    local_t locals[MAX_LOCALS];
    uint32_t num_locals;
    uint32_t num_params;
    uint32_t last_local;
    uint32_t last_source; /* the local a named one was last made from */
    uint32_t pointers[2]; /* locals of ROLE_POINTER, by type */
    uint32_t counters[NUM_LOOPS];
    uint32_t filler_at; /* index of the first of the locals that make the frame wide */
    uint32_t num_filler;
    label_t labels[MAX_LABELS];
    uint32_t num_labels;
    uint32_t num_loops;
    uint32_t num_tries;
    int budget;
} gen_t;

static void fail(const char* what) {
    fprintf(stderr, "module generator: %s\n", what);
    abort();
}

/* ── Encoding ─────────────────────────────────────────────────────── */

static void put(buf_t* b, uint32_t byte) {
    if (b->len == b->cap) {
        b->cap = b->cap ? b->cap * 2u : 1024u;
        b->data = (uint8_t*)realloc(b->data, b->cap);
        if (!b->data) fail("out of memory");
    }
    b->data[b->len++] = (uint8_t)byte;
}

static void put_bytes(buf_t* b, const void* bytes, size_t n) {
    size_t i;

    for (i = 0; i < n; i++) put(b, ((const uint8_t*)bytes)[i]);
}

static void put_u(buf_t* b, uint64_t v) {
    for (; v >= 0x80u; v >>= 7) put(b, (uint32_t)(v & 0x7Fu) | 0x80u);
    put(b, (uint32_t)v);
}

static void put_s(buf_t* b, int64_t v) {
    uint64_t u = (uint64_t)v;
    uint64_t sign = v < 0 ? ~UINT64_C(0) : 0u;

    for (;;) {
        uint32_t low = (uint32_t)(u & 0x7Fu);

        u = (u >> 7) | (sign << 57);
        if (u == sign && ((low & 0x40u) != 0) == (v < 0)) {
            put(b, low);
            return;
        }
        put(b, low | 0x80u);
    }
}

static void put_name(buf_t* b, const char* name) {
    put_u(b, strlen(name));
    put_bytes(b, name, strlen(name));
}

/* Appends the length and the contents of from, and empties it. */
static void put_sized(buf_t* b, buf_t* from) {
    put_u(b, from->len);
    put_bytes(b, from->data, from->len);
    from->len = 0;
}

static void put_heap_type(buf_t* b, uint32_t t) {
    static const uint8_t codes[] = { 0, 0, 0, 0, 0, 0x70, 0x6F, 0x6E, 0x6D, 0x6C, 0x6B, 0x6A, 0x69 };

    if (t >= DEFINED)
        put_s(b, (int64_t)t - DEFINED);
    else
        put(b, codes[t]);
}

static void put_type(buf_t* b, uint32_t t) {
    static const uint8_t codes[] = { 0x7F, 0x7E, 0x7D, 0x7C, 0x7B };

    if (t <= V128) {
        put(b, codes[t]);
    } else if (t == I8 || t == I16) {
        put(b, t == I8 ? 0x78u : 0x77u);
    } else {
        if (t >= DEFINED) put(b, 0x63u);
        put_heap_type(b, t);
    }
}

/* Closes the locals of ROLE_NAMED set in the innermost arm. */
static void close_named(gen_t* g) {
    uint32_t i;

    for (i = 0; i < g->num_locals; i++) {
        if (g->locals[i].role == ROLE_NAMED && g->locals[i].depth == g->num_labels) g->locals[i].role = ROLE_CLOSED;
    }
}

/* Appends an opcode, which has its prefix byte above bit 16. */
static void op(gen_t* g, uint32_t code) {
    if (code == 0x05 || code == 0x07 || code == 0x0B || code == 0x18 || code == 0x19) close_named(g);
    if (code > 0xFFu) {
        put(&g->code, code >> 16);
        put_u(&g->code, code & 0xFFFFu);
    } else {
        put(&g->code, code);
    }
}

static void op_u(gen_t* g, uint32_t code, uint64_t immediate) {
    op(g, code);
    put_u(&g->code, immediate);
}

static void op_uu(gen_t* g, uint32_t code, uint64_t first, uint64_t second) {
    op_u(g, code, first);
    put_u(&g->code, second);
}

static void op_heap(gen_t* g, uint32_t code, uint32_t t) {
    op(g, code);
    put_heap_type(&g->code, t);
}

/* ── Choices ──────────────────────────────────────────────────────── */

static uint64_t next_random(gen_t* g) {
    uint64_t z = g->state += UINT64_C(0x9E3779B97F4A7C15);

    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}

/* Returns a number below n, which is at most 1 << 16; 0 once the source's bytes are used up. No expression may make two
 * choices in an order that C leaves open. */
static uint32_t pick(gen_t* g, uint32_t n) {
    uint32_t left;
    uint32_t x = 0;

    if (!g->source->data) return (uint32_t)(((next_random(g) >> 32) * n) >> 32);
    for (left = n - 1u; left > 0; left >>= 8) x = (x << 8) | (g->at < g->source->size ? g->source->data[g->at++] : 0u);
    return x % n;
}

/* Returns whether to do something done percent times in a hundred; 0 once the source's bytes are used up. */
static int chance(gen_t* g, uint32_t percent) {
    return pick(g, 100) >= 100u - percent;
}

static uint32_t pick_bits32(gen_t* g) {
    uint32_t high = pick(g, 65536);

    return (high << 16) | pick(g, 65536);
}

/* ── Types ────────────────────────────────────────────────────────── */

static int is_object_type(const gen_t* g, uint32_t t) {
    return t >= DEFINED && (g->types[t - DEFINED].kind == KIND_STRUCT || g->types[t - DEFINED].kind == KIND_ARRAY);
}

static int is_reference(uint32_t t) {
    return t >= FUNC && t != I8 && t != I16;
}

/* Returns whether t is a reference to a value of the hierarchy of any. */
static int is_any(const gen_t* g, uint32_t t) {
    return (t >= ANY && t <= ARRAY) || is_object_type(g, t);
}

static int is_subtype(const gen_t* g, uint32_t t, uint32_t of) {
    int i;

    if (t == of) return 1;
    if (!is_reference(t) || !is_reference(of)) return 0;
    switch (of) {
        case FUNC:
            return t >= DEFINED && g->types[t - DEFINED].kind == KIND_FUNC;
        case ANY:
            return is_any(g, t);
        case EQ:
            return is_any(g, t) && t != ANY;
        case STRUCT:
        case ARRAY:
            return t >= DEFINED && g->types[t - DEFINED].kind == (of == STRUCT ? KIND_STRUCT : KIND_ARRAY);
        default:
            if (of < DEFINED || t < DEFINED) return 0;
            for (i = (int)(t - DEFINED); i >= 0; i = g->types[i].super) {
                if ((uint32_t)i == of - DEFINED) return 1;
            }
            return 0;
    }
}

static uint32_t value_type(uint32_t field) {
    return field == I8 || field == I16 ? (uint32_t)I32 : field;
}

static uint32_t any_type(gen_t* g) {
    return g->pool[pick(g, g->pool_size)];
}

static seq_t any_types(gen_t* g, uint32_t max) {
    seq_t s;
    uint32_t i;

    memset(&s, 0, sizeof(s));
    s.n = pick(g, max + 1u);
    if (max > 1u && chance(g, 5)) s.n = 9u + pick(g, 4);
    for (i = 0; i < s.n; i++) s.t[i] = (uint16_t)any_type(g);
    return s;
}

static seq_t one_type(uint32_t t) {
    seq_t s;

    memset(&s, 0, sizeof(s));
    s.n = 1;
    s.t[0] = (uint16_t)t;
    return s;
}

static seq_t no_types(void) {
    seq_t s;

    memset(&s, 0, sizeof(s));
    return s;
}

static void add_to_seq(seq_t* s, uint32_t t) {
    if (s->n == MAX_SEQ) fail("too many types");
    s->t[s->n++] = (uint16_t)t;
}

static int same_seq(const seq_t* a, const seq_t* b) {
    return a->n == b->n && memcmp(a->t, b->t, a->n * sizeof(a->t[0])) == 0;
}

static deftype_t* new_type(gen_t* g, uint8_t kind) {
    deftype_t* type;

    if (g->num_types == MAX_TYPES) fail("too many types");
    type = &g->types[g->num_types++];
    memset(type, 0, sizeof(*type));
    type->kind = kind;
    type->super = -1;
    return type;
}

static seq_t params_of(const gen_t* g, uint32_t type) {
    seq_t s = no_types();

    s.n = g->types[type].n;
    memcpy(s.t, g->types[type].items, s.n * sizeof(s.t[0]));
    return s;
}

static seq_t results_of(const gen_t* g, uint32_t type) {
    seq_t s = no_types();

    s.n = g->types[type].num_results;
    memcpy(s.t, g->types[type].items + g->types[type].n, s.n * sizeof(s.t[0]));
    return s;
}

static uint32_t func_type(gen_t* g, const seq_t* params, const seq_t* results) {
    deftype_t* type;
    uint32_t i;

    for (i = 0; i < g->num_types; i++) {
        seq_t p;
        seq_t r;

        if (g->types[i].kind != KIND_FUNC || i == SWITCH_FUNC_TYPE) continue;
        p = params_of(g, i);
        r = results_of(g, i);
        if (same_seq(&p, params) && same_seq(&r, results)) return i;
    }
    type = new_type(g, KIND_FUNC);
    type->n = params->n;
    type->num_results = results->n;
    memcpy(type->items, params->t, params->n * sizeof(params->t[0]));
    memcpy(type->items + params->n, results->t, results->n * sizeof(results->t[0]));
    return i;
}

static uint32_t cont_type(gen_t* g, uint32_t func) {
    uint32_t i;

    for (i = g->num_gc; i < g->num_types; i++) {
        if (g->types[i].kind == KIND_CONT && g->types[i].func == func) return i;
    }
    new_type(g, KIND_CONT)->func = func;
    return i;
}

static uint32_t field_type(gen_t* g) {
    static const uint8_t types[] = { I32, I8, I16, I32, I64, F32, F64, I64, ANY, EQ, I31, FUNC, EXTERN, STRUCT, ARRAY };
    uint32_t i = pick(g, sizeof(types) + 5u);

    if (i < sizeof(types)) return types[i];
    if (i < sizeof(types) + 2u && (g->uses & USE_SIMD)) return V128;
    return i & 1u ? (uint32_t)DEFINED : DEFINED + g->num_types - 1u;
}

static void add_fields(gen_t* g, deftype_t* type, uint32_t count) {
    for (; count > 0 && type->n < MAX_ITEMS; count--) {
        uint32_t t = field_type(g);

        if (t >= DEFINED && !is_object_type(g, t)) t = ANY;
        type->fixed[type->n] = (uint8_t)chance(g, 15);
        type->items[type->n++] = (uint16_t)t;
    }
}

static void make_object_types(gen_t* g) {
    static const uint8_t elements[] = { I8, I16, I32, I64, F32, F64, ANY, V128, FUNC, DEFINED };
    deftype_t* type = new_type(g, KIND_STRUCT);
    uint32_t first;
    uint32_t count;
    uint32_t i;

    type->n = 1;
    type->items[0] = I32;
    type = new_type(g, KIND_FUNC);
    type->n = 2;
    type->num_results = 1;
    type->items[0] = I32;
    type->items[1] = DEFINED + SWITCH_CONT_TYPE;
    type->items[2] = I32;
    new_type(g, KIND_CONT)->func = SWITCH_FUNC_TYPE;
    first = g->num_types;
    if (g->uses & USE_GC) {
        count = 2u + pick(g, 6);
        for (i = 0; i < count; i++) {
            uint32_t super = pick(g, i + 1u);

            type = new_type(g, KIND_STRUCT);
            type->is_open = 1;
            if (super > 0) {
                const deftype_t* from = &g->types[first + super - 1u];

                type->super = (int)(first + super - 1u);
                type->n = from->n;
                memcpy(type->items, from->items, sizeof(type->items));
                memcpy(type->fixed, from->fixed, sizeof(type->fixed));
            }
            add_fields(g, type, chance(g, 5) ? 20u + pick(g, 30) : pick(g, 5));
        }
        for (i = 0; i < sizeof(elements); i++) {
            if ((elements[i] == V128 && !(g->uses & USE_SIMD)) || (i > 0 && chance(g, 40))) continue;
            type = new_type(g, KIND_ARRAY);
            type->n = 1;
            type->items[0] = (uint16_t)(elements[i] == DEFINED ? DEFINED + first : elements[i]);
        }
        if (chance(g, 30)) {
            uint32_t described = g->num_types;

            type = new_type(g, KIND_STRUCT);
            add_fields(g, type, pick(g, 4));
            type->is_open = 1;
            type->descriptor = described + 1u;
            type = new_type(g, KIND_STRUCT);
            add_fields(g, type, 1);
            type->is_open = 1;
            type->describes = described;
        }
    }
    g->num_gc = g->num_types;
}

/* Returns the index of an object type that is a subtype of t, or 0, which is a type of its own. */
static uint32_t object_type(gen_t* g, uint32_t t) {
    uint32_t found[64];
    uint32_t count = 0;
    uint32_t i;

    for (i = 0; i < g->num_gc && count < 64u; i++) {
        if (is_object_type(g, DEFINED + i) && is_subtype(g, DEFINED + i, t)) found[count++] = i;
    }
    return count ? found[pick(g, count)] : 0u;
}

/* Returns a type that values of t, a reference of the hierarchy of any, may be given as. */
static uint32_t wider_type(gen_t* g, uint32_t t) {
    uint32_t i = pick(g, 4);

    if (i == 0 || t == ANY) return ANY;
    if (i == 1 || t < STRUCT) return EQ;
    if (t < DEFINED) return t;
    if (i == 2 && g->types[t - DEFINED].super >= 0) return DEFINED + (uint32_t)g->types[t - DEFINED].super;
    return g->types[t - DEFINED].kind == KIND_STRUCT ? STRUCT : ARRAY;
}

/* ── Constants, locals, and globals ───────────────────────────────── */

static const int64_t numbers[] = {
    0, 1, 2, 3, 4, 7, 8, 15, 16, 24, 31, 32, 63, 64, 100, 127, 128, 255, 256, 511, 1000, 0x7FFF, 0x8000, 0xFFFF,
    0x10000, 0x3FFFFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x100000000, 0x7FFFFFFFFFFFFFFF, -1, -2, -4, -8, -100,
    -128, -129, -0x7FFF, -0x8000, -0x8001, -0x7FFFFFFF, -0x7FFFFFFF - INT64_C(1), -0x7FFFFFFF - INT64_C(2), INT64_MIN
};
static const uint32_t floats32[] = {
    0, 0x3F800000, 0xBF800000, 0x80000000, 0x7F800000, 0xFF800000, 0x7FC00000, 0x7FA00001, 0xFFC12345, 0x4F000000,
    0xCF000000, 0x4F800000, 0x42280000, 0x3F000000, 1, 0x00800000
};
/* Upper halves; the lower are zero. */
static const uint32_t floats64[] = {
    0, 0x3FF00000, 0xBFF80000, 0x80000000, 0x7FF00000, 0xFFF00000, 0x7FF80000, 0x7FF40000, 0xFFF80000, 0x41E00000,
    0xC1E00000, 0x41F00000, 0x43E00000, 0x40450000, 0x3FE00000, 1
};

#define COUNT(a) ((uint32_t)(sizeof(a) / sizeof((a)[0])))

static uint32_t local_index(const gen_t* g, uint32_t local) {
    return local < g->filler_at ? local : local + g->num_filler;
}

static void local_op(gen_t* g, uint32_t code, uint32_t local) {
    op_u(g, code, local_index(g, local));
}

static uint32_t add_local(gen_t* g, uint32_t type, uint8_t role) {
    if (g->num_locals == MAX_LOCALS) fail("too many locals");
    g->locals[g->num_locals].type = (uint16_t)type;
    g->locals[g->num_locals].role = role;
    g->locals[g->num_locals].is_pointer = 0;
    g->locals[g->num_locals].depth = g->num_labels;
    g->locals[g->num_locals].source = MAX_LOCALS;
    return g->num_locals++;
}

/* Returns the hidden local of type t, which it adds if there is none. */
static uint32_t hidden_local(gen_t* g, uint32_t t) {
    uint32_t i;

    for (i = g->num_params; i < g->num_locals; i++) {
        if (g->locals[i].type == t && g->locals[i].role == ROLE_HIDDEN) return i;
    }
    return add_local(g, t, ROLE_HIDDEN);
}

/* Returns a local to read a value of type t from or, if is_write, to store one in, or MAX_LOCALS if there is none. The
 * one returned last is likely. */
static uint32_t find_local(gen_t* g, uint32_t t, int is_write) {
    uint32_t found[MAX_LOCALS];
    uint32_t count = 0;
    int reads_closed = chance(g, 4);
    uint32_t i;

    for (i = 0; i < g->num_locals; i++) {
        const local_t* local = &g->locals[i];

        if (local->role == ROLE_HIDDEN || (is_write && local->role != ROLE_VALUE)) continue;
        if (local->role == ROLE_CLOSED && !reads_closed) continue;
        if (is_write ? !is_subtype(g, t, local->type) : !is_subtype(g, local->type, t)) continue;
        if (i == g->last_local && chance(g, 40)) return i;
        found[count++] = i;
    }
    if (count == 0) return MAX_LOCALS;
    return g->last_local = found[pick(g, count)];
}

/* As find_local, for globals; returns num_globals if there is none. */
static uint32_t find_global(gen_t* g, uint32_t t, int is_write) {
    uint32_t start = pick(g, g->num_globals);
    uint32_t i;

    for (i = 0; i < g->num_globals; i++) {
        uint32_t k = (start + i) % g->num_globals;
        const global_t* global = &g->globals[k];

        if (is_write && (!global->is_mutable || k == GLOBAL_TICKS)) continue;
        if (is_write ? is_subtype(g, t, global->type) : is_subtype(g, global->type, t)) return k;
    }
    return g->num_globals;
}

static void int_const(gen_t* g, uint32_t t, int64_t v) {
    op(g, t == I64 ? 0x42u : 0x41u);
    put_s(&g->code, t == I64 || (v >= INT32_MIN && v <= INT32_MAX)
                        ? v
                        : (int64_t)(((uint64_t)v & 0xFFFFFFFFu) ^ 0x80000000u) - 0x80000000);
}

/* Appends the instruction on values of type t that has opcode code for i32, one of those from i32.add to i32.rotr. */
static void int_op(gen_t* g, uint32_t t, uint32_t code) {
    op(g, t == I64 ? code + 0x12u : code);
}

static void mask(gen_t* g, uint32_t t, int64_t bits) {
    int_const(g, t, bits);
    int_op(g, t, 0x71);
}

/* Pushes zero or null. */
static void zero(gen_t* g, uint32_t t) {
    static const uint8_t bytes[16] = { 0 };

    if (t <= I64) {
        int_const(g, t, 0);
    } else if (t <= F64) {
        op(g, t == F32 ? 0x43u : 0x44u);
        put_bytes(&g->code, bytes, t == F32 ? 4u : 8u);
    } else if (t == V128) {
        op(g, 0xFD000C);
        put_bytes(&g->code, bytes, sizeof(bytes));
    } else {
        op_heap(g, 0xD0, t);
    }
}

static void put_le(buf_t* b, uint64_t v, uint32_t bytes) {
    for (; bytes > 0; bytes--, v >>= 8) put(b, (uint32_t)(v & 0xFFu));
}

static void constant(gen_t* g, uint32_t t) {
    uint32_t i;
    uint32_t kind;

    switch (t) {
        case I32:
        case I64:
            if (chance(g, 20)) {
                uint32_t low = pick_bits32(g);

                int_const(g, t, (int64_t)(t == I64 ? ((uint64_t)pick_bits32(g) << 32) | low : low));
            } else {
                int_const(g, t, numbers[pick(g, COUNT(numbers))]);
            }
            break;
        case F32:
            op(g, 0x43);
            put_le(&g->code, chance(g, 10) ? pick_bits32(g) : floats32[pick(g, COUNT(floats32))], 4);
            break;
        case F64:
            op(g, 0x44);
            put_le(&g->code, chance(g, 10) ? pick_bits32(g) : 0u, 4);
            put_le(&g->code, floats64[pick(g, COUNT(floats64))], 4);
            break;
        case V128:
            op(g, 0xFD000C);
            kind = pick(g, 6);
            for (i = 0; i < 16u;) {
                uint32_t width = kind == 0 || kind == 3 ? 4u : kind == 1 ? 8u : kind == 2 ? 2u : 1u;

                if (kind == 0)
                    put_le(&g->code, floats32[pick(g, COUNT(floats32))], 4);
                else if (kind == 1)
                    put_le(&g->code, (uint64_t)floats64[pick(g, COUNT(floats64))] << 32, 8);
                else
                    put_le(&g->code, kind == 5 ? pick(g, 256) : (uint64_t)numbers[pick(g, COUNT(numbers))], width);
                i += width;
            }
            break;
        case FUNC:
            if (chance(g, 60))
                op_u(g, 0xD2, pick(g, g->num_funcs));
            else
                zero(g, t);
            break;
        case I31:
            constant(g, I32);
            op(g, 0xFB001C);
            break;
        default:
            zero(g, t);
            break;
    }
}

/* ── Statements and operands ──────────────────────────────────────── */

/* What the functions below are asked for is at most depth levels deep. */
static void operand(gen_t* g, uint32_t t, int depth);
static void statement(gen_t* g, int depth);
static void object(gen_t* g, uint32_t t, int depth);

static int is_dropped(const gen_t* g, uint32_t site) {
    return g->drops && site < g->num_drops && g->drops[site];
}

/* Runs a statement now and then while operands are pending. */
static void interrupt(gen_t* g, int depth) {
    if (chance(g, 7)) statement(g, depth);
}

static void operands(gen_t* g, const seq_t* types, int depth) {
    uint32_t i;

    for (i = 0; i < types->n; i++) {
        if (i > 0) interrupt(g, depth);
        operand(g, types->t[i], i < 6u ? depth : 0);
    }
}

static void statements(gen_t* g, uint32_t max, int depth) {
    uint32_t count = 1u + pick(g, max);

    for (; count > 0 && g->budget > 0; count--) statement(g, depth);
}

/* Pops a value of type t into a local, a global, or nothing. */
static void sink(gen_t* g, uint32_t t) {
    uint32_t local = chance(g, 75) ? find_local(g, t, 1) : MAX_LOCALS;
    uint32_t global;

    if (local != MAX_LOCALS) {
        local_op(g, 0x21, local);
        return;
    }
    global = chance(g, 40) ? find_global(g, t, 1) : g->num_globals;
    if (global != g->num_globals)
        op_u(g, 0x24, global);
    else
        op(g, 0x1A);
}

static void sink_all(gen_t* g, const seq_t* types) {
    uint32_t i;

    for (i = types->n; i-- > 0;) sink(g, types->t[i]);
}

/* Appends a block type that takes params and leaves results. */
static void put_block_type(gen_t* g, const seq_t* params, const seq_t* results) {
    if (params->n == 0 && results->n == 0)
        put(&g->code, 0x40);
    else if (params->n == 0 && results->n == 1 && chance(g, 60))
        put_type(&g->code, results->t[0]);
    else
        put_s(&g->code, func_type(g, params, results));
}

static label_t* push_label(gen_t* g, uint8_t kind, const seq_t* types) {
    label_t* label;

    if (g->num_labels == MAX_LABELS) fail("too many labels");
    label = &g->labels[g->num_labels++];
    label->kind = kind;
    label->counter = 0;
    label->types = *types;
    return label;
}

/* Opens a block, loop, or if, by its opcode. */
static void open_block(gen_t* g, uint32_t code, uint8_t kind, const seq_t* params, const seq_t* results) {
    op(g, code);
    put_block_type(g, params, results);
    push_label(g, kind, code == 0x03 ? params : results);
}

/* As open_block, for one that leaves a value of type t. */
static void open_typed(gen_t* g, uint32_t code, uint8_t kind, uint32_t t) {
    seq_t result = one_type(t);

    op(g, code);
    put_type(&g->code, t);
    push_label(g, kind, &result);
}

static void close_block(gen_t* g) {
    op(g, 0x0B);
    g->num_labels--;
}

/* Returns the index an instruction names label by. */
static uint32_t depth_of(const gen_t* g, uint32_t label) {
    return g->num_labels - 1u - label;
}

static void condition(gen_t* g, int depth);

/* Opens an if without operands. */
static void open_if(gen_t* g, int depth) {
    seq_t none = no_types();

    condition(g, depth);
    open_block(g, 0x04, LABEL_OPEN, &none, &none);
}

/* ── Numbers ──────────────────────────────────────────────────────── */

/* Instructions first to last, that take params and an immediate below lanes if that is not 0. */
typedef struct instruction_t {
    uint32_t first;
    uint32_t last;
    uint8_t weight;
    uint8_t result;
    uint8_t params[3];
    uint8_t lanes;
} instruction_t;

static const instruction_t instructions[] = {
    { 0x6A, 0x6C, 8, I32, { I32, I32, NONE }, 0 },
    { 0x71, 0x78, 8, I32, { I32, I32, NONE }, 0 },
    { 0x6D, 0x70, 2, I32, { I32, I32, NONE }, 0 },
    { 0x45, 0x45, 2, I32, { I32, NONE, NONE }, 0 },
    { 0x46, 0x4F, 4, I32, { I32, I32, NONE }, 0 },
    { 0x50, 0x50, 1, I32, { I64, NONE, NONE }, 0 },
    { 0x51, 0x5A, 3, I32, { I64, I64, NONE }, 0 },
    { 0x5B, 0x60, 2, I32, { F32, F32, NONE }, 0 },
    { 0x61, 0x66, 2, I32, { F64, F64, NONE }, 0 },
    { 0x67, 0x69, 2, I32, { I32, NONE, NONE }, 0 },
    { 0xA7, 0xA7, 5, I32, { I64, NONE, NONE }, 0 },
    { 0xA8, 0xA9, 1, I32, { F32, NONE, NONE }, 0 },
    { 0xAA, 0xAB, 1, I32, { F64, NONE, NONE }, 0 },
    { 0xBC, 0xBC, 1, I32, { F32, NONE, NONE }, 0 },
    { 0xC0, 0xC1, 2, I32, { I32, NONE, NONE }, 0 },
    { 0xFC0000, 0xFC0001, 1, I32, { F32, NONE, NONE }, 0 },
    { 0xFC0002, 0xFC0003, 1, I32, { F64, NONE, NONE }, 0 },
    { 0x7C, 0x7E, 8, I64, { I64, I64, NONE }, 0 },
    { 0x83, 0x8A, 8, I64, { I64, I64, NONE }, 0 },
    { 0x7F, 0x82, 2, I64, { I64, I64, NONE }, 0 },
    { 0x79, 0x7B, 2, I64, { I64, NONE, NONE }, 0 },
    { 0xAC, 0xAD, 8, I64, { I32, NONE, NONE }, 0 },
    { 0xAE, 0xAF, 1, I64, { F32, NONE, NONE }, 0 },
    { 0xB0, 0xB1, 1, I64, { F64, NONE, NONE }, 0 },
    { 0xBD, 0xBD, 1, I64, { F64, NONE, NONE }, 0 },
    { 0xC2, 0xC4, 2, I64, { I64, NONE, NONE }, 0 },
    { 0xFC0004, 0xFC0005, 1, I64, { F32, NONE, NONE }, 0 },
    { 0xFC0006, 0xFC0007, 1, I64, { F64, NONE, NONE }, 0 },
    { 0x8B, 0x91, 3, F32, { F32, NONE, NONE }, 0 },
    { 0x92, 0x98, 8, F32, { F32, F32, NONE }, 0 },
    { 0xB2, 0xB3, 2, F32, { I32, NONE, NONE }, 0 },
    { 0xB4, 0xB5, 1, F32, { I64, NONE, NONE }, 0 },
    { 0xB6, 0xB6, 1, F32, { F64, NONE, NONE }, 0 },
    { 0xBE, 0xBE, 1, F32, { I32, NONE, NONE }, 0 },
    { 0x99, 0x9F, 3, F64, { F64, NONE, NONE }, 0 },
    { 0xA0, 0xA6, 8, F64, { F64, F64, NONE }, 0 },
    { 0xB7, 0xB8, 2, F64, { I32, NONE, NONE }, 0 },
    { 0xB9, 0xBA, 1, F64, { I64, NONE, NONE }, 0 },
    { 0xBB, 0xBB, 1, F64, { F32, NONE, NONE }, 0 },
    { 0xBF, 0xBF, 1, F64, { I64, NONE, NONE }, 0 },
    { 0xFD0053, 0xFD0053, 1, I32, { V128, NONE, NONE }, 0 },
    { 0xFD0063, 0xFD0064, 1, I32, { V128, NONE, NONE }, 0 },
    { 0xFD0083, 0xFD0084, 1, I32, { V128, NONE, NONE }, 0 },
    { 0xFD00A3, 0xFD00A4, 1, I32, { V128, NONE, NONE }, 0 },
    { 0xFD00C3, 0xFD00C4, 1, I32, { V128, NONE, NONE }, 0 },
    { 0xFD0015, 0xFD0016, 1, I32, { V128, NONE, NONE }, 16 },
    { 0xFD0018, 0xFD0019, 1, I32, { V128, NONE, NONE }, 8 },
    { 0xFD001B, 0xFD001B, 1, I32, { V128, NONE, NONE }, 4 },
    { 0xFD001D, 0xFD001D, 3, I64, { V128, NONE, NONE }, 2 },
    { 0xFD001F, 0xFD001F, 2, F32, { V128, NONE, NONE }, 4 },
    { 0xFD0021, 0xFD0021, 2, F64, { V128, NONE, NONE }, 2 },
    { 0xFD0017, 0xFD0017, 1, V128, { V128, I32, NONE }, 16 },
    { 0xFD001A, 0xFD001A, 1, V128, { V128, I32, NONE }, 8 },
    { 0xFD001C, 0xFD001C, 1, V128, { V128, I32, NONE }, 4 },
    { 0xFD001E, 0xFD001E, 1, V128, { V128, I64, NONE }, 2 },
    { 0xFD0020, 0xFD0020, 1, V128, { V128, F32, NONE }, 4 },
    { 0xFD0022, 0xFD0022, 1, V128, { V128, F64, NONE }, 2 },
    { 0xFD000F, 0xFD0011, 2, V128, { I32, NONE, NONE }, 0 },
    { 0xFD0012, 0xFD0012, 1, V128, { I64, NONE, NONE }, 0 },
    { 0xFD0013, 0xFD0013, 1, V128, { F32, NONE, NONE }, 0 },
    { 0xFD0014, 0xFD0014, 1, V128, { F64, NONE, NONE }, 0 },
    { 0xFD000E, 0xFD000E, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD0023, 0xFD004C, 6, V128, { V128, V128, NONE }, 0 },
    { 0xFD004D, 0xFD004D, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD004E, 0xFD0051, 3, V128, { V128, V128, NONE }, 0 },
    { 0xFD0052, 0xFD0052, 2, V128, { V128, V128, V128 }, 0 },
    { 0xFD005E, 0xFD0062, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD0065, 0xFD0066, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD0067, 0xFD006A, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD006B, 0xFD006D, 1, V128, { V128, I32, NONE }, 0 },
    { 0xFD006E, 0xFD0073, 2, V128, { V128, V128, NONE }, 0 },
    { 0xFD0074, 0xFD0075, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD0076, 0xFD0079, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD007A, 0xFD007A, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD007B, 0xFD007B, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD007C, 0xFD0081, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD0082, 0xFD0082, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD0085, 0xFD0086, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD0087, 0xFD008A, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD008B, 0xFD008D, 1, V128, { V128, I32, NONE }, 0 },
    { 0xFD008E, 0xFD0093, 2, V128, { V128, V128, NONE }, 0 },
    { 0xFD0094, 0xFD0094, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD0095, 0xFD0099, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD009B, 0xFD009F, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD00A0, 0xFD00A1, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD00A7, 0xFD00AA, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD00AB, 0xFD00AD, 1, V128, { V128, I32, NONE }, 0 },
    { 0xFD00AE, 0xFD00AE, 2, V128, { V128, V128, NONE }, 0 },
    { 0xFD00B1, 0xFD00B1, 2, V128, { V128, V128, NONE }, 0 },
    { 0xFD00B5, 0xFD00BA, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD00BC, 0xFD00BF, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD00C0, 0xFD00C1, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD00C7, 0xFD00CA, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD00CB, 0xFD00CD, 1, V128, { V128, I32, NONE }, 0 },
    { 0xFD00CE, 0xFD00CE, 2, V128, { V128, V128, NONE }, 0 },
    { 0xFD00D1, 0xFD00D1, 2, V128, { V128, V128, NONE }, 0 },
    { 0xFD00D5, 0xFD00DF, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD00E0, 0xFD00E1, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD00E3, 0xFD00E3, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD00E4, 0xFD00EB, 2, V128, { V128, V128, NONE }, 0 },
    { 0xFD00EC, 0xFD00ED, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD00EF, 0xFD00EF, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD00F0, 0xFD00F7, 2, V128, { V128, V128, NONE }, 0 },
    { 0xFD00F8, 0xFD00FF, 2, V128, { V128, NONE, NONE }, 0 },
    { 0xFD0100, 0xFD0100, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD0101, 0xFD0104, 1, V128, { V128, NONE, NONE }, 0 },
    { 0xFD0105, 0xFD010C, 2, V128, { V128, V128, V128 }, 0 },
    { 0xFD010D, 0xFD0112, 1, V128, { V128, V128, NONE }, 0 },
    { 0xFD0113, 0xFD0113, 1, V128, { V128, V128, V128 }, 0 },
};

/* Pushes the operands of the trapping instruction code, on which it seldom traps; returns 0 if it is another. */
static int safe_operands(gen_t* g, uint32_t code, int depth) {
    uint32_t t = code >= 0x7Fu && code <= 0x82u ? (uint32_t)I64 : (uint32_t)I32;

    if ((code >= 0x6Du && code <= 0x70u) || t == I64) {
        operand(g, t, depth);
        if (chance(g, 40)) {
            constant(g, t);
            return 1;
        }
        operand(g, t, depth);
        if (chance(g, 95)) {
            int_const(g, t, 1 + (int64_t)pick(g, 3));
            int_op(g, t, 0x72);
        }
        return 1;
    }
    if ((code >= 0xA8u && code <= 0xABu) || (code >= 0xAEu && code <= 0xB1u)) {
        int is_f32 = code == 0xA8u || code == 0xA9u || code == 0xAEu || code == 0xAFu;

        operand(g, I32, depth);
        op(g, is_f32 ? 0xB2u : 0xB7u);
        if (chance(g, 90)) op(g, is_f32 ? 0x8Bu : 0x99u);
        return 1;
    }
    return 0;
}

static void instruction(gen_t* g, uint32_t t, int depth) {
    const instruction_t* found = NULL;
    uint32_t total = 0;
    uint32_t code;
    uint32_t i;

    for (i = 0; i < COUNT(instructions); i++) {
        if (instructions[i].result == t && (instructions[i].params[0] != V128 || (g->uses & USE_SIMD)))
            total += instructions[i].weight;
    }
    total = pick(g, total) + 1u;
    for (i = 0; !found; i++) {
        if (instructions[i].result != t || (instructions[i].params[0] == V128 && !(g->uses & USE_SIMD))) continue;
        if (total <= instructions[i].weight)
            found = &instructions[i];
        else
            total -= instructions[i].weight;
    }
    code = found->first + pick(g, found->last - found->first + 1u);
    if (!safe_operands(g, code, depth)) {
        for (i = 0; i < 3u && found->params[i] != NONE; i++) {
            if (i > 0) interrupt(g, depth);
            if (chance(g, i > 0 ? 25 : 8))
                constant(g, found->params[i]);
            else
                operand(g, found->params[i], depth);
        }
        if (chance(g, 50)) interrupt(g, depth);
    }
    op(g, code);
    if (found->lanes) put(&g->code, pick(g, found->lanes));
}

/* Pushes a sum of values, some multiplied by a constant, and constants. */
static void sum(gen_t* g, uint32_t t, int depth) {
    static const uint32_t factors[] = { 1, 2, 3, 4, 5, 8, 12, 16, 24, 255, 0x7FFF, 0x8000, 0xFFFF, 0x10000 };
    int has_left = chance(g, 25);

    if (has_left) constant(g, t);
    operand(g, t, depth);
    if (chance(g, 65)) {
        interrupt(g, depth);
        operand(g, t, depth);
        if (chance(g, 65)) {
            if (chance(g, 50)) {
                int_const(g, t, (int64_t)factors[pick(g, COUNT(factors))]);
                int_op(g, t, 0x6C);
            } else {
                int_const(g, t, (int64_t)pick(g, chance(g, 10) ? 70u : 5u));
                int_op(g, t, 0x74);
            }
        }
        int_op(g, t, 0x6A);
    }
    if (chance(g, 60)) {
        constant(g, t);
        int_op(g, t, 0x6A + pick(g, 2));
    }
    if (has_left) int_op(g, t, 0x6A);
}

/* Pushes an i32 the translator knows few bits of to be set. */
static void narrow(gen_t* g, int depth);

static const int64_t masks[] = {
    0xFF, 0x7F, 0x1FF, 0xFFFF, 0x7FFF, 0x1FFFF, 1, 0, 3, 15, 0xFE, 0x80, 0xFFFFFF, 0x7FFFFF, -1, 0xFFFFFFFF
};

static void masked(gen_t* g, uint32_t t, int depth) {
    uint32_t count = 1u + pick(g, 2);

    if (chance(g, 60)) {
        narrow(g, depth);
        if (t == I64) op(g, 0xADu - pick(g, 2));
    } else {
        operand(g, t, depth);
    }
    for (; count > 0; count--) {
        mask(g, t, masks[pick(g, COUNT(masks))]);
    }
}

/* Pushes the comparison of two values of a type, one of them likely a constant. */
static void comparison(gen_t* g, int depth) {
    static const uint32_t first[] = { 0x46, 0x51, 0x5B, 0x61 };
    uint32_t t = pick(g, 8);
    uint32_t side = pick(g, 10);

    t = t < 4u ? (uint32_t)I32 : t < 6u ? (uint32_t)I64 : t == 6u ? (uint32_t)F32 : (uint32_t)F64;
    if (side == 0)
        constant(g, t);
    else
        operand(g, t, depth);
    interrupt(g, depth);
    if (side >= 1 && side < 6)
        constant(g, t);
    else
        operand(g, t, depth);
    op(g, first[t] + pick(g, t <= I64 ? 10u : 6u));
}

/* Appends a heap type of the hierarchy of t. */
static void put_related_type(gen_t* g, uint32_t t) {
    uint32_t kind = pick(g, 10);

    if (kind == 0)
        put(&g->code, t == FUNC ? 0x73u : t == EXTERN ? 0x72u : 0x71u);
    else if (t == FUNC)
        put_heap_type(&g->code, kind < 4u ? t : DEFINED + g->funcs[pick(g, g->num_funcs)].type);
    else if (t == EXTERN)
        put_heap_type(&g->code, t);
    else
        put_heap_type(&g->code, kind < 5u ? ANY + pick(g, 5) : DEFINED + object_type(g, t));
}

/* Pushes a reference and tests it. */
static void reference_test(gen_t* g, int depth) {
    uint32_t kind = pick(g, 10);
    uint32_t t = kind == 0 ? (uint32_t)EXTERN : kind == 1u ? (uint32_t)FUNC : ANY;

    if ((g->uses & USE_GC) && kind > 2u) t = wider_type(g, object_type(g, ANY) + DEFINED);
    if (kind == 2u) {
        operand(g, EQ, depth);
        operand(g, EQ, depth);
        op(g, 0xD3);
        return;
    }
    operand(g, t, depth);
    if (chance(g, 70)) {
        op(g, 0xFB0014 + pick(g, 2));
        put_related_type(g, t);
    } else {
        op(g, 0xD1);
    }
}

static void condition(gen_t* g, int depth) {
    uint32_t kind = pick(g, 20);
    uint32_t negations = chance(g, 25) ? 1u + pick(g, 2) : 0u;

    if (kind < 10u && depth > 0)
        comparison(g, depth - 1);
    else if (kind < 13u && depth > 0)
        masked(g, I32, depth - 1);
    else if (kind < 16u && depth > 0 && (g->uses & (USE_GC | USE_REFS)))
        reference_test(g, depth - 1);
    else
        operand(g, I32, depth);
    for (; negations > 0; negations--) op(g, 0x45);
}

/* ── Memory ───────────────────────────────────────────────────────── */

/* A load or store: its type and width in bytes. */
typedef struct access_t {
    uint32_t code;
    uint8_t type;
    uint8_t width;
} access_t;

static const access_t loads[] = { { 0x28, I32, 4 },       { 0x2D, I32, 1 },       { 0x2C, I32, 1 },
                                  { 0x2E, I32, 2 },       { 0x2F, I32, 2 },       { 0x29, I64, 8 },
                                  { 0x30, I64, 1 },       { 0x31, I64, 1 },       { 0x32, I64, 2 },
                                  { 0x33, I64, 2 },       { 0x34, I64, 4 },       { 0x35, I64, 4 },
                                  { 0x2A, F32, 4 },       { 0x2B, F64, 8 },       { 0xFD0000, V128, 16 },
                                  { 0xFD0000, V128, 16 }, { 0xFD0000, V128, 16 }, { 0xFD0001, V128, 8 },
                                  { 0xFD0002, V128, 8 },  { 0xFD0003, V128, 8 },  { 0xFD0004, V128, 8 },
                                  { 0xFD0005, V128, 8 },  { 0xFD0006, V128, 8 },  { 0xFD0007, V128, 1 },
                                  { 0xFD0008, V128, 2 },  { 0xFD0009, V128, 4 },  { 0xFD000A, V128, 8 },
                                  { 0xFD005C, V128, 4 },  { 0xFD005D, V128, 8 } };
static const access_t stores[] = { { 0x36, I32, 4 }, { 0x3A, I32, 1 },      { 0x3B, I32, 2 }, { 0x37, I64, 8 },
                                   { 0x3C, I64, 1 }, { 0x3D, I64, 2 },      { 0x3E, I64, 4 }, { 0x38, F32, 4 },
                                   { 0x39, F64, 8 }, { 0xFD000B, V128, 16 } };

static const access_t* find_access(gen_t* g, const access_t* list, uint32_t count, uint32_t t) {
    uint32_t start = pick(g, count);

    while (list[start].type != t) start = (start + 1u) % count;
    return &list[start];
}

/* Returns a local of type t, I32 or I64, that holds a small address. */
static uint32_t find_pointer(gen_t* g, uint32_t t) {
    uint32_t found[MAX_LOCALS];
    uint32_t count = 0;
    uint32_t i;

    for (i = 0; i < g->num_locals; i++) {
        if (g->locals[i].role == ROLE_NAMED && g->locals[i].is_pointer && g->locals[i].type == t) found[count++] = i;
    }
    return count > 0 && chance(g, 60) ? found[pick(g, count)] : g->pointers[t];
}

/* Pushes an address of memory; returns the offset to add to it, with which an access of width bytes is seldom out of
 * bounds. is_aligned asks for a multiple of 8. */
static uint64_t address(gen_t* g, uint32_t memory, uint32_t width, int is_aligned, int depth) {
    const memory_t* m = &g->memories[memory];
    uint32_t t = m->is_64 ? I64 : I32;
    uint32_t room = m->size - width;
    uint32_t rest = room - 350u; /* room beyond a pointer, a scaled index, and a small constant */
    uint32_t kind = pick(g, 20);
    uint64_t offset = 0;
    uint32_t limit = POINTER_MASK;

    if (is_aligned) {
        operand(g, t, depth);
        mask(g, t, 120);
        if (!chance(g, 98)) {
            int_const(g, t, 1 + (int64_t)pick(g, 7));
            int_op(g, t, 0x6A);
        }
        return 8u * pick(g, 8);
    }
    if (kind >= 13u) {
        while (limit * 2u < rest && chance(g, 50)) limit = limit * 2u + 1u;
        rest = limit < rest ? rest - limit : 1u;
    }
    if (chance(g, 50)) offset = pick(g, chance(g, 75) && rest > 65u ? 65u : rest);
    if (chance(g, 1) && chance(g, m->is_64 ? 80 : 40)) {
        offset = m->is_64 ? UINT64_C(1) << pick(g, 64) : UINT64_C(0xFFFFFFFF);
        offset -= pick(g, 17);
    }
    if (chance(g, 2)) offset = room - pick(g, room < 200u ? room + 1u : 200u);
    if (kind < 4u) {
        uint32_t back = pick(g, 9);
        uint32_t at =
            chance(g, 50) ? room - (back > room ? room : back) : pick(g, (room > 65535u ? 65535u : room) + 1u);

        if (offset > at) offset = pick(g, at + 1u > 65536u ? 65536u : at + 1u);
        int_const(g, t, (int64_t)(at - offset + (chance(g, 2) ? 1u + pick(g, 20) : 0u)));
        return offset;
    }
    if (kind == 4u && chance(g, 8)) {
        operand(g, t, depth);
        return offset;
    }
    if (kind < 13u) {
        local_op(g, 0x20, find_pointer(g, t));
    } else {
        operand(g, t, depth);
        mask(g, t, limit);
    }
    if (chance(g, 50)) {
        interrupt(g, depth);
        if (g->num_loops > 0 && chance(g, 60)) {
            uint32_t counter = g->counters[pick(g, g->num_loops)];

            local_op(g, 0x20, counter);
            if (g->locals[counter].type != t) op(g, t == I64 ? 0xADu - pick(g, 2) : 0xA7u);
        } else {
            operand(g, t, depth);
            mask(g, t, 7);
        }
        if (chance(g, 70)) {
            int_const(g, t, 1 + (int64_t)pick(g, 8));
            int_op(g, t, 0x6C);
        } else if (chance(g, 70)) {
            int_const(g, t, (int64_t)pick(g, 4));
            int_op(g, t, 0x74);
        }
        int_op(g, t, 0x6A);
    }
    if (chance(g, 40)) {
        int_const(g, t, chance(g, 97) ? (int64_t)pick(g, 64) : -(int64_t)pick(g, 9));
        int_op(g, t, chance(g, 1) ? 0x6B : 0x6A);
    }
    return offset;
}

/* Appends the alignment, memory, and offset of an access; align_log2 is at most that of its width. */
static void put_memarg(gen_t* g, uint32_t align_log2, uint32_t memory, uint64_t offset) {
    if (memory > 0 || chance(g, 2)) {
        put_u(&g->code, align_log2 | 0x40u);
        put_u(&g->code, memory);
    } else {
        put_u(&g->code, align_log2);
    }
    put_u(&g->code, offset);
}

static uint32_t any_memory(gen_t* g) {
    return chance(g, 35) ? pick(g, g->num_memories) : 0u;
}

static int memory_load(gen_t* g, uint32_t t, int depth) {
    const access_t* load;
    uint32_t memory = any_memory(g);
    uint64_t offset;

    if (t > V128) return 0;
    if (t == V128 && chance(g, 20)) {
        uint32_t size = pick(g, 4);

        offset = address(g, memory, 1u << size, 0, depth);
        interrupt(g, depth);
        operand(g, V128, depth);
        op(g, 0xFD0054 + size);
        put_memarg(g, 0, memory, offset);
        put(&g->code, pick(g, 16u >> size));
        return 1;
    }
    load = find_access(g, loads, COUNT(loads), t);
    offset = address(g, memory, load->width, 0, depth);
    op(g, load->code);
    put_memarg(g, 0, memory, offset);
    return 1;
}

static void memory_store(gen_t* g, int depth) {
    uint32_t memory = any_memory(g);
    uint32_t t = pick(g, (g->uses & USE_SIMD) ? 6u : 4u);
    const access_t* store = find_access(g, stores, COUNT(stores), t > V128 ? (uint32_t)V128 : t);
    uint32_t size = 4;
    uint64_t offset;

    if (store->type == V128 && chance(g, 20)) size = pick(g, 4);
    if (store->type <= I64 && chance(g, 3) && (store->type == I64) == g->memories[memory].is_64) {
        local_op(g, 0x20, g->pointers[store->type]);
        local_op(g, 0x20, g->pointers[store->type]);
        offset = pick(g, 65);
    } else {
        offset = address(g, memory, size < 4u ? 1u << size : store->width, 0, depth);
        interrupt(g, depth);
        if (chance(g, 25))
            constant(g, store->type);
        else
            operand(g, store->type, depth);
    }
    op(g, size < 4u ? 0xFD0058 + size : store->code);
    put_memarg(g, 0, memory, offset);
    if (size < 4u) put(&g->code, pick(g, 16u >> size));
}

/* Types and widths of the atomic accesses of each kind, in the order of their opcodes. */
static const uint8_t atomic_types[7] = { I32, I64, I32, I32, I64, I64, I64 };
static const uint8_t atomic_sizes[7] = { 2, 3, 0, 1, 0, 1, 2 };

static int atomic_read(gen_t* g, uint32_t t, int depth) {
    uint32_t memory = any_memory(g);
    uint32_t kind = pick(g, 9);
    uint32_t access = pick(g, 7);
    uint32_t i;
    uint64_t offset;

    if (t > I64 || !(g->uses & USE_ATOMICS)) return 0;
    while (atomic_types[access] != t) access = (access + 1u) % 7u;
    offset = address(g, memory, 8, 1, depth);
    if (kind == 1u) {
        operand(g, I32, depth);
        op(g, 0xFE0000);
        put_memarg(g, 2, memory, offset & ~(uint64_t)3);
        if (t == I64) op(g, 0xAD);
        return 1;
    }
    for (i = kind == 0 ? 2u : kind == 8u ? 0u : 1u; i < 2u; i++) {
        interrupt(g, depth);
        operand(g, t, depth);
    }
    op(g, 0xFE0010 + kind * 7u + access);
    put_memarg(g, atomic_sizes[access], memory, offset);
    return 1;
}

static void atomic_store(gen_t* g, int depth) {
    uint32_t memory = any_memory(g);
    uint32_t access = pick(g, 7);
    uint64_t offset;

    if (chance(g, 10)) {
        op_u(g, 0xFE0003, 0);
        return;
    }
    offset = address(g, memory, 8, 1, depth);
    operand(g, atomic_types[access], depth);
    op(g, 0xFE0017 + access);
    put_memarg(g, atomic_sizes[access], memory, offset);
}

static void narrow(gen_t* g, int depth) {
    static const uint32_t extracts[] = { 0xFD0016, 0xFD0019, 0xFD0064, 0xFD0084, 0xFD00A4, 0xFD00C4 };
    uint32_t kind = pick(g, 8);
    uint32_t memory = any_memory(g);

    if (kind < 3u) {
        uint64_t offset = address(g, memory, 2, 0, depth);

        op(g, kind == 2u ? 0x2Fu : 0x2Du);
        put_memarg(g, 0, memory, offset);
    } else if (kind == 3u && (g->uses & USE_SIMD)) {
        uint32_t i = pick(g, COUNT(extracts));

        operand(g, V128, depth);
        op(g, extracts[i]);
        if (i < 2u) put(&g->code, pick(g, 8));
    } else if (kind < 6u) {
        operand(g, I32, depth);
        mask(g, I32, masks[pick(g, 6)]);
    } else {
        comparison(g, depth);
    }
}

/* ── References ───────────────────────────────────────────────────── */

/* Pushes an index of a table or array of n elements, or n and more at times. */
static void index_below(gen_t* g, uint32_t t, uint32_t n, int depth) {
    if (depth > 0 && n > 3u && chance(g, 40)) {
        operand(g, t, depth - 1);
        mask(g, t, 3);
    } else {
        int_const(g, t, (int64_t)pick(g, chance(g, 2) ? n + 2u : n));
    }
}

static uint32_t table_type(const gen_t* g, uint32_t table) {
    return g->tables[table].is_64 ? I64 : I32;
}

static uint32_t find_table(gen_t* g, uint32_t t, int is_write) {
    uint32_t start = pick(g, g->num_tables);
    uint32_t i;

    for (i = 0; i < g->num_tables; i++) {
        uint32_t k = (start + i) % g->num_tables;

        if (is_write ? is_subtype(g, t, g->tables[k].type) : is_subtype(g, g->tables[k].type, t)) return k;
    }
    return g->num_tables;
}

/* Pushes a new object of type index. */
static void allocate(gen_t* g, uint32_t index, int depth) {
    const deftype_t* type = &g->types[index];
    uint32_t element = value_type(type->items[0]);
    uint32_t i;
    uint32_t n;

    g->budget--;
    if (type->kind == KIND_STRUCT) {
        int is_full = type->n > 0 && depth > 0 && chance(g, 70);

        for (i = 0; is_full && i < type->n; i++) {
            if (i > 0 && i < 6u) interrupt(g, depth - 1);
            operand(g, value_type(type->items[i]), i < 6u ? depth - 1 : 0);
        }
        if (type->descriptor) allocate(g, type->descriptor, depth - 1);
        op_u(g, (type->descriptor ? 0xFB0020u : 0xFB0000u) + (is_full ? 0u : 1u), index);
        return;
    }
    switch (pick(g, 5)) {
        case 0:
            int_const(g, I32, 4 + (int64_t)pick(g, chance(g, 5) ? 300u : 8u));
            op_u(g, 0xFB0007, index);
            break;
        case 1:
            operand(g, element, depth - 1);
            if (chance(g, 50)) {
                int_const(g, I32, 4 + (int64_t)pick(g, 8));
            } else {
                operand(g, I32, depth - 1);
                mask(g, I32, 15);
                int_const(g, I32, 4);
                op(g, 0x72);
            }
            op_u(g, 0xFB0006, index);
            break;
        case 2:
        case 3:
            n = chance(g, 5) ? 60u + pick(g, 10) : 4u + pick(g, 6);
            for (i = 0; i < n; i++) operand(g, element, i < 4u ? depth - 1 : 0);
            op_uu(g, 0xFB0008, index, n);
            break;
        default:
            if (element <= V128) {
                int_const(g, I32, (int64_t)pick(g, 8));
                int_const(g, I32, 4 + (int64_t)pick(g, chance(g, 3) ? 200u : 5u));
                op_uu(g, 0xFB0009, index, 1u + pick(g, 2));
                break;
            }
            for (i = 0; i < g->num_segments && !is_subtype(g, g->segment_types[i], element); i++) {
            }
            if (i < g->num_segments) {
                int_const(g, I32, (int64_t)pick(g, 3));
                int_const(g, I32, (int64_t)pick(g, chance(g, 3) ? 40u : 4u));
                op_uu(g, 0xFB000A, index, i + 1u);
                break;
            }
            int_const(g, I32, 4);
            op_u(g, 0xFB0007, index);
            break;
    }
}

/* Pushes a new reference of type t that is not null. */
static void new_object(gen_t* g, uint32_t t, int depth) {
    if (t == I31 || ((t == ANY || t == EQ) && (chance(g, 40) || !(g->uses & USE_GC)))) {
        operand(g, I32, depth - 1);
        op(g, 0xFB001C);
    } else {
        allocate(g, object_type(g, t), depth);
    }
}

/* Pushes a reference of type t, one of the hierarchy of any, FUNC, or EXTERN, that is seldom null. */
static void object(gen_t* g, uint32_t t, int depth) {
    uint32_t local;

    g->budget--;
    if (chance(g, 2)) {
        operand(g, t, depth - 1);
        return;
    }
    if (t == FUNC) {
        op_u(g, 0xD2, pick(g, g->num_funcs));
        return;
    }
    if (t == EXTERN) {
        object(g, ANY, depth - 1);
        op(g, 0xFB001B);
        return;
    }
    local = chance(g, 45) ? find_local(g, t, 0) : MAX_LOCALS;
    if (local == MAX_LOCALS) {
        new_object(g, t, depth);
        return;
    }
    if (chance(g, 50)) {
        local_op(g, 0x20, local);
        op(g, 0xD1);
        open_typed(g, 0x04, LABEL_OPEN, t);
        new_object(g, t, depth);
        op(g, 0x05);
        local_op(g, 0x20, local);
        op(g, 0xD4);
        close_block(g);
    } else {
        open_typed(g, 0x02, LABEL_OPEN, t);
        local_op(g, 0x20, local);
        op_u(g, 0xD6, 0);
        new_object(g, t, depth);
        close_block(g);
    }
}

/* Pushes a reference of type t cast from a wider type. */
static void cast(gen_t* g, uint32_t t, int depth) {
    uint32_t from = wider_type(g, t);
    uint32_t nullable = pick(g, 2);
    uint32_t local;

    switch (pick(g, 4)) {
        case 0:
            if (chance(g, 95))
                object(g, t, depth);
            else
                operand(g, from, depth);
            op_heap(g, 0xFB0017, from);
            op_heap(g, 0xFB0016 + nullable, t);
            break;
        case 1:
            operand(g, from, depth);
            local = hidden_local(g, from);
            local_op(g, 0x22, local);
            op_heap(g, 0xFB0014 + nullable, t);
            open_typed(g, 0x04, LABEL_OPEN, t);
            local_op(g, 0x20, local);
            op_heap(g, 0xFB0016 + nullable, t);
            op(g, 0x05);
            operand(g, t, depth - 1);
            close_block(g);
            break;
        case 2:
            open_typed(g, 0x02, LABEL_OPEN, t);
            operand(g, from, depth);
            op(g, 0xFB0018);
            put(&g->code, 1u | (nullable << 1));
            put_u(&g->code, 0);
            put_heap_type(&g->code, from);
            put_heap_type(&g->code, t);
            op(g, 0x1A);
            operand(g, t, depth - 1);
            close_block(g);
            break;
        default:
            open_typed(g, 0x02, LABEL_OPEN, t);
            open_typed(g, 0x02, LABEL_OPEN, from);
            operand(g, from, depth);
            op(g, 0xFB0019);
            put(&g->code, 1u | (nullable << 1));
            put_u(&g->code, 0);
            put_heap_type(&g->code, from);
            put_heap_type(&g->code, t);
            op_u(g, 0x0C, 1);
            close_block(g);
            op(g, 0x1A);
            operand(g, t, depth - 1);
            close_block(g);
            break;
    }
}

/* Pushes the descriptor of an object, or an object cast by descriptor, if t is of one of those types. */
static int described_object(gen_t* g, uint32_t t, int depth) {
    const deftype_t* type;

    if (t < DEFINED || !is_object_type(g, t)) return 0;
    type = &g->types[t - DEFINED];
    if (type->describes) {
        object(g, DEFINED + type->describes, depth);
        op_u(g, 0xFB0022, type->describes);
        return 1;
    }
    if (!type->descriptor) return 0;
    if (chance(g, 80)) {
        uint32_t local = hidden_local(g, t);

        object(g, t, depth);
        local_op(g, 0x22, local);
        if (chance(g, 50)) op_heap(g, 0xFB0017, ANY);
        local_op(g, 0x20, local);
        op_u(g, 0xFB0022, t - DEFINED);
    } else {
        operand(g, chance(g, 50) ? (uint32_t)ANY : t, depth);
        object(g, DEFINED + type->descriptor, depth);
    }
    op_heap(g, 0xFB0023 + pick(g, 2), t);
    return 1;
}

/* Pushes an array of type index and the index of one of its elements. */
static void element_operands(gen_t* g, uint32_t index, int depth) {
    uint32_t local;

    if (chance(g, 60)) {
        object(g, DEFINED + index, depth);
        interrupt(g, depth);
        index_below(g, I32, 4, depth);
        return;
    }
    local = hidden_local(g, I32);
    index_below(g, I32, 4, depth);
    local_op(g, 0x21, local);
    object(g, DEFINED + index, depth);
    interrupt(g, depth);
    local_op(g, 0x20, local);
}

/* Pushes a field or an element of type t. */
static int field_get(gen_t* g, uint32_t t, int depth) {
    uint32_t tries;

    if (!(g->uses & USE_GC)) return 0;
    for (tries = 0; tries < 12u; tries++) {
        uint32_t index = object_type(g, ANY);
        const deftype_t* type = &g->types[index];
        uint32_t field;
        uint32_t code;

        if (type->n == 0) continue;
        field = pick(g, type->n);
        if (!is_subtype(g, value_type(type->items[field]), t)) continue;
        code = type->items[field] == I8 || type->items[field] == I16 ? 1u + pick(g, 2) : 0u;
        if (type->kind == KIND_STRUCT) {
            object(g, DEFINED + index, depth);
            op_uu(g, 0xFB0002 + code, index, field);
        } else {
            element_operands(g, index, depth);
            op_u(g, 0xFB000B + code, index);
        }
        return 1;
    }
    return 0;
}

static int table_get(gen_t* g, uint32_t t, int depth) {
    uint32_t table;

    if (!is_reference(t)) return 0;
    table = find_table(g, t, 0);
    if (table == g->num_tables) return 0;
    index_below(g, table_type(g, table), g->tables[table].min, depth);
    op_u(g, 0x25, table);
    return 1;
}

/* Pushes a reference to a caught exception. */
static void caught_exception(gen_t* g, int depth) {
    seq_t none = no_types();
    uint32_t tag = pick(g, 4);

    open_typed(g, 0x02, LABEL_CLOSED, EXN);
    op(g, 0x1F);
    put(&g->code, 0x40);
    put_u(&g->code, 1);
    put(&g->code, 3);
    put_u(&g->code, 0);
    push_label(g, LABEL_CLOSED, &none);
    operands(g, &g->tag_params[tag], depth - 1);
    op_u(g, 0x08, tag);
    close_block(g);
    op(g, 0x00);
    close_block(g);
}

/* Pushes the value of an i31 or the length of an array. */
static int reference_number(gen_t* g, uint32_t t, int depth) {
    if (t != I32 || !(g->uses & USE_REFS)) return 0;
    if ((g->uses & USE_GC) && chance(g, 40)) {
        object(g, ARRAY, depth);
        op(g, 0xFB000F);
    } else {
        object(g, I31, depth);
        op(g, 0xFB001D + pick(g, 2));
    }
    return 1;
}

static int reference(gen_t* g, uint32_t t, int depth) {
    uint32_t kind = pick(g, 11);

    if (!is_reference(t)) return 0;
    if (t == EXN) {
        if (kind >= 5u || !(g->uses & USE_EXN)) return 0;
        caught_exception(g, depth);
        return 1;
    }
    if (t == EXTERN) {
        operand(g, ANY, depth - 1);
        op(g, 0xFB001B);
        return 1;
    }
    if (t == FUNC) {
        object(g, t, depth);
        return 1;
    }
    if (!is_any(g, t)) return 0;
    if (kind < 4u)
        object(g, t, depth);
    else if (kind < 8u && t != ANY && (g->uses & USE_GC))
        cast(g, t, depth - 1);
    else if (kind == 8u && t == ANY) {
        operand(g, EXTERN, depth - 1);
        op(g, 0xFB001A);
    } else if (kind == 9u) {
        if (chance(g, 30)) {
            zero(g, t);
            op_u(g, 0xFB0017, 0x71);
        } else {
            object(g, t, depth);
            op(g, 0xD4);
            if (t == ANY) op_heap(g, 0xFB0016, ANY);
        }
    } else if (!described_object(g, t, depth - 1)) {
        object(g, t, depth);
    }
    return 1;
}

/* ── Calls ────────────────────────────────────────────────────────── */

/* Returns whether function i does something that ends a call here, for lack of a handler. */
static int needs_handler(const gen_t* g, uint32_t i) {
    if (g->num_tries == 0 && strncmp(g->funcs[i].name, "throw", 5) == 0) return 1;
    return g->funcs[i].is_coroutine && !g->funcs[g->func].is_coroutine;
}

/* Returns a function the current one may call that leaves results, or any if results is NULL; num_funcs if none. */
static uint32_t find_callee(gen_t* g, const seq_t* results) {
    uint32_t found[MAX_FUNCS];
    uint32_t count = 0;
    uint32_t i;

    for (i = 0; i < g->func; i++) {
        seq_t r;

        if (g->types[g->funcs[i].type].items[1] == DEFINED + SWITCH_CONT_TYPE) continue;
        r = results_of(g, g->funcs[i].type);
        if ((!results || same_seq(&r, results)) && (!needs_handler(g, i) || chance(g, 3))) found[count++] = i;
    }
    return count ? found[pick(g, count)] : g->num_funcs;
}

static void call(gen_t* g, uint32_t callee, int is_tail, int depth) {
    uint32_t type = g->funcs[callee].type;
    seq_t params = params_of(g, type);
    uint32_t kind = pick(g, 10);
    uint32_t t = table_type(g, 0);
    uint32_t tail = is_tail ? 2u : 0u;

    operands(g, &params, depth);
    interrupt(g, depth);
    if (kind < 6u) {
        op_u(g, 0x10 + tail, callee);
    } else if (kind < 9u) {
        if (chance(g, 60)) {
            int_const(g, t, callee);
        } else {
            operand(g, t, depth);
            mask(g, t, 0);
            int_const(g, t, callee);
            int_op(g, t, 0x6A);
        }
        op_uu(g, 0x11 + tail, type, 0);
    } else {
        if (chance(g, 2))
            zero(g, DEFINED + type);
        else
            op_u(g, 0xD2, callee);
        op_u(g, is_tail ? 0x15u : 0x14u, type);
    }
}

static int call_value(gen_t* g, uint32_t t, int depth) {
    seq_t result = one_type(t);
    uint32_t callee = find_callee(g, &result);

    if (callee == g->num_funcs) return 0;
    call(g, callee, 0, depth);
    return 1;
}

static void call_statement(gen_t* g, int depth) {
    uint32_t callee = find_callee(g, NULL);
    seq_t results;

    if (callee == g->num_funcs) return;
    call(g, callee, 0, depth);
    results = results_of(g, g->funcs[callee].type);
    interrupt(g, depth);
    sink_all(g, &results);
}

/* Calls a function that may call this one, while GLOBAL_TICKS lasts. */
static void recursive_call(gen_t* g, int depth) {
    uint32_t callee = pick(g, g->num_funcs);
    seq_t none = no_types();
    seq_t params = params_of(g, g->funcs[callee].type);
    seq_t results = results_of(g, g->funcs[callee].type);

    op_u(g, 0x23, GLOBAL_TICKS);
    int_const(g, I32, 0);
    op(g, 0x4A);
    open_block(g, 0x04, LABEL_OPEN, &none, &none);
    op_u(g, 0x23, GLOBAL_TICKS);
    int_const(g, I32, 1);
    op(g, 0x6B);
    op_u(g, 0x24, GLOBAL_TICKS);
    operands(g, &params, depth);
    op_u(g, 0x10, callee);
    sink_all(g, &results);
    close_block(g);
}

/* ── Values ───────────────────────────────────────────────────────── */

static void leaf(gen_t* g, uint32_t t) {
    uint32_t kind = pick(g, 100);
    uint32_t i;

    if (kind < 65u && (i = find_local(g, t, 0)) != MAX_LOCALS)
        local_op(g, 0x20, i);
    else if (kind >= 90u && (i = find_global(g, t, 0)) != g->num_globals)
        op_u(g, 0x23, i);
    else
        constant(g, t);
}

static int tee(gen_t* g, uint32_t t, int depth) {
    uint32_t local = find_local(g, t, 1);

    operand(g, t, depth);
    if (local != MAX_LOCALS && g->locals[local].type == t) local_op(g, 0x22, local);
    return 1;
}

static int select_value(gen_t* g, uint32_t t, int depth) {
    operand(g, t, depth);
    interrupt(g, depth);
    operand(g, t, depth);
    condition(g, depth);
    if (is_reference(t) || chance(g, 20)) {
        op_u(g, 0x1C, 1);
        put_type(&g->code, t);
    } else {
        op(g, 0x1B);
    }
    return 1;
}

static int if_value(gen_t* g, uint32_t t, int depth) {
    seq_t params = any_types(g, 1);
    seq_t result = one_type(t);
    uint32_t arm;

    operands(g, &params, depth);
    condition(g, depth);
    open_block(g, 0x04, LABEL_OPEN, &params, &result);
    for (arm = 0; arm < 2u; arm++) {
        if (arm == 1u) op(g, 0x05);
        sink_all(g, &params);
        if (chance(g, 40)) statements(g, 2, depth);
        operand(g, t, depth);
    }
    close_block(g);
    return 1;
}

static int block_value(gen_t* g, uint32_t t, int depth) {
    seq_t params = any_types(g, 1);
    seq_t result = one_type(t);

    operands(g, &params, depth);
    open_block(g, 0x02, LABEL_OPEN, &params, &result);
    interrupt(g, depth);
    sink_all(g, &params);
    if (chance(g, 50)) statements(g, 2, depth);
    operand(g, t, depth);
    if (chance(g, 60)) {
        condition(g, depth);
        op_u(g, 0x0D, 0);
        if (chance(g, 40)) {
            sink(g, t);
            operand(g, t, depth);
        }
    }
    close_block(g);
    return 1;
}

static int number(gen_t* g, uint32_t t, int depth) {
    if (t > V128) return 0;
    if (t == V128 && chance(g, 10)) {
        uint32_t kind = pick(g, 3);
        uint32_t i;

        operand(g, V128, depth);
        interrupt(g, depth);
        operand(g, V128, depth);
        op(g, 0xFD000D);
        for (i = 0; i < 16u; i++)
            put(&g->code, kind == 0    ? pick(g, 32)
                          : kind == 1u ? i / 2u + (i & 1u) * 16u
                                       : (i & 3u) + 4u * ((i / 4u * 5u) & 7u));
        return 1;
    }
    instruction(g, t, depth);
    return 1;
}

/* Pushes many values at once and combines them. */
static int fold(gen_t* g, uint32_t t, int depth) {
    static const uint32_t binaries[] = { 0x6A, 0x7C, 0x92, 0xA0, 0xFD0050 };
    static const uint32_t unaries[] = { 0x67, 0x79, 0x8B, 0x99, 0xFD0060 };
    uint32_t count = 30u + pick(g, 20);
    uint32_t i;

    if (t > V128) return 0;
    for (i = 0; i < count; i++) {
        if (chance(g, 6)) statement(g, depth);
        if (t <= I64 && chance(g, 10))
            sum(g, t, 0);
        else if (chance(g, 10))
            operand(g, t, depth);
        else if (!chance(g, 8) || !call_value(g, t, 0))
            leaf(g, t);
        if (chance(g, 15)) op(g, unaries[t] + pick(g, 3));
    }
    for (i = 1; i < count; i++) op(g, binaries[t] + pick(g, 2));
    return 1;
}

static int sum_value(gen_t* g, uint32_t t, int depth) {
    if (t > I64) return 0;
    sum(g, t, depth);
    return 1;
}

static int masked_value(gen_t* g, uint32_t t, int depth) {
    if (t > I64) return 0;
    masked(g, t, depth);
    return 1;
}

/* Pushes an i32 cut from an i64, or an i64 made from an i32. */
static int resized_value(gen_t* g, uint32_t t, int depth) {
    if (t > I64) return 0;
    if (t == I64) {
        operand(g, I32, depth);
        op(g, chance(g, 80) ? 0xADu : 0xACu);
        return 1;
    }
    operand(g, I64, depth);
    if (chance(g, 60)) {
        constant(g, I64);
        op(g, 0x7C + pick(g, 3));
    }
    op(g, 0xA7);
    return 1;
}

static int condition_value(gen_t* g, uint32_t t, int depth) {
    if (t != I32) return 0;
    condition(g, depth);
    return 1;
}

static int size_value(gen_t* g, uint32_t t, int depth) {
    uint32_t memory = any_memory(g);
    uint32_t table = pick(g, g->num_tables);
    uint32_t is_table = pick(g, 2);
    uint32_t from = is_table ? table_type(g, table) : g->memories[memory].is_64 ? (uint32_t)I64 : (uint32_t)I32;

    (void)depth;
    if (t > I64) return 0;
    if (is_table)
        op_u(g, 0xFC0010, table);
    else
        op_u(g, 0x3F, memory);
    if (t != from) op(g, t == I64 ? 0xADu : 0xA7u);
    return 1;
}

/* Pushes a value from an instruction that leaves two i64. */
static int wide_arithmetic(gen_t* g, uint32_t t, int depth) {
    uint32_t kind = pick(g, 4);
    uint32_t i;

    if (t != I64) return 0;
    for (i = 0; i < (kind < 2u ? 4u : 2u); i++) operand(g, I64, depth);
    op(g, 0xFC0013 + kind);
    op(g, chance(g, 50) ? 0x7Cu : 0x85u);
    return 1;
}

static int suspend_value(gen_t* g, uint32_t t, int depth) {
    uint32_t tag;

    if (!(g->uses & USE_CONT) || !(g->funcs[g->func].is_coroutine || chance(g, 2))) return 0;
    for (tag = 4; tag < SWITCH_TAG; tag++) {
        if (g->tag_results[tag].n != 1u || g->tag_results[tag].t[0] != t) continue;
        operands(g, &g->tag_params[tag], depth);
        op_u(g, 0xE2, tag);
        return 1;
    }
    return 0;
}

/* Pushes the two shifts of a local that together rotate it, or nearly do, and what combines them. */
static int rotated_value(gen_t* g, uint32_t t, int depth) {
    uint32_t width = t == I64 ? 64u : 32u;
    uint32_t by = 1u + pick(g, width - 1u);
    uint32_t other = chance(g, 80) ? width - by : pick(g, width + 2u);
    uint32_t is_right_first = pick(g, 2);
    int is_mixed = chance(g, 50);
    uint32_t local;

    if (t > I64) return 0;
    local = find_local(g, t, 0);
    if (local == MAX_LOCALS) return 0;
    if (is_mixed) operand(g, t, depth);
    local_op(g, 0x20, local);
    int_const(g, t, by);
    if (chance(g, 25)) {
        int_op(g, t, 0x77 + pick(g, 2));
    } else {
        int_op(g, t, is_right_first ? 0x76 : 0x74);
        interrupt(g, depth);
        local_op(g, 0x20, chance(g, 90) ? local : find_local(g, t, 0));
        if (is_right_first && other < 31u && chance(g, 30)) {
            int_const(g, t, (int64_t)(UINT64_C(1) << other));
            int_op(g, t, 0x6C);
        } else {
            int_const(g, t, other);
            int_op(g, t, chance(g, 5) ? 0x75 : is_right_first ? 0x74 : 0x76);
        }
        int_op(g, t, chance(g, 90) ? 0x72 : 0x73);
    }
    if (is_mixed) int_op(g, t, chance(g, 80) ? 0x73 : 0x6A);
    return 1;
}

/* Ways to compute a value of a type; each returns 0, having done nothing, if it has none for it. */
static const struct {
    uint32_t weight;
    int (*make)(gen_t* g, uint32_t t, int depth);
} values[] = {
    { 20, number },      { 3, fold },          { 14, sum_value },
    { 8, masked_value }, { 8, resized_value }, { 8, condition_value },
    { 12, reference },   { 12, field_get },    { 4, reference_number },
    { 5, rotated_value },
    { 12, memory_load }, { 6, tee },           { 4, select_value },
    { 4, if_value },     { 4, block_value },   { 6, call_value },
    { 4, table_get },    { 1, size_value },    { 2, wide_arithmetic },
    { 5, atomic_read },  { 4, suspend_value },
};

static void value(gen_t* g, uint32_t t, int depth) {
    uint32_t total = 0;
    uint32_t tries;
    uint32_t i;

    g->budget--;
    if (depth <= 0 || g->budget <= 0 || g->num_labels > MAX_LABELS / 2u || !chance(g, 75)) {
        leaf(g, t);
        return;
    }
    for (i = 0; i < COUNT(values); i++) total += values[i].weight;
    for (tries = 0; tries < 6u; tries++) {
        uint32_t at = pick(g, total);

        for (i = 0; at >= values[i].weight; i++) at -= values[i].weight;
        if (values[i].make(g, t, depth - 1)) return;
    }
    leaf(g, t);
}

static void operand(gen_t* g, uint32_t t, int depth) {
    uint32_t site = g->num_sites++;
    size_t start = g->code.len;

    value(g, t, depth);
    if (is_dropped(g, site)) {
        g->code.len = start;
        zero(g, t);
    }
}

/* ── Statements ───────────────────────────────────────────────────── */

static void set_local(gen_t* g, int depth) {
    uint32_t t = any_type(g);
    uint32_t local = MAX_LOCALS;

    if (g->locals[g->last_source].role == ROLE_VALUE && chance(g, 40)) {
        local = g->last_source;
        t = g->locals[local].type;
    } else {
        local = find_local(g, t, 1);
    }
    operand(g, t, depth);
    if (local != MAX_LOCALS)
        local_op(g, 0x21, local);
    else
        sink(g, t);
}

static void set_global(gen_t* g, int depth) {
    uint32_t global = 2u + pick(g, g->num_globals - 2u);

    if (!g->globals[global].is_mutable) return;
    operand(g, g->globals[global].type, depth);
    op_u(g, 0x24, global);
}

/* Sets a global of integers to a local, or that plus a constant, as functions do with a stack pointer before they return. */
static void leave_frame(gen_t* g) {
    uint32_t t = pick(g, 2) ? I32 : I64;
    uint32_t global = find_global(g, t, 1);
    uint32_t local = find_local(g, t, 0);

    if (global == g->num_globals || local == MAX_LOCALS) return;
    local_op(g, 0x20, local);
    if (chance(g, 60)) {
        constant(g, t);
        int_op(g, t, 0x6A + pick(g, 2));
    }
    op_u(g, 0x24, global);
}

/* Lowers a global of integers, and traps, though seldom, if it is too low. */
static void enter_frame(gen_t* g) {
    uint32_t t = pick(g, 2) ? I32 : I64;
    uint32_t global = find_global(g, t, 1);
    int has_limit = chance(g, 70);
    uint32_t local;

    if (global == g->num_globals) return;
    op_u(g, 0x23, global);
    if (has_limit) local_op(g, 0x22, add_local(g, t, ROLE_NAMED));
    int_const(g, t, chance(g, 90) ? 16 * (int64_t)pick(g, 20) : numbers[pick(g, COUNT(numbers))]);
    int_op(g, t, 0x6B);
    local = add_local(g, t, ROLE_NAMED);
    local_op(g, 0x22, local);
    if (has_limit) {
        int_const(g, t, chance(g, 90) ? (int64_t)pick(g, 2) : numbers[pick(g, COUNT(numbers))]);
        op(g, t == I64 ? 0x54 : 0x49);
        op(g, 0x04);
        put(&g->code, 0x40);
        op(g, 0x00);
        put(&g->code, 0x0B);
        local_op(g, 0x20, local);
    }
    op_u(g, 0x24, global);
}

static void set_pointer(gen_t* g, int depth) {
    uint32_t t = pick(g, 2) ? I32 : I64;

    operand(g, t, depth);
    mask(g, t, POINTER_MASK);
    local_op(g, 0x21, g->pointers[t]);
}

/* Names a value: sets a local that nothing else sets. */
static void name_value(gen_t* g, int depth) {
    uint32_t t = chance(g, 80) ? pick(g, 2) ? (uint32_t)I32 : (uint32_t)I64 : any_type(g);
    uint32_t kind = pick(g, t <= I64 ? 10u : 4u);
    int is_pointer = 0;
    uint32_t from;
    uint32_t local;

    if (g->num_locals > MAX_LOCALS - 24u) return;
    from = kind < 6u ? find_local(g, t, 0) : MAX_LOCALS;
    if (kind >= 6u && kind < 9u) {
        local_op(g, 0x20, g->pointers[t]);
        int_const(g, t, (int64_t)pick(g, 64) + (chance(g, 4) ? (int64_t)g->memories[0].size - 150 : 0));
        int_op(g, t, 0x6A);
        is_pointer = 1;
    } else if (from == MAX_LOCALS || (kind == 3u && !is_reference(t))) {
        if (kind & 1u)
            constant(g, t);
        else
            operand(g, t, depth);
    } else {
        local_op(g, 0x20, from);
        g->last_source = from;
        if (kind == 4u) {
            constant(g, t);
            int_op(g, t, chance(g, 50) ? 0x6A : 0x6C);
        } else if (kind == 5u) {
            operand(g, t, 0);
            int_const(g, t, (int64_t)pick(g, 10));
            int_op(g, t, 0x6C);
            int_op(g, t, 0x6A);
        }
    }
    local = add_local(g, t, ROLE_NAMED);
    g->locals[local].is_pointer = (uint8_t)is_pointer;
    g->locals[local].source = is_pointer ? g->pointers[t] : from;
    if (chance(g, 30)) {
        local_op(g, 0x22, local);
        sink(g, t);
    } else {
        local_op(g, 0x21, local);
    }
    if (chance(g, 60)) g->last_local = local;
}

/* Mixes a local into GLOBAL_HASH. */
static void mix_local(gen_t* g, uint32_t local);

/* Sets the local a named one was made from to a value near it, and reads the named one. */
static void step(gen_t* g, int depth) {
    uint32_t found[MAX_LOCALS];
    uint32_t count = 0;
    uint32_t local;
    uint32_t i;

    for (i = 0; i < g->num_locals; i++) {
        uint32_t source = g->locals[i].source;

        if (g->locals[i].role == ROLE_NAMED && g->locals[i].type <= I64 && source < MAX_LOCALS &&
            (g->locals[source].role == ROLE_VALUE || g->locals[source].role == ROLE_POINTER))
            found[count++] = i;
    }
    if (count == 0) return;
    local = found[pick(g, count)];
    if (g->locals[local].is_pointer) {
        if (chance(g, 60)) return;
        local_op(g, 0x20, local);
        int_const(g, g->locals[local].type, (int64_t)pick(g, 3));
        int_op(g, g->locals[local].type, 0x6A);
        local_op(g, 0x21, g->locals[local].source);
        if (g->memories[0].is_64 != (g->locals[local].type == I64)) return;
        local_op(g, 0x20, local);
        op(g, 0x2D);
        put_memarg(g, 0, 0, pick(g, 20));
        sink(g, I32);
        return;
    }
    if (chance(g, 30)) mix_local(g, local);
    local_op(g, 0x20, local);
    int_const(g, g->locals[local].type, (int64_t)pick(g, 10) - 4);
    int_op(g, g->locals[local].type, 0x6A + pick(g, 2));
    local_op(g, 0x21, g->locals[local].source);
    interrupt(g, depth);
    if (chance(g, 80)) mix_local(g, local);
}

static void observe(gen_t* g, int depth) {
    uint32_t local = pick(g, g->num_locals);

    (void)depth;
    if (g->locals[local].role == ROLE_HIDDEN || (g->locals[local].role == ROLE_CLOSED && !chance(g, 15))) return;
    mix_local(g, local);
}

static void mix_local(gen_t* g, uint32_t local) {
    op_u(g, 0x23, GLOBAL_HASH);
    int_const(g, I64, 5);
    op(g, 0x89);
    local_op(g, 0x20, local);
    switch (g->locals[local].type) {
        case I32:
            op(g, 0xAD);
            break;
        case I64:
            break;
        case F32:
            op(g, 0xBC);
            op(g, 0xAD);
            break;
        case F64:
            op(g, 0xBD);
            break;
        case V128:
            op_u(g, 0xFD001D, 0);
            local_op(g, 0x20, local);
            op_u(g, 0xFD001D, 1);
            op(g, 0x7D);
            break;
        default:
            op(g, 0xD1);
            op(g, 0xAD);
            break;
    }
    op(g, 0x85);
    op_u(g, 0x24, GLOBAL_HASH);
}

static void observe_locals(gen_t* g) {
    uint32_t count;

    for (count = g->num_locals; count > 0; count--) {
        uint32_t site = g->num_sites++;
        size_t start = g->code.len;

        observe(g, 0);
        if (is_dropped(g, site)) g->code.len = start;
    }
}

/* Leaves values pending while statements run, some of which set the locals they come from. */
static void statements_between(gen_t* g, int depth) {
    seq_t types = any_types(g, 6);

    operands(g, &types, depth);
    statements(g, 3, depth);
    sink_all(g, &types);
}

static void drop_value(gen_t* g, int depth) {
    operand(g, any_type(g), depth);
    op(g, 0x1A);
}

static void if_statement(gen_t* g, int depth) {
    open_if(g, depth);
    statements(g, 3, depth);
    if (chance(g, 50)) {
        op(g, 0x05);
        statements(g, 3, depth);
    }
    close_block(g);
}

/* Counts local counter down, and pushes whether it is above zero if is_test. */
static void count_down(gen_t* g, uint32_t counter, int is_test) {
    uint32_t t = g->locals[counter].type;
    uint32_t compare = t == I64 ? 0x51u : 0x46u;
    uint32_t kind = pick(g, 5);
    int is_sub = chance(g, 50);

    local_op(g, 0x20, counter);
    int_const(g, t, is_sub ? 1 : -1);
    int_op(g, t, is_sub ? 0x6B : 0x6A);
    if (!is_test) {
        local_op(g, 0x21, counter);
        return;
    }
    if (chance(g, 50)) {
        local_op(g, 0x22, counter);
    } else {
        local_op(g, 0x21, counter);
        if (kind == 0) int_const(g, t, 0);
        local_op(g, 0x20, counter);
        if (kind == 0) {
            op(g, compare + 2u);
            return;
        }
    }
    int_const(g, t, kind & 1u);
    op(g, compare + (kind == 4u ? 6u : kind & 1u ? 8u : 4u));
    if (kind == 4u) op(g, 0x45);
}

static void loop_statement(gen_t* g, int depth) {
    seq_t none = no_types();
    seq_t params = chance(g, 40) ? any_types(g, 2) : none;
    seq_t results = chance(g, 20) ? any_types(g, 2) : none;
    uint32_t counter;
    uint32_t t;

    if (g->num_loops == NUM_LOOPS) return;
    counter = g->counters[g->num_loops];
    t = g->locals[counter].type;
    int_const(g, t, 1 + (int64_t)pick(g, chance(g, 10) ? 20u : 4u));
    local_op(g, 0x21, counter);
    g->num_loops++;
    if (chance(g, 50)) {
        operands(g, &params, depth);
        open_block(g, 0x03, LABEL_COUNTED, &params, &results);
        g->labels[g->num_labels - 1u].counter = counter;
        interrupt(g, depth);
        sink_all(g, &params);
        statements(g, 4, depth);
        operands(g, &params, depth);
        if (chance(g, 20)) {
            count_down(g, counter, 0);
            open_block(g, 0x02, LABEL_CLOSED, &none, &none);
            condition(g, depth);
            op_u(g, 0x0D, 0);
            count_down(g, counter, 0);
            close_block(g);
            local_op(g, 0x20, counter);
            int_const(g, t, 0);
            op(g, t == I64 ? 0x55u : 0x4Au);
        } else {
            count_down(g, counter, 1);
        }
        op_u(g, 0x0D, 0);
        sink_all(g, &params);
        operands(g, &results, depth);
        close_block(g);
        sink_all(g, &results);
    } else {
        open_block(g, 0x02, LABEL_OPEN, &none, &none);
        operands(g, &params, depth);
        open_block(g, 0x03, LABEL_OPEN, &params, &none);
        local_op(g, 0x20, counter);
        int_const(g, t, 0);
        op(g, t == I64 ? 0x57u : 0x4Cu);
        op_u(g, 0x0D, 1);
        if (chance(g, 50)) {
            count_down(g, counter, 0);
            sink_all(g, &params);
            statements(g, 4, depth);
        } else {
            sink_all(g, &params);
            count_down(g, counter, 0);
            statements(g, 4, depth);
        }
        operands(g, &params, depth);
        if (chance(g, 60)) {
            condition(g, depth);
            op_u(g, 0x0D, 0);
            sink_all(g, &params);
        } else {
            op_u(g, 0x0C, 0);
        }
        close_block(g);
        close_block(g);
    }
    g->num_loops--;
}

/* Emits a loop that counts up, reading what it had counted to at its start from a named local. */
static void counting_loop(gen_t* g, int depth) {
    seq_t none = no_types();
    uint32_t counter;
    uint32_t local;
    uint32_t next;
    uint32_t t;
    int is_early = chance(g, 30);

    if (g->num_loops == NUM_LOOPS || g->num_locals > MAX_LOCALS - 24u) return;
    counter = g->counters[g->num_loops];
    t = g->locals[counter].type;
    zero(g, t);
    local_op(g, 0x21, counter);
    g->num_loops++;
    open_block(g, 0x02, LABEL_OPEN, &none, &none);
    open_block(g, 0x03, LABEL_CLOSED, &none, &none);
    local_op(g, 0x20, counter);
    local = add_local(g, t, ROLE_NAMED);
    local_op(g, 0x21, local);
    local_op(g, 0x20, local);
    int_const(g, t, 1 + (int64_t)pick(g, 5));
    op(g, t == I64 ? 0x59 : 0x4E);
    if (chance(g, 30)) {
        next = add_local(g, I32, ROLE_NAMED);
        local_op(g, 0x22, next);
    }
    op_u(g, 0x0D, 1);
    if (is_early) {
        local_op(g, 0x20, local);
        int_const(g, t, 1);
        int_op(g, t, 0x6A);
        local_op(g, 0x21, counter);
    }
    g->last_local = local;
    statements(g, 4, depth);
    if (!is_early) {
        local_op(g, 0x20, local);
        int_const(g, t, 1);
        int_op(g, t, 0x6A);
        if (chance(g, 30)) {
            next = add_local(g, t, ROLE_NAMED);
            local_op(g, 0x21, next);
            local_op(g, 0x20, next);
        }
        local_op(g, 0x21, counter);
    }
    op_u(g, 0x0C, 0);
    close_block(g);
    close_block(g);
    g->num_loops--;
}

static void block_statement(gen_t* g, int depth) {
    seq_t params = any_types(g, 3);
    seq_t results = any_types(g, 3);

    operands(g, &params, depth);
    open_block(g, 0x02, LABEL_OPEN, &params, &results);
    interrupt(g, depth);
    sink_all(g, &params);
    statements(g, 2, depth);
    operands(g, &results, depth);
    if (chance(g, 70)) {
        condition(g, depth);
        op_u(g, 0x0D, 0);
        if (chance(g, 30)) {
            sink_all(g, &results);
            operands(g, &results, depth);
        }
    }
    close_block(g);
    interrupt(g, depth);
    sink_all(g, &results);
}

/* Returns a label branches may go to that takes types, or any if types is NULL; num_labels if there is none. */
static uint32_t find_label(gen_t* g, const seq_t* types) {
    uint32_t start = pick(g, g->num_labels);
    uint32_t i;

    for (i = 0; i < g->num_labels; i++) {
        uint32_t k = (start + i) % g->num_labels;
        const label_t* label = &g->labels[k];

        if (label->kind == LABEL_CLOSED || (types && label->kind == LABEL_COUNTED)) continue;
        if (!types || same_seq(&label->types, types)) return k;
    }
    return g->num_labels;
}

static void branch_if(gen_t* g, int depth) {
    uint32_t label = find_label(g, NULL);
    seq_t types = g->labels[label].types;

    operands(g, &types, depth);
    if (g->labels[label].kind == LABEL_COUNTED)
        count_down(g, g->labels[label].counter, 1);
    else
        condition(g, depth);
    op_u(g, 0x0D, depth_of(g, label));
    sink_all(g, &types);
}

/* Leaves the current block, always or, mostly, under a condition. */
static void jump(gen_t* g, int depth) {
    int is_conditional = chance(g, 85);
    uint32_t kind = pick(g, 20);
    uint32_t label = find_label(g, NULL);
    seq_t types;

    if (is_conditional) open_if(g, depth);
    if (kind == 19u) {
        op(g, 0x00);
    } else if (kind < 8u || g->labels[label].kind == LABEL_COUNTED) {
        if (chance(g, 25)) leave_frame(g);
        operands(g, &g->labels[0].types, depth);
        op(g, 0x0F);
    } else {
        types = g->labels[label].types;
        operands(g, &types, depth);
        op_u(g, 0x0C, depth_of(g, label));
    }
    if (is_conditional) close_block(g);
}

static void branch_table(gen_t* g, int depth) {
    seq_t none = no_types();
    seq_t types = any_types(g, chance(g, 40) ? 2u : 0u);
    uint32_t base = g->num_labels;
    uint32_t count = 1u + pick(g, 4);
    uint32_t cases = pick(g, 7);
    uint32_t i;

    for (i = 0; i < count; i++) open_block(g, 0x02, LABEL_OPEN, &none, &types);
    operands(g, &types, depth);
    operand(g, I32, depth);
    if (chance(g, 80)) {
        mask(g, I32, 7);
    }
    op_u(g, 0x0E, cases);
    for (i = 0; i <= cases; i++) {
        uint32_t label = chance(g, 30) ? find_label(g, &types) : g->num_labels;

        put_u(&g->code, depth_of(g, label == g->num_labels ? base + pick(g, count) : label));
    }
    for (i = 0; i < count; i++) {
        close_block(g);
        if (chance(g, 60)) {
            sink_all(g, &types);
            statement(g, depth);
            operands(g, &types, depth);
        }
    }
    sink_all(g, &types);
}

/* Returns a function the current one may tail call, mostly an import if its frame is wide; num_funcs if there is none. */
static uint32_t find_tail_callee(gen_t* g) {
    uint32_t callee = find_callee(g, &g->labels[0].types);
    uint32_t tries;

    for (tries = 0; g->num_filler > 0 && callee != g->num_funcs && callee >= g->num_imports && tries < 4u; tries++)
        callee = find_callee(g, &g->labels[0].types);
    return callee;
}

static void tail_call(gen_t* g, int depth) {
    uint32_t callee = find_tail_callee(g);

    if (callee == g->num_funcs) return;
    open_if(g, depth);
    call(g, callee, 1, depth);
    close_block(g);
}

/* Emits code that cannot run and takes operands from nowhere. */
static void dead_code(gen_t* g, int depth) {
    static const uint32_t codes[] = {
        0x6A, 0x7C, 0x92, 0xA0, 0x36, 0x29, 0x1A, 0x45, 0xA7, 0xFC0002, 0xFD00AE, 0xFD000B, 0xD1, 0xD4
    };
    seq_t none = no_types();
    uint32_t count = pick(g, 6);

    open_block(g, 0x02, LABEL_OPEN, &none, &none);
    jump(g, depth);
    op_u(g, 0x0C, 0);
    for (; count > 0; count--) {
        uint32_t code = codes[pick(g, COUNT(codes) - ((g->uses & USE_REFS) ? 0u : 2u))];

        op(g, code);
        if (code == 0x36 || code == 0x29 || code == 0xFD000B) put_memarg(g, 0, 0, pick(g, 300));
        if (code != 0x1A && code != 0x36 && code != 0xFD000B) op(g, 0x1A);
    }
    if (chance(g, 50)) statements(g, 2, depth);
    close_block(g);
}

/* Pushes an index of type t, below limit unless it traps, and a length that rarely passes it. */
static void range(gen_t* g, uint32_t t, uint32_t length_type, uint32_t limit) {
    uint32_t at = pick(g, limit + 1u);

    int_const(g, t, at);
    int_const(g, length_type, (int64_t)pick(g, chance(g, 3) ? limit + 2u : limit - at + 1u));
}

static void bulk_memory_of(gen_t* g, int depth) {
    static const uint32_t sizes[] = { 0, 1, 2, 4, 7, 8, 12, 16, 20, 24, 32, 40, 48, 64, 100, 128 };
    uint32_t to = any_memory(g);
    uint32_t from = any_memory(g);
    uint32_t kind = pick(g, 10);
    uint32_t t = g->memories[to].is_64 ? I64 : I32;
    uint32_t size = sizes[pick(g, COUNT(sizes))];
    uint32_t segment;

    address(g, to, 128, 0, depth);
    interrupt(g, depth);
    if (kind < 4u) {
        address(g, from, 128, 0, depth);
        if (!g->memories[from].is_64) t = I32;
    } else if (kind < 8u) {
        if (chance(g, 50))
            int_const(g, I32, chance(g, 50) ? 0 : 0x100);
        else
            operand(g, I32, depth);
    } else {
        segment = 1u + pick(g, 2);
        range(g, I32, I32, g->segment_sizes[segment]);
        op_uu(g, 0xFC0008, segment, to);
        if (chance(g, 5)) op_u(g, 0xFC0009, segment);
        return;
    }
    if (chance(g, 80)) {
        int_const(g, t, size);
    } else if (chance(g, 3)) {
        constant(g, t);
    } else {
        operand(g, t, depth);
        mask(g, t, 63);
    }
    if (kind < 4u)
        op_uu(g, 0xFC000A, to, from);
    else
        op_u(g, 0xFC000B, to);
}

/* Copies or fills, at times between a computation of a float and its use. */
static void bulk_memory(gen_t* g, int depth) {
    uint32_t t = chance(g, 50) ? F32 : F64;
    int has_float = chance(g, 40);

    if (has_float) {
        operand(g, t, depth);
        op(g, t == F32 ? 0x8Cu : 0x9Au);
    }
    bulk_memory_of(g, depth);
    if (has_float) {
        op(g, t == F32 ? 0x8Cu : 0x9Au);
        sink(g, t);
    }
}

static void grow(gen_t* g, int depth) {
    uint32_t memory = any_memory(g);

    (void)depth;
    int_const(g, g->memories[memory].is_64 ? I64 : I32,
              (int64_t)pick(g, g->memories[memory].has_byte_pages ? 300u : 3u));
    op_u(g, 0x40, memory);
    sink(g, g->memories[memory].is_64 ? I64 : I32);
}

static void table_statement(gen_t* g, int depth) {
    uint32_t to = pick(g, g->num_tables);
    uint32_t type = g->tables[to].type;
    uint32_t t = table_type(g, to);
    uint32_t start = to == 0 ? g->num_funcs : 0u; /* the first table keeps the functions indirect calls look for */
    uint32_t room = g->tables[to].min - start;
    uint32_t from;
    uint32_t i;

    switch (pick(g, 6)) {
        case 0:
        case 1:
            if (chance(g, 20)) {
                int_const(g, t, (int64_t)start + 1);
            } else {
                index_below(g, t, room > 4u ? 4u : room, depth);
                int_const(g, t, start);
                int_op(g, t, 0x6A);
            }
            interrupt(g, depth);
            operand(g, type, depth);
            op_u(g, 0x26, to);
            break;
        case 2:
            operand(g, type, depth);
            int_const(g, t, (int64_t)pick(g, 4));
            op_u(g, 0xFC000F, to);
            sink(g, t);
            break;
        case 3:
            int_const(g, t, start);
            operand(g, type, depth);
            int_const(g, t, (int64_t)pick(g, chance(g, 5) ? 40u : room + 1u));
            op_u(g, 0xFC0011, to);
            break;
        case 4:
            from = find_table(g, type, 0);
            int_const(g, t, start);
            range(g, table_type(g, from), t == I64 ? table_type(g, from) : (uint32_t)I32, room < 4u ? room : 4u);
            op_uu(g, 0xFC000E, to, from);
            break;
        default:
            for (i = 0; i < g->num_segments && !is_subtype(g, g->segment_types[i], type); i++) {
            }
            if (i == g->num_segments) return;
            int_const(g, t, start);
            range(g, I32, I32, room < 4u ? room : 4u);
            op_uu(g, 0xFC000C, i + 1u, to);
            if (chance(g, 5)) op_u(g, 0xFC000D, i + 1u);
            break;
    }
}

static void field_set(gen_t* g, int depth) {
    uint32_t index = object_type(g, ANY);
    const deftype_t* type = &g->types[index];
    uint32_t field;

    if (type->n == 0) return;
    field = pick(g, type->n);
    if (type->fixed[field]) return;
    if (type->kind == KIND_ARRAY)
        element_operands(g, index, depth);
    else
        object(g, DEFINED + index, depth);
    interrupt(g, depth);
    if (chance(g, 25))
        constant(g, value_type(type->items[field]));
    else
        operand(g, value_type(type->items[field]), depth);
    if (type->kind == KIND_STRUCT)
        op_uu(g, 0xFB0005, index, field);
    else
        op_u(g, 0xFB000E, index);
}

static void bulk_array(gen_t* g, int depth) {
    uint32_t to = object_type(g, ARRAY);
    uint32_t from = object_type(g, ARRAY);
    uint32_t element = value_type(g->types[to].items[0]);
    uint32_t i;

    if (g->types[to].kind != KIND_ARRAY) return;
    object(g, DEFINED + to, depth);
    if (chance(g, 40)) {
        op(g, 0xFB000F);
        sink(g, I32);
        return;
    }
    index_below(g, I32, 3, depth);
    if (chance(g, 40)) {
        operand(g, element, depth);
        int_const(g, I32, (int64_t)pick(g, 3));
        op_u(g, 0xFB0010, to);
    } else if (g->types[to].items[0] == g->types[from].items[0]) {
        object(g, DEFINED + from, depth);
        range(g, I32, I32, 2);
        op_uu(g, 0xFB0011, to, from);
    } else if (element <= V128) {
        range(g, I32, I32, 2);
        op_uu(g, 0xFB0012, to, 1u + pick(g, 2));
    } else {
        for (i = 0; i < g->num_segments && !is_subtype(g, g->segment_types[i], element); i++) {
        }
        if (i == g->num_segments) {
            op(g, 0x1A);
            op(g, 0x1A);
            return;
        }
        range(g, I32, I32, 2);
        op_uu(g, 0xFB0013, to, i + 1u);
    }
}

/* Branches on a reference, with values below it. */
static void reference_branch(gen_t* g, int depth) {
    seq_t below = any_types(g, chance(g, 50) ? 2u : 0u);
    seq_t types = below;
    seq_t none = no_types();
    uint32_t to = (g->uses & USE_GC) && chance(g, 75) ? DEFINED + object_type(g, ANY)
                                                      : ANY + pick(g, (g->uses & USE_GC) ? 5u : 4u);
    uint32_t from = wider_type(g, to);
    uint32_t kind = pick(g, 6);
    uint32_t left = from;
    uint32_t label;

    if (kind < 2u && !chance(g, 60)) from = left = chance(g, 50) ? (uint32_t)EXTERN : (uint32_t)FUNC;
    if (kind == 1u || kind == 2u) add_to_seq(&types, kind == 1u ? from : to);
    if (kind == 3u) {
        add_to_seq(&types, from);
        left = to;
    }
    if (kind >= 4u && (to < DEFINED || !g->types[to - DEFINED].descriptor)) return;
    if (kind >= 4u) add_to_seq(&types, kind == 4u ? to : from);
    label = chance(g, 30) ? find_label(g, &types) : g->num_labels;
    open_block(g, 0x02, LABEL_OPEN, &none, &types);
    label = depth_of(g, label);
    operands(g, &below, depth);
    interrupt(g, depth);
    operand(g, from, depth);
    if (kind == 0) {
        op_u(g, 0xD5, label);
        sink(g, from);
    } else if (kind == 1u) {
        op_u(g, 0xD6, label);
    } else {
        if (kind >= 4u) object(g, DEFINED + g->types[to - DEFINED].descriptor, depth);
        op(g, (kind >= 4u ? 0xFB0025u - 4u : 0xFB0018u - 2u) + kind);
        put(&g->code, 1u | (pick(g, 2) << 1));
        put_u(&g->code, label);
        put_heap_type(&g->code, from);
        put_heap_type(&g->code, to);
        sink(g, kind == 5u ? to : left);
    }
    sink_all(g, &below);
    operands(g, &types, depth);
    close_block(g);
    sink_all(g, &types);
}

/* Throws, always or, mostly, under a condition. */
static void throw_statement(gen_t* g, int depth) {
    uint32_t tag = pick(g, 4);
    uint32_t i;
    int is_in_catch;

    for (i = 0; i < g->num_labels && g->labels[i].kind != LABEL_CATCH; i++) {
    }
    is_in_catch = i < g->num_labels;
    if (g->num_tries == 0 && !chance(g, is_in_catch ? 50 : 15)) return;
    open_if(g, depth);
    if (is_in_catch && chance(g, 60)) {
        op_u(g, 0x09, depth_of(g, i));
    } else if (chance(g, 15)) {
        operand(g, EXN, depth);
        op(g, 0x0A);
    } else {
        operands(g, &g->tag_params[tag], depth);
        op_u(g, 0x08, tag);
    }
    close_block(g);
}

/* Emits a try_table whose clauses go to blocks around it or to labels further out. */
static void try_table_statement(gen_t* g, int depth) {
    seq_t none = no_types();
    seq_t results = chance(g, 40) ? any_types(g, 2) : none;
    seq_t below = any_types(g, chance(g, 50) ? 1u : 0u);
    seq_t types[3];
    uint32_t kinds[3];
    uint32_t tags[3];
    uint32_t labels[3];
    uint32_t count = 1u + pick(g, 3);
    uint32_t done;
    uint32_t i;

    operands(g, &below, depth);
    open_block(g, 0x02, LABEL_OPEN, &none, &none);
    done = g->num_labels - 1u;
    for (i = 0; i < count; i++) {
        kinds[i] = pick(g, 4);
        tags[i] = pick(g, 4);
        types[i] = kinds[i] < 2u ? g->tag_params[tags[i]] : none;
        if (kinds[i] & 1u) add_to_seq(&types[i], EXN);
        labels[i] = chance(g, 45) ? find_label(g, &types[i]) : g->num_labels;
        if (labels[i] == g->num_labels) open_block(g, 0x02, LABEL_OPEN, &none, &types[i]);
    }
    op(g, 0x1F);
    put_block_type(g, &none, &results);
    put_u(&g->code, count);
    for (i = 0; i < count; i++) {
        put(&g->code, kinds[i]);
        if (kinds[i] < 2u) put_u(&g->code, tags[i]);
        put_u(&g->code, depth_of(g, labels[i]));
    }
    push_label(g, LABEL_OPEN, &results);
    g->num_tries++;
    statements(g, 3, depth);
    operands(g, &results, depth);
    g->num_tries--;
    close_block(g);
    sink_all(g, &results);
    op_u(g, 0x0C, depth_of(g, done));
    for (i = count; i-- > 0;) {
        if (labels[i] != g->num_labels - 1u || labels[i] <= done) continue;
        close_block(g);
        interrupt(g, depth);
        sink_all(g, &types[i]);
        if (chance(g, 60))
            op_u(g, 0x0C, depth_of(g, done));
        else
            operands(g, &g->labels[g->num_labels - 1u].types, depth);
    }
    close_block(g);
    sink_all(g, &below);
}

/* Emits a try with its legacy clauses. */
static void try_statement(gen_t* g, int depth) {
    seq_t none = no_types();
    seq_t results = chance(g, 40) ? any_types(g, 2) : none;
    uint32_t clauses = pick(g, 3);
    int has_catch_all = chance(g, 50);

    open_block(g, 0x06, LABEL_OPEN, &none, &results);
    g->num_tries++;
    statements(g, 3, depth);
    operands(g, &results, depth);
    g->num_tries--;
    if (chance(g, 20)) {
        g->num_labels--;
        op_u(g, 0x18, pick(g, g->num_labels));
    } else {
        g->labels[g->num_labels - 1u].kind = LABEL_CATCH;
        for (; clauses > 0 || has_catch_all; clauses--) {
            uint32_t tag = pick(g, 4);

            if (clauses == 0) {
                op(g, 0x19);
                has_catch_all = 0;
                clauses = 1;
            } else {
                op_u(g, 0x07, tag);
                interrupt(g, depth);
                sink_all(g, &g->tag_params[tag]);
            }
            if (chance(g, 30)) throw_statement(g, depth);
            if (chance(g, 30)) jump(g, depth);
            statements(g, 2, depth);
            operands(g, &results, depth);
        }
        close_block(g);
    }
    sink_all(g, &results);
}

/* The handlers of a resume: suspensions with tags leave their continuation in locals. */
typedef struct handlers_t {
    uint32_t count;
    uint32_t tags[SWITCH_TAG];
    uint32_t conts[SWITCH_TAG]; /* type of the continuation each tag passes */
    uint32_t locals[SWITCH_TAG];
    uint32_t base; /* label of the block around them */
} handlers_t;

/* Opens the blocks that handle suspensions of continuations that leave results. */
static void open_handlers(gen_t* g, const seq_t* results, handlers_t* h) {
    seq_t none = no_types();
    uint32_t tag;

    open_block(g, 0x02, LABEL_CLOSED, &none, &none);
    h->base = g->num_labels - 1u;
    h->count = 0;
    for (tag = 4; tag < SWITCH_TAG; tag++) {
        seq_t types = g->tag_params[tag];
        uint32_t cont;

        if (chance(g, 10)) continue;
        cont = cont_type(g, func_type(g, &g->tag_results[tag], results));
        add_to_seq(&types, DEFINED + cont);
        open_block(g, 0x02, LABEL_CLOSED, &none, &types);
        h->tags[h->count] = tag;
        h->conts[h->count] = cont;
        h->locals[h->count++] = hidden_local(g, DEFINED + cont);
    }
}

static void put_handlers(gen_t* g, const handlers_t* h) {
    uint32_t i;

    put_u(&g->code, h->count);
    for (i = 0; i < h->count; i++) {
        put(&g->code, 0);
        put_u(&g->code, h->tags[i]);
        put_u(&g->code, depth_of(g, h->base + 1u + i));
    }
}

static void close_handlers(gen_t* g, const seq_t* results, const handlers_t* h, int depth) {
    uint32_t i;

    sink_all(g, results);
    op_u(g, 0x0C, depth_of(g, h->base));
    for (i = h->count; i-- > 0;) {
        close_block(g);
        local_op(g, 0x21, h->locals[i]);
        sink_all(g, &g->tag_params[h->tags[i]]);
        if (chance(g, 30)) statement(g, depth);
        op_u(g, 0x0C, depth_of(g, h->base));
    }
    close_block(g);
}

/* Goes on with the continuation in local, whose tag has index tag, if there is one. */
static void continue_coroutine(gen_t* g, const seq_t* results, uint32_t tag, uint32_t cont, uint32_t local, int depth) {
    seq_t none = no_types();
    seq_t passed = g->tag_results[tag];
    uint32_t kind = pick(g, 10);
    uint32_t thrown = pick(g, 4);
    handlers_t h;

    local_op(g, 0x20, local);
    op(g, 0xD1);
    op(g, 0x45);
    open_block(g, 0x04, LABEL_CLOSED, &none, &none);
    open_handlers(g, results, &h);
    if (kind == 0) operand(g, EXN, depth);
    if (kind == 1u) operands(g, &g->tag_params[thrown], depth);
    if (kind == 2u && passed.n > 0) {
        seq_t rest = no_types();
        uint32_t i;

        for (i = 1; i < passed.n; i++) add_to_seq(&rest, passed.t[i]);
        operands(g, &rest, depth);
        operand(g, passed.t[0], depth);
        thrown = cont_type(g, func_type(g, &rest, results));
    } else if (kind > 1u) {
        operands(g, &passed, depth);
    }
    local_op(g, 0x20, local);
    if (chance(g, 95)) {
        zero(g, DEFINED + cont);
        local_op(g, 0x21, local);
    }
    if (kind == 0) {
        op_u(g, 0xE5, cont);
    } else if (kind == 1u) {
        op_uu(g, 0xE4, cont, thrown);
    } else if (kind == 2u && passed.n > 0) {
        op_uu(g, 0xE1, cont, thrown);
        op_u(g, 0xE3, thrown);
    } else {
        op_u(g, 0xE3, cont);
    }
    put_handlers(g, &h);
    close_handlers(g, results, &h, depth);
    close_block(g);
}

/* Runs a function as a coroutine for a few steps. */
static void coroutine(gen_t* g, int depth) {
    uint32_t callee = chance(g, 20) ? find_callee(g, NULL) : g->num_funcs;
    uint32_t steps = pick(g, 4);
    uint32_t bound;
    uint32_t type;
    uint32_t cont;
    uint32_t i;
    seq_t params;
    seq_t results;
    seq_t rest = no_types();
    seq_t first = no_types();
    handlers_t h;

    for (i = g->num_imports; callee == g->num_funcs && i < g->func; i++) {
        if (g->funcs[i].is_coroutine && (chance(g, 50) || i + 1u == g->func)) callee = i;
    }
    if (callee == g->num_funcs) return;
    type = g->funcs[callee].type;
    params = params_of(g, type);
    results = results_of(g, type);
    cont = cont_type(g, type);
    bound = params.n > 0 && chance(g, 30) ? 1u + pick(g, params.n) : 0u;
    for (i = 0; i < params.n; i++) add_to_seq(i < bound ? &first : &rest, params.t[i]);
    open_handlers(g, &results, &h);
    operands(g, &rest, depth);
    operands(g, &first, depth);
    op_u(g, 0xD2, callee);
    op_u(g, 0xE0, cont);
    if (bound > 0) {
        uint32_t left = cont_type(g, func_type(g, &rest, &results));

        op_uu(g, 0xE1, cont, left);
        cont = left;
    }
    op_u(g, 0xE3, cont);
    put_handlers(g, &h);
    close_handlers(g, &results, &h, depth);
    for (; steps > 0 && h.count > 0; steps--) {
        i = pick(g, h.count);
        continue_coroutine(g, &results, h.tags[i], h.conts[i], h.locals[i], depth);
    }
}

static void suspend_statement(gen_t* g, int depth) {
    uint32_t tag = 4u + pick(g, SWITCH_TAG - 4u);

    if (!g->funcs[g->func].is_coroutine && !chance(g, 3)) return;
    operands(g, &g->tag_params[tag], depth);
    op_u(g, 0xE2, tag);
    sink_all(g, &g->tag_results[tag]);
}

/* Switches to a continuation, or starts one that may. */
static void switch_statement(gen_t* g, int depth) {
    seq_t none = no_types();
    seq_t result = one_type(DEFINED + SWITCH_CONT_TYPE);
    int is_switcher = g->func == g->switchers[0] || g->func == g->switchers[1];

    operand(g, I32, depth);
    if (!is_switcher) zero(g, DEFINED + SWITCH_CONT_TYPE);
    if (is_switcher && chance(g, 50)) {
        local_op(g, 0x20, 1);
    } else {
        op_u(g, 0x23, GLOBAL_TICKS);
        int_const(g, I32, 0);
        op(g, 0x4A);
        open_block(g, 0x04, LABEL_CLOSED, &none, &result);
        op_u(g, 0x23, GLOBAL_TICKS);
        int_const(g, I32, 1);
        op(g, 0x6B);
        op_u(g, 0x24, GLOBAL_TICKS);
        op_u(g, 0xD2, g->switchers[pick(g, 2)]);
        op_u(g, 0xE0, SWITCH_CONT_TYPE);
        op(g, 0x05);
        zero(g, DEFINED + SWITCH_CONT_TYPE);
        close_block(g);
    }
    if (is_switcher) {
        op_uu(g, 0xE6, SWITCH_CONT_TYPE, SWITCH_TAG);
        local_op(g, 0x21, 1);
    } else {
        op_uu(g, 0xE3, SWITCH_CONT_TYPE, 1);
        put(&g->code, 1);
        put_u(&g->code, SWITCH_TAG);
    }
    sink(g, I32);
}

static const struct {
    uint32_t weight;
    uint32_t uses;
    void (*make)(gen_t* g, int depth);
} kinds_of_statement[] = {
    { 14, USE_ALL, set_local },
    { 16, USE_ALL, name_value },
    { 10, USE_ALL, step },
    { 6, USE_ALL, observe },
    { 10, USE_ALL, memory_store },
    { 5, USE_ALL, set_global },
    { 5, USE_ALL, set_pointer },
    { 6, USE_ALL, statements_between },
    { 2, USE_ALL, drop_value },
    { 8, USE_ALL, if_statement },
    { 9, USE_ALL, loop_statement },
    { 6, USE_ALL, counting_loop },
    { 6, USE_ALL, block_statement },
    { 8, USE_ALL, branch_if },
    { 4, USE_ALL, jump },
    { 5, USE_ALL, branch_table },
    { 8, USE_ALL, call_statement },
    { 3, USE_ALL, tail_call },
    { 2, USE_ALL, recursive_call },
    { 2, USE_ALL, dead_code },
    { 4, USE_ALL, bulk_memory },
    { 1, USE_ALL, grow },
    { 6, USE_REFS, table_statement },
    { 3, USE_REFS, reference_branch },
    { 12, USE_GC, field_set },
    { 5, USE_GC, bulk_array },
    { 5, USE_GC, reference_branch },
    { 10, USE_EXN, try_table_statement },
    { 10, USE_EXN, try_statement },
    { 8, USE_EXN, throw_statement },
    { 14, USE_CONT, coroutine },
    { 8, USE_CONT, suspend_statement },
    { 5, USE_CONT, switch_statement },
    { 5, USE_ATOMICS, atomic_store },
    { 25, USE_WIDE, tail_call },
};

static void statement(gen_t* g, int depth) {
    uint32_t site = g->num_sites++;
    size_t start = g->code.len;
    uint32_t total = 0;
    uint32_t i;

    g->budget--;
    if (depth <= 0 || g->budget <= 0 || g->num_labels > MAX_LABELS / 2u) return;
    for (i = 0; i < COUNT(kinds_of_statement); i++) {
        if ((kinds_of_statement[i].uses & ~g->uses) == 0) total += kinds_of_statement[i].weight;
    }
    total = pick(g, total);
    for (i = 0;; i++) {
        if ((kinds_of_statement[i].uses & ~g->uses) != 0) continue;
        if (total < kinds_of_statement[i].weight) break;
        total -= kinds_of_statement[i].weight;
    }
    kinds_of_statement[i].make(g, depth - 1);
    if (is_dropped(g, site)) g->code.len = start;
}

/* ── Modules ──────────────────────────────────────────────────────── */

static uint32_t add_func(gen_t* g, uint32_t type, char module, const char* name, uint32_t number) {
    func_t* func = &g->funcs[g->num_funcs];

    if (g->num_funcs == MAX_FUNCS) fail("too many functions");
    func->type = type;
    func->module = module;
    snprintf(func->name, sizeof(func->name), number == NONE ? "%s" : "%s%u", name, (unsigned)number);
    return g->num_funcs++;
}

static uint32_t any_func_type(gen_t* g) {
    seq_t params = any_types(g, chance(g, 20) ? 0u : 4u);
    seq_t results = chance(g, 65) ? one_type(any_type(g)) : any_types(g, 3);

    if (g->num_funcs > 0 && chance(g, (g->uses & USE_WIDE) ? 70u : 40u))
        results = results_of(g, g->funcs[pick(g, g->num_funcs)].type);
    return func_type(g, &params, &results);
}

static void choose_uses(gen_t* g) {
    static const uint8_t uses[] = {
        USE_SIMD, USE_REFS, USE_GC | USE_REFS, USE_EXN | USE_REFS, USE_CONT | USE_EXN | USE_REFS, USE_ATOMICS,
        USE_HOST
    };
    static const uint8_t chances[] = { 40, 25, 30, 30, 20, 20, 60 };
    static const uint8_t common[] = { I32, I32, I32, I32, I64, I64, I64, F32, F64 };
    static const uint8_t references[] = { ANY, FUNC, EXTERN, EQ, I31 };
    uint32_t i;

    for (i = 0; i < COUNT(uses); i++) {
        if (chance(g, chances[i])) g->uses |= uses[i];
    }
    if (chance(g, 5)) g->uses |= USE_WIDE | USE_HOST | (chance(g, 80) ? USE_REFS : 0u);
    for (i = 0; i < COUNT(common); i++) g->pool[g->pool_size++] = common[i];
    for (i = 0; (g->uses & USE_SIMD) && i < 4u; i++) g->pool[g->pool_size++] = V128;
    for (i = 0; (g->uses & USE_REFS) && i < COUNT(references); i++) g->pool[g->pool_size++] = references[i];
    if (g->uses & USE_EXN) g->pool[g->pool_size++] = EXN;
}

static void make_state(gen_t* g) {
    static const uint8_t global_types[] = { I64, I32, I32, I64, F32, F64 };
    uint32_t i;

    make_object_types(g);
    for (i = 0; (g->uses & USE_GC) && i < 6u; i++)
        g->pool[g->pool_size++] = (uint16_t)(DEFINED + object_type(g, i & 1u ? ANY : STRUCT));
    g->num_memories = 1u + (chance(g, 40) ? pick(g, COUNT(g->memories)) : 0u);
    for (i = 0; i < g->num_memories; i++) {
        memory_t* m = &g->memories[i];

        m->is_64 = (uint8_t)pick(g, 2);
        m->is_shared = (uint8_t)((g->uses & USE_ATOMICS) && (i > 0 || !g->has_shared_state) && chance(g, 40));
        m->has_byte_pages = (uint8_t)(!m->is_shared && chance(g, 75));
        m->min = m->has_byte_pages ? 520u + pick(g, chance(g, 20) ? 40000u : 600u) : 1u + pick(g, 2);
        m->max = m->min + 1u + pick(g, m->has_byte_pages ? 1000u : 3u);
        m->size = m->has_byte_pages ? m->min : m->min * 65536u;
    }
    for (i = 0; i < COUNT(global_types); i++) {
        g->globals[g->num_globals].type = global_types[i];
        g->globals[g->num_globals++].is_mutable = 1;
    }
    for (i = 0; i < 6u; i++) {
        g->globals[g->num_globals].type = any_type(g);
        g->globals[g->num_globals++].is_mutable = (uint8_t)chance(g, 85);
    }
    g->num_tables = 1u + ((g->uses & USE_REFS) ? pick(g, 4) : 0u);
    for (i = 0; i < g->num_tables; i++) {
        static const uint8_t types[] = { FUNC, ANY, EXTERN };

        g->tables[i].type = i < 3u ? types[i] : (g->uses & USE_GC) ? DEFINED + object_type(g, ANY) : (uint32_t)I31;
        g->tables[i].is_64 = (uint8_t)chance(g, 30);
        g->tables[i].min = 3u + pick(g, 8);
    }
    g->num_segments = 3;
    g->segment_types[0] = FUNC;
    g->segment_types[1] = I31;
    g->segment_types[2] = (g->uses & USE_GC) ? DEFINED + object_type(g, STRUCT) : (uint32_t)ANY;
    g->segment_sizes[0] = 256;
    g->segment_sizes[1] = 200;
    g->segment_sizes[2] = 20;
    g->tag_params[0] = one_type(I32);
    g->tag_params[2] = any_types(g, 2);
    g->tag_params[3] = any_types(g, 3);
    g->tag_params[5] = g->tag_results[5] = one_type(I32);
    g->tag_params[6] = any_types(g, 2);
    g->tag_results[6] = any_types(g, 2);
    g->tag_results[SWITCH_TAG] = one_type(I32);
}

static void declare_functions(gen_t* g) {
    static const char* const names[] = { "plain", "yield", "collect", "interrupt", "throw", "call" };
    seq_t i32 = one_type(I32);
    seq_t none = no_types();
    uint32_t to_i32 = func_type(g, &i32, &i32);
    uint32_t types[2];
    uint32_t shared = g->has_shared_state ? 1u + pick(g, 2) : 0u;
    uint32_t count = 1u + pick(g, 5);
    uint32_t i;

    for (i = 0; (g->uses & USE_HOST) && i < 6u; i++) {
        uint32_t kind = i < 5u ? i + 1u : pick(g, COUNT(names));

        if (chance(g, 25)) continue;
        (void)add_func(g, kind == 5u ? to_i32 : any_func_type(g), 'h', names[kind], i);
    }
    for (i = 0; i < shared; i++) {
        types[i] = any_func_type(g);
        (void)add_func(g, types[i], 'm', "f", i);
    }
    g->num_imports = g->num_funcs;
    (void)add_func(g, func_type(g, &i32, &none), 0, "throw", NONE);
    (void)add_func(g, to_i32, 0, "call", NONE);
    for (i = 0; (g->uses & USE_CONT) && i < 2u; i++) g->switchers[i] = add_func(g, SWITCH_FUNC_TYPE, 0, "s", i);
    for (i = 0; i < shared || i < count; i++) (void)add_func(g, i < shared ? types[i] : any_func_type(g), 0, "f", i);
    g->tables[0].min = g->num_funcs + 4u;
}

/* Declares the locals of a function that takes params, with those of roles other than ROLE_VALUE first or last. */
static void add_locals(gen_t* g, const seq_t* params) {
    uint32_t count = 2u + pick(g, 6);
    uint32_t values_at = pick(g, 2);
    uint32_t pass;
    uint32_t i;

    g->num_locals = 0;
    for (i = 0; i < params->n; i++) (void)add_local(g, params->t[i], ROLE_VALUE);
    g->num_params = g->num_locals;
    for (pass = 0; pass < 2u; pass++) {
        if (pass == values_at) {
            for (i = 0; i < count; i++) (void)add_local(g, any_type(g), ROLE_VALUE);
            continue;
        }
        g->pointers[I32] = add_local(g, I32, ROLE_POINTER);
        g->pointers[I64] = add_local(g, I64, ROLE_POINTER);
        for (i = 0; i < NUM_LOOPS; i++) g->counters[i] = add_local(g, pick(g, 3) ? I32 : I64, ROLE_COUNTER);
    }
    g->last_local = 0;
    g->last_source = 0;
    g->num_filler = 0;
    g->filler_at = MAX_LOCALS;
    if ((g->uses & USE_WIDE) && chance(g, 60)) {
        g->filler_at = g->num_params + pick(g, count + 1u);
        g->num_filler = 65400u + pick(g, chance(g, 50) ? 160u : 5000u);
    }
}

static void put_locals(const gen_t* g, buf_t* b) {
    uint32_t i;

    put_u(b, g->num_locals - g->num_params + (g->num_filler > 0 ? 1u : 0u));
    for (i = g->num_params; i < g->num_locals; i++) {
        if (i == g->filler_at) {
            put_u(b, g->num_filler);
            put_type(b, I64);
        }
        put_u(b, 1);
        put_type(b, g->locals[i].type);
    }
}

/* Generates the body of function g->func into g->code and appends it to out. */
static void make_body(gen_t* g, buf_t* out) {
    static const uint32_t budgets[] = { 30, 80, 80, 160, 300 };
    static const uint32_t depths[] = { 2, 3, 3, 4, 4, 5, 12 };
    seq_t params = params_of(g, g->funcs[g->func].type);
    seq_t results = results_of(g, g->funcs[g->func].type);
    uint32_t site = g->num_sites++;
    int depth = (int)depths[pick(g, COUNT(depths))];
    buf_t body = { NULL, 0, 0 };
    uint32_t callee;
    uint32_t i;

    g->code.len = 0;
    g->num_labels = 0;
    g->num_loops = 0;
    g->num_tries = 0;
    g->budget = (int)budgets[pick(g, COUNT(budgets))];
    g->funcs[g->func].is_coroutine = (uint8_t)((g->uses & USE_CONT) && chance(g, 50));
    add_locals(g, &params);
    if (g->num_filler > 0) g->budget = 60;
    push_label(g, LABEL_OPEN, &results);
    if (g->func == g->num_imports + FUNC_THROW) {
        local_op(g, 0x20, 0);
        op_u(g, 0x08, 0);
    } else {
        if (chance(g, 30)) enter_frame(g);
        statements(g, 8, depth);
        g->budget += 10;
        observe_locals(g);
        callee = chance(g, g->num_filler > 0 ? 60 : 5) ? find_tail_callee(g) : g->num_funcs;
        if (callee != g->num_funcs) {
            call(g, callee, 1, depth);
        } else {
            if (chance(g, 25)) leave_frame(g);
            operands(g, &results, depth);
        }
    }
    if (is_dropped(g, site)) {
        g->code.len = 0;
        for (i = 0; i < results.n; i++) zero(g, results.t[i]);
    }
    op(g, 0x0B);
    put_locals(g, &body);
    put_bytes(&body, g->code.data, g->code.len);
    put_sized(out, &body);
    free(body.data);
}

static void put_deftype(buf_t* b, const deftype_t* type) {
    static const uint8_t kinds[] = { 0x60, 0x5F, 0x5E, 0x5D };
    uint32_t i;

    if (type->is_open) {
        put(b, 0x50);
        put_u(b, type->super >= 0 ? 1u : 0u);
        if (type->super >= 0) put_u(b, (uint32_t)type->super);
        if (type->describes) {
            put(b, 0x4C);
            put_u(b, type->describes);
        }
        if (type->descriptor) {
            put(b, 0x4D);
            put_u(b, type->descriptor);
        }
    }
    put(b, kinds[type->kind]);
    if (type->kind == KIND_CONT) {
        put_s(b, type->func);
        return;
    }
    if (type->kind != KIND_ARRAY) put_u(b, type->n);
    for (i = 0; i < type->n; i++) {
        put_type(b, type->items[i]);
        if (type->kind != KIND_FUNC) put(b, !type->fixed[i]);
    }
    if (type->kind != KIND_FUNC) return;
    put_u(b, type->num_results);
    for (i = 0; i < type->num_results; i++) put_type(b, type->items[type->n + i]);
}

static void put_types(const gen_t* g, buf_t* b) {
    uint32_t groups = g->num_types - 1u;
    uint32_t i;

    for (i = 0; i < g->num_types; i++) groups -= g->types[i].descriptor != 0;
    put_u(b, groups);
    for (i = 0; i < g->num_types; i++) {
        if (i == SWITCH_FUNC_TYPE || g->types[i].descriptor) {
            put(b, 0x4E);
            put_u(b, 2);
        }
        put_deftype(b, &g->types[i]);
    }
}

static void put_limits(buf_t* b, uint32_t flags, uint32_t min, uint32_t max) {
    put_u(b, 1u | flags);
    put_u(b, min);
    put_u(b, max);
}

static void put_table(const gen_t* g, buf_t* b, uint32_t i) {
    put_type(b, g->tables[i].type);
    put_limits(b, g->tables[i].is_64 ? 4u : 0u, g->tables[i].min, g->tables[i].min + 10u);
}

static void put_memory(const gen_t* g, buf_t* b, uint32_t i) {
    const memory_t* m = &g->memories[i];

    put_limits(b, (m->is_shared ? 2u : 0u) | (m->is_64 ? 4u : 0u) | (m->has_byte_pages ? 8u : 0u), m->min, m->max);
    if (m->has_byte_pages) put_u(b, 0);
}

static void put_global(const gen_t* g, buf_t* b, uint32_t i) {
    put_type(b, g->globals[i].type);
    put(b, g->globals[i].is_mutable);
}

static void put_tag(gen_t* g, buf_t* b, uint32_t i) {
    put(b, 0);
    put_u(b, func_type(g, &g->tag_params[i], &g->tag_results[i]));
}

static void put_import(buf_t* b, char module, const char* name, uint32_t kind) {
    char text[2];

    text[0] = module;
    text[1] = 0;
    put_name(b, text);
    put_name(b, name);
    put(b, kind);
}

static void put_export(buf_t* b, const char* name, uint32_t kind, uint32_t index) {
    put_name(b, name);
    put(b, kind);
    put_u(b, index);
}

/* Appends expr, a constant expression made in g->code. */
static void put_expression(gen_t* g, buf_t* b) {
    op(g, 0x0B);
    put_bytes(b, g->code.data, g->code.len);
    g->code.len = 0;
}

static void put_segments(gen_t* g, buf_t* b) {
    uint32_t i;
    uint32_t k;

    put_u(b, g->num_segments + 1u);
    put_u(b, 0);
    int_const(g, table_type(g, 0), 0);
    put_expression(g, b);
    put_u(b, g->num_funcs);
    for (i = 0; i < g->num_funcs; i++) put_u(b, i);
    for (i = 0; i < g->num_segments; i++) {
        uint32_t t = g->segment_types[i];

        put_u(b, 5);
        put_type(b, t);
        put_u(b, 6);
        for (k = 0; k < 6u; k++) {
            if (is_object_type(g, t) && !g->types[t - DEFINED].descriptor && !g->types[t - DEFINED].describes &&
                (k & 1u))
                op_u(g, 0xFB0001, t - DEFINED);
            else
                constant(g, t);
            put_expression(g, b);
        }
    }
}

static void put_section(buf_t* out, uint32_t id, buf_t* section) {
    put(out, id);
    put_sized(out, section);
}

static void put_module(gen_t* g, buf_t* bodies, buf_t* out) {
    static const uint8_t header[] = { 0, 0x61, 0x73, 0x6D, 1, 0, 0, 0 };
    uint32_t shared = g->has_shared_state ? 1u : 0u;
    uint32_t defined = g->num_funcs - g->num_imports;
    buf_t b = { NULL, 0, 0 };
    uint32_t i;
    uint32_t k;

    for (i = 0; i < NUM_TAGS; i++) (void)func_type(g, &g->tag_params[i], &g->tag_results[i]);
    put_bytes(out, header, sizeof(header));
    put_types(g, &b);
    put_section(out, 1, &b);

    put_u(&b, g->num_imports + shared * 4u);
    for (i = 0; i < g->num_imports; i++) {
        put_import(&b, g->funcs[i].module, g->funcs[i].name, 0);
        put_u(&b, g->funcs[i].type);
    }
    if (shared) {
        put_import(&b, 'm', "table", 1);
        put_table(g, &b, 0);
        put_import(&b, 'm', "memory", 2);
        put_memory(g, &b, 0);
        put_import(&b, 'm', "global", 3);
        put_global(g, &b, 0);
        put_import(&b, 'm', "tag", 4);
        put_tag(g, &b, 0);
    }
    put_section(out, 2, &b);

    put_u(&b, defined);
    for (i = g->num_imports; i < g->num_funcs; i++) put_u(&b, g->funcs[i].type);
    put_section(out, 3, &b);

    put_u(&b, g->num_tables - shared);
    for (i = shared; i < g->num_tables; i++) put_table(g, &b, i);
    put_section(out, 4, &b);

    put_u(&b, g->num_memories - shared);
    for (i = shared; i < g->num_memories; i++) put_memory(g, &b, i);
    put_section(out, 5, &b);

    put_u(&b, NUM_TAGS - shared);
    for (i = shared; i < NUM_TAGS; i++) put_tag(g, &b, i);
    put_section(out, 13, &b);

    put_u(&b, g->num_globals - shared);
    for (i = shared; i < g->num_globals; i++) {
        put_global(g, &b, i);
        if (i == GLOBAL_TICKS)
            int_const(g, I32, 20);
        else
            constant(g, g->globals[i].type);
        put_expression(g, &b);
    }
    put_section(out, 6, &b);

    put_u(&b, defined + 4u);
    for (i = g->num_imports; i < g->num_funcs; i++) put_export(&b, g->funcs[i].name, 0, i);
    put_export(&b, "table", 1, 0);
    put_export(&b, "memory", 2, 0);
    put_export(&b, "global", 3, 0);
    put_export(&b, "tag", 4, 0);
    put_section(out, 7, &b);

    put_segments(g, &b);
    put_section(out, 9, &b);
    put_u(&b, 3);
    put_section(out, 12, &b);
    put_u(&b, defined);
    put_bytes(&b, bodies->data, bodies->len);
    put_section(out, 10, &b);

    put_u(&b, 3);
    for (i = 0; i < 3u; i++) {
        put_u(&b, i > 0);
        if (i == 0) {
            int_const(g, g->memories[0].is_64 ? I64 : I32, 0);
            put_expression(g, &b);
        }
        put_u(&b, g->segment_sizes[i]);
        for (k = 0; k < g->segment_sizes[i]; k++) put(&b, pick(g, 256));
    }
    put_section(out, 11, &b);
    free(b.data);
}

void fuzz_generate(const fuzz_source_t* source, const uint8_t* drops, uint32_t num_drops, fuzz_module_t* out) {
    gen_t* g = (gen_t*)calloc(1, sizeof(*g));
    buf_t bodies = { NULL, 0, 0 };
    buf_t bytes = { NULL, 0, 0 };

    if (!g) fail("out of memory");
    g->source = source;
    g->state = source->seed;
    g->drops = drops;
    g->num_drops = num_drops;
    choose_uses(g);
    g->has_shared_state = chance(g, 30);
    make_state(g);
    declare_functions(g);
    for (g->func = g->num_imports; g->func < g->num_funcs; g->func++) make_body(g, &bodies);
    g->code.len = 0;
    put_module(g, &bodies, &bytes);
    out->bytes = bytes.data;
    out->size = bytes.len;
    out->num_sites = g->num_sites;
    free(bodies.data);
    free(g->code.data);
    free(g);
}
