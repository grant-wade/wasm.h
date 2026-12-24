#include "wasi_path.h"
#include "host.h"
#include "../module.h"
#include "../runtime.h"
#include "../internal/alloc.h"
#include "../portable.h"
#include "wasi_state.h"
#include "wasi_resolve.h"
#include "wasi_io.h"
#include "../memory_internal.h"
#include <errno.h>
#include <string.h>

#if WASM_ENABLE_PLATFORM
#if WASM__PLATFORM_POSIX
/* The WASI errno for making a file that is not a directory at target, whose path must not end in a slash. */
static uint32_t wasm__wasi_new_name_errno(const wasm__wasi_target_t* target) {
    uint32_t result;

    if (!target->must_be_dir) return WASM__WASI_ERRNO_SUCCESS;
    result = wasm__wasi_target_check_dir(target);
    return result == WASM__WASI_ERRNO_SUCCESS ? WASM__WASI_ERRNO_EXIST : result;
}
#endif

#if WASM__PLATFORM_WINDOWS
static HANDLE wasm__wasi_windows_open_link(const wchar_t* path) {
    return CreateFileW(path, 0u, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
}

/* Whether both paths name one file, directory, or link, without following a final link. */
static int wasm__wasi_windows_same_file(const wchar_t* a, const wchar_t* b) {
    BY_HANDLE_FILE_INFORMATION a_info;
    BY_HANDLE_FILE_INFORMATION b_info;
    HANDLE a_handle = wasm__wasi_windows_open_link(a);
    HANDLE b_handle = wasm__wasi_windows_open_link(b);
    int same = a_handle != INVALID_HANDLE_VALUE && b_handle != INVALID_HANDLE_VALUE &&
               GetFileInformationByHandle(a_handle, &a_info) && GetFileInformationByHandle(b_handle, &b_info) &&
               a_info.dwVolumeSerialNumber == b_info.dwVolumeSerialNumber &&
               a_info.nFileIndexHigh == b_info.nFileIndexHigh && a_info.nFileIndexLow == b_info.nFileIndexLow;

    if (a_handle != INVALID_HANDLE_VALUE) CloseHandle(a_handle);
    if (b_handle != INVALID_HANDLE_VALUE) CloseHandle(b_handle);
    return same;
}

/* Renames old_path to new_path with the results of POSIX rename; returns a WASI errno. */
static uint32_t wasm__wasi_windows_rename(const wchar_t* old_path, const wchar_t* new_path) {
    DWORD old_attributes = GetFileAttributesW(old_path);
    DWORD new_attributes;
    int old_is_dir;
    int new_is_dir;
    int removed = 0;
    uint32_t result;

    if (old_attributes == INVALID_FILE_ATTRIBUTES) return wasm__wasi_windows_error_to_wasi(GetLastError());
    old_is_dir = wasm__wasi_windows_filetype_from_attributes(old_attributes) == WASM__WASI_FILETYPE_DIRECTORY;
    new_attributes = GetFileAttributesW(new_path);
    if (new_attributes != INVALID_FILE_ATTRIBUTES && !wasm__wasi_windows_same_file(old_path, new_path)) {
        new_is_dir = wasm__wasi_windows_filetype_from_attributes(new_attributes) == WASM__WASI_FILETYPE_DIRECTORY;
        if (old_is_dir && !new_is_dir) return WASM__WASI_ERRNO_NOTDIR;
        if (!old_is_dir && new_is_dir) return WASM__WASI_ERRNO_ISDIR;
        if ((new_attributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
            if (!RemoveDirectoryW(new_path)) return wasm__wasi_windows_error_to_wasi(GetLastError());
            removed = new_is_dir;
        }
    }
    if (MoveFileExW(old_path, new_path, MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING))
        return WASM__WASI_ERRNO_SUCCESS;
    result = wasm__wasi_windows_error_to_wasi(GetLastError());
    if (removed) (void)CreateDirectoryW(new_path, NULL);
    return result;
}
#endif

static int wasm__wasi_oflags_to_host(uint32_t oflags, uint32_t fdflags, uint64_t rights) {
    int host_flags = 0;
    int can_read = (rights & 0x2u) != 0u;
    int can_write = (rights & 0x40u) != 0u || (fdflags & 0x1u) != 0u;

#ifdef O_BINARY
    host_flags |= O_BINARY;
#endif
    if (!can_write)
        host_flags |= O_RDONLY;
    else if (can_read)
        host_flags |= O_RDWR;
    else
        host_flags |= O_WRONLY;
    if ((fdflags & 0x1u) != 0u) host_flags |= O_APPEND;
#ifdef O_NONBLOCK
    if ((fdflags & 0x4u) != 0u) host_flags |= O_NONBLOCK;
#endif
#ifdef O_DSYNC
    if ((fdflags & 0x2u) != 0u) host_flags |= O_DSYNC;
#endif
#ifdef O_RSYNC
    if ((fdflags & 0x8u) != 0u) host_flags |= O_RSYNC;
#endif
#ifdef O_SYNC
    if ((fdflags & 0x10u) != 0u) host_flags |= O_SYNC;
#endif
    if ((oflags & 0x1u) != 0u) host_flags |= O_CREAT;
#ifdef O_DIRECTORY
    if ((oflags & 0x2u) != 0u) host_flags |= O_DIRECTORY;
#endif
    if ((oflags & 0x4u) != 0u) host_flags |= O_EXCL;
    if ((oflags & 0x8u) != 0u) host_flags |= O_TRUNC;
    return host_flags;
}

WASM_PRIVATE wasm_error_t wasm__wasi_fd_prestat_get(wasm_module_t* mod,
                                              const wasm_value_t* args, uint32_t num_args,
                                              wasm_value_t* results, uint32_t num_results,
                                              void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t prestat_ptr;

    (void)userdata;

    if (!mod || !args || !results || num_args != 2 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "fd_prestat_get", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    if (args[0].of.i32 < 0 || args[1].of.i32 < 0) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_INVAL);
        return WASM_OK;
    }
    prestat_ptr = (uint32_t)args[1].of.i32;
    if (!wasm__range_in_bounds_u64((uint64_t)prestat_ptr, 8u, mem_size)) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_FAULT);
        return WASM_OK;
    }
    entry = wasm__wasi_fd_entry(rt, (uint32_t)args[0].of.i32);
    if (!entry || !entry->is_preopen || !entry->preopen_path) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_BADF);
        return WASM_OK;
    }
    memset(memory->data + prestat_ptr, 0, 8u);
    memory->data[prestat_ptr] = WASM__WASI_PREOPENTYPE_DIR;
    wasm__store_le32(memory->data + prestat_ptr + 4u, (uint32_t)strlen(entry->preopen_path));
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_fd_prestat_dir_name(wasm_module_t* mod,
                                                   const wasm_value_t* args, uint32_t num_args,
                                                   wasm_value_t* results, uint32_t num_results,
                                                   void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t path_ptr;
    uint32_t path_len;
    size_t name_len;

    (void)userdata;

    if (!mod || !args || !results || num_args != 3 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "fd_prestat_dir_name", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    if (args[0].of.i32 < 0 || args[1].of.i32 < 0 || args[2].of.i32 < 0) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_INVAL);
        return WASM_OK;
    }
    entry = wasm__wasi_fd_entry(rt, (uint32_t)args[0].of.i32);
    if (!entry || !entry->is_preopen || !entry->preopen_path) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_BADF);
        return WASM_OK;
    }
    path_ptr = (uint32_t)args[1].of.i32;
    path_len = (uint32_t)args[2].of.i32;
    name_len = strlen(entry->preopen_path);
    if (path_len < name_len) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NAMETOOLONG);
        return WASM_OK;
    }
    if (!wasm__range_in_bounds_u64((uint64_t)path_ptr, path_len, mem_size)) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_FAULT);
        return WASM_OK;
    }
    memcpy(memory->data + path_ptr, entry->preopen_path, name_len);
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_path_create_directory(wasm_module_t* mod,
                                                     const wasm_value_t* args, uint32_t num_args,
                                                     wasm_value_t* results, uint32_t num_results,
                                                     void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t fd_errno;
    char* path = NULL;
    uint32_t path_errno = WASM__WASI_ERRNO_FAULT;

    (void)userdata;

    if (!mod || !args || !results || num_args != 3 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "path_create_directory", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    if (args[0].of.i32 < 0 || args[1].of.i32 < 0 || args[2].of.i32 < 0) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_INVAL);
        return WASM_OK;
    }
    fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_PATH_CREATE_DIRECTORY, &entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    if ((path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[1].of.i32, (uint32_t)args[2].of.i32, &path)) != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, path_errno);
        return WASM_OK;
    }
