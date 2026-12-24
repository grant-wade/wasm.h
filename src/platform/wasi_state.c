#include "wasi_state.h"
#include "host.h"
#include "../runtime.h"
#include "../internal/alloc.h"
#include "../portable.h"
#include "../memory_internal.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#if WASM_ENABLE_PLATFORM && defined(_WIN32)
#include <winioctl.h>
#endif

#if WASM_ENABLE_PLATFORM
WASM_PRIVATE char* wasm__wasi_strdup(const wasm_allocator_t* a, const char* text) {
    size_t len;
    char* copy;

    if (!text) return NULL;
    len = strlen(text);
    copy = (char*)wasm__malloc(a, len + 1u);
    if (!copy) return NULL;
    memcpy(copy, text, len + 1u);
    return copy;
}

WASM_PRIVATE int wasm__wasi_host_close(int fd) {
#if defined(_WIN32)
    return _close(fd);
#else
    return close(fd);
#endif
}

static int wasm__wasi_host_fileno(FILE* stream) {
#if defined(_WIN32)
    return _fileno(stream);
#else
    return fileno(stream);
#endif
}

WASM_PRIVATE uint8_t wasm__wasi_filetype_from_mode(int mode) {
#if defined(_WIN32)
    switch (mode & _S_IFMT) {
        case _S_IFCHR:
            return WASM__WASI_FILETYPE_CHARACTER_DEVICE;
        case _S_IFDIR:
            return WASM__WASI_FILETYPE_DIRECTORY;
        case _S_IFREG:
            return WASM__WASI_FILETYPE_REGULAR_FILE;
        default:
            return WASM__WASI_FILETYPE_UNKNOWN;
    }
#elif defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    if (S_ISBLK(mode)) return WASM__WASI_FILETYPE_BLOCK_DEVICE;
    if (S_ISCHR(mode)) return WASM__WASI_FILETYPE_CHARACTER_DEVICE;
    if (S_ISDIR(mode)) return WASM__WASI_FILETYPE_DIRECTORY;
    if (S_ISREG(mode)) return WASM__WASI_FILETYPE_REGULAR_FILE;
#ifdef S_ISLNK
    if (S_ISLNK(mode)) return WASM__WASI_FILETYPE_SYMBOLIC_LINK;
#endif
#ifdef S_ISSOCK
    if (S_ISSOCK(mode)) return WASM__WASI_FILETYPE_SOCKET_STREAM;
#endif
#else
    (void)mode;
#endif
    return WASM__WASI_FILETYPE_UNKNOWN;
}

WASM_PRIVATE void wasm__wasi_fd_entry_reset(const wasm_allocator_t* a, wasm__wasi_fd_entry_t* entry) {
    if (!entry) return;
    if (entry->owns_host_fd && entry->host_fd >= 0) (void)wasm__wasi_host_close(entry->host_fd);
    wasm__free(a, entry->host_path);
    wasm__free(a, entry->preopen_path);
    wasm__free(a, entry->root_path);
    memset(entry, 0, sizeof(*entry));
    entry->host_fd = -1;
}

WASM_PRIVATE void wasm__wasi_strings_free(const wasm_allocator_t* a, wasm__wasi_strings_t* strings) {
    uint32_t i;

    if (!strings) return;
    for (i = 0; i < strings->count; i++) wasm__free(a, strings->items[i]);
    wasm__free(a, strings->items);
    memset(strings, 0, sizeof(*strings));
}

WASM_PRIVATE wasm_error_t wasm__wasi_strings_set(const wasm_allocator_t* a, wasm__wasi_strings_t* strings, uint32_t count,
                                                 const char* const* values) {
    wasm__wasi_strings_t copy;
    uint32_t i;

    if (!strings || (count > 0u && !values)) return WASM_ERR_MALFORMED;
    memset(&copy, 0, sizeof(copy));
    copy.is_set = 1;
    if (count > 0u) {
        copy.items = (char**)wasm__calloc(a, count, sizeof(char*));
        if (!copy.items) return WASM_ERR_OOM;
    }
    for (i = 0; i < count; i++) {
        if (!values[i]) {
            wasm__wasi_strings_free(a, &copy);
            return WASM_ERR_MALFORMED;
        }
        copy.items[i] = wasm__wasi_strdup(a, values[i]);
        if (!copy.items[i]) {
            wasm__wasi_strings_free(a, &copy);
            return WASM_ERR_OOM;
        }
        copy.count = i + 1u;
    }
    wasm__wasi_strings_free(a, strings);
    *strings = copy;
    return WASM_OK;
}

WASM_PRIVATE void wasm__wasi_state_destroy(wasm_runtime_t* rt) {
    uint32_t i;
    wasm__wasi_state_t* state;

    if (!rt || !rt->wasi_state) return;

    state = rt->wasi_state;
    for (i = 0; i < WASM__WASI_MAX_FDS; i++) wasm__wasi_fd_entry_reset(&rt->allocator, &state->fds[i]);
    wasm__wasi_strings_free(&rt->allocator, &state->args);
    wasm__wasi_strings_free(&rt->allocator, &state->env);
    wasm__free(&rt->allocator, state);
    rt->wasi_state = NULL;
}

#if defined(_WIN32)
/* Whether host_fd is a console; _isatty also holds for the NUL device. */
static int wasm__wasi_windows_is_console(int host_fd) {
    DWORD mode;

    return host_fd >= 0 && _isatty(host_fd) && GetConsoleMode((HANDLE)_get_osfhandle(host_fd), &mode) != 0;
}
#endif

