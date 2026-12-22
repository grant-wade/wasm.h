#include "wasi_resolve.h"
#include "host.h"
#include "wasi_io.h"
#include "wasi_state.h"
#include "../internal/alloc.h"
#include "../runtime.h"
#include <errno.h>
#include <string.h>

#if WASM_ENABLE_PLATFORM && WASM__PLATFORM_POSIX
#define WASM__WASI_PATH_MAX 4096u
#define WASM__WASI_MAX_SYMLINKS 40u

/* Flags that open a directory with only search permission on it. */
#if defined(O_PATH)
#define WASM__WASI_O_SEARCH O_PATH
#elif defined(__O_PATH)
#define WASM__WASI_O_SEARCH __O_PATH
#elif defined(O_SEARCH)
#define WASM__WASI_O_SEARCH O_SEARCH
#endif

/* A walk from a directory the guest holds; the buffers hold WASM__WASI_PATH_MAX bytes each. */
typedef struct wasm__wasi_walk_t {
    wasm_runtime_t* rt;
    const wasm__wasi_fd_entry_t* entry;
    int base_fd;
    int dir_fd;  /* the directory `done` names, or -1 when it is not open */
    char* done;  /* path from base_fd without links, "." or ".." */
    char* rest;  /* path still to walk */
    char* link;
    uint32_t links;
} wasm__wasi_walk_t;

/* Writes absolute path to out, which holds strlen(path) + 1 bytes and may be path, with "." and ".." resolved
 * lexically and no trailing "/"; the root becomes "". */
static void wasm__wasi_normalize_absolute(const char* path, char* out) {
    const char* p = path;
    size_t len = 0u;

    while (*p) {
        const char* start;
        size_t n;

        while (*p == '/') p++;
        start = p;
        while (*p && *p != '/') p++;
        n = (size_t)(p - start);
        if (n == 0u || (n == 1u && start[0] == '.')) continue;
        if (n == 2u && start[0] == '.' && start[1] == '.') {
            while (len > 0u && out[len - 1u] != '/') len--;
            if (len > 0u) len--;
            continue;
        }
        out[len++] = '/';
        memmove(out + len, start, n);
        len += n;
    }
    out[len] = 0;
}

/* Returns the preopen whose host directory holds path most closely, or NULL, and sets *out_rest to the part of path
 * beneath it. path must be normalized. */
static const wasm__wasi_fd_entry_t* wasm__wasi_preopen_of(wasm_runtime_t* rt, const char* path, const char** out_rest) {
    const wasm__wasi_fd_entry_t* found = NULL;
    size_t found_len = 0u;
    uint32_t i;

    for (i = 0; i < WASM__WASI_MAX_FDS; i++) {
        const wasm__wasi_fd_entry_t* entry = &rt->wasi_state->fds[i];
        char* base;
        size_t len;

        if (!entry->used || !entry->is_preopen || !entry->host_path || entry->host_path[0] != '/') continue;
        base = wasm__wasi_strdup(&rt->allocator, entry->host_path);
        if (!base) return NULL;
        wasm__wasi_normalize_absolute(base, base);
        len = strlen(base);
        if (strncmp(path, base, len) == 0 && (path[len] == 0 || path[len] == '/') && (!found || len > found_len)) {
            found = entry;
            found_len = len;
        }
        wasm__free(&rt->allocator, base);
    }
    if (found) *out_rest = path + found_len;
    return found;
}

WASM_PRIVATE int wasm__wasi_path_in_preopen(wasm_runtime_t* rt, const char* path) {
    char* copy = wasm__wasi_strdup(&rt->allocator, path);
    const char* rest;
    int found;

    if (!copy) return 0;
    wasm__wasi_normalize_absolute(copy, copy);
    found = wasm__wasi_preopen_of(rt, copy, &rest) != NULL;
    wasm__free(&rt->allocator, copy);
    return found;
}

static void wasm__wasi_walk_close(wasm__wasi_walk_t* walk) {
    if (walk->dir_fd >= 0 && walk->dir_fd != walk->base_fd) (void)wasm__wasi_host_close(walk->dir_fd);
    walk->dir_fd = -1;
}

/* Moves the walk into the directory `name` of its open directory; returns a host errno. */
static int wasm__wasi_walk_enter(wasm__wasi_walk_t* walk, const char* name) {
    int flags = O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    int fd = openat(walk->dir_fd, name, O_RDONLY | flags);

#ifdef WASM__WASI_O_SEARCH
    if (fd < 0 && errno == EACCES) fd = openat(walk->dir_fd, name, WASM__WASI_O_SEARCH | flags);
#endif
    if (fd < 0) return errno;
    wasm__wasi_walk_close(walk);
    walk->dir_fd = fd;
    return 0;
}

