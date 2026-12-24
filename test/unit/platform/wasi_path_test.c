#include "../support.h"

#ifdef WASM_TEST_MODULAR
#include "../../../src/platform/wasi_path.h"
#include "../../../src/platform/wasi_state.h"
#include "../../../src/portable.h"
#endif

#if WASM_ENABLE_PLATFORM
static uint32_t wasm_test_wasi_path_open(wasm_module_t* m, uint32_t dir_fd, const char* path,
                                         uint32_t oflags, uint32_t* out_fd) {
    wasm_value_t args[9];
    wasm_value_t result = wasm_i32(-1);
    uint8_t fd_bytes[4] = { 0 };
    size_t len = strlen(path);

    if (wasm_memory_write(m, 0, 256, path, len) != WASM_OK) return UINT32_MAX;
    args[0] = wasm_i32((int32_t)dir_fd);
    args[1] = wasm_i32(1);
    args[2] = wasm_i32(256);
    args[3] = wasm_i32((int32_t)len);
    args[4] = wasm_i32((int32_t)oflags);
    args[5] = wasm_i64((oflags & 0x2u) != 0u ? ~(int64_t)WASM__WASI_RIGHT_FD_WRITE : -1);
    args[6] = wasm_i64(-1);
    args[7] = wasm_i32(0);
    args[8] = wasm_i32(128);
    if (wasm__wasi_path_open(m, args, 9, &result, 1, NULL) != WASM_OK) return UINT32_MAX;
    if (out_fd && wasm_memory_read(m, 0, 128, fd_bytes, sizeof(fd_bytes)) == WASM_OK)
        *out_fd = wasm__load_le32(fd_bytes);
    return (uint32_t)result.of.i32;
}

static uint32_t wasm_test_wasi_symlink(wasm_module_t* m, uint32_t dir_fd, const char* target, const char* link) {
    wasm_value_t args[5];
    wasm_value_t result = wasm_i32(-1);
    size_t target_len = strlen(target);
    size_t link_len = strlen(link);

    if (wasm_memory_write(m, 0, 256, target, target_len) != WASM_OK) return UINT32_MAX;
    if (wasm_memory_write(m, 0, 512, link, link_len) != WASM_OK) return UINT32_MAX;
    args[0] = wasm_i32(256);
    args[1] = wasm_i32((int32_t)target_len);
    args[2] = wasm_i32((int32_t)dir_fd);
    args[3] = wasm_i32(512);
    args[4] = wasm_i32((int32_t)link_len);
    if (wasm__wasi_path_symlink(m, args, 5, &result, 1, NULL) != WASM_OK) return UINT32_MAX;
    return (uint32_t)result.of.i32;
}

static wasm_module_t* wasm_test_load_memory_module(test_ctx* t, wasm_runtime_t* rt) {
    wasm_builder_t mod = { 0 };
    wasm_builder_t sec = { 0 };
    wasm_module_t* m;

    emit_header(&mod);
    emit_leb128_u32(&sec, 1);
    emit_memory_type(&sec, 0, 0, 1u, 0u);
    emit_section(&mod, 5, sec.buf, sec.len);
    sec.len = 0;
    emit_leb128_u32(&sec, 1);
    emit_export_kind(&sec, "memory", 0x02, 0);
    emit_section(&mod, 7, sec.buf, sec.len);
    WASM_CHECK_OK(t, wasm_bind_wasi_stubs(rt));
    m = wasm_load(rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt->error_msg);
    if (m) WASM_CHECK_OK(t, wasm__wasi_state_ensure(rt));
    return m;
}

#if WASM__PLATFORM_WINDOWS
#define WASM_TEST_MKDIR(path) _mkdir(path)
#else
#define WASM_TEST_MKDIR(path) mkdir(path, 0700)
#endif

/* A directory "box" preopened as fd 3 inside "outer", which also holds "secret.txt". */
typedef struct wasm_test_wasi_jail_t {
    char outer[512];
    char box[540];
} wasm_test_wasi_jail_t;

static void wasm_test_wasi_jail_make(test_ctx* t, wasm_runtime_t* rt, wasm_test_wasi_jail_t* jail, const char* name) {
    char path[600];
    FILE* f;
#if WASM__PLATFORM_WINDOWS
    char temp[MAX_PATH + 1];
    DWORD len = GetTempPathA((DWORD)sizeof(temp), temp);

    CHECK_MSG(t, len > 0u && len < sizeof(temp), "%s", "GetTempPath failed");
    snprintf(jail->outer, sizeof(jail->outer), "%swasm_test_jail_%s_%lu", temp, name, (unsigned long)GetCurrentProcessId());
#else
    snprintf(jail->outer, sizeof(jail->outer), "/tmp/wasm_test_jail_%s_%ld", name, (long)getpid());
#endif
    snprintf(jail->box, sizeof(jail->box), "%s/box", jail->outer);
    CHECK_MSG(t, WASM_TEST_MKDIR(jail->outer) == 0, "mkdir %s failed", jail->outer);
    CHECK_MSG(t, WASM_TEST_MKDIR(jail->box) == 0, "mkdir %s failed", jail->box);
    snprintf(path, sizeof(path), "%s/secret.txt", jail->outer);
    f = fopen(path, "w");
    CHECK_MSG(t, f != NULL, "fopen %s failed", path);
    if (f) fclose(f);
    WASM_CHECK_OK(t, wasm__wasi_state_preopen_dir(rt, jail->box, "/"));
}