WASM_PRIVATE void wasm__wasi_fd_entry_init_stdio(wasm__wasi_fd_entry_t* entry, int host_fd) {
    wasm__wasi_host_stat_t st;
    uint8_t filetype = WASM__WASI_FILETYPE_UNKNOWN;
    uint64_t rights = WASM__WASI_RIGHTS_ALL;
    int seekable = 0;

    if (!entry) return;
    memset(entry, 0, sizeof(*entry));
    entry->used = 1;
    entry->host_fd = host_fd;
    entry->owns_host_fd = 0;
    if (host_fd >= 0 && wasm__wasi_host_fstat(host_fd, &st)) filetype = wasm__wasi_filetype_from_mode((int)st.st_mode);
#if defined(_WIN32)
    if (wasm__wasi_windows_is_console(host_fd))
        filetype = WASM__WASI_FILETYPE_CHARACTER_DEVICE;
    else
        seekable = filetype == WASM__WASI_FILETYPE_CHARACTER_DEVICE || (host_fd >= 0 && _lseeki64(host_fd, 0, SEEK_CUR) >= 0);
#elif defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    if (filetype == WASM__WASI_FILETYPE_SOCKET_STREAM) {
        int type = 0;
        socklen_t len = sizeof(type);

        if (getsockopt(host_fd, SOL_SOCKET, SO_TYPE, &type, &len) == 0 && type == SOCK_DGRAM)
            filetype = WASM__WASI_FILETYPE_SOCKET_DGRAM;
    }
    if (host_fd >= 0 && isatty(host_fd))
        filetype = WASM__WASI_FILETYPE_CHARACTER_DEVICE;
    else
        seekable = filetype == WASM__WASI_FILETYPE_CHARACTER_DEVICE || (host_fd >= 0 && lseek(host_fd, 0, SEEK_CUR) >= 0);
#endif
    if (!seekable) rights &= ~(WASM__WASI_RIGHT_FD_SEEK | WASM__WASI_RIGHT_FD_TELL);
    entry->filetype = filetype;
    entry->rights_base = rights;
    entry->rights_inheriting = rights;
}

WASM_PRIVATE wasm_error_t wasm__wasi_state_add_fd(wasm_runtime_t* rt,
                                            int host_fd,
                                            int owns_host_fd,
                                            uint8_t filetype,
                                            uint64_t rights_base,
                                            uint64_t rights_inheriting,
                                            const char* host_path,
                                            const char* preopen_path,
                                            uint32_t* out_fd) {
    uint32_t i;
    wasm__wasi_fd_entry_t* entry;
    char* copied_host_path = NULL;
    char* copied_preopen_path = NULL;

    if (!rt || !rt->wasi_state) {
        if (owns_host_fd && host_fd >= 0) (void)wasm__wasi_host_close(host_fd);
        return WASM_ERR_MALFORMED;
    }
    if (host_path) {
        copied_host_path = wasm__wasi_strdup(&rt->allocator, host_path);
        if (!copied_host_path) goto fail;
    }
    if (preopen_path) {
        copied_preopen_path = wasm__wasi_strdup(&rt->allocator, preopen_path);
        if (!copied_preopen_path) goto fail;
    }

    for (i = 3u; i < WASM__WASI_MAX_FDS; i++) {
        entry = &rt->wasi_state->fds[i];
        if (entry->used) continue;
        memset(entry, 0, sizeof(*entry));
        entry->used = 1;
        entry->host_fd = host_fd;
        entry->owns_host_fd = owns_host_fd;
        entry->filetype = filetype;
        entry->rights_base = rights_base;
        entry->rights_inheriting = rights_inheriting;
        entry->is_preopen = preopen_path ? 1 : 0;
        entry->can_path = preopen_path != NULL || filetype == WASM__WASI_FILETYPE_DIRECTORY;
        entry->host_path = copied_host_path;
        entry->preopen_path = copied_preopen_path;
        if (out_fd) *out_fd = i;
        return WASM_OK;
    }

fail:
    wasm__free(&rt->allocator, copied_host_path);
    wasm__free(&rt->allocator, copied_preopen_path);
    if (owns_host_fd && host_fd >= 0) (void)wasm__wasi_host_close(host_fd);
    return WASM_ERR_OOM;
}

WASM_PRIVATE wasm_error_t wasm__wasi_state_preopen_dir(wasm_runtime_t* rt, const char* host_path,
                                                      const char* guest_path) {
    wasm__wasi_host_stat_t st;
    int host_fd = -1;
    int owns_host_fd = 0;

    if (!rt || !rt->wasi_state || !host_path || !guest_path || !guest_path[0]) return WASM_ERR_MALFORMED;
#if defined(_WIN32)
    if (!wasm__wasi_windows_stat_path(&rt->allocator, host_path, &st)) return WASM_ERR_MALFORMED;
#elif defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        int flags = O_RDONLY;

#ifdef O_DIRECTORY
        flags |= O_DIRECTORY;
#endif
#ifdef O_CLOEXEC
        flags |= O_CLOEXEC;
#endif
        host_fd = open(host_path, flags);
        if (host_fd < 0) return WASM_ERR_MALFORMED;
        owns_host_fd = 1;
        if (!wasm__wasi_host_fstat(host_fd, &st)) {
            (void)wasm__wasi_host_close(host_fd);
            return WASM_ERR_MALFORMED;
        }
    }
#else
    (void)st;
    return WASM_ERR_MALFORMED;
#endif
    if (wasm__wasi_filetype_from_mode((int)st.st_mode) != WASM__WASI_FILETYPE_DIRECTORY) {
        if (owns_host_fd) (void)wasm__wasi_host_close(host_fd);
        return WASM_ERR_MALFORMED;
    }
    return wasm__wasi_state_add_fd(rt, host_fd, owns_host_fd, WASM__WASI_FILETYPE_DIRECTORY,
                                   wasm__wasi_filetype_rights(WASM__WASI_FILETYPE_DIRECTORY), WASM__WASI_RIGHTS_ALL,
                                   host_path, guest_path, NULL);
}

WASM_PRIVATE wasm_error_t wasm__wasi_state_ensure(wasm_runtime_t* rt) {
    wasm__wasi_state_t* state;

    if (!rt) return WASM_ERR_MALFORMED;
    if (rt->wasi_state) return WASM_OK;

    state = (wasm__wasi_state_t*)wasm__calloc(&rt->allocator, 1u, sizeof(*state));
    if (!state) return WASM_ERR_OOM;

    state->fds[WASM__WASI_FD_STDIN].host_fd = -1;
    state->fds[WASM__WASI_FD_STDOUT].host_fd = -1;
    state->fds[WASM__WASI_FD_STDERR].host_fd = -1;
    wasm__wasi_fd_entry_init_stdio(&state->fds[WASM__WASI_FD_STDIN], wasm__wasi_host_fileno(stdin));
    wasm__wasi_fd_entry_init_stdio(&state->fds[WASM__WASI_FD_STDOUT], wasm__wasi_host_fileno(stdout));
    wasm__wasi_fd_entry_init_stdio(&state->fds[WASM__WASI_FD_STDERR], wasm__wasi_host_fileno(stderr));

    /* No host directory is preopened implicitly. Embedders get stdio and the
     * non-filesystem preview1 helpers, but guest path operations have no
     * directory capability and therefore return BADF. */
    rt->wasi_state = state;
    return WASM_OK;
}

