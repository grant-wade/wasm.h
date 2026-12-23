/* Compiled C to benchmark, as bench/workloads.c, but not to profile: it checks what was tuned for those programs.
 * emcc -O3 -sSTANDALONE_WASM bench/heldout.c -o heldout.wasm && wasm heldout.wasm run huffman */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rng_state = 98765;

static uint32_t rng(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

/* Canonical Huffman codes of up to 15 bits. */
typedef struct huffman {
    uint16_t counts[16];
    uint16_t symbols[256];
} huffman;

typedef struct bits {
    uint8_t* data;
    size_t at;
    uint32_t buffer;
    int count;
} bits;

static void put_bits(bits* b, uint32_t code, int len) {
    while (len-- > 0) {
        b->buffer |= ((code >> len) & 1u) << b->count;
        if (++b->count == 8) b->data[b->at++] = (uint8_t)b->buffer, b->buffer = 0, b->count = 0;
    }
}

static int get_symbol(bits* b, const huffman* h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
        int count = h->counts[len];
        if (b->count == 0) b->buffer = b->data[b->at++], b->count = 8;
        code |= (int)(b->buffer & 1);
        b->buffer >>= 1, b->count--;
        if (code - count < first) return h->symbols[index + (code - first)];
        index += count, first = (first + count) << 1, code <<= 1;
    }
    return -1;
}

static uint32_t run_huffman(void) {
    enum { SIZE = 150000 };
    static huffman h;
    static uint8_t lens[256];
    static uint32_t codes[256];
    static uint16_t offsets[16];
    uint8_t* text = malloc(SIZE);
    uint32_t sum = 0, code = 0;
    bits b = { malloc(SIZE * 2), 0, 0, 0 };
    for (int s = 0; s < 256; s++) lens[s] = (uint8_t)(s < 8 ? 4 : s < 40 ? 7 : s < 72 ? 9 : 11);
    for (int s = 0; s < 256; s++) h.counts[lens[s]]++;
    for (int l = 1; l < 15; l++) offsets[l + 1] = (uint16_t)(offsets[l] + h.counts[l]);
    for (int s = 0; s < 256; s++) h.symbols[offsets[lens[s]]++] = (uint16_t)s;
    for (int l = 1; l < 16; l++, code <<= 1)
        for (int s = 0; s < 256; s++)
            if (lens[s] == l) codes[s] = code++;
    for (int i = 0; i < SIZE; i++) {
        uint32_t r = rng();
        text[i] = (uint8_t)(r & 1 ? (r >> 8) % 8 : r & 2 ? (r >> 8) % 40 : (r >> 8) % 256);
        put_bits(&b, codes[text[i]], lens[text[i]]);
    }
    put_bits(&b, 0, 16);
    for (int round = 0; round < 12; round++) {
        bits in = { b.data, 0, 0, 0 };
        for (int i = 0; i < SIZE; i++) {
            int s = get_symbol(&in, &h);
            sum = sum * 33 + (uint32_t)s + (s == text[i]);
        }
    }
    free(text);
    free(b.data);
    return sum;
}

typedef struct vec {
    double x, y, z;
} vec;