static void wasm_test_wasi_jail_remove(test_ctx* t, const wasm_test_wasi_jail_t* jail) {
    char command[600];

#if WASM__PLATFORM_WINDOWS
    snprintf(command, sizeof(command), "rmdir /s /q \"%s\"", jail->outer);
#else
    snprintf(command, sizeof(command), "rm -rf '%s'", jail->outer);
#endif
    CHECK_MSG(t, system(command) == 0, "%s", command);
}

/* Whether the host can open the file `name` of the directory `base`. */
static int wasm_test_host_opens(const char* base, const char* name) {
    char path[640];
    FILE* f;

    snprintf(path, sizeof(path), "%s/%s", base, name);
    f = fopen(path, "r");
    if (f) fclose(f);
    return f != NULL;
}

/* Calls a WASI function that takes a directory descriptor and a path. */
static uint32_t wasm_test_wasi_path_op(wasm_module_t* m, wasm_host_func_t fn, uint32_t dir_fd, const char* path) {
    wasm_value_t args[3];
    wasm_value_t result = wasm_i32(-1);
    size_t len = strlen(path);

    if (wasm_memory_write(m, 0, 256, path, len) != WASM_OK) return UINT32_MAX;
    args[0] = wasm_i32((int32_t)dir_fd);
    args[1] = wasm_i32(256);
    args[2] = wasm_i32((int32_t)len);
    if (fn(m, args, 3, &result, 1, NULL) != WASM_OK) return UINT32_MAX;
    return (uint32_t)result.of.i32;
}

static uint32_t wasm_test_wasi_path_stat(wasm_module_t* m, uint32_t dir_fd, const char* path) {
    wasm_value_t args[5];
    wasm_value_t result = wasm_i32(-1);
    size_t len = strlen(path);

    if (wasm_memory_write(m, 0, 256, path, len) != WASM_OK) return UINT32_MAX;
    args[0] = wasm_i32((int32_t)dir_fd);
    args[1] = wasm_i32(1);
    args[2] = wasm_i32(256);
    args[3] = wasm_i32((int32_t)len);
    args[4] = wasm_i32(1024);
    if (wasm__wasi_path_filestat_get(m, args, 5, &result, 1, NULL) != WASM_OK) return UINT32_MAX;
    return (uint32_t)result.of.i32;
}

static uint32_t wasm_test_wasi_rename(wasm_module_t* m, uint32_t dir_fd, const char* old_path, const char* new_path) {
    wasm_value_t args[6];
    wasm_value_t result = wasm_i32(-1);
    size_t old_len = strlen(old_path);
    size_t new_len = strlen(new_path);

    if (wasm_memory_write(m, 0, 256, old_path, old_len) != WASM_OK) return UINT32_MAX;
    if (wasm_memory_write(m, 0, 512, new_path, new_len) != WASM_OK) return UINT32_MAX;
    args[0] = wasm_i32((int32_t)dir_fd);
    args[1] = wasm_i32(256);
    args[2] = wasm_i32((int32_t)old_len);
    args[3] = wasm_i32((int32_t)dir_fd);
    args[4] = wasm_i32(512);
    args[5] = wasm_i32((int32_t)new_len);
    if (wasm__wasi_path_rename(m, args, 6, &result, 1, NULL) != WASM_OK) return UINT32_MAX;
    return (uint32_t)result.of.i32;
}

static void wasm_test_host_write(test_ctx* t, const char* base, const char* name, const char* text) {
    char path[640];
    FILE* f;

    snprintf(path, sizeof(path), "%s/%s", base, name);
    f = fopen(path, "w");
    CHECK_MSG(t, f != NULL, "fopen %s failed", path);
    if (!f) return;
    CHECK_MSG(t, fputs(text, f) >= 0, "writing %s failed", path);
    fclose(f);
}

/* Whether the file `name` of the directory `base` holds exactly `text`. */
static int wasm_test_host_holds(const char* base, const char* name, const char* text) {
    char path[640];
    char buf[64];
    size_t len;
    FILE* f;

    snprintf(path, sizeof(path), "%s/%s", base, name);
    f = fopen(path, "r");
    if (!f) return 0;
    len = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    return len == strlen(text) && memcmp(buf, text, len) == 0;
}

