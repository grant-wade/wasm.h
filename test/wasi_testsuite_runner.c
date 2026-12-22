#ifndef WASM_TEST_MODULAR
#define WASM_IMPL
#endif
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef WASM_TEST_MODULAR
#include "../src/wasm.h"
#else
#include "../wasm.h"
#endif

/* Runs one test of https://github.com/WebAssembly/wasi-testsuite as its doc/specification.md describes, for
 * specifications in the legacy form. */

typedef struct wasi_strings_t {
    char** items;
    uint32_t count;
} wasi_strings_t;

/* A test's JSON specification. */
typedef struct wasi_spec_t {
    wasi_strings_t args;
    wasi_strings_t env; /* NAME=value entries */
    char* root;
    char* expected_stdout; /* NULL when the output is not checked */
    int exit_code;
} wasi_spec_t;

static void fail(const char* what, const char* detail) {
    fprintf(stderr, "wasi_testsuite_runner: %s: %s\n", what, detail);
    exit(2);
}

static void* check_alloc(void* p) {
    if (!p) fail("allocation", "out of memory");
    return p;
}

static char* join(const char* a, const char* separator, const char* b) {
    size_t size = strlen(a) + strlen(separator) + strlen(b) + 1u;
    char* s = (char*)check_alloc(malloc(size));

    snprintf(s, size, "%s%s%s", a, separator, b);
    return s;
}

static void push_string(wasi_strings_t* strings, char* s) {
    strings->items = (char**)check_alloc(realloc(strings->items, (strings->count + 1u) * sizeof(char*)));
    strings->items[strings->count++] = s;
}

/* Returns the file's bytes followed by a NUL, or NULL when it cannot be opened. */
static char* read_file(const char* path, size_t* out_size) {
    FILE* f = fopen(path, "rb");
    char* data = NULL;
    size_t size = 0u;
    size_t capacity = 0u;

    if (!f) return NULL;
    for (;;) {
        size_t n;

        if (capacity - size < 2u) {
            capacity = capacity ? capacity * 2u : 65536u;
            data = (char*)check_alloc(realloc(data, capacity));
        }
        n = fread(data + size, 1u, capacity - size - 1u, f);
        if (n == 0u) break;
        size += n;
    }
    if (ferror(f)) fail("read", path);
    fclose(f);
    data[size] = '\0';
    if (out_size) *out_size = size;
    return data;
}

static char json_peek(const char** p) {
    while (**p == ' ' || **p == '\t' || **p == '\n' || **p == '\r') ++*p;
    return **p;
}

static void json_expect(const char** p, char c) {
    if (json_peek(p) != c) fail("malformed specification at", *p);
    ++*p;
}

static char* json_string(const char** p) {
    char* s;
    size_t len = 0u;

    json_expect(p, '"');
    s = (char*)check_alloc(malloc(strlen(*p) + 1u));
    while (**p && **p != '"') {
        char c = *(*p)++;

        if (c == '\\') {
            c = *(*p)++;
            switch (c) {
                case 'n':
                    c = '\n';
                    break;
                case 't':
                    c = '\t';
                    break;
                case 'r':
                    c = '\r';
                    break;
                case '"':
                case '\\':
                case '/':
                    break;
                default:
                    fail("unsupported escape before", *p);
            }
        }
        s[len++] = c;
    }
    json_expect(p, '"');
    s[len] = '\0';
    return s;
}