WASM_PRIVATE wasm__wasi_fd_entry_t* wasm__wasi_fd_entry(wasm_runtime_t* rt, uint32_t fd) {
    if (!rt || !rt->wasi_state || fd >= WASM__WASI_MAX_FDS) return NULL;
    if (!rt->wasi_state->fds[fd].used) return NULL;
    return &rt->wasi_state->fds[fd];
}

WASM_PRIVATE uint64_t wasm__wasi_filetype_rights(uint8_t filetype) {
    const uint64_t sock = WASM__WASI_RIGHT_SOCK_SHUTDOWN | WASM__WASI_RIGHT_SOCK_ACCEPT;
    const uint64_t file_only = WASM__WASI_RIGHT_FD_READ | WASM__WASI_RIGHT_FD_WRITE | WASM__WASI_RIGHT_FD_SEEK |
                               WASM__WASI_RIGHT_FD_TELL | WASM__WASI_RIGHT_FD_ALLOCATE |
                               WASM__WASI_RIGHT_FD_FILESTAT_SET_SIZE;
    const uint64_t dir_only = WASM__WASI_RIGHT_PATH_CREATE_DIRECTORY | WASM__WASI_RIGHT_PATH_CREATE_FILE |
                              WASM__WASI_RIGHT_PATH_LINK_SOURCE | WASM__WASI_RIGHT_PATH_LINK_TARGET |
                              WASM__WASI_RIGHT_PATH_OPEN | WASM__WASI_RIGHT_FD_READDIR |
                              WASM__WASI_RIGHT_PATH_READLINK | WASM__WASI_RIGHT_PATH_RENAME_SOURCE |
                              WASM__WASI_RIGHT_PATH_RENAME_TARGET | WASM__WASI_RIGHT_PATH_FILESTAT_GET |
                              WASM__WASI_RIGHT_PATH_FILESTAT_SET_SIZE | WASM__WASI_RIGHT_PATH_FILESTAT_SET_TIMES |
                              WASM__WASI_RIGHT_PATH_SYMLINK | WASM__WASI_RIGHT_PATH_REMOVE_DIRECTORY |
                              WASM__WASI_RIGHT_PATH_UNLINK_FILE;

    switch (filetype) {
        case WASM__WASI_FILETYPE_DIRECTORY:
            return WASM__WASI_RIGHTS_ALL & ~(file_only | sock);
        case WASM__WASI_FILETYPE_REGULAR_FILE:
            return WASM__WASI_RIGHTS_ALL & ~(dir_only | sock);
        default:
            return WASM__WASI_RIGHTS_ALL & ~dir_only;
    }
}

WASM_PRIVATE uint32_t wasm__wasi_fd_lookup(wasm_runtime_t* rt, uint32_t fd, uint64_t rights,
                                           wasm__wasi_fd_entry_t** out_entry) {
    wasm__wasi_fd_entry_t* entry = wasm__wasi_fd_entry(rt, fd);
    uint64_t missing;

    *out_entry = NULL;
    if (!entry || !wasm__wasi_entry_has_host(entry)) return WASM__WASI_ERRNO_BADF;
    missing = rights & ~entry->rights_base;
    if (missing != 0u) {
        if (entry->filetype == WASM__WASI_FILETYPE_DIRECTORY)
            return (missing & ~wasm__wasi_filetype_rights(entry->filetype)) != 0u ? WASM__WASI_ERRNO_ISDIR
                                                                                  : WASM__WASI_ERRNO_NOTCAPABLE;
        if (entry->filetype != WASM__WASI_FILETYPE_REGULAR_FILE &&
            (missing & ~(WASM__WASI_RIGHT_FD_SEEK | WASM__WASI_RIGHT_FD_TELL)) == 0u)
            return WASM__WASI_ERRNO_SPIPE;
        return WASM__WASI_ERRNO_NOTCAPABLE;
    }
    *out_entry = entry;
    return WASM__WASI_ERRNO_SUCCESS;
}

WASM_PRIVATE uint32_t wasm__wasi_host_fd_lookup(wasm_runtime_t* rt, uint32_t fd, uint64_t rights,
                                                wasm__wasi_fd_entry_t** out_entry) {
    uint32_t result = wasm__wasi_fd_lookup(rt, fd, rights, out_entry);

    if (result == WASM__WASI_ERRNO_SUCCESS && (*out_entry)->host_fd < 0) return WASM__WASI_ERRNO_BADF;
    return result;
}

WASM_PRIVATE uint32_t wasm__wasi_dir_lookup(wasm_runtime_t* rt, uint32_t fd, uint64_t rights,
                                            wasm__wasi_fd_entry_t** out_entry) {
    wasm__wasi_fd_entry_t* entry = wasm__wasi_fd_entry(rt, fd);

    *out_entry = NULL;
    if (!entry) return WASM__WASI_ERRNO_BADF;
    if (entry->filetype != WASM__WASI_FILETYPE_DIRECTORY) return WASM__WASI_ERRNO_NOTDIR;
    if (!wasm__wasi_entry_can_path(entry)) return WASM__WASI_ERRNO_BADF;
    return wasm__wasi_fd_lookup(rt, fd, rights, out_entry);
}

static int wasm__wasi_read_guest_bytes(const wasm_allocator_t* a, wasm_memory_t* memory,
                                       uint64_t mem_size,
                                       uint32_t ptr,
                                       uint32_t len,
                                       uint8_t** out_bytes) {
    uint8_t* copy;

    if (!memory || !out_bytes) return 0;
    *out_bytes = NULL;
    if (!wasm__range_in_bounds_u64((uint64_t)ptr, (uint64_t)len, mem_size)) return 0;
    copy = (uint8_t*)wasm__malloc(a, (size_t)len + 1u);
    if (!copy) return 0;
    if (len > 0u) memcpy(copy, memory->data + ptr, len);
    copy[len] = 0u;
    *out_bytes = copy;
    return 1;
}

WASM_PRIVATE int wasm__wasi_read_guest_string(const wasm_allocator_t* a, wasm_memory_t* memory,
                                        uint64_t mem_size,
                                        uint32_t ptr,
                                        uint32_t len,
                                        char** out_text) {
    uint8_t* bytes = NULL;

    if (!out_text) return 0;
    *out_text = NULL;
    if (!wasm__wasi_read_guest_bytes(a, memory, mem_size, ptr, len, &bytes)) return 0;
    *out_text = (char*)bytes;
    return 1;
}