#if defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        wasm__wasi_target_t target;
        uint32_t result = wasm__wasi_resolve(rt, entry, path, 0, &target);

        if (result == WASM__WASI_ERRNO_SUCCESS && mkdirat(target.dir_fd, target.name, 0777) != 0)
            result = wasm__wasi_errno_from_host(errno);
        wasm__wasi_target_release(rt, &target);
        wasm__wasi_set_errno(results, num_results, result);
    }
#elif defined(_WIN32)
    {
        char* full_path = NULL;
        wchar_t* wide_path = NULL;

        if ((path_errno = wasm__wasi_windows_resolve_path(rt, entry, path, 0, &full_path)) != WASM__WASI_ERRNO_SUCCESS)
            wasm__wasi_set_errno(results, num_results, path_errno);
        else if (!wasm__wasi_windows_utf8_to_wide(&mod->rt->allocator, full_path, &wide_path))
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
        else if (_wmkdir(wide_path) != 0)
            wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(errno));
        else
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
        wasm__free(&mod->rt->allocator, full_path);
        wasm__free(&mod->rt->allocator, wide_path);
    }
#else
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOSYS);
#endif
    wasm__free(&mod->rt->allocator, path);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_path_filestat_get(wasm_module_t* mod,
                                                 const wasm_value_t* args, uint32_t num_args,
                                                 wasm_value_t* results, uint32_t num_results,
                                                 void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t fd_errno;
    char* path = NULL;
    uint32_t path_errno = WASM__WASI_ERRNO_FAULT;
    uint32_t out_ptr;

    (void)userdata;

    if (!mod || !args || !results || num_args != 5 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "path_filestat_get", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    if (args[0].of.i32 < 0 || args[1].of.i32 < 0 || args[2].of.i32 < 0 || args[3].of.i32 < 0 || args[4].of.i32 < 0) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_INVAL);
        return WASM_OK;
    }
    fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_PATH_FILESTAT_GET, &entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    out_ptr = (uint32_t)args[4].of.i32;
    if (!wasm__range_in_bounds_u64((uint64_t)out_ptr, 64u, mem_size) ||
        (path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[2].of.i32, (uint32_t)args[3].of.i32, &path)) != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, path_errno);
        return WASM_OK;
    }
#if defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        wasm__wasi_target_t target;
        struct stat st;
        uint32_t result = wasm__wasi_resolve(rt, entry, path, ((uint32_t)args[1].of.i32 & 0x1u) != 0u, &target);

        if (result == WASM__WASI_ERRNO_SUCCESS) result = wasm__wasi_target_check_dir(&target);
        if (result == WASM__WASI_ERRNO_SUCCESS && fstatat(target.dir_fd, target.name, &st, AT_SYMLINK_NOFOLLOW) != 0)
            result = wasm__wasi_errno_from_host(errno);
        if (result == WASM__WASI_ERRNO_SUCCESS) wasm__wasi_store_filestat(memory->data + out_ptr, &st);
        wasm__wasi_target_release(rt, &target);
        wasm__wasi_set_errno(results, num_results, result);
    }
#elif defined(_WIN32)
    {
        char* full_path = NULL;
        wasm__wasi_host_stat_t st;

        if ((path_errno = wasm__wasi_windows_resolve_path(rt, entry, path, 1, &full_path)) != WASM__WASI_ERRNO_SUCCESS)
            wasm__wasi_set_errno(results, num_results, path_errno);
        else if (!wasm__wasi_windows_stat_path(&mod->rt->allocator, full_path, &st))
            wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(errno));
        else {
            wasm__wasi_store_filestat(memory->data + out_ptr, &st);
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
        }
        wasm__free(&mod->rt->allocator, full_path);
    }
#else
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOSYS);
#endif
    wasm__free(&mod->rt->allocator, path);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_path_filestat_set_times(wasm_module_t* mod,
                                                       const wasm_value_t* args, uint32_t num_args,
                                                       wasm_value_t* results, uint32_t num_results,
                                                       void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    char* path = NULL;
    uint64_t atim;
    uint64_t mtim;
    uint32_t flags;
    uint32_t result;

    (void)userdata;

    if (!mod || !args || !results || num_args != 7 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "path_filestat_set_times", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    atim = (uint64_t)args[4].of.i64;
    mtim = (uint64_t)args[5].of.i64;
    flags = (uint32_t)args[6].of.i32;
    result = wasm__wasi_dir_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_PATH_FILESTAT_SET_TIMES, &entry);
    if (result == WASM__WASI_ERRNO_SUCCESS && !wasm__wasi_fstflags_valid(flags)) result = WASM__WASI_ERRNO_INVAL;
    if (result == WASM__WASI_ERRNO_SUCCESS)
        result = wasm__wasi_read_guest_path(&rt->allocator, memory, mem_size, (uint32_t)args[2].of.i32,
                                            (uint32_t)args[3].of.i32, &path);
    if (result != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, result);
        return WASM_OK;
    }
