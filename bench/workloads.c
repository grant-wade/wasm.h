/* Compiled C to benchmark: the first argument names a program, which prints a checksum.
 * emcc -O3 -sSTANDALONE_WASM bench/workloads.c -o workloads.wasm && wasm workloads.wasm run sha256 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rng_state = 12345;

static uint32_t rng(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static uint32_t rotr(uint32_t x, int n) {
    return (x >> n) | (x << (32 - n));
}

static uint32_t run_sha256(void) {
    static uint32_t k[64];
    static uint8_t data[1 << 16];
    uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    for (int i = 0; i < 64; i++) k[i] = rng();
    for (size_t i = 0; i < sizeof(data); i++) data[i] = (uint8_t)rng();
    for (int round = 0; round < 60; round++) {
        for (size_t at = 0; at + 64 <= sizeof(data); at += 64) {
            uint32_t w[64], v[8];
            for (int i = 0; i < 16; i++)
                w[i] = (uint32_t)data[at + i * 4] << 24 | (uint32_t)data[at + i * 4 + 1] << 16 |
                       (uint32_t)data[at + i * 4 + 2] << 8 | data[at + i * 4 + 3];
            for (int i = 16; i < 64; i++)
                w[i] = w[i - 16] + w[i - 7] + (rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3)) +
                       (rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10));
            memcpy(v, h, sizeof(v));
            for (int i = 0; i < 64; i++) {
                uint32_t t1 = v[7] + (rotr(v[4], 6) ^ rotr(v[4], 11) ^ rotr(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) +
                              k[i] + w[i];
                uint32_t t2 = (rotr(v[0], 2) ^ rotr(v[0], 13) ^ rotr(v[0], 22)) +
                              ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
                v[7] = v[6], v[6] = v[5], v[5] = v[4], v[4] = v[3] + t1;
                v[3] = v[2], v[2] = v[1], v[1] = v[0], v[0] = t1 + t2;
            }
            for (int i = 0; i < 8; i++) h[i] += v[i];
        }
    }
    return h[0] ^ h[7];
}

static int compare_u32(const void* a, const void* b) {
    uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b;
    return x < y ? -1 : x > y;
}

static uint32_t run_sort(void) {
    enum { N = 200000 };
    uint32_t* v = malloc(N * sizeof(*v));
    uint32_t sum = 0;
    for (int round = 0; round < 8; round++) {
        for (int i = 0; i < N; i++) v[i] = rng();
        qsort(v, N, sizeof(*v), compare_u32);
        for (int i = 0; i < N; i += 97) sum = sum * 31 + v[i];
    }
    free(v);
    return sum;
}

typedef struct node {
    struct node* next;
    uint32_t count;
    char key[12];
} node;

static uint32_t run_hash(void) {
    enum { BUCKETS = 4096 };
    static node* table[BUCKETS];
    uint32_t sum = 0;
    for (int i = 0; i < 2000000; i++) {
        char key[12];
        uint32_t v = rng() % 20000, h = 2166136261u;
        int len = 0;
        node* n;
        do key[len++] = (char)('a' + v % 26); while (v /= 26);
        key[len] = 0;
        for (int j = 0; j < len; j++) h = (h ^ (uint8_t)key[j]) * 16777619u;
        for (n = table[h % BUCKETS]; n && strcmp(n->key, key) != 0; n = n->next) {}
        if (!n) {
            n = malloc(sizeof(*n));
            strcpy(n->key, key);
            n->count = 0;
            n->next = table[h % BUCKETS];
            table[h % BUCKETS] = n;
        }
        sum += ++n->count;
    }
    return sum;
}

static uint32_t run_matmul(void) {
    enum { N = 160 };
    static double a[N][N], b[N][N], c[N][N];
    for (int i = 0; i < N; i++)
        for (int j = 0; j < N; j++) a[i][j] = rng() % 100, b[i][j] = rng() % 100;
    for (int round = 0; round < 8; round++)
        for (int i = 0; i < N; i++)
            for (int j = 0; j < N; j++) {
                double s = 0;
                for (int k = 0; k < N; k++) s += a[i][k] * b[k][j];
                c[i][j] += s;
            }
    return (uint32_t)(c[3][5] + c[N - 1][N - 1]);
}

typedef struct body {
    double x, y, z, vx, vy, vz, m;
} body;

static uint32_t run_nbody(void) {
    body b[5];
    double e = 0;
    for (int i = 0; i < 5; i++) {
        double* p = &b[i].x;
        for (int j = 0; j < 7; j++) p[j] = (rng() % 1000) / 100.0 + 0.1;
    }
    for (int step = 0; step < 300000; step++) {
        for (int i = 0; i < 5; i++)
            for (int j = i + 1; j < 5; j++) {
                double dx = b[i].x - b[j].x, dy = b[i].y - b[j].y, dz = b[i].z - b[j].z;
                double d2 = dx * dx + dy * dy + dz * dz + 0.01;
                double mag = 0.0001 / (d2 * sqrt(d2));
                b[i].vx -= dx * b[j].m * mag, b[i].vy -= dy * b[j].m * mag, b[i].vz -= dz * b[j].m * mag;
                b[j].vx += dx * b[i].m * mag, b[j].vy += dy * b[i].m * mag, b[j].vz += dz * b[i].m * mag;
            }
        for (int i = 0; i < 5; i++)
            b[i].x += 0.0001 * b[i].vx, b[i].y += 0.0001 * b[i].vy, b[i].z += 0.0001 * b[i].vz;
    }
    for (int i = 0; i < 5; i++) e += b[i].m * (b[i].vx * b[i].vx + b[i].vy * b[i].vy);
    return (uint32_t)(int64_t)(e * 1000);
}

static uint32_t run_lz(void) {
    enum { SIZE = 1 << 20 };
    uint8_t* in = malloc(SIZE);
    uint8_t* out = malloc(SIZE * 2);
    uint32_t* heads = malloc(65536 * sizeof(uint32_t));
    uint32_t total = 0;
    for (uint32_t i = 0; i < SIZE; i++) in[i] = i > 64 && rng() % 8 ? in[i - 1 - rng() % 60] : (uint8_t)(rng() % 64);
    for (int round = 0; round < 6; round++) {
        uint32_t at = 0, len = 0;
        memset(heads, 0, 65536 * sizeof(uint32_t));
        while (at + 4 < SIZE) {
            uint32_t word, h, from, n = 0;
            memcpy(&word, in + at, 4);
            h = (word * 2654435761u) >> 16;
            from = heads[h];
            heads[h] = at;
            if (from < at && at - from < 65535)
                while (at + n < SIZE && n < 255 && in[from + n] == in[at + n]) n++;
            if (n >= 4) {
                out[len++] = 255, out[len++] = (uint8_t)n;
                out[len++] = (uint8_t)(at - from), out[len++] = (uint8_t)((at - from) >> 8);
                at += n;
            } else {
                out[len++] = in[at++];
            }
        }
        for (uint32_t i = 0; i < len; i++) total = (total << 1 | total >> 31) ^ out[i];
        total += len;
    }
    return total;
}

static uint32_t run_vm(void) {
    static const uint8_t code[] = { 0, 1, 2, 3, 4, 2, 5, 0 };
    uint32_t stack[16], acc = 0, count = 6000000;
    int sp = 0;
    for (uint32_t pc = 0;;) {
        switch (code[pc++]) {
            case 0: stack[sp++] = count; break;
            case 1: stack[sp++] = 17; break;
            case 2: { uint32_t y = stack[--sp]; stack[sp - 1] = stack[sp - 1] * y + 3; break; }
            case 3: stack[sp++] = acc; break;
            case 4: stack[sp] = stack[sp - 1] >> 3; sp++; break;
            default: acc ^= stack[--sp]; if (--count == 0) return acc; pc = 0; break;
        }
        sp &= 15;
    }
}

static uint32_t run_mandel(void) {
    uint32_t total = 0;
    for (int py = 0; py < 240; py++)
        for (int px = 0; px < 320; px++) {
            float cx = (float)px / 160.0f - 1.5f, cy = (float)py / 120.0f - 1.0f, x = 0, y = 0;
            int i = 0;
            while (i < 200 && x * x + y * y < 4.0f) {
                float t = x * x - y * y + cx;
                y = 2 * x * y + cy;
                x = t;
                i++;
            }
            total += (uint32_t)i;
        }
    return total;
}

static int queens(int n, uint32_t cols, uint32_t left, uint32_t right) {
    uint32_t all = (1u << n) - 1, open = all & ~(cols | left | right);
    int count = 0;
    if (cols == all) return 1;
    while (open) {
        uint32_t bit = open & (0u - open);
        open ^= bit;
        count += queens(n, cols | bit, (left | bit) << 1, (right | bit) >> 1);
    }
    return count;
}

static uint32_t run_queens(void) {
    return (uint32_t)queens(13, 0, 0, 0);
}

typedef struct json {
    struct json* next;
    struct json* child;
    char* text; /* key of an object's member */
    double number;
    char kind;
} json;