static int wasm__wasi_path_is_separator(char c) {
#if defined(_WIN32)
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

WASM_PRIVATE int wasm__wasi_path_walk(const char* path, uint32_t depth, uint32_t* out_depth) {
    const char* p = path;

    if (!path) return 0;
    if (wasm__wasi_path_is_separator(path[0])) return 0;
    while (*p) {
        const char* start = p;
        size_t len;

        while (*p && !wasm__wasi_path_is_separator(*p)) {
#if defined(_WIN32)
            if (*p == ':') return 0;
#endif
            p++;
        }
        len = (size_t)(p - start);
        if (len == 2u && start[0] == '.' && start[1] == '.') {
            if (depth == 0u) return 0;
            depth--;
        } else if (len > 0u && !(len == 1u && start[0] == '.')) {
            depth++;
        }
        while (wasm__wasi_path_is_separator(*p)) p++;
    }
    if (out_depth) *out_depth = depth;
    return 1;
}

WASM_PRIVATE uint32_t wasm__wasi_read_guest_path(const wasm_allocator_t* a, wasm_memory_t* memory,
                                           uint64_t mem_size,
                                           uint32_t ptr,
                                           uint32_t len,
                                           char** out_path) {
    char* path = NULL;

    if (!out_path) return WASM__WASI_ERRNO_FAULT;
    *out_path = NULL;
    if (!wasm__wasi_read_guest_string(a, memory, mem_size, ptr, len, &path)) return WASM__WASI_ERRNO_FAULT;
    if (strlen(path) != (size_t)len) {
        wasm__free(a, path);
        return WASM__WASI_ERRNO_INVAL;
    }
    if (!wasm__wasi_path_walk(path, 0u, NULL)) {
        wasm__free(a, path);
        return WASM__WASI_ERRNO_NOTCAPABLE;
    }
    *out_path = path;
    return WASM__WASI_ERRNO_SUCCESS;
}

WASM_PRIVATE const char* wasm__wasi_entry_host_path(const wasm__wasi_fd_entry_t* entry) {
    if (!entry) return NULL;
    if (entry->host_path) return entry->host_path;
    return entry->preopen_path;
}

WASM_PRIVATE int wasm__wasi_entry_has_host(const wasm__wasi_fd_entry_t* entry) {
    return entry && (entry->host_fd >= 0 || wasm__wasi_entry_host_path(entry) != NULL);
}

WASM_PRIVATE int wasm__wasi_entry_can_path(const wasm__wasi_fd_entry_t* entry) {
    return entry && entry->can_path && wasm__wasi_entry_has_host(entry);
}

WASM_PRIVATE int wasm__wasi_host_read(int fd, void* buf, size_t len, size_t* out_count) {
#if defined(_WIN32)
    int rc = _read(fd, buf, (unsigned int)len);

    if (rc < 0) return 0;
    if (out_count) *out_count = (size_t)rc;
    return 1;
#else
    ssize_t rc = read(fd, buf, len);

    if (rc < 0) return 0;
    if (out_count) *out_count = (size_t)rc;
    return 1;
#endif
}

WASM_PRIVATE int wasm__wasi_host_write(int fd, const void* buf, size_t len, size_t* out_count) {
#if defined(_WIN32)
    int rc = _write(fd, buf, (unsigned int)len);

    if (rc < 0) return 0;
    if (out_count) *out_count = (size_t)rc;
    return 1;
#else
    ssize_t rc = write(fd, buf, len);

    if (rc < 0) return 0;
    if (out_count) *out_count = (size_t)rc;
    return 1;
#endif
}

WASM_PRIVATE int wasm__wasi_host_seek(int fd, int64_t offset, int whence, uint64_t* out_offset) {
#if defined(_WIN32)
    __int64 rc = _lseeki64(fd, (__int64)offset, whence);

    if (rc < 0) return 0;
    if (out_offset) *out_offset = (uint64_t)rc;
    return 1;
#else
    off_t rc = lseek(fd, (off_t)offset, whence);

    if (rc == (off_t)-1) return 0;
    if (out_offset) *out_offset = (uint64_t)rc;
    return 1;
#endif
}

WASM_PRIVATE int wasm__wasi_host_sync(int fd) {
#if defined(_WIN32)
    return _commit(fd) == 0;
#else
    return fsync(fd) == 0;
#endif
}

WASM_PRIVATE int wasm__wasi_host_datasync(int fd) {
#if defined(_WIN32)
    return _commit(fd) == 0;
#elif defined(__APPLE__)
    return fsync(fd) == 0;
#else
    return fdatasync(fd) == 0;
#endif
}

#if defined(_WIN32)
static int64_t wasm__wasi_windows_filetime_to_ns(FILETIME time) {
    uint64_t ticks = ((uint64_t)time.dwHighDateTime << 32) | (uint64_t)time.dwLowDateTime;

    return ticks < UINT64_C(116444736000000000) ? 0 : (int64_t)((ticks - UINT64_C(116444736000000000)) * 100u);
}

static FILETIME wasm__wasi_windows_filetime_from_ns(uint64_t ns) {
    uint64_t ticks = ns / 100u + UINT64_C(116444736000000000);
    FILETIME time;

    time.dwLowDateTime = (DWORD)(ticks & 0xFFFFFFFFu);
    time.dwHighDateTime = (DWORD)(ticks >> 32);
    return time;
}

/* Sets st from `host` and, when `handle` is valid, the device, inode, link count and times GetFileInformationByHandle
 * gives for it. */
static void wasm__wasi_windows_fill_stat(wasm__wasi_host_stat_t* st, const struct __stat64* host, HANDLE handle) {
    BY_HANDLE_FILE_INFORMATION info;

    st->st_dev = (uint64_t)host->st_dev;
    st->st_ino = (uint64_t)host->st_ino;
    st->st_mode = (int)host->st_mode;
    st->st_nlink = (uint64_t)host->st_nlink;
    st->st_size = (int64_t)host->st_size;
    st->st_atime = (int64_t)host->st_atime * 1000000000;
    st->st_mtime = (int64_t)host->st_mtime * 1000000000;
    st->st_ctime = (int64_t)host->st_ctime * 1000000000;
    if (handle != INVALID_HANDLE_VALUE && GetFileInformationByHandle(handle, &info)) {
        st->st_dev = (uint64_t)info.dwVolumeSerialNumber;
        st->st_ino = ((uint64_t)info.nFileIndexHigh << 32) | (uint64_t)info.nFileIndexLow;
        st->st_nlink = (uint64_t)info.nNumberOfLinks;
        st->st_atime = wasm__wasi_windows_filetime_to_ns(info.ftLastAccessTime);
        st->st_mtime = wasm__wasi_windows_filetime_to_ns(info.ftLastWriteTime);
        st->st_ctime = wasm__wasi_windows_filetime_to_ns(info.ftCreationTime);
    }
}
#endif

WASM_PRIVATE int wasm__wasi_host_fstat(int fd, wasm__wasi_host_stat_t* st) {
#if defined(_WIN32)
    struct __stat64 host;

    if (_fstat64(fd, &host) != 0) return 0;
    wasm__wasi_windows_fill_stat(st, &host, (HANDLE)_get_osfhandle(fd));
    return 1;
#else
    return fstat(fd, st) == 0;
#endif
}

WASM_PRIVATE int wasm__wasi_host_ftruncate(int fd, uint64_t size) {
#if defined(_WIN32)
    return _chsize_s(fd, size) == 0;
#else
    return ftruncate(fd, (off_t)size) == 0;
#endif
}

WASM_PRIVATE int wasm__wasi_fstflags_valid(uint32_t flags) {
    const uint32_t atim = WASM__WASI_FSTFLAG_ATIM | WASM__WASI_FSTFLAG_ATIM_NOW;
    const uint32_t mtim = WASM__WASI_FSTFLAG_MTIM | WASM__WASI_FSTFLAG_MTIM_NOW;

    return (flags & ~(atim | mtim)) == 0u && (flags & atim) != atim && (flags & mtim) != mtim;
}

#if WASM__PLATFORM_POSIX
static struct timespec wasm__wasi_timespec(uint64_t ns, int set, int now) {
    struct timespec ts;

    ts.tv_sec = set ? (time_t)(ns / 1000000000u) : 0;
    ts.tv_nsec = set ? (long)(ns % 1000000000u) : now ? UTIME_NOW : UTIME_OMIT;
    return ts;
}

WASM_PRIVATE void wasm__wasi_timespecs(struct timespec times[2], uint64_t atim, uint64_t mtim, uint32_t flags) {
    times[0] = wasm__wasi_timespec(atim, (flags & WASM__WASI_FSTFLAG_ATIM) != 0u,
                                   (flags & WASM__WASI_FSTFLAG_ATIM_NOW) != 0u);
    times[1] = wasm__wasi_timespec(mtim, (flags & WASM__WASI_FSTFLAG_MTIM) != 0u,
                                   (flags & WASM__WASI_FSTFLAG_MTIM_NOW) != 0u);
}
#endif

WASM_PRIVATE int wasm__wasi_host_pread(int fd, void* buf, size_t len, uint64_t offset, size_t* out_count) {
#if defined(_WIN32)
    uint64_t saved = 0u;
    size_t count = 0u;

    if (!wasm__wasi_host_seek(fd, 0, SEEK_CUR, &saved)) return 0;
    if (!wasm__wasi_host_seek(fd, (int64_t)offset, SEEK_SET, NULL)) return 0;
    if (!wasm__wasi_host_read(fd, buf, len, &count)) {
        (void)wasm__wasi_host_seek(fd, (int64_t)saved, SEEK_SET, NULL);
        return 0;
    }
    (void)wasm__wasi_host_seek(fd, (int64_t)saved, SEEK_SET, NULL);
    if (out_count) *out_count = count;
    return 1;
#else
    ssize_t rc = pread(fd, buf, len, (off_t)offset);

    if (rc < 0) return 0;
    if (out_count) *out_count = (size_t)rc;
    return 1;
#endif
}

WASM_PRIVATE int wasm__wasi_host_pwrite(int fd, const void* buf, size_t len, uint64_t offset, size_t* out_count) {
#if defined(_WIN32)
    uint64_t saved = 0u;
    size_t count = 0u;

    if (!wasm__wasi_host_seek(fd, 0, SEEK_CUR, &saved)) return 0;
    if (!wasm__wasi_host_seek(fd, (int64_t)offset, SEEK_SET, NULL)) return 0;
    if (!wasm__wasi_host_write(fd, buf, len, &count)) {
        (void)wasm__wasi_host_seek(fd, (int64_t)saved, SEEK_SET, NULL);
        return 0;
    }
    (void)wasm__wasi_host_seek(fd, (int64_t)saved, SEEK_SET, NULL);
    if (out_count) *out_count = count;
    return 1;
#else
    ssize_t rc = pwrite(fd, buf, len, (off_t)offset);

    if (rc < 0) return 0;
    if (out_count) *out_count = (size_t)rc;
    return 1;
#endif
}

#endif
#if WASM_ENABLE_PLATFORM
#if defined(_WIN32)
WASM_PRIVATE int wasm__wasi_windows_utf8_to_wide(const wasm_allocator_t* a, const char* text, wchar_t** out_wide) {
    int count;
    wchar_t* wide;

    if (!text || !out_wide) return 0;
    *out_wide = NULL;
    count = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    if (count <= 0) return 0;
    wide = (wchar_t*)wasm__malloc_array(a, (size_t)count, sizeof(wchar_t));
    if (!wide) return 0;
    if (MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, count) <= 0) {
        wasm__free(a, wide);
        return 0;
    }
    *out_wide = wide;
    return 1;
}