static vec add(vec a, vec b) { return (vec){ a.x + b.x, a.y + b.y, a.z + b.z }; }
static vec scale(vec a, double k) { return (vec){ a.x * k, a.y * k, a.z * k }; }
static double dot(vec a, vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

typedef struct sphere {
    vec center, color;
    double radius, mirror;
} sphere;

static vec trace(const sphere* s, int count, vec from, vec dir, int depth) {
    double nearest = 1e30;
    const sphere* hit = NULL;
    vec at, normal, light = { 0.57, 0.57, -0.57 }, color;
    for (int i = 0; i < count; i++) {
        vec to = add(s[i].center, scale(from, -1));
        double along = dot(to, dir), gap = dot(to, to) - along * along, half = s[i].radius * s[i].radius - gap, t;
        if (along < 0 || half < 0) continue;
        t = along - sqrt(half);
        if (t > 1e-6 && t < nearest) nearest = t, hit = &s[i];
    }
    if (!hit) return (vec){ 0.2, 0.3, 0.5 + 0.3 * dir.y };
    at = add(from, scale(dir, nearest));
    normal = scale(add(at, scale(hit->center, -1)), 1 / hit->radius);
    color = scale(hit->color, 0.1 + 0.9 * fmax(0, dot(normal, light)));
    if (depth > 0 && hit->mirror > 0) {
        vec bounce = trace(s, count, add(at, scale(normal, 1e-5)), add(dir, scale(normal, -2 * dot(dir, normal))), depth - 1);
        color = add(scale(color, 1 - hit->mirror), scale(bounce, hit->mirror));
    }
    return color;
}

static uint32_t run_rays(void) {
    sphere s[9];
    double sum = 0;
    for (int i = 0; i < 9; i++) {
        s[i].center = (vec){ (i % 3) * 2.0 - 2, (i / 3) * 2.0 - 2, 6 + (rng() % 100) / 50.0 };
        s[i].color = (vec){ (rng() % 100) / 100.0, (rng() % 100) / 100.0, (rng() % 100) / 100.0 };
        s[i].radius = 0.6 + (rng() % 60) / 100.0, s[i].mirror = (rng() % 3) / 4.0;
    }
    for (int y = 0; y < 180; y++)
        for (int x = 0; x < 240; x++) {
            vec dir = { (x - 120) / 160.0, (y - 90) / 160.0, 1 };
            vec c = trace(s, 9, (vec){ 0, 0, 0 }, scale(dir, 1 / sqrt(dot(dir, dir))), 4);
            sum += c.x + 2 * c.y + 3 * c.z;
        }
    return (uint32_t)(sum * 100);
}

typedef struct expr {
    char op;
    int value;
    struct expr *left, *right;
} expr;

typedef struct source {
    const char* at;
    expr* pool;
    int used;
} source;

static expr* make_expr(source* s, char op, int value, expr* left, expr* right) {
    expr* e = &s->pool[s->used++];
    e->op = op, e->value = value, e->left = left, e->right = right;
    return e;
}

static int precedence(char c) {
    switch (c) {
        case '|': return 1;
        case '&': return 2;
        case '<': case '>': return 3;
        case '+': case '-': return 4;
        case '*': case '/': case '%': return 5;
        default: return 0;
    }
}

static expr* parse_expr(source* s, int level) {
    expr* left;
    while (*s->at == ' ') s->at++;
    if (*s->at == '(') {
        s->at++;
        left = parse_expr(s, 1);
        while (*s->at != ')') s->at++;
        s->at++;
    } else if (*s->at >= 'a' && *s->at <= 'z') {
        left = make_expr(s, 'v', *s->at++ - 'a', NULL, NULL);
    } else {
        int n = 0;
        while (*s->at >= '0' && *s->at <= '9') n = n * 10 + (*s->at++ - '0');
        left = make_expr(s, 'n', n, NULL, NULL);
    }
    for (;;) {
        char op;
        int p;
        while (*s->at == ' ') s->at++;
        op = *s->at, p = precedence(op);
        if (p < level || p == 0) return left;
        s->at++;
        left = make_expr(s, op, 0, left, parse_expr(s, p + 1));
    }
}

static expr* fold_expr(expr* e) {
    if (!e->left) return e;
    e->left = fold_expr(e->left), e->right = fold_expr(e->right);
    if (e->left->op == 'n' && e->right->op == 'n' && (e->op == '+' || e->op == '*')) {
        e->value = e->op == '+' ? e->left->value + e->right->value : (int)((unsigned)e->left->value * (unsigned)e->right->value);
        e->op = 'n', e->left = e->right = NULL;
    }
    return e;
}

static int emit_expr(const expr* e, int* code, int at) {
    if (e->op == 'n' || e->op == 'v') {
        code[at++] = e->op, code[at++] = e->value;
        return at;
    }
    at = emit_expr(e->right, code, emit_expr(e->left, code, at));
    code[at++] = e->op;
    return at;
}

static int eval_code(const int* code, int len, const int* vars) {
    int stack[128], sp = 0;
    for (int at = 0; at < len;) {
        int op = code[at++], x, y;
        if (op == 'n') { stack[sp++] = code[at++]; continue; }
        if (op == 'v') { stack[sp++] = vars[code[at++]]; continue; }
        y = stack[--sp], x = stack[sp - 1];
        switch (op) {
            case '|': x |= y; break;
            case '&': x &= y; break;
            case '<': x = x < y; break;
            case '>': x = x > y; break;
            case '+': x = (int)((unsigned)x + (unsigned)y); break;
            case '-': x = (int)((unsigned)x - (unsigned)y); break;
            case '*': x = (int)((unsigned)x * (unsigned)y); break;
            case '/': x = y > 0 ? x / y : x; break;
            default: x = y > 0 ? x % y : 0; break;
        }
        stack[sp - 1] = x;
    }
    return stack[0];
}

static char* make_source(char* p, int depth) {
    uint32_t r = rng();
    if (depth == 0 || r % 7 == 0) {
        if (r & 256) *p++ = (char)('a' + (r >> 10) % 26);
        else *p++ = (char)('1' + (r >> 10) % 9), *p++ = (char)('0' + (r >> 14) % 10);
        return p;
    }
    if (r & 512) *p++ = '(';
    p = make_source(p, depth - 1);
    *p++ = ' ', *p++ = "|&<>+-*/%+*+-"[(r >> 10) % 13], *p++ = ' ';
    p = make_source(p, depth - 1);
    if (r & 512) *p++ = ')';
    return p;
}

static uint32_t run_compile(void) {
    static char text[1 << 14];
    static expr pool[1 << 13];
    static int code[1 << 14];
    int vars[26];
    uint32_t h = 0;
    for (int i = 0; i < 26; i++) vars[i] = (int)(rng() % 1000);
    for (int round = 0; round < 1200; round++) {
        source s = { text, pool, 0 };
        int len;
        *make_source(text, 9) = 0;
        len = emit_expr(fold_expr(parse_expr(&s, 1)), code, 0);
        for (int i = 0; i < 4; i++) vars[i]++, h = h * 31 + (uint32_t)eval_code(code, len, vars);
    }
    return h;
}

static uint32_t run_paths(void) {
    enum { W = 220, H = 160 };
    static uint8_t cost[W * H];
    static uint32_t dist[W * H];
    static struct {
        uint32_t key, node;
    } heap[W * H * 4];
    uint32_t sum = 0;
    for (int i = 0; i < W * H; i++) cost[i] = (uint8_t)(1 + rng() % 9);
    for (int round = 0; round < 6; round++) {
        uint32_t size = 0, start = rng() % (W * H);
        memset(dist, 255, sizeof(dist));
        dist[start] = 0, heap[size].key = 0, heap[size++].node = start;
        while (size > 0) {
            uint32_t key = heap[0].key, node = heap[0].node, at = 0, last_key = heap[--size].key, last = heap[size].node;
            for (;;) {
                uint32_t child = at * 2 + 1;
                if (child >= size) break;
                if (child + 1 < size && heap[child + 1].key < heap[child].key) child++;
                if (heap[child].key >= last_key) break;
                heap[at] = heap[child], at = child;
            }
            heap[at].key = last_key, heap[at].node = last;
            if (key > dist[node]) continue;
            for (int side = 0; side < 4; side++) {
                uint32_t x = node % W, y = node / W, next, d;
                if ((side == 0 && x == 0) || (side == 1 && x == W - 1) || (side == 2 && y == 0) || (side == 3 && y == H - 1)) continue;
                next = side == 0 ? node - 1 : side == 1 ? node + 1 : side == 2 ? node - W : node + W;
                d = key + cost[next];
                if (d >= dist[next]) continue;
                dist[next] = d;
                for (at = size++; at > 0 && heap[(at - 1) / 2].key > d; at = (at - 1) / 2) heap[at] = heap[(at - 1) / 2];
                heap[at].key = d, heap[at].node = next;
            }
        }
        for (int i = 0; i < W * H; i += 7) sum += dist[i];
    }
    return sum;
}

static uint32_t run_encode(void) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    enum { SIZE = 90000 };
    static uint32_t crc_table[256];
    static uint8_t reverse[256];
    uint8_t* in = malloc(SIZE);
    uint8_t* back = malloc(SIZE + 4);
    char* out = malloc(SIZE * 2);
    uint32_t crc = 0;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
    for (int i = 0; i < 64; i++) reverse[(uint8_t)digits[i]] = (uint8_t)i;
    for (int i = 0; i < SIZE; i++) in[i] = (uint8_t)rng();
    for (int round = 0; round < 25; round++) {
        size_t len = 0, n = 0;
        for (size_t i = 0; i + 2 < SIZE; i += 3) {
            uint32_t v = (uint32_t)in[i] << 16 | (uint32_t)in[i + 1] << 8 | in[i + 2];
            out[len++] = digits[v >> 18], out[len++] = digits[(v >> 12) & 63];
            out[len++] = digits[(v >> 6) & 63], out[len++] = digits[v & 63];
        }
        for (size_t i = 0; i < len; i += 4) {
            uint32_t v = (uint32_t)reverse[(uint8_t)out[i]] << 18 | (uint32_t)reverse[(uint8_t)out[i + 1]] << 12 |
                         (uint32_t)reverse[(uint8_t)out[i + 2]] << 6 | reverse[(uint8_t)out[i + 3]];
            back[n++] = (uint8_t)(v >> 16), back[n++] = (uint8_t)(v >> 8), back[n++] = (uint8_t)v;
        }
        for (size_t i = 0; i < n; i++) crc = crc_table[(crc ^ back[i]) & 255] ^ (crc >> 8);
        in[round] ^= (uint8_t)crc;
    }
    return crc;
}

int main(int argc, char** argv) {
    static const struct {
        const char* name;
        uint32_t (*run)(void);
    } programs[] = { { "huffman", run_huffman }, { "rays", run_rays }, { "compile", run_compile },
                     { "paths", run_paths },     { "encode", run_encode } };
    for (size_t i = 0; i < sizeof(programs) / sizeof(programs[0]); i++)
        if (argc > 1 && strcmp(argv[1], programs[i].name) == 0) printf("%s %u\n", argv[1], programs[i].run());
    return 0;
}