#if WASM__PLATFORM_POSIX
    {
        wasm__wasi_target_t target;
        struct timespec times[2];

        wasm__wasi_timespecs(times, atim, mtim, flags);
        result = wasm__wasi_resolve(rt, entry, path, ((uint32_t)args[1].of.i32 & 0x1u) != 0u, &target);
        if (result == WASM__WASI_ERRNO_SUCCESS) result = wasm__wasi_target_check_dir(&target);
        if (result == WASM__WASI_ERRNO_SUCCESS && utimensat(target.dir_fd, target.name, times, AT_SYMLINK_NOFOLLOW) != 0)
            result = wasm__wasi_errno_from_host(errno);
        wasm__wasi_target_release(rt, &target);
    }
#elif WASM__PLATFORM_WINDOWS
    {
        char* full_path = NULL;
        int follow = ((uint32_t)args[1].of.i32 & 0x1u) != 0u;

        result = wasm__wasi_windows_resolve_path(rt, entry, path, follow, &full_path);
        if (result == WASM__WASI_ERRNO_SUCCESS)
            result = wasm__wasi_windows_set_path_times(&rt->allocator, full_path, follow, atim, mtim, flags);
        wasm__free(&rt->allocator, full_path);
    }
#else
    (void)atim;
    (void)mtim;
    result = WASM__WASI_ERRNO_NOSYS;
#endif
    wasm__free(&rt->allocator, path);
    wasm__wasi_set_errno(results, num_results, result);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_path_link(wasm_module_t* mod,
                                         const wasm_value_t* args, uint32_t num_args,
                                         wasm_value_t* results, uint32_t num_results,
                                         void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* old_entry;
    wasm__wasi_fd_entry_t* new_entry = NULL;
    uint32_t fd_errno;
    char* old_path = NULL;
    char* new_path = NULL;
    uint32_t path_errno = WASM__WASI_ERRNO_FAULT;

    (void)userdata;

    if (!mod || !args || !results || num_args != 7 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "path_link", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_PATH_LINK_SOURCE, &old_entry);
    if (fd_errno == WASM__WASI_ERRNO_SUCCESS)
        fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[4].of.i32, WASM__WASI_RIGHT_PATH_LINK_TARGET, &new_entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    if ((path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[2].of.i32, (uint32_t)args[3].of.i32, &old_path)) != WASM__WASI_ERRNO_SUCCESS ||
        (path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[5].of.i32, (uint32_t)args[6].of.i32, &new_path)) != WASM__WASI_ERRNO_SUCCESS) {
        wasm__free(&mod->rt->allocator, old_path);
        wasm__free(&mod->rt->allocator, new_path);
        wasm__wasi_set_errno(results, num_results, path_errno);
        return WASM_OK;
    }
#if defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        wasm__wasi_target_t old_target;
        wasm__wasi_target_t new_target;
        uint32_t result = wasm__wasi_resolve(rt, old_entry, old_path, ((uint32_t)args[1].of.i32 & 0x1u) != 0u, &old_target);
        uint32_t new_result = wasm__wasi_resolve(rt, new_entry, new_path, 0, &new_target);

        if (result == WASM__WASI_ERRNO_SUCCESS) result = new_result;
        if (result == WASM__WASI_ERRNO_SUCCESS) result = wasm__wasi_target_check_dir(&old_target);
        if (result == WASM__WASI_ERRNO_SUCCESS) result = wasm__wasi_new_name_errno(&new_target);
        if (result == WASM__WASI_ERRNO_SUCCESS &&
            linkat(old_target.dir_fd, old_target.name, new_target.dir_fd, new_target.name, 0) != 0)
            result = wasm__wasi_errno_from_host(errno);
        wasm__wasi_target_release(rt, &old_target);
        wasm__wasi_target_release(rt, &new_target);
        wasm__wasi_set_errno(results, num_results, result);
    }
#elif defined(_WIN32)
    {
        char* old_full_path = NULL;
        char* new_full_path = NULL;
        wchar_t* old_wide_path = NULL;
        wchar_t* new_wide_path = NULL;

        if ((path_errno = wasm__wasi_windows_resolve_path(rt, old_entry, old_path, 0, &old_full_path)) !=
                WASM__WASI_ERRNO_SUCCESS ||
            (path_errno = wasm__wasi_windows_resolve_path(rt, new_entry, new_path, 0, &new_full_path)) !=
                WASM__WASI_ERRNO_SUCCESS)
            wasm__wasi_set_errno(results, num_results, path_errno);
        else if (!wasm__wasi_windows_utf8_to_wide(&mod->rt->allocator, old_full_path, &old_wide_path) ||
                 !wasm__wasi_windows_utf8_to_wide(&mod->rt->allocator, new_full_path, &new_wide_path))
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
        else if (!CreateHardLinkW(new_wide_path, old_wide_path, NULL))
            wasm__wasi_set_errno(results, num_results, wasm__wasi_windows_error_to_wasi(GetLastError()));
        else
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
        wasm__free(&mod->rt->allocator, old_full_path);
        wasm__free(&mod->rt->allocator, new_full_path);
        wasm__free(&mod->rt->allocator, old_wide_path);
        wasm__free(&mod->rt->allocator, new_wide_path);
    }
#else
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOSYS);
#endif
    wasm__free(&mod->rt->allocator, old_path);
    wasm__free(&mod->rt->allocator, new_path);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_path_open(wasm_module_t* mod,
                                         const wasm_value_t* args, uint32_t num_args,
                                         wasm_value_t* results, uint32_t num_results,
                                         void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    char* path = NULL;
    uint32_t path_errno = WASM__WASI_ERRNO_FAULT;
    uint32_t opened_fd_ptr;
    uint32_t fd_errno;
    uint32_t new_fd = 0u;
    uint64_t needed;
    uint64_t base;
    uint64_t inheriting;

    (void)userdata;

    if (!mod || !args || !results || num_args != 9 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "path_open", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    needed = WASM__WASI_RIGHT_PATH_OPEN;
    if (((uint32_t)args[4].of.i32 & 0x1u) != 0u) needed |= WASM__WASI_RIGHT_PATH_CREATE_FILE;
    if (((uint32_t)args[4].of.i32 & 0x8u) != 0u) needed |= WASM__WASI_RIGHT_PATH_FILESTAT_SET_SIZE;
    fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[0].of.i32, needed, &entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    base = (uint64_t)args[5].of.i64 & entry->rights_inheriting;
    inheriting = (uint64_t)args[6].of.i64 & entry->rights_inheriting;
    opened_fd_ptr = (uint32_t)args[8].of.i32;
    if (!wasm__range_in_bounds_u64((uint64_t)opened_fd_ptr, 4u, mem_size) ||
        (path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[2].of.i32, (uint32_t)args[3].of.i32, &path)) != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, path_errno);
        return WASM_OK;
    }
