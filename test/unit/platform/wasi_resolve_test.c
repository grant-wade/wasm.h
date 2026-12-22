#include "../support.h"

#ifdef WASM_TEST_MODULAR
#include "../../../src/platform/wasi_resolve.h"
#include "../../../src/platform/wasi_state.h"
#endif

#if WASM_ENABLE_PLATFORM && WASM__PLATFORM_POSIX
/* A directory "box" to preopen inside "outer", which also holds "secret.txt". */
typedef struct wasm_test_box_t {
    char outer[128];
    char box[160];
    const wasm__wasi_fd_entry_t* entry;
} wasm_test_box_t;

static void wasm_test_box_command(test_ctx* t, const wasm_test_box_t* box, const char* command) {
    char line[1536];

    snprintf(line, sizeof(line), "cd '%s' && %s", box->outer, command);
    CHECK_MSG(t, system(line) == 0, "%s", line);
}

static const wasm__wasi_fd_entry_t* wasm_test_box_preopen(test_ctx* t, wasm_runtime_t* rt, const char* host_path) {
    uint32_t fd;

    WASM_CHECK_OK(t, wasm__wasi_state_preopen_dir(rt, host_path, "/"));
    for (fd = 3u; fd < WASM__WASI_MAX_FDS; fd++) {
        const wasm__wasi_fd_entry_t* entry = wasm__wasi_fd_entry(rt, fd);

        if (entry && strcmp(entry->host_path, host_path) == 0) return entry;
    }
    return NULL;
}

static void wasm_test_box_make(test_ctx* t, wasm_runtime_t* rt, wasm_test_box_t* box, const char* name) {
    snprintf(box->outer, sizeof(box->outer), "/tmp/wasm_test_resolve_%s_%ld", name, (long)getpid());
    snprintf(box->box, sizeof(box->box), "%s/box", box->outer);
    CHECK_MSG(t, mkdir(box->outer, 0700) == 0, "mkdir %s failed", box->outer);
    CHECK_MSG(t, mkdir(box->box, 0700) == 0, "mkdir %s failed", box->box);
    wasm_test_box_command(t, box, "echo secret > secret.txt && mkdir box/d box/d/e && echo top > box/top.txt && "
                                  "echo in > box/d/in.txt");
    WASM_CHECK_OK(t, wasm__wasi_state_ensure(rt));
    box->entry = wasm_test_box_preopen(t, rt, box->box);
    CHECK_MSG(t, box->entry != NULL, "%s", "no preopen");
}

static void wasm_test_box_remove(test_ctx* t, const wasm_test_box_t* box) {
    char line[256];

    snprintf(line, sizeof(line), "rm -rf '%s'", box->outer);
    CHECK_MSG(t, system(line) == 0, "%s", line);
}

/* Resolves path and checks the errno and, on success, that it leads to the file at `expected` beneath the box, or to
 * a missing file or link when expected is NULL. */
static void wasm_test_box_check(test_ctx* t, wasm_runtime_t* rt, const wasm_test_box_t* box, const char* path, int follow,
                                uint32_t expected_errno, const char* expected) {
    wasm__wasi_target_t target;
    uint32_t result = wasm__wasi_resolve(rt, box->entry, path, follow, &target);

    CHECK_MSG(t, result == expected_errno, "%s (follow %d): expected errno %u, got %u", path, follow, expected_errno,
              result);
    if (result == WASM__WASI_ERRNO_SUCCESS && expected) {
        char full[512];
        struct stat want;
        struct stat got;

        snprintf(full, sizeof(full), "%s/%s", box->box, expected);
        CHECK_MSG(t, lstat(full, &want) == 0, "lstat %s failed", full);
        CHECK_MSG(t, fstatat(target.dir_fd, target.name, &got, AT_SYMLINK_NOFOLLOW) == 0, "%s leads nowhere", path);
        CHECK_MSG(t, want.st_dev == got.st_dev && want.st_ino == got.st_ino, "%s does not lead to %s", path, expected);
    }
    wasm__wasi_target_release(rt, &target);
}

