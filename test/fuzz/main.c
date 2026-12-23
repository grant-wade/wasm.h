#include "exec.h"
#include "gen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Sites of a module to leave out, as fuzz_generate takes them. */
typedef struct drops_t {
    uint8_t* sites;
    uint32_t count;
} drops_t;

static void* read_file(const char* path, size_t* size) {
    FILE* file = fopen(path, "rb");
    uint8_t* data = (uint8_t*)malloc(1u << 20);

    if (!file || !data) {
        fprintf(stderr, "cannot read %s\n", path);
        exit(2);
    }
    *size = fread(data, 1, 1u << 20, file);
    fclose(file);
    return data;
}

static void write_file(const char* path, const void* data, size_t size) {
    FILE* file = fopen(path, "wb");

    if (!file || fwrite(data, 1, size, file) != size || fclose(file) != 0) {
        fprintf(stderr, "cannot write %s\n", path);
        exit(2);
    }
}

/* Reads text, a seed or the path of an input of the libFuzzer target. */
static fuzz_source_t read_source(const char* text) {
    fuzz_source_t source = { NULL, 0, 0 };
    char* end;

    source.seed = strtoull(text, &end, 10);
    if (*end != '\0') source.data = (const uint8_t*)read_file(text, &source.size);
    return source;
}

/* Generates and checks a module; returns whether there is a difference, whose report it prints if is_loud. */
static int fails(const fuzz_source_t* source, const drops_t* drops, int is_loud) {
    fuzz_module_t module;
    fuzz_result_t result;
    int is_failure;

    fuzz_generate(source, drops->sites, drops->count, &module);
    fuzz_check(module.bytes, module.size, 1, &result);
    is_failure = result.report != NULL;
    if (is_failure && is_loud) fputs(result.report, stdout);
    free(result.report);
    free(module.bytes);
    return is_failure;
}

/* As fails, in another process, in which the module may crash. */
static int fails_apart(const char* program, const char* source, const drops_t* drops, const char* path) {
    char command[2048];

    write_file(path, drops->sites, drops->count);
    if (snprintf(command, sizeof(command), "%s check %s %s > %s.log 2>&1", program, source, path, path) >=
        (int)sizeof(command))
        exit(2);
    return system(command) != 0;
}

/* Leaves out as much of a failing module as it can, and writes the rest to path. */
static int shrink(const char* program, const char* text, const char* path) {
    fuzz_source_t source = read_source(text);
    fuzz_module_t module;
    drops_t drops;
    char drops_path[1024];
    uint32_t size;
    uint32_t kept = 0;
    uint32_t i;
    int is_crash;

    snprintf(drops_path, sizeof(drops_path), "%s.drops", path);
    fuzz_generate(&source, NULL, 0, &module);
    free(module.bytes);
    drops.count = module.num_sites;
    drops.sites = (uint8_t*)calloc(drops.count, 1);
    if (!drops.sites) exit(2);
    if (!fails_apart(program, text, &drops, drops_path)) {
        printf("%s does not fail\n", text);
        return 1;
    }
    {
        size_t length;
        char* log;
        char log_path[1100];

        snprintf(log_path, sizeof(log_path), "%s.log", drops_path);
        log = (char*)read_file(log_path, &length);
        is_crash = length < 6u || memcmp(log + length - 6u, "fails\n", 6) != 0;
        free(log);
    }
    for (size = drops.count / 2u + 1u;; size /= 2u) {
        uint32_t changed = 0;

        for (i = 0; i < drops.count; i += size) {
            uint32_t n = drops.count - i < size ? drops.count - i : size;
            uint8_t* before = (uint8_t*)malloc(n);

            if (!before) exit(2);
            memcpy(before, drops.sites + i, n);
            memset(drops.sites + i, 1, n);
            if (memcmp(before, drops.sites + i, n) != 0) {
                if (is_crash ? fails_apart(program, text, &drops, drops_path) : fails(&source, &drops, 0))
                    changed = 1;
                else
                    memcpy(drops.sites + i, before, n);
            }
            free(before);
        }
        if (size == 1u && !changed) break;
        if (size == 1u) size = 2u;
    }
    for (i = 0; i < drops.count; i++) kept += !drops.sites[i];
    write_file(drops_path, drops.sites, drops.count);
    fuzz_generate(&source, drops.sites, drops.count, &module);
    write_file(path, module.bytes, module.size);
    printf("%u of %u sites left, %u bytes in %s\n", (unsigned)kept, (unsigned)drops.count, (unsigned)module.size, path);
    if (!is_crash) (void)fails(&source, &drops, 1);
    free(module.bytes);
    free(drops.sites);
    return 0;
}