#if defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        int host_flags = wasm__wasi_oflags_to_host((uint32_t)args[4].of.i32, (uint32_t)args[7].of.i32,
                                                   base);
        int follow = ((uint32_t)args[1].of.i32 & 0x1u) != 0u &&
                     ((uint32_t)args[4].of.i32 & (0x1u | 0x4u)) != (0x1u | 0x4u);
        wasm__wasi_target_t target;
        uint32_t result = wasm__wasi_resolve(rt, entry, path, follow, &target);
        int host_fd = -1;

        if (result == WASM__WASI_ERRNO_SUCCESS && target.must_be_dir) {
            if ((host_flags & O_CREAT) != 0)
                result = WASM__WASI_ERRNO_ISDIR;
            else
                host_flags |= O_DIRECTORY;
        }
        if (result == WASM__WASI_ERRNO_SUCCESS) {
            host_fd = openat(target.dir_fd, target.name, host_flags | O_NOFOLLOW, 0666);
            /* FreeBSD reports a symlink opened with O_NOFOLLOW as EMLINK. */
            if (host_fd < 0) result = wasm__wasi_errno_from_host(errno == EMLINK ? ELOOP : errno);
        }
        wasm__wasi_target_release(rt, &target);
        if (host_fd < 0)
            wasm__wasi_set_errno(results, num_results, result);
        else {
            struct stat st;
            uint8_t filetype;

            if (fstat(host_fd, &st) != 0) {
                int saved_errno = errno;

                (void)wasm__wasi_host_close(host_fd);
                wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(saved_errno));
            } else {
                filetype = wasm__wasi_filetype_from_mode(st.st_mode);
                if (wasm__wasi_state_add_fd(rt, host_fd, 1, filetype, base & wasm__wasi_filetype_rights(filetype),
                                            inheriting, NULL, NULL, &new_fd) != WASM_OK)
                    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
                else
                    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
            }
        }
    }
#elif defined(_WIN32)
    {
        char* full_path = NULL;
        uint32_t oflags = (uint32_t)args[4].of.i32;
        int host_flags = wasm__wasi_oflags_to_host(oflags, (uint32_t)args[7].of.i32, base);
        wasm__wasi_host_stat_t st;
        uint8_t filetype = WASM__WASI_FILETYPE_UNKNOWN;

        if ((path_errno = wasm__wasi_windows_resolve_path(rt, entry, path, 1, &full_path)) != WASM__WASI_ERRNO_SUCCESS)
            wasm__wasi_set_errno(results, num_results, path_errno);
        else if ((oflags & 0x2u) != 0u) {
            if (!wasm__wasi_windows_stat_path(&mod->rt->allocator, full_path, &st))
                wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(errno));
            else if (wasm__wasi_filetype_from_mode(st.st_mode) != WASM__WASI_FILETYPE_DIRECTORY)
                wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOTDIR);
            else if (wasm__wasi_state_add_fd(rt, -1, 0, WASM__WASI_FILETYPE_DIRECTORY,
                                             base & wasm__wasi_filetype_rights(WASM__WASI_FILETYPE_DIRECTORY),
                                             inheriting, full_path, NULL, &new_fd) != WASM_OK)
                wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
            else {
                wasm__wasi_fd_entry_t* opened = &rt->wasi_state->fds[new_fd];

                opened->root_path = wasm__wasi_strdup(&rt->allocator, entry->root_path ? entry->root_path
                                                                                       : wasm__wasi_entry_host_path(entry));
                if (!opened->root_path) {
                    wasm__wasi_fd_entry_reset(&rt->allocator, opened);
                    new_fd = 0u;
                    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
                } else {
                    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
                }
            }
        } else {
            int host_fd = wasm__wasi_windows_open_path(&mod->rt->allocator, full_path, host_flags);

            if (host_fd < 0)
                wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(errno));
            else if (!wasm__wasi_host_fstat(host_fd, &st)) {
                int saved_errno = errno;

                (void)wasm__wasi_host_close(host_fd);
                wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(saved_errno));
            } else {
                filetype = wasm__wasi_filetype_from_mode(st.st_mode);
                if (wasm__wasi_state_add_fd(rt, host_fd, 1, filetype, base & wasm__wasi_filetype_rights(filetype),
                                            inheriting, full_path, NULL, &new_fd) != WASM_OK)
                    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
                else
                    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
            }
        }
        wasm__free(&mod->rt->allocator, full_path);
    }
#else
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOSYS);
#endif
    if (new_fd != 0u) {
        rt->wasi_state->fds[new_fd].fdflags = (uint16_t)args[7].of.i32;
        wasm__store_le32(memory->data + opened_fd_ptr, new_fd);
    }
    wasm__free(&mod->rt->allocator, path);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_path_readlink(wasm_module_t* mod,
                                             const wasm_value_t* args, uint32_t num_args,
                                             wasm_value_t* results, uint32_t num_results,
                                             void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t fd_errno;
    char* path = NULL;
    uint32_t path_errno = WASM__WASI_ERRNO_FAULT;

    (void)userdata;

    if (!mod || !args || !results || num_args != 6 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "path_readlink", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_PATH_READLINK, &entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    if (!wasm__range_in_bounds_u64((uint64_t)(uint32_t)args[3].of.i32, (uint64_t)(uint32_t)args[4].of.i32, mem_size) ||
        !wasm__range_in_bounds_u64((uint64_t)(uint32_t)args[5].of.i32, 4u, mem_size) ||
        (path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[1].of.i32, (uint32_t)args[2].of.i32, &path)) != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, path_errno);
        return WASM_OK;
    }
#if defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        wasm__wasi_target_t target;
        uint32_t result = wasm__wasi_resolve(rt, entry, path, 0, &target);

        if (result == WASM__WASI_ERRNO_SUCCESS) result = wasm__wasi_target_check_dir(&target);
        if (result == WASM__WASI_ERRNO_SUCCESS) {
            ssize_t rc = readlinkat(target.dir_fd, target.name, (char*)memory->data + (uint32_t)args[3].of.i32,
                                    (size_t)(uint32_t)args[4].of.i32);

            if (rc < 0)
                result = wasm__wasi_errno_from_host(errno);
            else
                wasm__store_le32(memory->data + (uint32_t)args[5].of.i32, (uint32_t)rc);
        }
        wasm__wasi_target_release(rt, &target);
        wasm__wasi_set_errno(results, num_results, result);
    }
#elif defined(_WIN32)
    {
        char* full_path = NULL;
        char* target_path = NULL;
        size_t target_len;
        uint32_t link_errno = WASM__WASI_ERRNO_SUCCESS;

        if ((link_errno = wasm__wasi_windows_resolve_path(rt, entry, path, 0, &full_path)) != WASM__WASI_ERRNO_SUCCESS)
            wasm__wasi_set_errno(results, num_results, link_errno);
        else if ((link_errno = wasm__wasi_windows_readlink_path(rt, full_path, &target_path)) != WASM__WASI_ERRNO_SUCCESS) {
            wasm__wasi_set_errno(results, num_results, link_errno);
        } else {
            target_len = strlen(target_path);
            if (target_len > (size_t)(uint32_t)args[4].of.i32) target_len = (size_t)(uint32_t)args[4].of.i32;
            memcpy(memory->data + (uint32_t)args[3].of.i32, target_path, target_len);
            wasm__store_le32(memory->data + (uint32_t)args[5].of.i32, (uint32_t)target_len);
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
        }
        wasm__free(&mod->rt->allocator, full_path);
        wasm__free(&mod->rt->allocator, target_path);
    }