/* Opens the directory `done` names when it is not open; returns a WASI errno. */
static uint32_t wasm__wasi_walk_reopen(wasm__wasi_walk_t* walk) {
    char* p = walk->done;

    if (walk->dir_fd >= 0) return WASM__WASI_ERRNO_SUCCESS;
    walk->dir_fd = walk->base_fd;
    while (*p) {
        char* end = strchr(p, '/');
        int error;

        if (end) *end = 0;
        error = wasm__wasi_walk_enter(walk, p);
        if (end) *end = '/';
        if (error != 0) return wasm__wasi_errno_from_host(error);
        p = end ? end + 1 : p + strlen(p);
    }
    return WASM__WASI_ERRNO_SUCCESS;
}

/* Reads the symbolic link `name` of the open directory into walk->link; returns whether it is one. */
static int wasm__wasi_walk_readlink(wasm__wasi_walk_t* walk, const char* name) {
    ssize_t len = readlinkat(walk->dir_fd, name, walk->link, WASM__WASI_PATH_MAX);

    if (len < 0) return 0;
    walk->link[(size_t)len < WASM__WASI_PATH_MAX ? (size_t)len : 0u] = 0;
    return 1;
}

/* Continues the walk at walk->link followed by after, a suffix of walk->rest; returns a WASI errno. */
static uint32_t wasm__wasi_walk_link(wasm__wasi_walk_t* walk, const char* after) {
    const char* link = walk->link;
    size_t link_len = strlen(link);
    size_t after_len = strlen(after);

    if (walk->links++ >= WASM__WASI_MAX_SYMLINKS) return WASM__WASI_ERRNO_LOOP;
    if (link_len == 0u) return WASM__WASI_ERRNO_NOENT;
    if (link[0] == '/') {
        int slash = link[link_len - 1u] == '/';
        const wasm__wasi_fd_entry_t* preopen;

        wasm__wasi_normalize_absolute(link, walk->link);
        if (slash) {
            size_t len = strlen(walk->link);

            walk->link[len] = '/';
            walk->link[len + 1u] = 0;
        }
        preopen = wasm__wasi_preopen_of(walk->rt, walk->link, &link);
        if (!preopen || (walk->entry->rights_base & ~preopen->rights_base) != 0u ||
            (walk->entry->rights_inheriting & ~preopen->rights_inheriting) != 0u)
            return WASM__WASI_ERRNO_NOTCAPABLE;
        wasm__wasi_walk_close(walk);
        walk->base_fd = preopen->host_fd;
        walk->dir_fd = preopen->host_fd;
        walk->done[0] = 0;
        link_len = strlen(link);
    }
    if (link_len + after_len >= WASM__WASI_PATH_MAX) return WASM__WASI_ERRNO_NAMETOOLONG;
    memmove(walk->rest + link_len, after, after_len + 1u);
    memcpy(walk->rest, link, link_len);
    return WASM__WASI_ERRNO_SUCCESS;
}

/* Walks walk->rest up to its last component, which *out_name points to; returns a WASI errno. */
static uint32_t wasm__wasi_walk_run(wasm__wasi_walk_t* walk, int follow, const char** out_name, int* out_slash) {
    char* p = walk->rest;

    *out_slash = 0;
    for (;;) {
        char* name;
        char* end;
        char* next;
        char saved;
        uint32_t result;
        int error;

        while (*p == '/') p++;
        name = p;
        while (*p && *p != '/') p++;
        end = p;
        next = end;
        while (*next == '/') next++;

        if (end == name || (end - name == 1 && name[0] == '.')) {
            if (*next) continue;
            *out_name = ".";
            return wasm__wasi_walk_reopen(walk);
        }
        if (end - name == 2 && name[0] == '.' && name[1] == '.') {
            char* parent = strrchr(walk->done, '/');

            if (!walk->done[0]) return WASM__WASI_ERRNO_NOTCAPABLE;
            *(parent ? parent : walk->done) = 0;
            wasm__wasi_walk_close(walk);
            if (*next) continue;
            *out_name = ".";
            return wasm__wasi_walk_reopen(walk);
        }

        result = wasm__wasi_walk_reopen(walk);
        if (result != WASM__WASI_ERRNO_SUCCESS) return result;
        saved = *end;
        *end = 0;
        if (!*next) {
            if ((!follow && !saved) || !wasm__wasi_walk_readlink(walk, name)) {
                *out_name = name;
                *out_slash = saved != 0;
                return WASM__WASI_ERRNO_SUCCESS;
            }
        } else {
            error = wasm__wasi_walk_enter(walk, name);
            if (error == 0) {
                size_t done_len = strlen(walk->done);
                size_t name_len = strlen(name);

                if (done_len + name_len + 2u > WASM__WASI_PATH_MAX) return WASM__WASI_ERRNO_NAMETOOLONG;
                if (done_len > 0u) walk->done[done_len++] = '/';
                memcpy(walk->done + done_len, name, name_len + 1u);
                *end = saved;
                continue;
            }
            /* Hosts report a link opened with O_NOFOLLOW | O_DIRECTORY as any of these. */
            if (error != ENOTDIR && error != ELOOP && error != EMLINK) return wasm__wasi_errno_from_host(error);
            if (!wasm__wasi_walk_readlink(walk, name)) return WASM__WASI_ERRNO_NOTDIR;
        }
        *end = saved;
        result = wasm__wasi_walk_link(walk, end);
        if (result != WASM__WASI_ERRNO_SUCCESS) return result;
        p = walk->rest;
    }
}