/* Checks that no operation through `link`, which leads to the jail's outer directory, gets there. */
static void wasm_test_wasi_check_jailed(test_ctx* t, wasm_module_t* m, const wasm_test_wasi_jail_t* jail,
                                        const char* link) {
    const int32_t denied = (int32_t)WASM__WASI_ERRNO_NOTCAPABLE;
    char secret[64];
    char made[64];

    snprintf(secret, sizeof(secret), "%s/secret.txt", link);
    snprintf(made, sizeof(made), "%s/made", link);
    CHECK_MSG(t, wasm_test_host_opens(jail->box, secret), "%s does not lead out for the host", secret);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_open(m, 3u, secret, 0u, NULL), denied);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_open(m, 3u, made, 0x1u, NULL), denied);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_open(m, 3u, link, 0x2u, NULL), denied);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_stat(m, 3u, secret), denied);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_op(m, wasm__wasi_path_create_directory, 3u, made), denied);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_op(m, wasm__wasi_path_unlink_file, 3u, secret), denied);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, secret, "stolen"), denied);
    CHECK_MSG(t, wasm_test_host_opens(jail->outer, "secret.txt"), "%s", "the outer file is gone");
    CHECK_MSG(t, !wasm_test_host_opens(jail->outer, "made"), "%s", "a file was made outside");
}

/* Whether result is the failure of a Windows user without the right to make symbolic links; CI has it. */
static int wasm_test_cannot_symlink(test_ctx* t, uint32_t result) {
#if WASM__PLATFORM_WINDOWS
    if (result == WASM__WASI_ERRNO_PERM) {
        CHECK_MSG(t, getenv("CI") == NULL, "%s", "cannot make symbolic links");
        return 1;
    }
#endif
    WASM_CHECK_I32(t, (int32_t)result, (int32_t)WASM__WASI_ERRNO_SUCCESS);
    return result != WASM__WASI_ERRNO_SUCCESS;
}

TEST(test_wasi_links_a_guest_makes_and_moves_stay_beneath_the_preopen) {
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_test_wasi_jail_t jail;
    uint32_t result;

    wasm_init(&rt);
    m = wasm_test_load_memory_module(t, &rt);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    wasm_test_wasi_jail_make(t, &rt, &jail, "moved");
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_op(m, wasm__wasi_path_create_directory, 3u, "d"),
                   (int32_t)WASM__WASI_ERRNO_SUCCESS);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_open(m, 3u, "top.txt", 0x1u, NULL), (int32_t)WASM__WASI_ERRNO_SUCCESS);
    if (!wasm_test_cannot_symlink(t, wasm_test_wasi_symlink(m, 3u, "..", "d/l"))) {
        WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_open(m, 3u, "d/l/top.txt", 0u, NULL),
                       (int32_t)WASM__WASI_ERRNO_SUCCESS);
        result = wasm_test_wasi_path_open(m, 3u, "d/l/../secret.txt", 0u, NULL);
        CHECK_MSG(t, result != WASM__WASI_ERRNO_SUCCESS, "%s", "opened a file through a link and ..");
        WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "d/l", "l"), (int32_t)WASM__WASI_ERRNO_SUCCESS);
        wasm_test_wasi_check_jailed(t, m, &jail, "l");

        WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_symlink(m, 3u, "../missing", "d/dangle"),
                       (int32_t)WASM__WASI_ERRNO_SUCCESS);
        WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "d/dangle", "dangle"), (int32_t)WASM__WASI_ERRNO_SUCCESS);
        WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_open(m, 3u, "dangle", 0x1u, NULL),
                       (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);
        CHECK_MSG(t, !wasm_test_host_opens(jail.outer, "missing"), "%s", "a file was made through a dangling link");
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
    wasm_test_wasi_jail_remove(t, &jail);
}