#else
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOSYS);
#endif
    wasm__free(&mod->rt->allocator, path);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_path_remove_directory(wasm_module_t* mod,
                                                     const wasm_value_t* args, uint32_t num_args,
                                                     wasm_value_t* results, uint32_t num_results,
                                                     void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t fd_errno;
    char* path = NULL;
    uint32_t path_errno = WASM__WASI_ERRNO_FAULT;

    (void)userdata;

    if (!mod || !args || !results || num_args != 3 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "path_remove_directory", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_PATH_REMOVE_DIRECTORY, &entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    if ((path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[1].of.i32, (uint32_t)args[2].of.i32, &path)) != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, path_errno);
        return WASM_OK;
    }
#if defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        wasm__wasi_target_t target;
        uint32_t result = wasm__wasi_resolve(rt, entry, path, 0, &target);

        if (result == WASM__WASI_ERRNO_SUCCESS && unlinkat(target.dir_fd, target.name, AT_REMOVEDIR) != 0)
            result = wasm__wasi_errno_from_host(errno);
        wasm__wasi_target_release(rt, &target);
        wasm__wasi_set_errno(results, num_results, result);
    }
#elif defined(_WIN32)
    {
        char* full_path = NULL;
        wchar_t* wide_path = NULL;

        if ((path_errno = wasm__wasi_windows_resolve_path(rt, entry, path, 0, &full_path)) != WASM__WASI_ERRNO_SUCCESS)
            wasm__wasi_set_errno(results, num_results, path_errno);
        else if (!wasm__wasi_windows_utf8_to_wide(&mod->rt->allocator, full_path, &wide_path))
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
        else if (_wrmdir(wide_path) != 0)
            wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(errno));
        else
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
        wasm__free(&mod->rt->allocator, full_path);
        wasm__free(&mod->rt->allocator, wide_path);
    }
#else
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOSYS);
#endif
    wasm__free(&mod->rt->allocator, path);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_path_rename(wasm_module_t* mod,
                                           const wasm_value_t* args, uint32_t num_args,
                                           wasm_value_t* results, uint32_t num_results,
                                           void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* old_entry;
    wasm__wasi_fd_entry_t* new_entry = NULL;
    uint32_t fd_errno;
    char* old_path = NULL;
    char* new_path = NULL;
    uint32_t path_errno = WASM__WASI_ERRNO_FAULT;

    (void)userdata;

    if (!mod || !args || !results || num_args != 6 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "path_rename", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_PATH_RENAME_SOURCE, &old_entry);
    if (fd_errno == WASM__WASI_ERRNO_SUCCESS)
        fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[3].of.i32, WASM__WASI_RIGHT_PATH_RENAME_TARGET, &new_entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    if ((path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[1].of.i32, (uint32_t)args[2].of.i32, &old_path)) != WASM__WASI_ERRNO_SUCCESS ||
        (path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[4].of.i32, (uint32_t)args[5].of.i32, &new_path)) != WASM__WASI_ERRNO_SUCCESS) {
        wasm__free(&mod->rt->allocator, old_path);
        wasm__free(&mod->rt->allocator, new_path);
        wasm__wasi_set_errno(results, num_results, path_errno);
        return WASM_OK;
    }
#if defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        wasm__wasi_target_t old_target;
        wasm__wasi_target_t new_target;
        uint32_t result = wasm__wasi_resolve(rt, old_entry, old_path, 0, &old_target);
        uint32_t new_result = wasm__wasi_resolve(rt, new_entry, new_path, 0, &new_target);

        if (result == WASM__WASI_ERRNO_SUCCESS) result = new_result;
        if (result == WASM__WASI_ERRNO_SUCCESS) result = wasm__wasi_target_check_dir(&old_target);
        if (result == WASM__WASI_ERRNO_SUCCESS && new_target.must_be_dir) {
            old_target.must_be_dir = 1;
            result = wasm__wasi_target_check_dir(&old_target);
        }
        if (result == WASM__WASI_ERRNO_SUCCESS &&
            renameat(old_target.dir_fd, old_target.name, new_target.dir_fd, new_target.name) != 0)
            result = wasm__wasi_errno_from_host(errno);
        wasm__wasi_target_release(rt, &old_target);
        wasm__wasi_target_release(rt, &new_target);
        wasm__wasi_set_errno(results, num_results, result);
    }
#elif defined(_WIN32)
    {
        char* old_full_path = NULL;
        char* new_full_path = NULL;
        wchar_t* old_wide_path = NULL;
        wchar_t* new_wide_path = NULL;

        if ((path_errno = wasm__wasi_windows_resolve_path(rt, old_entry, old_path, 0, &old_full_path)) !=
                WASM__WASI_ERRNO_SUCCESS ||
            (path_errno = wasm__wasi_windows_resolve_path(rt, new_entry, new_path, 0, &new_full_path)) !=
                WASM__WASI_ERRNO_SUCCESS)
            wasm__wasi_set_errno(results, num_results, path_errno);
        else if (!wasm__wasi_windows_utf8_to_wide(&mod->rt->allocator, old_full_path, &old_wide_path) ||
                 !wasm__wasi_windows_utf8_to_wide(&mod->rt->allocator, new_full_path, &new_wide_path))
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
        else
            wasm__wasi_set_errno(results, num_results, wasm__wasi_windows_rename(old_wide_path, new_wide_path));
        wasm__free(&mod->rt->allocator, old_full_path);
        wasm__free(&mod->rt->allocator, new_full_path);
        wasm__free(&mod->rt->allocator, old_wide_path);
        wasm__free(&mod->rt->allocator, new_wide_path);
    }
#else
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOSYS);
#endif
    wasm__free(&mod->rt->allocator, old_path);
    wasm__free(&mod->rt->allocator, new_path);
    return WASM_OK;
}

static int wasm__wasi_symlink_target_contained(const wasm_allocator_t* a, const char* target, const char* link_path) {
    uint32_t depth = 0u;
    const char* last = link_path;
    const char* p;
    char* parent;
    size_t parent_len;
    int ok;

    for (p = link_path; *p; p++) {
        if (*p == '/' || *p == '\\') last = p;
    }
    parent_len = last == link_path ? 0u : (size_t)(last - link_path);
    parent = (char*)wasm__malloc(a, parent_len + 1u);
    if (!parent) return 0;
    memcpy(parent, link_path, parent_len);
    parent[parent_len] = 0;
    ok = wasm__wasi_path_walk(parent, 0u, &depth) && wasm__wasi_path_walk(target, depth, NULL);
    wasm__free(a, parent);
    return ok;
}