WASM_PRIVATE uint32_t wasm__wasi_resolve(wasm_runtime_t* rt, const wasm__wasi_fd_entry_t* entry, const char* path,
                                         int follow, wasm__wasi_target_t* target) {
    wasm__wasi_walk_t walk;
    size_t path_len = strlen(path);
    uint32_t result;

    memset(target, 0, sizeof(*target));
    target->dir_fd = -1;
    if (path_len == 0u) return WASM__WASI_ERRNO_NOENT;
    if (path[0] == '/') return WASM__WASI_ERRNO_NOTCAPABLE;
    if (path_len >= WASM__WASI_PATH_MAX) return WASM__WASI_ERRNO_NAMETOOLONG;
    target->storage = (char*)wasm__malloc(&rt->allocator, 3u * WASM__WASI_PATH_MAX);
    if (!target->storage) return WASM__WASI_ERRNO_NOMEM;

    memset(&walk, 0, sizeof(walk));
    walk.rt = rt;
    walk.entry = entry;
    walk.base_fd = entry->host_fd;
    walk.dir_fd = entry->host_fd;
    walk.rest = target->storage;
    walk.done = target->storage + WASM__WASI_PATH_MAX;
    walk.link = target->storage + 2u * WASM__WASI_PATH_MAX;
    memcpy(walk.rest, path, path_len + 1u);
    walk.done[0] = 0;

    result = wasm__wasi_walk_run(&walk, follow, &target->name, &target->must_be_dir);
    if (result != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_walk_close(&walk);
        return result;
    }
    target->dir_fd = walk.dir_fd;
    target->owns_dir_fd = walk.dir_fd != walk.base_fd;
    return WASM__WASI_ERRNO_SUCCESS;
}

WASM_PRIVATE void wasm__wasi_target_release(wasm_runtime_t* rt, wasm__wasi_target_t* target) {
    if (target->owns_dir_fd) (void)wasm__wasi_host_close(target->dir_fd);
    wasm__free(&rt->allocator, target->storage);
    memset(target, 0, sizeof(*target));
    target->dir_fd = -1;
}

WASM_PRIVATE uint32_t wasm__wasi_target_check_dir(const wasm__wasi_target_t* target) {
    struct stat st;

    if (!target->must_be_dir) return WASM__WASI_ERRNO_SUCCESS;
    if (fstatat(target->dir_fd, target->name, &st, AT_SYMLINK_NOFOLLOW) != 0) return wasm__wasi_errno_from_host(errno);
    return S_ISDIR(st.st_mode) ? WASM__WASI_ERRNO_SUCCESS : WASM__WASI_ERRNO_NOTDIR;
}
#endif

#if WASM_ENABLE_PLATFORM && WASM__PLATFORM_WINDOWS
WASM_PRIVATE uint32_t wasm__wasi_windows_resolve_path(wasm_runtime_t* rt, const wasm__wasi_fd_entry_t* entry,
                                                      const char* path, int follow, char** out_path) {
    const wasm_allocator_t* a = &rt->allocator;
    const char* base = wasm__wasi_entry_host_path(entry);
    const char* root = entry->root_path ? entry->root_path : base;
    char* full = NULL;
    char* parent = NULL;
    size_t len;
    size_t name_at;
    uint32_t result;

    *out_path = NULL;
    if (!base || !wasm__wasi_windows_join_path(a, base, path, &full)) return WASM__WASI_ERRNO_INVAL;
    parent = wasm__wasi_strdup(a, full);
    if (!parent) {
        wasm__free(a, full);
        return WASM__WASI_ERRNO_NOMEM;
    }
    len = strlen(parent);
    while (len > 1u && parent[len - 1u] == '\\') parent[--len] = 0;
    name_at = len;
    while (name_at > 0u && parent[name_at - 1u] != '\\') name_at--;
    if (strcmp(parent + name_at, ".") != 0 && strcmp(parent + name_at, "..") != 0) {
        if (name_at > 1u && parent[name_at - 2u] != ':') name_at--;
        parent[name_at] = 0;
    }
    result = wasm__wasi_windows_check_beneath(a, root, parent[0] ? parent : ".");
    if (result == WASM__WASI_ERRNO_SUCCESS && follow) {
        result = wasm__wasi_windows_check_beneath(a, root, full);
        if (result != WASM__WASI_ERRNO_SUCCESS && result != WASM__WASI_ERRNO_NOTCAPABLE)
            result = wasm__wasi_windows_is_link(a, full) ? WASM__WASI_ERRNO_NOTCAPABLE : WASM__WASI_ERRNO_SUCCESS;
    }
    wasm__free(a, parent);
    if (result != WASM__WASI_ERRNO_SUCCESS) {
        wasm__free(a, full);
        return result;
    }
    *out_path = full;
    return WASM__WASI_ERRNO_SUCCESS;
}
#endif