static json* json_free_list;

static json* json_new(char kind) {
    json* v = json_free_list;
    if (v) json_free_list = v->next;
    else v = malloc(sizeof(*v));
    memset(v, 0, sizeof(*v));
    v->kind = kind;
    return v;
}

static void json_release(json* v) {
    while (v) {
        json* next = v->next;
        json_release(v->child);
        free(v->text);
        v->next = json_free_list;
        json_free_list = v;
        v = next;
    }
}

static const char* json_space(const char* p) {
    while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') p++;
    return p;
}

static const char* json_string(const char* p, char** out) {
    const char* start = ++p;
    size_t len = 0;
    while (*p != '"') p += *p == '\\' ? 2 : 1;
    *out = malloc((size_t)(p - start) + 1);
    for (const char* q = start; q < p; q++) {
        char c = *q;
        if (c == '\\') {
            c = *++q;
            if (c == 'n') c = '\n';
            if (c == 't') c = '\t';
        }
        (*out)[len++] = c;
    }
    (*out)[len] = 0;
    return p + 1;
}

static const char* json_parse(const char* p, json** out) {
    json* v;
    p = json_space(p);
    if (*p == '{' || *p == '[') {
        char open = *p, close = open == '{' ? '}' : ']';
        json** tail;
        *out = v = json_new(open);
        tail = &v->child;
        p = json_space(p + 1);
        while (*p != close) {
            char* key = NULL;
            if (open == '{') p = json_space(json_string(p, &key)) + 1;
            p = json_space(json_parse(p, tail));
            (*tail)->text = key ? key : (*tail)->text;
            tail = &(*tail)->next;
            if (*p == ',') p = json_space(p + 1);
        }
        return p + 1;
    }
    if (*p == '"') {
        char* text;
        p = json_string(p, &text);
        *out = v = json_new('s');
        v->child = json_new('t');
        v->child->text = text;
        return p;
    }
    if (*p == 't' || *p == 'f' || *p == 'n') {
        *out = json_new(*p);
        return p + (*p == 'f' ? 5 : 4);
    }
    {
        int negative = *p == '-';
        double n = 0, scale = 1;
        p += negative;
        while (*p >= '0' && *p <= '9') n = n * 10 + (*p++ - '0');
        if (*p == '.')
            for (p++; *p >= '0' && *p <= '9'; p++) n += (*p - '0') * (scale /= 10);
        *out = v = json_new('0');
        v->number = negative ? -n : n;
        return p;
    }
}