TEST(test_wasi_path_rename_replaces_its_target) {
    const int32_t success = (int32_t)WASM__WASI_ERRNO_SUCCESS;
    static const char* const dirs[] = { "full", "empty", "parent", "parent/child" };
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_test_wasi_jail_t jail;
    uint32_t i;

    wasm_init(&rt);
    m = wasm_test_load_memory_module(t, &rt);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    wasm_test_wasi_jail_make(t, &rt, &jail, "rename");
    for (i = 0; i < COUNTOF(dirs); i++)
        WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_op(m, wasm__wasi_path_create_directory, 3u, dirs[i]), success);
    wasm_test_host_write(t, jail.box, "a", "moved");
    wasm_test_host_write(t, jail.box, "b", "replaced");
    wasm_test_host_write(t, jail.box, "full/f", "inside");

    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "a", "b"), success);
    CHECK_MSG(t, wasm_test_host_holds(jail.box, "b", "moved"), "%s", "the target was not replaced");
    CHECK_MSG(t, !wasm_test_host_opens(jail.box, "a"), "%s", "the source is still there");
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "b", "b"), success);
    CHECK_MSG(t, wasm_test_host_holds(jail.box, "b", "moved"), "%s", "a file renamed to itself changed");

    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "b", "empty"), (int32_t)WASM__WASI_ERRNO_ISDIR);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "empty", "b"), (int32_t)WASM__WASI_ERRNO_NOTDIR);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "missing", "b"), (int32_t)WASM__WASI_ERRNO_NOENT);
    CHECK_MSG(t, wasm_test_host_holds(jail.box, "b", "moved"), "%s", "a failed rename changed its target");

    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "empty", "full"), (int32_t)WASM__WASI_ERRNO_NOTEMPTY);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "empty", "empty"), success);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_stat(m, 3u, "empty"), success);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "full", "empty"), success);
    CHECK_MSG(t, wasm_test_host_holds(jail.box, "empty/f", "inside"), "%s", "the directory was not moved");
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_stat(m, 3u, "full"), (int32_t)WASM__WASI_ERRNO_NOENT);
    CHECK_MSG(t, wasm_test_wasi_rename(m, 3u, "parent", "parent/child") != WASM__WASI_ERRNO_SUCCESS, "%s",
              "moved a directory into itself");
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_stat(m, 3u, "parent/child"), success);

    if (!wasm_test_cannot_symlink(t, wasm_test_wasi_symlink(m, 3u, "empty", "link"))) {
        WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "b", "link"), success);
        CHECK_MSG(t, wasm_test_host_holds(jail.box, "link", "moved"), "%s", "the link was not replaced");
        CHECK_MSG(t, wasm_test_host_holds(jail.box, "empty/f", "inside"), "%s", "the target of the link changed");
    }
    wasm_module_free(m);
    wasm_destroy(&rt);
    wasm_test_wasi_jail_remove(t, &jail);
}

#if WASM__PLATFORM_WINDOWS
static void wasm_test_make_junction(test_ctx* t, const wasm_test_wasi_jail_t* jail, const char* name) {
    char command[1400];

    snprintf(command, sizeof(command), "cd /d \"%s\" && mklink /J \"%s\" \"%s\" >nul", jail->box, name, jail->outer);
    CHECK_MSG(t, system(command) == 0, "%s", command);
}

TEST(test_wasi_junctions_do_not_lead_out_of_the_preopen) {
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm_test_wasi_jail_t jail;
    wasm_value_t args[5];
    wasm_value_t result = wasm_i32(-1);
    uint32_t dir_fd = 0u;

    wasm_init(&rt);
    m = wasm_test_load_memory_module(t, &rt);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    wasm_test_wasi_jail_make(t, &rt, &jail, "junction");
    wasm_test_make_junction(t, &jail, "j");
    wasm_test_wasi_check_jailed(t, m, &jail, "j");

    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_op(m, wasm__wasi_path_create_directory, 3u, "d"),
                   (int32_t)WASM__WASI_ERRNO_SUCCESS);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_open(m, 3u, "d", 0x2u, &dir_fd), (int32_t)WASM__WASI_ERRNO_SUCCESS);
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_rename(m, 3u, "d", "old"), (int32_t)WASM__WASI_ERRNO_SUCCESS);
    wasm_test_make_junction(t, &jail, "d");
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_open(m, dir_fd, "secret.txt", 0u, NULL),
                   (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);
    args[0] = wasm_i32((int32_t)dir_fd);
    args[1] = wasm_i32(1024);
    args[2] = wasm_i32(512);
    args[3] = wasm_i64(0);
    args[4] = wasm_i32(128);
    WASM_CHECK_OK(t, wasm__wasi_fd_readdir(m, args, 5, &result, 1, NULL));
    WASM_CHECK_I32(t, result.of.i32, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);

    wasm_module_free(m);
    wasm_destroy(&rt);
    wasm_test_wasi_jail_remove(t, &jail);
}
#endif

#if WASM__PLATFORM_POSIX
static uint32_t wasm_test_wasi_link(wasm_module_t* m, uint32_t dir_fd, uint32_t lookup_flags, const char* old_path,
                                    const char* new_path) {
    wasm_value_t args[7];
    wasm_value_t result = wasm_i32(-1);
    size_t old_len = strlen(old_path);
    size_t new_len = strlen(new_path);

    if (wasm_memory_write(m, 0, 256, old_path, old_len) != WASM_OK) return UINT32_MAX;
    if (wasm_memory_write(m, 0, 512, new_path, new_len) != WASM_OK) return UINT32_MAX;
    args[0] = wasm_i32((int32_t)dir_fd);
    args[1] = wasm_i32((int32_t)lookup_flags);
    args[2] = wasm_i32(256);
    args[3] = wasm_i32((int32_t)old_len);
    args[4] = wasm_i32((int32_t)dir_fd);
    args[5] = wasm_i32(512);
    args[6] = wasm_i32((int32_t)new_len);
    if (wasm__wasi_path_link(m, args, 7, &result, 1, NULL) != WASM_OK) return UINT32_MAX;
    return (uint32_t)result.of.i32;
}