static void parse_spec(const char* text, wasi_spec_t* spec) {
    const char* p = text;

    json_expect(&p, '{');
    while (json_peek(&p) != '}') {
        char* key = json_string(&p);

        json_expect(&p, ':');
        json_peek(&p);
        if (strcmp(key, "args") == 0) {
            json_expect(&p, '[');
            while (json_peek(&p) != ']') {
                push_string(&spec->args, json_string(&p));
                if (json_peek(&p) == ',') ++p;
            }
            ++p;
        } else if (strcmp(key, "env") == 0) {
            json_expect(&p, '{');
            while (json_peek(&p) != '}') {
                char* name = json_string(&p);
                char* value;

                json_expect(&p, ':');
                value = json_string(&p);
                push_string(&spec->env, join(name, "=", value));
                free(name);
                free(value);
                if (json_peek(&p) == ',') ++p;
            }
            ++p;
        } else if (strcmp(key, "root") == 0) {
            spec->root = json_string(&p);
        } else if (strcmp(key, "stdout") == 0) {
            spec->expected_stdout = json_string(&p);
        } else if (strcmp(key, "exit_code") == 0) {
            char* end;

            spec->exit_code = (int)strtol(p, &end, 10);
            if (end == p) fail("malformed exit_code", p);
            p = end;
        } else {
            fail("unsupported specification key", key);
        }
        free(key);
        if (json_peek(&p) == ',') ++p;
    }
}

static void remove_tree(const char* path) {
    struct stat st;

    if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR* dir = opendir(path);
        struct dirent* entry;

        if (!dir) fail("opendir", path);
        while ((entry = readdir(dir)) != NULL) {
            char* child;

            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
            child = join(path, "/", entry->d_name);
            remove_tree(child);
            free(child);
        }
        closedir(dir);
        if (rmdir(path) != 0) fail("rmdir", path);
    } else if (unlink(path) != 0) {
        fail("unlink", path);
    }
}

static void make_dirs(const char* path) {
    char* copy = join(path, "", "");
    char* p;

    for (p = copy + 1; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        (void)mkdir(copy, 0755);
        *p = '/';
    }
    if (mkdir(copy, 0755) != 0 && errno != EEXIST) fail("mkdir", path);
    free(copy);
}

/* Copies the directories and regular files beneath from. */
static void copy_tree(const char* from, const char* to) {
    struct stat st;

    if (stat(from, &st) != 0) fail("stat", from);
    if (S_ISDIR(st.st_mode)) {
        DIR* dir = opendir(from);
        struct dirent* entry;

        if (!dir) fail("opendir", from);
        make_dirs(to);
        while ((entry = readdir(dir)) != NULL) {
            char* child_from;
            char* child_to;

            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
            child_from = join(from, "/", entry->d_name);
            child_to = join(to, "/", entry->d_name);
            copy_tree(child_from, child_to);
            free(child_from);
            free(child_to);
        }
        closedir(dir);
    } else {
        size_t size;
        char* data = read_file(from, &size);
        FILE* f = fopen(to, "wb");

        if (!data || !f || fwrite(data, 1u, size, f) != size || fclose(f) != 0) fail("copy", from);
        free(data);
    }
}

/* Runs the module's _start and returns its exit code, or -1 after a trap or load error. */
static int run_module(const char* path, const wasi_spec_t* spec, const char* root) {
    const char* base = strrchr(path, '/');
    wasi_strings_t argv = { NULL, 0u };
    wasm_runtime_t* rt = wasm_runtime_new(wasm_libc_allocator(), NULL);
    wasm_module_t* mod;
    wasm_error_t err;
    size_t size;
    char* bytes = read_file(path, &size);
    int exit_code = -1;
    uint32_t i;

    if (!rt) fail("wasm_runtime_new", path);
    if (!bytes) fail("read", path);
    push_string(&argv, join(base ? base + 1 : path, "", ""));
    for (i = 0; i < spec->args.count; i++) push_string(&argv, join(spec->args.items[i], "", ""));
    if (wasm_bind_wasi_stubs(rt) != WASM_OK ||
        wasm_wasi_set_args(rt, argv.count, (const char* const*)argv.items) != WASM_OK ||
        wasm_wasi_set_env(rt, spec->env.count, (const char* const*)spec->env.items) != WASM_OK ||
        (root && wasm_wasi_preopen_dir(rt, root, "/") != WASM_OK))
        fail("WASI setup", path);

    mod = wasm_load(rt, (const uint8_t*)bytes, size);
    err = mod ? wasm_call(mod, "_start", NULL, 0u, NULL, 0u) : wasm_runtime_last_error(rt);
    if (err == WASM_OK) {
        exit_code = 0;
    } else if (err == WASM_ERR_EXIT) {
        exit_code = wasm_runtime_exit_code(rt);
    } else {
        char trace[4096];

        trace[0] = '\0';
        fprintf(stderr, "%s: %s\n", mod ? "_start" : "load", wasm_runtime_error_message(rt));
        wasm_runtime_backtrace(rt, trace, sizeof(trace));
        fputs(trace, stderr);
    }
    if (mod) wasm_module_free(mod);
    wasm_runtime_free(rt);
    free(bytes);
    for (i = 0; i < argv.count; i++) free(argv.items[i]);
    free(argv.items);
    return exit_code;
}