static uint32_t json_digest(const json* v, uint32_t h) {
    for (; v; v = v->next) {
        h = h * 31 + (uint32_t)v->kind;
        for (const char* p = v->text; p && *p; p++) h = h * 31 + (uint8_t)*p;
        h += (uint32_t)(int32_t)(v->number * 100);
        h = json_digest(v->child, h);
    }
    return h;
}

static char* json_make(char* p, int depth) {
    uint32_t r = rng();
    if (depth > 0 && r % 3 != 0) {
        int count = 2 + (int)(r >> 8) % 6, is_object = (r >> 4) & 1;
        *p++ = is_object ? '{' : '[';
        for (int i = 0; i < count; i++) {
            if (i > 0) *p++ = ',', *p++ = ' ';
            if (is_object) {
                *p++ = '"';
                for (uint32_t k = 3 + rng() % 8; k > 0; k--) *p++ = (char)('a' + rng() % 26);
                *p++ = '"', *p++ = ':', *p++ = ' ';
            }
            p = json_make(p, depth - 1);
        }
        *p++ = is_object ? '}' : ']';
        return p;
    }
    if (r % 5 < 2) {
        *p++ = '"';
        for (uint32_t k = 1 + rng() % 30; k > 0; k--) {
            uint32_t c = rng() % 70;
            if (c < 2) *p++ = '\\', *p++ = c ? 'n' : '"';
            else *p++ = c < 60 ? (char)('A' + c % 26 + (c & 32)) : ' ';
        }
        *p++ = '"';
        return p;
    }
    if (r % 5 == 2) return strcpy(p, r & 64 ? "true" : "null") + 4;
    if (r & 32) *p++ = '-';
    for (uint32_t k = 1 + rng() % 5; k > 0; k--) *p++ = (char)('0' + rng() % 10);
    if (r & 128) *p++ = '.', *p++ = (char)('0' + rng() % 10), *p++ = (char)('0' + rng() % 10);
    return p;
}