/* Makes the directory root and preopens it; returns its WASI fd or UINT32_MAX. */
static uint32_t wasm_test_wasi_sandbox(test_ctx* t, wasm_runtime_t* rt, char* root, size_t root_size, const char* name) {
    uint32_t fd = UINT32_MAX;

    snprintf(root, root_size, "/tmp/wasm_test_wasi_%s_%ld", name, (long)getpid());
    CHECK_MSG(t, mkdir(root, 0700) == 0, "mkdir %s failed", root);
    WASM_CHECK_OK(t, wasm__wasi_state_preopen_dir(rt, root, "/sandbox"));
    for (fd = 3u; fd < WASM__WASI_MAX_FDS; fd++) {
        wasm__wasi_fd_entry_t* entry = wasm__wasi_fd_entry(rt, fd);

        if (entry && entry->is_preopen && entry->host_path && strcmp(entry->host_path, root) == 0) return fd;
    }
    return UINT32_MAX;
}

static void wasm_test_remove_in(const char* root, const char* name) {
    char path[256];

    snprintf(path, sizeof(path), "%s/%s", root, name);
    (void)unlink(path);
}

/* Lists dir_fd with fd_readdir reads of buf_len bytes, each resuming after the last whole entry; returns the
 * number of entries, or UINT32_MAX on error, and sets bit i of *seen when names[i] is listed. */
static uint32_t wasm_test_wasi_list(test_ctx* t, wasm_module_t* m, uint32_t dir_fd, uint32_t buf_len,
                                    const char* const* names, uint32_t name_count, uint64_t* seen) {
    uint8_t buf[512];
    uint64_t cookie = 0u;
    uint32_t count = 0u;

    *seen = 0u;
    for (;;) {
        wasm_value_t args[5];
        wasm_value_t result = wasm_i32(-1);
        uint8_t used_bytes[4];
        uint32_t used;
        uint32_t off = 0u;
        uint32_t whole = 0u;

        args[0] = wasm_i32((int32_t)dir_fd);
        args[1] = wasm_i32(1024);
        args[2] = wasm_i32((int32_t)buf_len);
        args[3] = wasm_i64((int64_t)cookie);
        args[4] = wasm_i32(64);
        if (wasm__wasi_fd_readdir(m, args, 5, &result, 1, NULL) != WASM_OK || result.of.i32 != 0) return UINT32_MAX;
        if (wasm_memory_read(m, 0, 64, used_bytes, 4) != WASM_OK) return UINT32_MAX;
        used = wasm__load_le32(used_bytes);
        if (used > buf_len || wasm_memory_read(m, 0, 1024, buf, used) != WASM_OK) return UINT32_MAX;
        while (off + 24u <= used) {
            uint32_t name_len = wasm__load_le32(buf + off + 16u);
            uint32_t i;

            if (off + 24u + name_len > used) break;
            for (i = 0; i < name_count; i++) {
                if (strlen(names[i]) == name_len && memcmp(names[i], buf + off + 24u, name_len) == 0) {
                    CHECK_MSG(t, (*seen & (UINT64_C(1) << i)) == 0u, "%s listed twice", names[i]);
                    *seen |= UINT64_C(1) << i;
                }
            }
            count++;
            whole++;
            cookie = wasm__load_le64(buf + off);
            off += 24u + name_len;
        }
        if (used < buf_len) return count;
        if (whole == 0u) return UINT32_MAX;
    }
}