/* Checks the modules of count seeds from first up; prints a line for each if is_digest, else what fails. */
static int run(uint64_t first, uint64_t count, int is_digest) {
    uint64_t calls = 0;
    uint64_t traps = 0;
    uint64_t bytes = 0;
    uint64_t cut = 0;
    uint64_t failures = 0;
    uint64_t i;

    for (i = first; i < first + count; i++) {
        fuzz_source_t source = { NULL, 0, 0 };
        fuzz_module_t module;
        fuzz_result_t result;

        source.seed = i;
        fuzz_generate(&source, NULL, 0, &module);
        fuzz_check(module.bytes, module.size, 1, &result);
        if (is_digest) printf("%llu %016llx\n", (unsigned long long)i, (unsigned long long)result.digest);
        if (result.report) printf("seed %llu fails\n%s\n", (unsigned long long)i, result.report);
        if (is_digest || result.report) fflush(stdout);
        failures += result.report != NULL;
        calls += result.num_calls;
        traps += result.num_traps;
        cut += result.is_cut_short != 0;
        bytes += module.size;
        free(result.report);
        free(module.bytes);
    }
    fprintf(stderr, "%llu modules, %llu bytes, %llu calls, %llu traps, %llu cut short, %llu failures\n",
            (unsigned long long)count, (unsigned long long)bytes, (unsigned long long)calls, (unsigned long long)traps,
            (unsigned long long)cut, (unsigned long long)failures);
    return failures > 0;
}

/* Checks count modules in files. */
static int replay(int count, char** paths) {
    int failures = 0;
    int i;

    for (i = 0; i < count; i++) {
        fuzz_result_t result;
        size_t size;
        void* bytes = read_file(paths[i], &size);

        fuzz_check((const uint8_t*)bytes, size, 0, &result);
        if (result.report) printf("%s fails\n%s\n", paths[i], result.report);
        printf("%s: %u calls\n", paths[i], (unsigned)result.num_calls);
        failures += result.report != NULL;
        free(result.report);
        free(bytes);
    }
    return failures > 0;
}

int main(int argc, char** argv) {
    const char* command = argc > 2 ? argv[1] : "";
    drops_t drops = { NULL, 0 };
    fuzz_source_t source;

    if ((strcmp(command, "run") == 0 || strcmp(command, "digest") == 0) && argc == 4)
        return run(strtoull(argv[2], NULL, 10), strtoull(argv[3], NULL, 10), command[0] == 'd');
    if (strcmp(command, "replay") == 0) return replay(argc - 2, argv + 2);
    if (strcmp(command, "shrink") == 0 && argc == 4) return shrink(argv[0], argv[2], argv[3]);
    if ((strcmp(command, "check") == 0 && argc <= 4) || (strcmp(command, "write") == 0 && argc >= 4 && argc <= 5)) {
        int is_write = command[0] == 'w';
        const char* drops_path = argc == (is_write ? 5 : 4) ? argv[argc - 1] : NULL;
        size_t size = 0;

        source = read_source(argv[2]);
        if (drops_path) drops.sites = (uint8_t*)read_file(drops_path, &size);
        drops.count = (uint32_t)size;
        if (is_write) {
            fuzz_module_t module;

            fuzz_generate(&source, drops.sites, drops.count, &module);
            write_file(argv[3], module.bytes, module.size);
            return 0;
        }
        if (!fails(&source, &drops, 1)) return 0;
        puts("fails");
        return 1;
    }
    fprintf(
        stderr,
        "usage: %s COMMAND\n"
        "  run FIRST COUNT             check the modules of COUNT seeds\n"
        "  digest FIRST COUNT          likewise, printing a line for each\n"
        "  check SOURCE [DROPS]        check the module of SOURCE, a seed or a file with an input of wasm_gen_fuzzer\n"
        "  write SOURCE FILE [DROPS]   write that module to FILE\n"
        "  shrink SOURCE FILE          write a smaller module that fails to FILE, and what it leaves out to "
        "FILE.drops\n"
        "  replay FILE...              check the modules in files\n",
        argv[0]);
    return 2;
}