static uint32_t run_json(void) {
    char* text = malloc(1 << 22);
    char* p = text;
    uint32_t h = 0;
    *p++ = '[';
    while (p - text < 200000) {
        if (p > text + 1) *p++ = ',', *p++ = '\n';
        p = json_make(p, 5);
    }
    *p++ = ']', *p = 0;
    for (int round = 0; round < 12; round++) {
        json* v;
        json_parse(text, &v);
        h = json_digest(v, h);
        json_release(v);
    }
    free(text);
    return h;
}

static uint32_t run_format(void) {
    static const char* const names[] = { "alpha", "beta", "gamma", "delta", "epsilon" };
    char line[200];
    uint32_t h = 2166136261u;
    for (int i = 0; i < 100000; i++) {
        uint32_t r = rng();
        int len = snprintf(line, sizeof(line), "%6d: %-10s %08x %c %5.2f %lld|%s", i, names[r % 5], (unsigned)r, 'a' + (int)(r % 26),
                           (double)(r % 100000) / 100.0, (long long)r * 1000003, names[(r >> 8) % 5]);
        for (int k = 0; k < len; k++) h = (h ^ (uint8_t)line[k]) * 16777619u;
    }
    return h;
}

enum {
    OP_LOADI, OP_MOVE, OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_AND, OP_OR, OP_XOR, OP_SHL, OP_SHR, OP_ADDI, OP_LOAD,
    OP_STORE, OP_JMP, OP_JLT, OP_JLE, OP_JEQ, OP_JNE, OP_CALL, OP_RET, OP_NEG, OP_NOT, OP_HALT
};
#define I3(op, a, b, c) ((uint32_t)(op) | (uint32_t)(a) << 8 | (uint32_t)(b) << 16 | (uint32_t)(uint8_t)(c) << 24)

typedef struct machine {
    int32_t regs[256];
    int32_t memory[16384];
    struct {
        uint32_t pc;
        uint32_t base;
    } calls[64];
    uint64_t steps;
} machine;

