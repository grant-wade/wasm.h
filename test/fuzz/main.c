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

typedef struct text_t {
    char* data;
    size_t size;
} text_t;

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

/* Generates and checks a module, printing what its calls do if is_loud and any difference; returns whether there is one. */
static int fails(const fuzz_source_t* source, const drops_t* drops, int is_loud) {
    fuzz_module_t module;
    fuzz_result_t result;
    int is_failure;

    fuzz_generate(source, drops->sites, drops->count, &module);
    fuzz_check(module.bytes, module.size, 1, &result);
    is_failure = result.report != NULL;
    if (is_loud && result.log) fputs(result.log, stdout);
    if (is_failure) fputs(result.report, stdout);
    fuzz_result_free(&result);
    free(module.bytes);
    return is_failure;
}

/* Runs command log of program, a build of this one, on a module; returns whether it fails, and its output in *log. */
static int log_apart(const char* program, const char* source, const char* drops_path, text_t* log) {
    char path[1100];
    char command[4096];
    int status;

    snprintf(path, sizeof(path), "%s.log", drops_path);
    if (snprintf(command, sizeof(command), "%s log %s %s > %s", program, source, drops_path, path) >=
        (int)sizeof(command))
        exit(2);
    status = system(command);
    log->data = (char*)read_file(path, &log->size);
    remove(path);
    return status != 0;
}

/* Returns whether a module fails or crashes program or, if other is not NULL, whether the two do different things. */
static int fails_apart(const char* program, const char* other, const char* source, const drops_t* drops,
                       const char* drops_path) {
    text_t log = { NULL, 0 };
    text_t other_log = { NULL, 0 };
    int is_failure;

    write_file(drops_path, drops->sites, drops->count);
    is_failure = log_apart(program, source, drops_path, &log);
    if (other) {
        is_failure = log_apart(other, source, drops_path, &other_log) != is_failure || log.size != other_log.size ||
                     memcmp(log.data, other_log.data, log.size) != 0;
    }
    free(log.data);
    free(other_log.data);
    return is_failure;
}

/* Leaves out as much as it can of a module for which fails_apart returns 1, and writes the rest to path. */
static int shrink(const char* program, const char* text, const char* path, const char* other) {
    fuzz_source_t source = read_source(text);
    fuzz_module_t module;
    drops_t drops;
    char drops_path[1024];
    uint32_t size;
    uint32_t kept = 0;
    uint32_t i;

    snprintf(drops_path, sizeof(drops_path), "%s.drops", path);
    fuzz_generate(&source, NULL, 0, &module);
    free(module.bytes);
    drops.count = module.num_sites;
    drops.sites = (uint8_t*)calloc(drops.count, 1);
    if (!drops.sites) exit(2);
    if (!fails_apart(program, other, text, &drops, drops_path)) {
        printf("%s does not fail\n", text);
        return 1;
    }
    for (size = drops.count / 2u + 1u; size > 0; size /= 2u) {
        int is_changed = 0;

        for (i = 0; i < drops.count; i += size) {
            uint32_t n = drops.count - i < size ? drops.count - i : size;
            uint8_t* before = (uint8_t*)malloc(n);

            if (!before) exit(2);
            memcpy(before, drops.sites + i, n);
            memset(drops.sites + i, 1, n);
            if (memcmp(before, drops.sites + i, n) != 0) {
                if (fails_apart(program, other, text, &drops, drops_path))
                    is_changed = 1;
                else
                    memcpy(drops.sites + i, before, n);
            }
            free(before);
        }
        if (size == 1u && is_changed) size = 2u;
    }
    for (i = 0; i < drops.count; i++) kept += !drops.sites[i];
    write_file(drops_path, drops.sites, drops.count);
    fuzz_generate(&source, drops.sites, drops.count, &module);
    write_file(path, module.bytes, module.size);
    printf("%u of %u sites left, %u bytes in %s\n", (unsigned)kept, (unsigned)drops.count, (unsigned)module.size, path);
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
        fuzz_result_free(&result);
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
        fuzz_result_free(&result);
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
    if (strcmp(command, "shrink") == 0 && (argc == 4 || argc == 5))
        return shrink(argv[0], argv[2], argv[3], argc == 5 ? argv[4] : NULL);
    if (((strcmp(command, "check") == 0 || strcmp(command, "log") == 0) && argc <= 4) ||
        (strcmp(command, "write") == 0 && argc >= 4 && argc <= 5)) {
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
        if (!fails(&source, &drops, command[0] == 'l')) return 0;
        puts("fails");
        return 1;
    }
    fprintf(
        stderr,
        "usage: %s COMMAND\n"
        "  run FIRST COUNT             check the modules of COUNT seeds\n"
        "  digest FIRST COUNT          likewise, printing a line for each\n"
        "  check SOURCE [DROPS]        check the module of SOURCE, a seed or a file with an input of wasm_gen_fuzzer\n"
        "  log SOURCE [DROPS]          likewise, printing what its calls do\n"
        "  write SOURCE FILE [DROPS]   write that module to FILE\n"
        "  shrink SOURCE FILE [OTHER]  write a smaller module that fails to FILE, and what it leaves out to "
        "FILE.drops;\n"
        "                              with OTHER, another build of this program, one for which their logs differ\n"
        "FILE.drops\n"
        "  replay FILE...              check the modules in files\n",
        argv[0]);
    return 2;
}