TEST(test_wasi_fd_readdir_resumes_from_the_cookie) {
    static const char* const names[] = {
        ".", "..", "a_first_file_with_a_long_name", "b_second_file_with_a_long_name", "c_third_file_with_a_long_name",
        "d_fourth_file_with_a_long_name", "e_fifth_file_with_a_long_name", "f_sixth_file_with_a_long_name",
        "g_seventh_file_with_a_long_name", "h_eighth_file_with_a_long_name", "i_ninth_file_with_a_long_name",
    };
    static const uint32_t buf_lens[] = { 512, 200, 64, 55 };
    uint32_t name_count = (uint32_t)(sizeof(names) / sizeof(names[0]));
    uint64_t all = (UINT64_C(1) << name_count) - 1u;
    wasm_runtime_t rt;
    wasm_module_t* m;
    char root[128];
    char path[256];
    uint32_t root_fd;
    uint32_t i;
    uint32_t k;

    wasm_init(&rt);
    m = wasm_test_load_memory_module(t, &rt);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    root_fd = wasm_test_wasi_sandbox(t, &rt, root, sizeof(root), "readdir");
    for (i = 2; i < name_count; i++) {
        FILE* f;

        snprintf(path, sizeof(path), "%s/%s", root, names[i]);
        f = fopen(path, "w");
        CHECK_MSG(t, f != NULL, "fopen %s failed", path);
        if (f) fclose(f);
    }
    for (k = 0; k < sizeof(buf_lens) / sizeof(buf_lens[0]); k++) {
        for (i = 0; i < 2; i++) {
            uint64_t seen = 0u;
            uint32_t count = wasm_test_wasi_list(t, m, root_fd, buf_lens[k], names, name_count, &seen);

            CHECK_MSG(t, count == name_count && seen == all, "listing %u with %u-byte reads gave %u names", i,
                      buf_lens[k], count);
        }
    }
    for (i = 2; i < name_count; i++) wasm_test_remove_in(root, names[i]);
    (void)rmdir(root);
    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_wasi_symlink_takes_absolute_targets_inside_preopens) {
    wasm_runtime_t rt;
    wasm_module_t* m;
    char root[128];
    char target[256];
    char path[256];
    char link_text[256];
    ssize_t link_len;
    uint32_t root_fd;
    uint32_t errno_value;
    uint32_t fd = 0u;
    FILE* f;

    wasm_init(&rt);
    m = wasm_test_load_memory_module(t, &rt);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    root_fd = wasm_test_wasi_sandbox(t, &rt, root, sizeof(root), "abs_symlink");
    snprintf(path, sizeof(path), "%s/file.txt", root);
    f = fopen(path, "w");
    CHECK_MSG(t, f != NULL, "%s", "fopen failed");
    if (f) fclose(f);

    snprintf(target, sizeof(target), "%s/./file.txt", root);
    errno_value = wasm_test_wasi_symlink(m, root_fd, target, "inside");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);
    snprintf(path, sizeof(path), "%s/inside", root);
    link_len = readlink(path, link_text, sizeof(link_text) - 1u);
    CHECK_MSG(t, link_len == (ssize_t)strlen(target) && memcmp(link_text, target, strlen(target)) == 0, "%s",
              "the link does not hold its target");
    WASM_CHECK_I32(t, (int32_t)wasm_test_wasi_path_open(m, root_fd, "inside", 0u, &fd),
                   (int32_t)WASM__WASI_ERRNO_SUCCESS);

    snprintf(target, sizeof(target), "%s/../file.txt", root);
    errno_value = wasm_test_wasi_symlink(m, root_fd, target, "up");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);
    snprintf(target, sizeof(target), "%s_sibling/file.txt", root);
    errno_value = wasm_test_wasi_symlink(m, root_fd, target, "sibling");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);
    errno_value = wasm_test_wasi_symlink(m, root_fd, "/etc/hosts", "hosts");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);

    WASM_CHECK_OK(t, wasm__wasi_state_preopen_dir(&rt, "/", "/"));
    errno_value = wasm_test_wasi_symlink(m, root_fd, "/etc/hosts", "hosts");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);

    wasm_test_remove_in(root, "hosts");
    wasm_test_remove_in(root, "inside");
    wasm_test_remove_in(root, "file.txt");
    (void)rmdir(root);
    wasm_module_free(m);
    wasm_destroy(&rt);
}

static uint32_t wasm_test_wasi_open_with_lookup(wasm_module_t* m, uint32_t dir_fd, uint32_t lookup_flags,
                                                const char* path) {
    wasm_value_t args[9];
    wasm_value_t result = wasm_i32(-1);
    size_t len = strlen(path);

    if (wasm_memory_write(m, 0, 256, path, len) != WASM_OK) return UINT32_MAX;
    args[0] = wasm_i32((int32_t)dir_fd);
    args[1] = wasm_i32((int32_t)lookup_flags);
    args[2] = wasm_i32(256);
    args[3] = wasm_i32((int32_t)len);
    args[4] = wasm_i32(0);
    args[5] = wasm_i64(-1);
    args[6] = wasm_i64(-1);
    args[7] = wasm_i32(0);
    args[8] = wasm_i32(128);
    if (wasm__wasi_path_open(m, args, 9, &result, 1, NULL) != WASM_OK) return UINT32_MAX;
    return (uint32_t)result.of.i32;
}

TEST(test_wasi_path_open_follows_a_final_symlink_only_when_asked) {
    wasm_runtime_t rt;
    wasm_module_t* m;
    char root[128];
    char path[256];
    uint32_t root_fd;
    uint32_t errno_value;
    FILE* f;

    wasm_init(&rt);
    m = wasm_test_load_memory_module(t, &rt);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    root_fd = wasm_test_wasi_sandbox(t, &rt, root, sizeof(root), "nofollow");
    snprintf(path, sizeof(path), "%s/file.txt", root);
    f = fopen(path, "w");
    CHECK_MSG(t, f != NULL, "%s", "fopen failed");
    if (f) fclose(f);
    snprintf(path, sizeof(path), "%s/sym", root);
    CHECK_MSG(t, symlink("file.txt", path) == 0, "%s", "symlink failed");

    errno_value = wasm_test_wasi_open_with_lookup(m, root_fd, 1u, "sym");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);
    errno_value = wasm_test_wasi_open_with_lookup(m, root_fd, 0u, "sym");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_LOOP);
    errno_value = wasm_test_wasi_open_with_lookup(m, root_fd, 0u, "file.txt");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);

    wasm_test_remove_in(root, "sym");
    wasm_test_remove_in(root, "file.txt");
    (void)rmdir(root);
    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_wasi_opened_files_get_no_rights_their_directory_lacks) {
    wasm_runtime_t rt;
    wasm_module_t* m;
    wasm__wasi_fd_entry_t* entry = NULL;
    char root[128];
    uint32_t root_fd;
    uint32_t errno_value;
    uint32_t fd = 0u;

    wasm_init(&rt);
    m = wasm_test_load_memory_module(t, &rt);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    root_fd = wasm_test_wasi_sandbox(t, &rt, root, sizeof(root), "rights");
    entry = wasm__wasi_fd_entry(&rt, root_fd);
    CHECK_MSG(t, entry != NULL, "%s", "no preopen");
    if (entry) {
        entry->rights_inheriting &= ~WASM__WASI_RIGHT_FD_WRITE;
        errno_value = wasm_test_wasi_path_open(m, root_fd, "file.txt", 0x1u, &fd);
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);
        errno_value = wasm__wasi_fd_lookup(&rt, fd, WASM__WASI_RIGHT_FD_WRITE, &entry);
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);
        errno_value = wasm__wasi_fd_lookup(&rt, fd, WASM__WASI_RIGHT_FD_READ, &entry);
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);
    }
    wasm_test_remove_in(root, "file.txt");
    (void)rmdir(root);
    wasm_module_free(m);
    wasm_destroy(&rt);
}