WASM_PRIVATE wasm_error_t wasm__wasi_path_symlink(wasm_module_t* mod,
                                            const wasm_value_t* args, uint32_t num_args,
                                            wasm_value_t* results, uint32_t num_results,
                                            void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t fd_errno;
    char* old_path = NULL;
    char* new_path = NULL;
    uint32_t path_errno = WASM__WASI_ERRNO_FAULT;

    (void)userdata;

    if (!mod || !args || !results || num_args != 5 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "path_symlink", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[2].of.i32, WASM__WASI_RIGHT_PATH_SYMLINK, &entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    if (!wasm__wasi_read_guest_string(&mod->rt->allocator, memory, mem_size, (uint32_t)args[0].of.i32, (uint32_t)args[1].of.i32, &old_path) ||
        (path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[3].of.i32, (uint32_t)args[4].of.i32, &new_path)) !=
            WASM__WASI_ERRNO_SUCCESS) {
        wasm__free(&mod->rt->allocator, old_path);
        wasm__free(&mod->rt->allocator, new_path);
        wasm__wasi_set_errno(results, num_results, path_errno);
        return WASM_OK;
    }
#if WASM__PLATFORM_POSIX
    if (old_path[0] == '/' ? !wasm__wasi_path_in_preopen(rt, old_path)
                           : !wasm__wasi_symlink_target_contained(&mod->rt->allocator, old_path, new_path)) {
#else
    if (!wasm__wasi_symlink_target_contained(&mod->rt->allocator, old_path, new_path)) {
#endif
        wasm__free(&mod->rt->allocator, old_path);
        wasm__free(&mod->rt->allocator, new_path);
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOTCAPABLE);
        return WASM_OK;
    }
#if defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        wasm__wasi_target_t target;
        uint32_t result = wasm__wasi_resolve(rt, entry, new_path, 0, &target);

        if (result == WASM__WASI_ERRNO_SUCCESS) result = wasm__wasi_new_name_errno(&target);
        if (result == WASM__WASI_ERRNO_SUCCESS && symlinkat(old_path, target.dir_fd, target.name) != 0)
            result = wasm__wasi_errno_from_host(errno);
        wasm__wasi_target_release(rt, &target);
        wasm__wasi_set_errno(results, num_results, result);
    }
#elif defined(_WIN32)
    {
        char* new_full_path = NULL;
        char* target_path = NULL;
        char* old_target_probe = NULL;
        size_t parent_len = strlen(new_path);
        wchar_t* old_wide_path = NULL;
        wchar_t* new_wide_path = NULL;
        wasm__wasi_host_stat_t st;
        DWORD flags = 0u;

#ifdef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
        flags |= SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
#endif
        if ((path_errno = wasm__wasi_windows_resolve_path(rt, entry, new_path, 0, &new_full_path)) !=
            WASM__WASI_ERRNO_SUCCESS)
            wasm__wasi_set_errno(results, num_results, path_errno);
        else {
            while (parent_len > 0u && new_path[parent_len - 1u] != '/' && new_path[parent_len - 1u] != '\\') parent_len--;
            target_path = (char*)wasm__malloc(&rt->allocator, parent_len + strlen(old_path) + 1u);
            if (target_path) {
                memcpy(target_path, new_path, parent_len);
                memcpy(target_path + parent_len, old_path, strlen(old_path) + 1u);
                (void)wasm__wasi_windows_resolve_path(rt, entry, target_path, 1, &old_target_probe);
            }
            if (old_target_probe && wasm__wasi_windows_stat_path(&mod->rt->allocator, old_target_probe, &st) &&
                wasm__wasi_filetype_from_mode(st.st_mode) == WASM__WASI_FILETYPE_DIRECTORY)
                flags |= SYMBOLIC_LINK_FLAG_DIRECTORY;
            if (!wasm__wasi_windows_utf8_to_wide(&mod->rt->allocator, old_path, &old_wide_path) ||
                !wasm__wasi_windows_utf8_to_wide(&mod->rt->allocator, new_full_path, &new_wide_path))
                wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
            else if (!CreateSymbolicLinkW(new_wide_path, old_wide_path, flags))
                wasm__wasi_set_errno(results, num_results, wasm__wasi_windows_error_to_wasi(GetLastError()));
            else
                wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
        }
        wasm__free(&mod->rt->allocator, new_full_path);
        wasm__free(&mod->rt->allocator, target_path);
        wasm__free(&mod->rt->allocator, old_target_probe);
        wasm__free(&mod->rt->allocator, old_wide_path);
        wasm__free(&mod->rt->allocator, new_wide_path);
    }
#else
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOSYS);
#endif
    wasm__free(&mod->rt->allocator, old_path);
    wasm__free(&mod->rt->allocator, new_path);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_path_unlink_file(wasm_module_t* mod,
                                                const wasm_value_t* args, uint32_t num_args,
                                                wasm_value_t* results, uint32_t num_results,
                                                void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t fd_errno;
    char* path = NULL;
    uint32_t path_errno = WASM__WASI_ERRNO_FAULT;

    (void)userdata;

    if (!mod || !args || !results || num_args != 3 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "path_unlink_file", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_PATH_UNLINK_FILE, &entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    if ((path_errno = wasm__wasi_read_guest_path(&mod->rt->allocator, memory, mem_size, (uint32_t)args[1].of.i32, (uint32_t)args[2].of.i32, &path)) != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, path_errno);
        return WASM_OK;
    }
#if defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        wasm__wasi_target_t target;
        uint32_t result = wasm__wasi_resolve(rt, entry, path, 0, &target);

        if (result == WASM__WASI_ERRNO_SUCCESS) result = wasm__wasi_target_check_dir(&target);
        if (result == WASM__WASI_ERRNO_SUCCESS && unlinkat(target.dir_fd, target.name, 0) != 0)
            result = wasm__wasi_errno_from_host(errno);
        wasm__wasi_target_release(rt, &target);
        wasm__wasi_set_errno(results, num_results, result);
    }
#elif defined(_WIN32)
    {
        char* full_path = NULL;
        wchar_t* wide_path = NULL;

        if ((path_errno = wasm__wasi_windows_resolve_path(rt, entry, path, 0, &full_path)) != WASM__WASI_ERRNO_SUCCESS)
            wasm__wasi_set_errno(results, num_results, path_errno);
        else if (!wasm__wasi_windows_utf8_to_wide(&mod->rt->allocator, full_path, &wide_path))
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
        else if (_wunlink(wide_path) != 0)
            wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(errno));
        else
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
        wasm__free(&mod->rt->allocator, full_path);
        wasm__free(&mod->rt->allocator, wide_path);
    }