WASM_PRIVATE int wasm__wasi_windows_wide_to_utf8(const wasm_allocator_t* a, const wchar_t* text, char** out_text) {
    int count;
    char* utf8;

    if (!text || !out_text) return 0;
    *out_text = NULL;
    count = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    if (count <= 0) return 0;
    utf8 = (char*)wasm__malloc(a, (size_t)count);
    if (!utf8) return 0;
    if (WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, count, NULL, NULL) <= 0) {
        wasm__free(a, utf8);
        return 0;
    }
    *out_text = utf8;
    return 1;
}

static void wasm__wasi_windows_normalize_slashes(char* text) {
    char* p;

    if (!text) return;
    for (p = text; *p; ++p) {
        if (*p == '/') *p = '\\';
    }
}

WASM_PRIVATE int wasm__wasi_windows_path_is_absolute(const char* path) {
    if (!path || !path[0]) return 0;
    if (path[0] == '/' || path[0] == '\\') return 1;
    return ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':';
}

WASM_PRIVATE int wasm__wasi_windows_join_path(const wasm_allocator_t* a, const char* base, const char* path, char** out_path) {
    size_t base_len;
    size_t path_len;
    char* joined;

    if (!path || !out_path) return 0;
    *out_path = NULL;
    if (wasm__wasi_windows_path_is_absolute(path)) return 0;
    if (!base || !base[0]) return (*out_path = wasm__wasi_strdup(a, path)) != NULL;

    base_len = strlen(base);
    path_len = strlen(path);
    joined = (char*)wasm__malloc(a, base_len + 1u + path_len + 1u);
    if (!joined) return 0;
    memcpy(joined, base, base_len);
    if (base_len > 0u && joined[base_len - 1u] != '\\' && joined[base_len - 1u] != '/') joined[base_len++] = '\\';
    memcpy(joined + base_len, path, path_len + 1u);
    wasm__wasi_windows_normalize_slashes(joined);
    *out_path = joined;
    return 1;
}