static int32_t machine_run(machine* m, const uint32_t* code) {
    uint32_t pc = 0, depth = 0, base = 0;
    for (;;) {
        uint32_t i = code[pc++];
        int32_t* r = &m->regs[base];
        uint32_t a = (i >> 8) & 0xFF, b = (i >> 16) & 0xFF, c = i >> 24;
        m->steps++;
        switch (i & 0xFF) {
            case OP_LOADI: r[a] = (int16_t)(i >> 16); break;
            case OP_MOVE: r[a] = r[b]; break;
            case OP_ADD: r[a] = r[b] + r[c]; break;
            case OP_SUB: r[a] = r[b] - r[c]; break;
            case OP_MUL: r[a] = r[b] * r[c]; break;
            case OP_DIV: r[a] = r[c] ? r[b] / r[c] : 0; break;
            case OP_MOD: r[a] = r[c] ? r[b] % r[c] : 0; break;
            case OP_AND: r[a] = r[b] & r[c]; break;
            case OP_OR: r[a] = r[b] | r[c]; break;
            case OP_XOR: r[a] = r[b] ^ r[c]; break;
            case OP_SHL: r[a] = (int32_t)((uint32_t)r[b] << (c & 31)); break;
            case OP_SHR: r[a] = r[b] >> (c & 31); break;
            case OP_ADDI: r[a] = r[b] + (int8_t)c; break;
            case OP_LOAD: r[a] = m->memory[(r[b] + (int8_t)c) & 16383]; break;
            case OP_STORE: m->memory[(r[b] + (int8_t)c) & 16383] = r[a]; break;
            case OP_JMP: pc += (uint32_t)((int32_t)i >> 16); break;
            case OP_JLT: if (r[a] < r[b]) pc += (uint32_t)(int8_t)c; break;
            case OP_JLE: if (r[a] <= r[b]) pc += (uint32_t)(int8_t)c; break;
            case OP_JEQ: if (r[a] == r[b]) pc += (uint32_t)(int8_t)c; break;
            case OP_JNE: if (r[a] != r[b]) pc += (uint32_t)(int8_t)c; break;
            case OP_CALL:
                m->calls[depth].pc = pc, m->calls[depth++].base = base;
                base += a, pc = i >> 16;
                break;
            case OP_RET:
                if (depth == 0) return r[0];
                base = m->calls[--depth].base, pc = m->calls[depth].pc;
                break;
            case OP_NEG: r[a] = -r[b]; break;
            case OP_NOT: r[a] = ~r[b]; break;
            default: return r[0];
        }
    }
}

static uint32_t run_machine(void) {
    static machine m;
    /* r0 = fib(25), then a sieve below 8192 200 times, counting primes in r0 */
    static const uint32_t code[] = {
        I3(OP_LOADI, 1, 25, 0),  I3(OP_CALL, 1, 33, 0),   I3(OP_MOVE, 0, 1, 0),    I3(OP_LOADI, 9, 0, 0),
        I3(OP_LOADI, 10, 200, 0), I3(OP_LOADI, 2, 0, 32),  I3(OP_LOADI, 3, 2, 0),   I3(OP_LOADI, 5, 1, 0),
        I3(OP_LOADI, 6, 0, 0),   I3(OP_STORE, 5, 3, 0),   I3(OP_ADDI, 3, 3, 1),    I3(OP_JLT, 3, 2, -3),
        I3(OP_LOADI, 3, 2, 0),   I3(OP_LOAD, 4, 3, 0),    I3(OP_JEQ, 4, 6, 9),     I3(OP_ADD, 0, 0, 4),
        I3(OP_MUL, 7, 3, 3),     I3(OP_JLT, 7, 6, 6),     I3(OP_JLE, 2, 7, 5),     I3(OP_STORE, 6, 7, 0),
        I3(OP_ADD, 7, 7, 3),     I3(OP_JLT, 7, 2, -3),    I3(OP_XOR, 8, 8, 7),     I3(OP_SHR, 8, 8, 1),
        I3(OP_ADDI, 3, 3, 1),    I3(OP_JLT, 3, 2, -13),   I3(OP_ADDI, 9, 9, 1),    I3(OP_JLT, 9, 10, -22),
        I3(OP_ADD, 0, 0, 8),     I3(OP_HALT, 0, 0, 0),    I3(OP_HALT, 0, 0, 0),    I3(OP_HALT, 0, 0, 0),
        I3(OP_HALT, 0, 0, 0),    I3(OP_LOADI, 1, 2, 0),   I3(OP_JLT, 0, 1, 7),     I3(OP_ADDI, 2, 0, -1),
        I3(OP_CALL, 2, 33, 0),   I3(OP_ADDI, 3, 0, -2),   I3(OP_CALL, 3, 33, 0),   I3(OP_ADD, 0, 2, 3),
        I3(OP_RET, 0, 0, 0),     I3(OP_RET, 0, 0, 0),     I3(OP_RET, 0, 0, 0)
    };
    int32_t r = machine_run(&m, code);
    return (uint32_t)r ^ (uint32_t)m.steps;
}