int main(int argc, char** argv) {
    wasi_spec_t spec;
    const char* wasm;
    const char* scratch;
    char* spec_path;
    char* spec_text;
    char* stdout_path;
    char* output;
    char* root = NULL;
    size_t stem_len;
    int saved_stdout;
    int output_fd;
    int exit_code;
    int ok = 1;
    uint32_t i;

    if (argc != 3 || strlen(argv[1]) < 5u) {
        fprintf(stderr, "usage: %s <test.wasm> <scratch directory>\n", argv[0]);
        return 2;
    }
    wasm = argv[1];
    scratch = argv[2];
    memset(&spec, 0, sizeof(spec));

    spec_path = join(wasm, "", ".json");
    stem_len = strlen(wasm) - strlen(".wasm");
    memcpy(spec_path + stem_len, ".json", sizeof(".json"));
    spec_text = read_file(spec_path, NULL);
    if (spec_text) parse_spec(spec_text, &spec);

    remove_tree(scratch);
    make_dirs(scratch);
    if (spec.root) {
        const char* slash = strrchr(wasm, '/');
        char* dir = slash ? join(wasm, "", "") : join(".", "", "");
        char* from;

        if (slash) dir[slash - wasm] = '\0';
        from = join(dir, "/", spec.root);
        root = join(scratch, "/", "root");
        copy_tree(from, root);
        free(from);
        free(dir);
    }

    stdout_path = join(scratch, "/", "stdout");
    if (!freopen("/dev/null", "r", stdin)) fail("open", "/dev/null");
    fflush(stdout);
    saved_stdout = dup(STDOUT_FILENO);
    output_fd = open(stdout_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (saved_stdout < 0 || output_fd < 0 || dup2(output_fd, STDOUT_FILENO) < 0) fail("redirect", stdout_path);
    close(output_fd);
    exit_code = run_module(wasm, &spec, root);
    fflush(stdout);
    if (dup2(saved_stdout, STDOUT_FILENO) < 0) fail("restore", "stdout");
    close(saved_stdout);

    output = read_file(stdout_path, NULL);
    if (!output) fail("read", stdout_path);
    if (exit_code != spec.exit_code) {
        printf("exit code: expected %d, got %d\n", spec.exit_code, exit_code);
        ok = 0;
    }
    if (spec.expected_stdout && strcmp(output, spec.expected_stdout) != 0) {
        printf("stdout: expected \"%s\"\n", spec.expected_stdout);
        ok = 0;
    }
    if (!ok)
        printf("guest stdout:\n%s\n", output);
    else
        remove_tree(scratch);

    for (i = 0; i < spec.args.count; i++) free(spec.args.items[i]);
    for (i = 0; i < spec.env.count; i++) free(spec.env.items[i]);
    free(spec.args.items);
    free(spec.env.items);
    free(spec.root);
    free(spec.expected_stdout);
    free(spec_path);
    free(spec_text);
    free(stdout_path);
    free(output);
    free(root);
    return ok ? 0 : 1;
}