TEST(test_wasi_path_link_follows_symlinks_only_when_asked) {
    wasm_runtime_t rt;
    wasm_module_t* m;
    char root[128];
    char path[256];
    struct stat file_st;
    struct stat st;
    uint32_t root_fd;
    uint32_t errno_value;
    FILE* f;

    wasm_init(&rt);
    m = wasm_test_load_memory_module(t, &rt);
    if (!m) {
        wasm_destroy(&rt);
        return;
    }
    root_fd = wasm_test_wasi_sandbox(t, &rt, root, sizeof(root), "link");
    snprintf(path, sizeof(path), "%s/file.txt", root);
    f = fopen(path, "w");
    CHECK_MSG(t, f != NULL, "%s", "fopen failed");
    if (f) fclose(f);
    CHECK_MSG(t, stat(path, &file_st) == 0, "%s", "stat failed");
    snprintf(path, sizeof(path), "%s/sym", root);
    CHECK_MSG(t, symlink("file.txt", path) == 0, "%s", "symlink failed");

    errno_value = wasm_test_wasi_link(m, root_fd, 0u, "file.txt", "hard");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);
    snprintf(path, sizeof(path), "%s/hard", root);
    CHECK_MSG(t, lstat(path, &st) == 0 && st.st_ino == file_st.st_ino, "%s", "hard is not a link to file.txt");

    errno_value = wasm_test_wasi_link(m, root_fd, 1u, "sym", "followed");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);
    snprintf(path, sizeof(path), "%s/followed", root);
    CHECK_MSG(t, lstat(path, &st) == 0 && st.st_ino == file_st.st_ino, "%s", "followed is not a link to file.txt");

    errno_value = wasm_test_wasi_link(m, root_fd, 0u, "sym", "unfollowed");
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);
    snprintf(path, sizeof(path), "%s/unfollowed", root);
    CHECK_MSG(t, lstat(path, &st) == 0 && S_ISLNK(st.st_mode), "%s", "unfollowed is not a link to the symlink");

    wasm_test_remove_in(root, "unfollowed");
    wasm_test_remove_in(root, "followed");
    wasm_test_remove_in(root, "hard");
    wasm_test_remove_in(root, "sym");
    wasm_test_remove_in(root, "file.txt");
    (void)rmdir(root);
    wasm_module_free(m);
    wasm_destroy(&rt);
}
#endif

TEST(test_wasi_paths_stay_beneath_preopens) {
    wasm_builder_t mod = { 0 };
    wasm_runtime_t rt;
    wasm_module_t* m;
    uint32_t errno_value;

    emit_header(&mod);
    {
        wasm_builder_t sec = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_memory_type(&sec, 0, 0, 1u, 0u);
        emit_section(&mod, 5, sec.buf, sec.len);
    }
    {
        wasm_builder_t sec = { 0 };

        emit_leb128_u32(&sec, 1);
        emit_export_kind(&sec, "memory", 0x02, 0);
        emit_section(&mod, 7, sec.buf, sec.len);
    }

    wasm_init(&rt);
    WASM_CHECK_OK(t, wasm_bind_wasi_stubs(&rt));
    m = wasm_load(&rt, mod.buf, mod.len);
    CHECK_MSG(t, m != NULL, "%s", rt.error_msg);
    if (m == NULL) {
        wasm_destroy(&rt);
        return;
    }
    WASM_CHECK_OK(t, wasm__wasi_state_ensure(&rt));

    errno_value = wasm_test_wasi_path_open(m, WASM__WASI_FD_STDIN, "/etc/hosts", 0u, NULL);
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTDIR);
    errno_value = wasm_test_wasi_path_open(m, WASM__WASI_FD_STDOUT, "hosts", 0u, NULL);
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTDIR);
    errno_value = wasm_test_wasi_path_open(m, 3u, "hosts", 0u, NULL);
    WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_BADF);