typedef struct tree {
    struct tree* link[2];
    uint32_t key;
    uint32_t priority;
    uint32_t value;
} tree;

static tree* tree_insert(tree* t, uint32_t key, uint32_t priority) {
    int side;
    if (!t) {
        t = calloc(1, sizeof(*t));
        t->key = key, t->priority = priority, t->value = 1;
        return t;
    }
    if (key == t->key) {
        t->value++;
        return t;
    }
    side = key > t->key;
    t->link[side] = tree_insert(t->link[side], key, priority);
    if (t->link[side]->priority > t->priority) {
        tree* up = t->link[side];
        t->link[side] = up->link[!side];
        up->link[!side] = t;
        return up;
    }
    return t;
}

static uint32_t tree_sum(const tree* t, uint32_t depth) {
    return t ? t->value * depth + tree_sum(t->link[0], depth + 1) + tree_sum(t->link[1], depth + 1) : 0;
}

static uint32_t run_tree(void) {
    tree* t = NULL;
    uint32_t found = 0;
    for (int i = 0; i < 60000; i++) t = tree_insert(t, rng() % 40000, rng());
    for (int i = 0; i < 400000; i++) {
        uint32_t key = rng() % 40000;
        const tree* at = t;
        while (at && at->key != key) at = at->link[key > at->key];
        if (at) found += at->value;
    }
    return found ^ tree_sum(t, 0);
}

typedef struct shape {
    double (*area)(const struct shape*);
    void (*grow)(struct shape*, double);
    double a, b;
} shape;

static double square_area(const shape* s) { return s->a * s->a; }
static double rect_area(const shape* s) { return s->a * s->b; }
static double circle_area(const shape* s) { return 3.14159265358979 * s->a * s->a; }
static void grow_one(shape* s, double by) { s->a += by; }
static void grow_both(shape* s, double by) { s->a += by, s->b += by; }

static uint32_t run_shapes(void) {
    enum { N = 1000 };
    static shape shapes[N];
    double total = 0;
    for (int i = 0; i < N; i++) {
        uint32_t kind = rng() % 3;
        shapes[i].area = kind == 0 ? square_area : kind == 1 ? rect_area : circle_area;
        shapes[i].grow = kind == 1 ? grow_both : grow_one;
        shapes[i].a = rng() % 10, shapes[i].b = rng() % 10;
    }
    for (int round = 0; round < 2500; round++)
        for (int i = 0; i < N; i++) {
            shape* s = &shapes[i];
            if ((round & 7) == 0) s->grow(s, 0.001);
            total += s->area(s);
        }
    return (uint32_t)(uint64_t)total;
}

int main(int argc, char** argv) {
    static const struct {
        const char* name;
        uint32_t (*run)(void);
    } programs[] = { { "sha256", run_sha256 }, { "sort", run_sort },     { "hash", run_hash },
                     { "matmul", run_matmul }, { "nbody", run_nbody },   { "lz", run_lz },
                     { "vm", run_vm },         { "mandel", run_mandel }, { "queens", run_queens },
                     { "json", run_json },     { "format", run_format }, { "machine", run_machine },
                     { "tree", run_tree },     { "shapes", run_shapes } };
    for (size_t i = 0; i < sizeof(programs) / sizeof(programs[0]); i++)
        if (argc > 1 && strcmp(argv[1], programs[i].name) == 0) printf("%s %u\n", argv[1], programs[i].run());
    return 0;
}
