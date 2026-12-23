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

int main(int argc, char** argv) {
    static const struct {
        const char* name;
        uint32_t (*run)(void);
    } programs[] = { { "sha256", run_sha256 }, { "sort", run_sort },     { "hash", run_hash },
                     { "matmul", run_matmul }, { "nbody", run_nbody },   { "lz", run_lz },
                     { "vm", run_vm },         { "mandel", run_mandel }, { "queens", run_queens } };
    for (size_t i = 0; i < sizeof(programs) / sizeof(programs[0]); i++)
        if (argc > 1 && strcmp(argv[1], programs[i].name) == 0) printf("%s %u\n", argv[1], programs[i].run());
    return 0;
}