WASM_PRIVATE int wasm__wasi_windows_stat_path(const wasm_allocator_t* a, const char* path, wasm__wasi_host_stat_t* st) {
    wchar_t* wide = NULL;
    struct __stat64 host;
    HANDLE handle;
    int ok;

    if (!path || !st) return 0;
    if (!wasm__wasi_windows_utf8_to_wide(a, path, &wide)) return 0;
    ok = _wstat64(wide, &host) == 0;
    if (ok) {
        handle = CreateFileW(wide, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                             OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        wasm__wasi_windows_fill_stat(st, &host, handle);
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    }
    wasm__free(a, wide);
    return ok;
}

WASM_PRIVATE int wasm__wasi_windows_open_path(const wasm_allocator_t* a, const char* path, int oflags) {
    wchar_t* wide = NULL;
    int fd;

    if (!path) return -1;
    if (!wasm__wasi_windows_utf8_to_wide(a, path, &wide)) {
        errno = EINVAL;
        return -1;
    }
    fd = _wopen(wide, oflags, _S_IREAD | _S_IWRITE);
    wasm__free(a, wide);
    return fd;
}

WASM_PRIVATE uint32_t wasm__wasi_windows_error_to_wasi(DWORD error_code) {
    switch (error_code) {
        case ERROR_SUCCESS:
            return WASM__WASI_ERRNO_SUCCESS;
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
        case ERROR_INVALID_DRIVE:
            return WASM__WASI_ERRNO_NOENT;
        case ERROR_ACCESS_DENIED:
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
            return WASM__WASI_ERRNO_ACCES;
        case ERROR_ALREADY_EXISTS:
        case ERROR_FILE_EXISTS:
            return WASM__WASI_ERRNO_EXIST;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return WASM__WASI_ERRNO_NOMEM;
        case ERROR_DIRECTORY:
            return WASM__WASI_ERRNO_NOTDIR;
        case ERROR_DIR_NOT_EMPTY:
            return WASM__WASI_ERRNO_NOTEMPTY;
        case ERROR_INVALID_NAME:
        case ERROR_INVALID_PARAMETER:
            return WASM__WASI_ERRNO_INVAL;
        case ERROR_PRIVILEGE_NOT_HELD:
            return WASM__WASI_ERRNO_PERM;
        case ERROR_NOT_SAME_DEVICE:
            return WASM__WASI_ERRNO_XDEV;
        case ERROR_NOT_SUPPORTED:
        case ERROR_CALL_NOT_IMPLEMENTED:
            return WASM__WASI_ERRNO_NOSYS;
        default:
            return WASM__WASI_ERRNO_IO;
    }
}

WASM_PRIVATE uint32_t wasm__wasi_windows_set_handle_times(HANDLE handle, uint64_t atim, uint64_t mtim, uint32_t flags) {
    FILETIME access;
    FILETIME write;
    int set_access = (flags & (WASM__WASI_FSTFLAG_ATIM | WASM__WASI_FSTFLAG_ATIM_NOW)) != 0u;
    int set_write = (flags & (WASM__WASI_FSTFLAG_MTIM | WASM__WASI_FSTFLAG_MTIM_NOW)) != 0u;

    GetSystemTimeAsFileTime(&access);
    write = access;
    if ((flags & WASM__WASI_FSTFLAG_ATIM) != 0u) access = wasm__wasi_windows_filetime_from_ns(atim);
    if ((flags & WASM__WASI_FSTFLAG_MTIM) != 0u) write = wasm__wasi_windows_filetime_from_ns(mtim);
    if (!SetFileTime(handle, NULL, set_access ? &access : NULL, set_write ? &write : NULL))
        return wasm__wasi_windows_error_to_wasi(GetLastError());
    return WASM__WASI_ERRNO_SUCCESS;
}

WASM_PRIVATE uint32_t wasm__wasi_windows_set_path_times(const wasm_allocator_t* a, const char* path, int follow,
                                                        uint64_t atim, uint64_t mtim, uint32_t flags) {
    wchar_t* wide = NULL;
    HANDLE handle;
    uint32_t result;

    if (!wasm__wasi_windows_utf8_to_wide(a, path, &wide)) return WASM__WASI_ERRNO_NOMEM;
    handle = CreateFileW(wide, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | (follow ? 0u : FILE_FLAG_OPEN_REPARSE_POINT),
                         NULL);
    wasm__free(a, wide);
    if (handle == INVALID_HANDLE_VALUE) return wasm__wasi_windows_error_to_wasi(GetLastError());
    result = wasm__wasi_windows_set_handle_times(handle, atim, mtim, flags);
    CloseHandle(handle);
    return result;
}

/* Sets *out_final to path with every link followed; returns a WASI errno. */
static uint32_t wasm__wasi_windows_final_path(const wasm_allocator_t* a, const char* path, wchar_t** out_final) {
    wchar_t* wide = NULL;
    wchar_t* final_path = NULL;
    HANDLE handle;
    DWORD size;
    DWORD len;
    uint32_t result;

    *out_final = NULL;
    if (!wasm__wasi_windows_utf8_to_wide(a, path, &wide)) return WASM__WASI_ERRNO_NOMEM;
    handle = CreateFileW(wide, 0u, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS, NULL);
    wasm__free(a, wide);
    if (handle == INVALID_HANDLE_VALUE) return wasm__wasi_windows_error_to_wasi(GetLastError());
    size = GetFinalPathNameByHandleW(handle, NULL, 0u, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (size == 0u) {
        result = wasm__wasi_windows_error_to_wasi(GetLastError());
        CloseHandle(handle);
        return result;
    }
    final_path = (wchar_t*)wasm__malloc_array(a, (size_t)size + 1u, sizeof(wchar_t));
    if (!final_path) {
        CloseHandle(handle);
        return WASM__WASI_ERRNO_NOMEM;
    }
    len = GetFinalPathNameByHandleW(handle, final_path, size + 1u, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(handle);
    if (len == 0u || len > size) {
        wasm__free(a, final_path);
        return WASM__WASI_ERRNO_IO;
    }
    *out_final = final_path;
    return WASM__WASI_ERRNO_SUCCESS;
}

WASM_PRIVATE uint32_t wasm__wasi_windows_check_beneath(const wasm_allocator_t* a, const char* root, const char* path) {
    wchar_t* final_root = NULL;
    wchar_t* final_path = NULL;
    size_t len;
    uint32_t result = wasm__wasi_windows_final_path(a, root, &final_root);

    if (result == WASM__WASI_ERRNO_SUCCESS) result = wasm__wasi_windows_final_path(a, path, &final_path);
    if (result == WASM__WASI_ERRNO_SUCCESS) {
        len = wcslen(final_root);
        while (len > 0u && final_root[len - 1u] == L'\\') len--;
        if (wcsncmp(final_path, final_root, len) != 0 || (final_path[len] != L'\0' && final_path[len] != L'\\'))
            result = WASM__WASI_ERRNO_NOTCAPABLE;
    }
    wasm__free(a, final_root);
    wasm__free(a, final_path);
    return result;
}

WASM_PRIVATE int wasm__wasi_windows_is_link(const wasm_allocator_t* a, const char* path) {
    wchar_t* wide = NULL;
    DWORD attributes;

    if (!wasm__wasi_windows_utf8_to_wide(a, path, &wide)) return 0;
    attributes = GetFileAttributesW(wide);
    wasm__free(a, wide);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0u;
}

WASM_PRIVATE uint32_t wasm__wasi_windows_check_entry(const wasm_allocator_t* a, const wasm__wasi_fd_entry_t* entry) {
    if (!entry->root_path || !entry->host_path) return WASM__WASI_ERRNO_SUCCESS;
    return wasm__wasi_windows_check_beneath(a, entry->root_path, entry->host_path);
}

WASM_PRIVATE uint8_t wasm__wasi_windows_filetype_from_attributes(DWORD attributes) {
    if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) return WASM__WASI_FILETYPE_SYMBOLIC_LINK;
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) return WASM__WASI_FILETYPE_DIRECTORY;
    return WASM__WASI_FILETYPE_REGULAR_FILE;
}

/* The header of REPARSE_DATA_BUFFER and the name fields its symbolic link and mount point forms share. */
typedef struct wasm__wasi_windows_reparse_t {
    ULONG tag;
    USHORT data_length;
    USHORT reserved;
    USHORT substitute_offset;
    USHORT substitute_length;
    USHORT print_offset;
    USHORT print_length;
} wasm__wasi_windows_reparse_t;

#define WASM__WASI_WINDOWS_TAG_SYMLINK 0xA000000Cu
#define WASM__WASI_WINDOWS_TAG_MOUNT_POINT 0xA0000003u
#define WASM__WASI_WINDOWS_SYMLINK_RELATIVE 1u
#define WASM__WASI_WINDOWS_REPARSE_SIZE (16u * 1024u)

static int wasm__wasi_windows_is_separator(char c) {
    return c == '\\' || c == '/';
}

static int wasm__wasi_windows_same_char(char x, char y) {
    if (wasm__wasi_windows_is_separator(x)) return wasm__wasi_windows_is_separator(y);
    if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
    return x == y;
}

/* The length of the host directory `root` when the host path `path` lies beneath it, else 0. */
static size_t wasm__wasi_windows_beneath(const char* root, const char* path) {
    size_t n = strlen(root);

    while (n > 0u && wasm__wasi_windows_is_separator(root[n - 1u])) n--;
    if (n == 0u) return 0u;
    for (size_t i = 0; i < n; i++)
        if (!path[i] || !wasm__wasi_windows_same_char(root[i], path[i])) return 0u;
    return path[n] == '\0' || wasm__wasi_windows_is_separator(path[n]) ? n : 0u;
}

/* Sets *out to the guest's path for the absolute host path `host`: the guest path of the preopen whose host directory
 * holds it most closely, followed by the rest of `host` with `/` separators, or `host` with `/` separators when no
 * preopen holds it. Returns 0 when memory runs out. */
static int wasm__wasi_windows_guest_path(wasm_runtime_t* rt, const char* host, char** out) {
    const char* prefix = "";
    size_t skip = 0u;
    size_t prefix_len;
    size_t rest_len;
    char* made;

    for (uint32_t fd = 0; rt->wasi_state && fd < WASM__WASI_MAX_FDS; fd++) {
        const wasm__wasi_fd_entry_t* entry = &rt->wasi_state->fds[fd];
        size_t n;

        if (!entry->used || !entry->is_preopen || !entry->host_path || !entry->preopen_path) continue;
        n = wasm__wasi_windows_beneath(entry->host_path, host);
        if (n > skip) {
            skip = n;
            prefix = entry->preopen_path;
        }
    }
    prefix_len = strlen(prefix);
    while (prefix_len > 0u && prefix[prefix_len - 1u] == '/') prefix_len--;
    rest_len = strlen(host + skip);
    made = (char*)wasm__malloc(&rt->allocator, prefix_len + rest_len + 2u);
    if (!made) return 0;
    memcpy(made, prefix, prefix_len);
    memcpy(made + prefix_len, host + skip, rest_len + 1u);
    for (char* c = made + prefix_len; *c; c++)
        if (*c == '\\') *c = '/';
    if (skip > 0u && made[0] == '\0') {
        made[0] = '/';
        made[1] = '\0';
    }
    *out = made;
    return 1;
}

WASM_PRIVATE uint32_t wasm__wasi_windows_readlink_path(wasm_runtime_t* rt, const char* path, char** out_target) {
    const wasm_allocator_t* a = &rt->allocator;
    wchar_t* wide_path = NULL;
    HANDLE handle = INVALID_HANDLE_VALUE;
    unsigned char* data = NULL;
    wchar_t* name = NULL;
    char* utf8_name = NULL;
    DWORD got = 0u;
    uint32_t result = WASM__WASI_ERRNO_NOMEM;
    wasm__wasi_windows_reparse_t header;
    size_t names_at;
    size_t offset;
    size_t length;
    int relative = 0;
    const char* shown;

    *out_target = NULL;
    if (!wasm__wasi_windows_utf8_to_wide(a, path, &wide_path)) goto cleanup;
    handle = CreateFileW(wide_path, FILE_READ_ATTRIBUTES,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,
                         NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        result = wasm__wasi_windows_error_to_wasi(GetLastError());
        goto cleanup;
    }
    data = (unsigned char*)wasm__malloc(a, WASM__WASI_WINDOWS_REPARSE_SIZE);
    if (!data) goto cleanup;
    if (!DeviceIoControl(handle, FSCTL_GET_REPARSE_POINT, NULL, 0u, data, WASM__WASI_WINDOWS_REPARSE_SIZE, &got, NULL)) {
        DWORD error = GetLastError();

        result = error == ERROR_NOT_A_REPARSE_POINT ? WASM__WASI_ERRNO_INVAL : wasm__wasi_windows_error_to_wasi(error);
        goto cleanup;
    }
    result = WASM__WASI_ERRNO_INVAL;
    if (got < sizeof(header)) goto cleanup;
    memcpy(&header, data, sizeof(header));
    if (header.tag == WASM__WASI_WINDOWS_TAG_SYMLINK) {
        ULONG flags;

        names_at = sizeof(header) + sizeof(ULONG);
        if (got < names_at) goto cleanup;
        memcpy(&flags, data + sizeof(header), sizeof(flags));
        relative = (flags & WASM__WASI_WINDOWS_SYMLINK_RELATIVE) != 0u;
    } else if (header.tag == WASM__WASI_WINDOWS_TAG_MOUNT_POINT) {
        names_at = sizeof(header);
    } else {
        goto cleanup;
    }
    offset = header.print_length != 0u ? header.print_offset : header.substitute_offset;
    length = header.print_length != 0u ? header.print_length : header.substitute_length;
    if (length % sizeof(wchar_t) != 0u || names_at + offset + length > got) goto cleanup;
    result = WASM__WASI_ERRNO_NOMEM;
    name = (wchar_t*)wasm__malloc(a, length + sizeof(wchar_t));
    if (!name) goto cleanup;
    memcpy(name, data + names_at + offset, length);
    name[length / sizeof(wchar_t)] = L'\0';
    if (!wasm__wasi_windows_wide_to_utf8(a, name, &utf8_name)) goto cleanup;
    shown = utf8_name;
    if (strncmp(shown, "\\??\\", 4u) == 0 || strncmp(shown, "\\\\?\\", 4u) == 0) shown += 4;
    if (relative) {
        char* c;

        *out_target = wasm__wasi_strdup(a, shown);
        if (!*out_target) goto cleanup;
        for (c = *out_target; *c; c++)
            if (*c == '\\') *c = '/';
    } else if (!wasm__wasi_windows_guest_path(rt, shown, out_target)) {
        goto cleanup;
    }
    result = WASM__WASI_ERRNO_SUCCESS;

cleanup:
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    wasm__free(a, wide_path);
    wasm__free(a, data);
    wasm__free(a, name);
    wasm__free(a, utf8_name);
    return result;
}

#endif
#endif
#if WASM_ENABLE_PLATFORM
#if defined(_WIN32)
#define WASM__WASI_STAT_NS(st, x) ((uint64_t)(st)->st_##x##time)
#elif defined(__APPLE__) && defined(_POSIX_C_SOURCE) && !defined(_DARWIN_C_SOURCE)
#define WASM__WASI_STAT_NS(st, x) \
    ((uint64_t)(st)->st_##x##time * UINT64_C(1000000000) + (uint64_t)(st)->st_##x##timensec)
#elif defined(__APPLE__)
#define WASM__WASI_STAT_NS(st, x) \
    ((uint64_t)(st)->st_##x##timespec.tv_sec * UINT64_C(1000000000) + (uint64_t)(st)->st_##x##timespec.tv_nsec)
#else
#define WASM__WASI_STAT_NS(st, x) \
    ((uint64_t)(st)->st_##x##tim.tv_sec * UINT64_C(1000000000) + (uint64_t)(st)->st_##x##tim.tv_nsec)
#endif

WASM_PRIVATE void wasm__wasi_store_filestat(uint8_t* dst, const wasm__wasi_host_stat_t* st) {
    memset(dst, 0, 64u);
    if (!dst || !st) return;
    wasm__store_le64(dst + 0u, (uint64_t)st->st_dev);
    wasm__store_le64(dst + 8u, (uint64_t)st->st_ino);
    dst[16u] = wasm__wasi_filetype_from_mode(st->st_mode);
    wasm__store_le64(dst + 24u, (uint64_t)st->st_nlink);
    wasm__store_le64(dst + 32u, (uint64_t)st->st_size);
    wasm__store_le64(dst + 40u, WASM__WASI_STAT_NS(st, a));
    wasm__store_le64(dst + 48u, WASM__WASI_STAT_NS(st, m));
    wasm__store_le64(dst + 56u, WASM__WASI_STAT_NS(st, c));
}

WASM_PRIVATE int wasm__wasi_entry_stat(const wasm_allocator_t* a, const wasm__wasi_fd_entry_t* entry, wasm__wasi_host_stat_t* st) {
    if (!entry || !st) return 0;
    if (entry->host_fd >= 0) return wasm__wasi_host_fstat(entry->host_fd, st);
#if defined(_WIN32)
    {
        const char* host_path = wasm__wasi_entry_host_path(entry);

        if (!host_path) return 0;
        if (wasm__wasi_windows_check_entry(a, entry) != WASM__WASI_ERRNO_SUCCESS) {
            errno = EACCES;
            return 0;
        }
        return wasm__wasi_windows_stat_path(a, host_path, st);
    }
#else
    (void)a;
    return 0;
#endif
}

#endif