#else
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOSYS);
#endif
    wasm__free(&mod->rt->allocator, path);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_fd_renumber(wasm_module_t* mod,
                                           const wasm_value_t* args, uint32_t num_args,
                                           wasm_value_t* results, uint32_t num_results,
                                           void* userdata) {
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* from_entry;
    wasm__wasi_fd_entry_t* to_entry;
    uint32_t from_fd;
    uint32_t to_fd;

    (void)userdata;

    if (!mod || !results || num_args != 2 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (args[0].of.i32 < 0 || args[1].of.i32 < 0) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_INVAL);
        return WASM_OK;
    }
    from_fd = (uint32_t)args[0].of.i32;
    to_fd = (uint32_t)args[1].of.i32;
    from_entry = wasm__wasi_fd_entry(rt, from_fd);
    to_entry = wasm__wasi_fd_entry(rt, to_fd);
    if (!from_entry || !to_entry) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_BADF);
        return WASM_OK;
    }
    if (from_fd == to_fd) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
        return WASM_OK;
    }
    wasm__wasi_fd_entry_reset(&mod->rt->allocator, to_entry);
    *to_entry = *from_entry;
    memset(from_entry, 0, sizeof(*from_entry));
    from_entry->host_fd = -1;
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_fd_pread(wasm_module_t* mod,
                                        const wasm_value_t* args, uint32_t num_args,
                                        wasm_value_t* results, uint32_t num_results,
                                        void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t fd_errno;
    uint64_t total_read = 0u;
    uint32_t i;

    (void)userdata;

    if (!mod || !args || !results || num_args != 5 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "fd_pread", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    fd_errno = wasm__wasi_host_fd_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_FD_READ | WASM__WASI_RIGHT_FD_SEEK, &entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    if (!wasm__range_in_bounds_u64((uint64_t)(uint32_t)args[4].of.i32, 4u, mem_size) ||
        !wasm__range_in_bounds_u64((uint64_t)(uint32_t)args[1].of.i32, (uint64_t)(uint32_t)args[2].of.i32 * 8u, mem_size)) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_FAULT);
        return WASM_OK;
    }
    for (i = 0; i < (uint32_t)args[2].of.i32; i++) {
        uint8_t* iov = memory->data + (uint32_t)args[1].of.i32 + i * 8u;
        uint32_t buf_ptr = wasm__load_le32(iov);
        uint32_t buf_len = wasm__load_le32(iov + 4u);
        size_t read_count = 0u;

        if (!wasm__range_in_bounds_u64((uint64_t)buf_ptr, (uint64_t)buf_len, mem_size)) {
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_FAULT);
            return WASM_OK;
        }
        if (!wasm__wasi_host_pread(entry->host_fd, memory->data + buf_ptr, (size_t)buf_len,
                                   (uint64_t)args[3].of.i64 + total_read, &read_count)) {
            wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(errno));
            return WASM_OK;
        }
        total_read += (uint64_t)read_count;
        if (read_count != (size_t)buf_len) break;
    }
    wasm__store_le32(memory->data + (uint32_t)args[4].of.i32, (uint32_t)total_read);
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__wasi_fd_pwrite(wasm_module_t* mod,
                                         const wasm_value_t* args, uint32_t num_args,
                                         wasm_value_t* results, uint32_t num_results,
                                         void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t fd_errno;
    uint64_t total_written = 0u;
    uint32_t i;

    (void)userdata;

    if (!mod || !args || !results || num_args != 5 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "fd_pwrite", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    fd_errno = wasm__wasi_host_fd_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_FD_WRITE | WASM__WASI_RIGHT_FD_SEEK, &entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    if (!wasm__range_in_bounds_u64((uint64_t)(uint32_t)args[4].of.i32, 4u, mem_size) ||
        !wasm__range_in_bounds_u64((uint64_t)(uint32_t)args[1].of.i32, (uint64_t)(uint32_t)args[2].of.i32 * 8u, mem_size)) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_FAULT);
        return WASM_OK;
    }
    for (i = 0; i < (uint32_t)args[2].of.i32; i++) {
        const uint8_t* iov = memory->data + (uint32_t)args[1].of.i32 + i * 8u;
        uint32_t buf_ptr = wasm__load_le32(iov);
        uint32_t buf_len = wasm__load_le32(iov + 4u);
        size_t write_count = 0u;

        if (!wasm__range_in_bounds_u64((uint64_t)buf_ptr, (uint64_t)buf_len, mem_size)) {
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_FAULT);
            return WASM_OK;
        }
        if (!wasm__wasi_host_pwrite(entry->host_fd, memory->data + buf_ptr, (size_t)buf_len,
                                    (uint64_t)args[3].of.i64 + total_written, &write_count)) {
            wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(errno));
            return WASM_OK;
        }
        total_written += (uint64_t)write_count;
        if (write_count != (size_t)buf_len) break;
    }
    wasm__store_le32(memory->data + (uint32_t)args[4].of.i32, (uint32_t)total_written);
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
    return WASM_OK;
}

#if WASM__PLATFORM_POSIX || WASM__PLATFORM_WINDOWS
/* Writes a dirent for name at buf + *used, cut short where buf's buf_len bytes run out. */
static void wasm__wasi_put_dirent(uint8_t* buf, uint32_t buf_len, uint32_t* used, uint64_t next, uint64_t ino,
                                  uint8_t filetype, const char* name, uint32_t name_len) {
    uint8_t header[24];
    uint32_t room = buf_len - *used;
    uint32_t count = room < sizeof(header) ? room : (uint32_t)sizeof(header);

    memset(header, 0, sizeof(header));
    wasm__store_le64(header, next);
    wasm__store_le64(header + 8u, ino);
    wasm__store_le32(header + 16u, name_len);
    header[20] = filetype;
    memcpy(buf + *used, header, count);
    *used += count;
    room -= count;
    count = room < name_len ? room : name_len;
    memcpy(buf + *used, name, count);
    *used += count;
}
#endif

WASM_PRIVATE wasm_error_t wasm__wasi_fd_readdir(wasm_module_t* mod,
                                          const wasm_value_t* args, uint32_t num_args,
                                          wasm_value_t* results, uint32_t num_results,
                                          void* userdata) {
    wasm_memory_t* memory;
    uint64_t mem_size;
    wasm_runtime_t* rt;
    wasm__wasi_fd_entry_t* entry;
    uint32_t fd_errno;
    uint32_t buf_ptr;
    uint32_t buf_len;
    uint32_t out_ptr;

    (void)userdata;

    if (!mod || !args || !results || num_args != 5 || num_results != 1) return WASM_ERR_TYPE_MISMATCH;
    rt = mod->rt;
    if (wasm__wasi_state_ensure(rt) != WASM_OK) return WASM_ERR_OOM;
    if (wasm__wasi_get_memory0(mod, "fd_readdir", &memory, &mem_size) != WASM_OK) return WASM_ERR_MALFORMED;
    fd_errno = wasm__wasi_dir_lookup(rt, (uint32_t)args[0].of.i32, WASM__WASI_RIGHT_FD_READDIR, &entry);
    if (fd_errno != WASM__WASI_ERRNO_SUCCESS) {
        wasm__wasi_set_errno(results, num_results, fd_errno);
        return WASM_OK;
    }
    buf_ptr = (uint32_t)args[1].of.i32;
    buf_len = (uint32_t)args[2].of.i32;
    out_ptr = (uint32_t)args[4].of.i32;
    if (!wasm__range_in_bounds_u64((uint64_t)buf_ptr, (uint64_t)buf_len, mem_size) ||
        !wasm__range_in_bounds_u64((uint64_t)out_ptr, 4u, mem_size)) {
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_FAULT);
        return WASM_OK;
    }