TEST(test_wasi_resolve_keeps_paths_beneath_their_directory) {
    wasm_runtime_t rt;
    wasm_test_box_t box;
    char command[1024];
    int first_free;
    int last_free;

    wasm_init(&rt);
    wasm_test_box_make(t, &rt, &box, "beneath");
    snprintf(command, sizeof(command),
             "ln -s .. box/d/up && ln -s ../.. box/d/e/top && ln -s ../secret.txt box/out && ln -s ../missing box/dangle && "
             "ln -s d/up box/via && ln -s '%s/secret.txt' box/abs_out && ln -s '%s/d' box/abs_in && "
             "ln -s '%s/d/up/../secret.txt' box/abs_up && ln -s ../../box_sibling box/sibling && "
             "ln -s loop box/loop && ln -s in.txt box/d/to_in && ln -s .. box/moved && "
             "mkdir box/search && echo x > box/search/file && chmod 311 box/search",
             box.outer, box.box, box.box);
    wasm_test_box_command(t, &box, command);
    if (box.entry) {
        first_free = dup(0);
        (void)close(first_free);

        wasm_test_box_check(t, &rt, &box, "top.txt", 1, WASM__WASI_ERRNO_SUCCESS, "top.txt");
        wasm_test_box_check(t, &rt, &box, "d/./e//..///in.txt", 1, WASM__WASI_ERRNO_SUCCESS, "d/in.txt");
        wasm_test_box_check(t, &rt, &box, "d/up/top.txt", 1, WASM__WASI_ERRNO_SUCCESS, "top.txt");
        wasm_test_box_check(t, &rt, &box, "d/e/top/d/up/d/to_in", 1, WASM__WASI_ERRNO_SUCCESS, "d/in.txt");
        wasm_test_box_check(t, &rt, &box, "via/d/in.txt", 1, WASM__WASI_ERRNO_SUCCESS, "d/in.txt");
        wasm_test_box_check(t, &rt, &box, "abs_in/in.txt", 1, WASM__WASI_ERRNO_SUCCESS, "d/in.txt");
        wasm_test_box_check(t, &rt, &box, "d/up/.", 1, WASM__WASI_ERRNO_SUCCESS, ".");
        wasm_test_box_check(t, &rt, &box, "d/to_in", 0, WASM__WASI_ERRNO_SUCCESS, "d/to_in");
        wasm_test_box_check(t, &rt, &box, "search/file", 1, WASM__WASI_ERRNO_SUCCESS, "search/file");
        wasm_test_box_check(t, &rt, &box, "d/new", 1, WASM__WASI_ERRNO_SUCCESS, NULL);
        wasm_test_box_check(t, &rt, &box, "out", 0, WASM__WASI_ERRNO_SUCCESS, "out");

        wasm_test_box_check(t, &rt, &box, "..", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "/etc/hosts", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "d/up/../secret.txt", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "d/up/../secret.txt", 0, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "d/up/..", 0, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "d/e/top/../secret.txt", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "via/../secret.txt", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "moved/secret.txt", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "moved/", 0, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "out", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "dangle", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "sibling", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "abs_out", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        wasm_test_box_check(t, &rt, &box, "abs_up", 1, WASM__WASI_ERRNO_SUCCESS, NULL);

        wasm_test_box_check(t, &rt, &box, "", 1, WASM__WASI_ERRNO_NOENT, NULL);
        wasm_test_box_check(t, &rt, &box, "missing/../top.txt", 1, WASM__WASI_ERRNO_NOENT, NULL);
        wasm_test_box_check(t, &rt, &box, "top.txt/../top.txt", 1, WASM__WASI_ERRNO_NOTDIR, NULL);
        wasm_test_box_check(t, &rt, &box, "loop", 1, WASM__WASI_ERRNO_LOOP, NULL);
        wasm_test_box_check(t, &rt, &box, "loop/x", 0, WASM__WASI_ERRNO_LOOP, NULL);

        last_free = dup(0);
        (void)close(last_free);
        WASM_CHECK_I32(t, last_free, first_free);
    }
    wasm_test_box_command(t, &box, "chmod 755 box/search");
    wasm_test_box_remove(t, &box);
    wasm_destroy(&rt);
}

TEST(test_wasi_resolve_limits_absolute_links_to_preopens_with_the_same_rights) {
    wasm_runtime_t rt;
    wasm_test_box_t box;
    wasm__wasi_fd_entry_t* other;
    char command[1024];
    char path[256];

    wasm_init(&rt);
    wasm_test_box_make(t, &rt, &box, "rights");
    snprintf(command, sizeof(command), "mkdir other && echo x > other/file && ln -s '%s/other/file' box/link", box.outer);
    wasm_test_box_command(t, &box, command);
    snprintf(path, sizeof(path), "%s/other", box.outer);
    if (box.entry) {
        wasm_test_box_check(t, &rt, &box, "link", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        other = (wasm__wasi_fd_entry_t*)wasm_test_box_preopen(t, &rt, path);
        if (other) {
            wasm_test_box_check(t, &rt, &box, "link", 1, WASM__WASI_ERRNO_SUCCESS, "../other/file");
            other->rights_inheriting &= ~WASM__WASI_RIGHT_FD_WRITE;
            wasm_test_box_check(t, &rt, &box, "link", 1, WASM__WASI_ERRNO_NOTCAPABLE, NULL);
        }
    }
    wasm_test_box_remove(t, &box);
    wasm_destroy(&rt);
}

TEST(test_wasi_target_check_dir_after_a_trailing_slash) {
    static const struct {
        const char* path;
        uint32_t result;
    } cases[] = {
        { "top.txt", WASM__WASI_ERRNO_SUCCESS }, { "top.txt/", WASM__WASI_ERRNO_NOTDIR },
        { "d/", WASM__WASI_ERRNO_SUCCESS },      { "d///", WASM__WASI_ERRNO_SUCCESS },
        { "missing/", WASM__WASI_ERRNO_NOENT },
    };
    wasm_runtime_t rt;
    wasm_test_box_t box;
    size_t i;

    wasm_init(&rt);
    wasm_test_box_make(t, &rt, &box, "slash");
    for (i = 0; box.entry && i < sizeof(cases) / sizeof(cases[0]); i++) {
        wasm__wasi_target_t target;
        uint32_t result = wasm__wasi_resolve(&rt, box.entry, cases[i].path, 0, &target);

        CHECK_MSG(t, result == WASM__WASI_ERRNO_SUCCESS, "resolving %s gave %u", cases[i].path, result);
        if (result == WASM__WASI_ERRNO_SUCCESS) {
            result = wasm__wasi_target_check_dir(&target);
            CHECK_MSG(t, result == cases[i].result, "%s: expected %u, got %u", cases[i].path, cases[i].result, result);
        }
        wasm__wasi_target_release(&rt, &target);
    }
    wasm_test_box_remove(t, &box);
    wasm_destroy(&rt);
}

static const test_case platform_wasi_resolve_cases[] = {
    { "WASI: a path never leads out of its directory, through links or ..",
      test_wasi_resolve_keeps_paths_beneath_their_directory },
    { "WASI: absolute links lead only into preopens with the same rights",
      test_wasi_resolve_limits_absolute_links_to_preopens_with_the_same_rights },
    { "WASI: a path ending in a slash must name a directory", test_wasi_target_check_dir_after_a_trailing_slash },
};
const test_suite platform_wasi_resolve_suite = { "platform.wasi_resolve", platform_wasi_resolve_cases,
                                                 COUNTOF(platform_wasi_resolve_cases) };
#else
const test_suite platform_wasi_resolve_suite = { "platform.wasi_resolve", NULL, 0 };
#endif