#if WASM__PLATFORM_POSIX
    {
        char root[64];
        char path[128];
        int root_fd;
        uint32_t root_wasi_fd = 0u;
        uint32_t fd = 0u;
        FILE* f;

        snprintf(root, sizeof(root), "/tmp/wasm_test_wasi_%ld", (long)getpid());
        CHECK_MSG(t, mkdir(root, 0700) == 0, "%s", "mkdir root failed");
        snprintf(path, sizeof(path), "%s/sub", root);
        CHECK_MSG(t, mkdir(path, 0700) == 0, "%s", "mkdir failed");
        snprintf(path, sizeof(path), "%s/file.txt", root);
        f = fopen(path, "w");
        CHECK_MSG(t, f != NULL, "%s", "fopen failed");
        if (f) fclose(f);

        root_fd = open(root, O_RDONLY);
        CHECK_MSG(t, root_fd >= 0, "%s", "open root failed");
        WASM_CHECK_OK(t, wasm__wasi_state_add_fd(&rt, root_fd, 1, WASM__WASI_FILETYPE_DIRECTORY,
                                                 WASM__WASI_RIGHTS_ALL, WASM__WASI_RIGHTS_ALL,
                                                 NULL, "/sandbox", &root_wasi_fd));

        errno_value = wasm_test_wasi_path_open(m, root_wasi_fd, "file.txt", 0u, &fd);
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);
        errno_value = wasm_test_wasi_path_open(m, root_wasi_fd, "sub/./../file.txt", 0u, &fd);
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);
        errno_value = wasm_test_wasi_path_open(m, root_wasi_fd, "/etc/hosts", 0u, NULL);
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);
        errno_value = wasm_test_wasi_path_open(m, root_wasi_fd, "../file.txt", 0u, NULL);
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);
        errno_value = wasm_test_wasi_path_open(m, root_wasi_fd, "sub/../../file.txt", 0u, NULL);
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);

        errno_value = wasm_test_wasi_path_open(m, root_wasi_fd, "sub", 0x2u, &fd);
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);
        if (errno_value == WASM__WASI_ERRNO_SUCCESS) {
            errno_value = wasm_test_wasi_path_open(m, fd, "../file.txt", 0u, NULL);
            WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);
        }

        errno_value = wasm_test_wasi_symlink(m, root_wasi_fd, "/etc/hosts", "abs_link");
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);
        errno_value = wasm_test_wasi_symlink(m, root_wasi_fd, "../../file.txt", "sub/up_link");
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_NOTCAPABLE);
        errno_value = wasm_test_wasi_symlink(m, root_wasi_fd, "../file.txt", "sub/ok_link");
        WASM_CHECK_I32(t, (int32_t)errno_value, (int32_t)WASM__WASI_ERRNO_SUCCESS);

        snprintf(path, sizeof(path), "%s/sub/ok_link", root);
        (void)unlink(path);
        snprintf(path, sizeof(path), "%s/sub", root);
        (void)rmdir(path);
        snprintf(path, sizeof(path), "%s/file.txt", root);
        (void)unlink(path);
        (void)rmdir(root);
    }
#endif

    wasm_module_free(m);
    wasm_destroy(&rt);
}
#endif

#if WASM_ENABLE_PLATFORM
static const test_case platform_wasi_path_cases[] = {
    { "WASI: path operations need a preopen and stay beneath it", test_wasi_paths_stay_beneath_preopens },
    { "WASI: links a guest makes and moves stay beneath the preopen",
      test_wasi_links_a_guest_makes_and_moves_stay_beneath_the_preopen },
    { "WASI: path_rename replaces its target", test_wasi_path_rename_replaces_its_target },
#if WASM__PLATFORM_WINDOWS
    { "WASI: junctions do not lead out of the preopen", test_wasi_junctions_do_not_lead_out_of_the_preopen },
#endif
#if WASM__PLATFORM_POSIX
    { "WASI: an opened file gets no rights its directory lacks", test_wasi_opened_files_get_no_rights_their_directory_lacks },
    { "WASI: path_link follows a symlink only with symlink_follow", test_wasi_path_link_follows_symlinks_only_when_asked },
    { "WASI: fd_readdir resumes from its cookie and fills the buffer", test_wasi_fd_readdir_resumes_from_the_cookie },
    { "WASI: path_symlink takes an absolute target inside a preopen", test_wasi_symlink_takes_absolute_targets_inside_preopens },
    { "WASI: path_open follows a final symlink only with symlink_follow",
      test_wasi_path_open_follows_a_final_symlink_only_when_asked },
#endif
};
const test_suite platform_wasi_path_suite = { "platform.wasi_path", platform_wasi_path_cases, COUNTOF(platform_wasi_path_cases) };
#else
const test_suite platform_wasi_path_suite = { "platform.wasi_path", NULL, 0 };
#endif