#if defined(__unix__) || defined(__unix) || defined(__APPLE__) || defined(__linux__)
    {
        int flags = O_RDONLY;
        int dir_fd;
        DIR* dir;
        struct dirent* host_ent;
        uint64_t cookie = (uint64_t)args[3].of.i64;
        uint64_t index = 0u;
        uint32_t used = 0u;
        int read_errno = 0;

#ifdef O_DIRECTORY
        flags |= O_DIRECTORY;
#endif
#ifdef O_CLOEXEC
        flags |= O_CLOEXEC;
#endif
        dir_fd = openat(entry->host_fd, ".", flags);
        if (dir_fd < 0) {
            wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(errno));
            return WASM_OK;
        }
        dir = fdopendir(dir_fd);
        if (!dir) {
            int saved_errno = errno;

            (void)wasm__wasi_host_close(dir_fd);
            wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(saved_errno));
            return WASM_OK;
        }
        while (used < buf_len) {
            uint8_t filetype = WASM__WASI_FILETYPE_UNKNOWN;
            uint64_t ino;

            errno = 0;
            host_ent = readdir(dir);
            if (!host_ent) {
                read_errno = errno;
                break;
            }
            if (index++ < cookie) continue;
#if defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__) || defined(__DragonFly__)
            /* The BSDs hide d_ino under strict POSIX feature macros; d_fileno is always declared. */
            ino = (uint64_t)host_ent->d_fileno;
#else
            ino = (uint64_t)host_ent->d_ino;
#endif
#ifdef DT_DIR
            switch (host_ent->d_type) {
                case DT_BLK:
                    filetype = WASM__WASI_FILETYPE_BLOCK_DEVICE;
                    break;
                case DT_CHR:
                    filetype = WASM__WASI_FILETYPE_CHARACTER_DEVICE;
                    break;
                case DT_DIR:
                    filetype = WASM__WASI_FILETYPE_DIRECTORY;
                    break;
                case DT_LNK:
                    filetype = WASM__WASI_FILETYPE_SYMBOLIC_LINK;
                    break;
                case DT_REG:
                    filetype = WASM__WASI_FILETYPE_REGULAR_FILE;
                    break;
                default:
                    break;
            }
#endif
            if (filetype == WASM__WASI_FILETYPE_UNKNOWN) {
                struct stat st;

                if (fstatat(entry->host_fd, host_ent->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0)
                    filetype = wasm__wasi_filetype_from_mode(st.st_mode);
            }
            wasm__wasi_put_dirent(memory->data + buf_ptr, buf_len, &used, index, ino, filetype, host_ent->d_name,
                                  (uint32_t)strlen(host_ent->d_name));
        }
        closedir(dir);
        if (read_errno != 0) {
            wasm__wasi_set_errno(results, num_results, wasm__wasi_errno_from_host(read_errno));
            return WASM_OK;
        }
        wasm__store_le32(memory->data + out_ptr, used);
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
    }
#elif defined(_WIN32)
    {
        const char* base_path = wasm__wasi_entry_host_path(entry);
        char* glob_path = NULL;
        wchar_t* wide_glob_path = NULL;
        WIN32_FIND_DATAW find_data;
        HANDLE find_handle;
        uint64_t cookie = (uint64_t)args[3].of.i64;
        uint64_t index = 0u;
        uint32_t used = 0u;
        int done = 0;
        uint32_t entry_errno = wasm__wasi_windows_check_entry(&mod->rt->allocator, entry);

        if (entry_errno != WASM__WASI_ERRNO_SUCCESS) {
            wasm__wasi_set_errno(results, num_results, entry_errno);
            return WASM_OK;
        }
        if (!base_path || !wasm__wasi_windows_join_path(&mod->rt->allocator, base_path, "*", &glob_path)) {
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_INVAL);
            return WASM_OK;
        }
        if (!wasm__wasi_windows_utf8_to_wide(&mod->rt->allocator, glob_path, &wide_glob_path)) {
            wasm__free(&mod->rt->allocator, glob_path);
            wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
            return WASM_OK;
        }
        find_handle = FindFirstFileW(wide_glob_path, &find_data);
        if (find_handle == INVALID_HANDLE_VALUE) {
            DWORD last_error = GetLastError();

            wasm__free(&mod->rt->allocator, glob_path);
            wasm__free(&mod->rt->allocator, wide_glob_path);
            if (last_error == ERROR_FILE_NOT_FOUND) {
                wasm__store_le32(memory->data + out_ptr, 0u);
                wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
            } else
                wasm__wasi_set_errno(results, num_results, wasm__wasi_windows_error_to_wasi(last_error));
            return WASM_OK;
        }

        while (!done) {
            char* name = NULL;

            if (index++ >= cookie) {
                if (!wasm__wasi_windows_wide_to_utf8(&mod->rt->allocator, find_data.cFileName, &name)) {
                    FindClose(find_handle);
                    wasm__free(&mod->rt->allocator, glob_path);
                    wasm__free(&mod->rt->allocator, wide_glob_path);
                    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOMEM);
                    return WASM_OK;
                }
                wasm__wasi_put_dirent(memory->data + buf_ptr, buf_len, &used, index, 0u,
                                      wasm__wasi_windows_filetype_from_attributes(find_data.dwFileAttributes), name,
                                      (uint32_t)strlen(name));
                wasm__free(&mod->rt->allocator, name);
                if (used == buf_len) break;
            }
            if (!FindNextFileW(find_handle, &find_data)) {
                DWORD last_error = GetLastError();

                if (last_error != ERROR_NO_MORE_FILES) {
                    FindClose(find_handle);
                    wasm__free(&mod->rt->allocator, glob_path);
                    wasm__free(&mod->rt->allocator, wide_glob_path);
                    wasm__wasi_set_errno(results, num_results, wasm__wasi_windows_error_to_wasi(last_error));
                    return WASM_OK;
                }
                done = 1;
            }
        }

        FindClose(find_handle);
        wasm__free(&mod->rt->allocator, glob_path);
        wasm__free(&mod->rt->allocator, wide_glob_path);
        wasm__store_le32(memory->data + out_ptr, used);
        wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_SUCCESS);
    }
#else
    wasm__wasi_set_errno(results, num_results, WASM__WASI_ERRNO_NOSYS);
#endif
    return WASM_OK;
}

#endif
