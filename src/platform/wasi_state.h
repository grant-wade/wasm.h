#ifndef WASM_PLATFORM_WASI_STATE_H
#define WASM_PLATFORM_WASI_STATE_H

#include "../internal/config.h"
#include "host.h"

#if WASM_ENABLE_PLATFORM
#define WASM__WASI_MODULE_NAME "wasi_snapshot_preview1"
#define WASM__WASI_FD_STDIN 0u
#define WASM__WASI_FD_STDOUT 1u
#define WASM__WASI_FD_STDERR 2u
#define WASM__WASI_FILETYPE_CHARACTER_DEVICE 2u
#define WASM__WASI_FILETYPE_REGULAR_FILE 4u
#define WASM__WASI_WHENCE_SET 0u
#define WASM__WASI_WHENCE_CUR 1u
#define WASM__WASI_WHENCE_END 2u
#define WASM__WASI_CLOCKID_REALTIME 0u
#define WASM__WASI_CLOCKID_MONOTONIC 1u
#define WASM__WASI_CLOCKID_PROCESS_CPUTIME_ID 2u
#define WASM__WASI_CLOCKID_THREAD_CPUTIME_ID 3u
#define WASM__WASI_ERRNO_SUCCESS 0u
#define WASM__WASI_ERRNO_ACCES 2u
#define WASM__WASI_ERRNO_AGAIN 6u
#define WASM__WASI_ERRNO_BADF 8u
#define WASM__WASI_ERRNO_EXIST 20u
#define WASM__WASI_ERRNO_INVAL 28u
#define WASM__WASI_ERRNO_IO 29u
#define WASM__WASI_ERRNO_FAULT 21u
#define WASM__WASI_ERRNO_NOENT 44u
#define WASM__WASI_ERRNO_NOMEM 48u
#define WASM__WASI_ERRNO_NOSPC 51u
#define WASM__WASI_ERRNO_NOSYS 52u
#define WASM__WASI_ERRNO_NOTDIR 54u
#define WASM__WASI_ERRNO_NOTEMPTY 55u
#define WASM__WASI_ERRNO_NOTSUP 58u
#define WASM__WASI_ERRNO_ISDIR 31u
#define WASM__WASI_ERRNO_PERM 63u
#define WASM__WASI_ERRNO_PIPE 64u
#define WASM__WASI_ERRNO_SPIPE 70u
#define WASM__WASI_ERRNO_NOTCAPABLE 76u
#define WASM__WASI_ERRNO_2BIG 1u
#define WASM__WASI_ERRNO_ADDRINUSE 3u
#define WASM__WASI_ERRNO_ADDRNOTAVAIL 4u
#define WASM__WASI_ERRNO_AFNOSUPPORT 5u
#define WASM__WASI_ERRNO_ALREADY 7u
#define WASM__WASI_ERRNO_BADMSG 9u
#define WASM__WASI_ERRNO_BUSY 10u
#define WASM__WASI_ERRNO_CANCELED 11u
#define WASM__WASI_ERRNO_CHILD 12u
#define WASM__WASI_ERRNO_CONNABORTED 13u
#define WASM__WASI_ERRNO_CONNREFUSED 14u
#define WASM__WASI_ERRNO_CONNRESET 15u
#define WASM__WASI_ERRNO_DEADLK 16u
#define WASM__WASI_ERRNO_DESTADDRREQ 17u
#define WASM__WASI_ERRNO_DOM 18u
#define WASM__WASI_ERRNO_DQUOT 19u
#define WASM__WASI_ERRNO_FBIG 22u
#define WASM__WASI_ERRNO_HOSTUNREACH 23u
#define WASM__WASI_ERRNO_IDRM 24u
#define WASM__WASI_ERRNO_ILSEQ 25u
#define WASM__WASI_ERRNO_INPROGRESS 26u
#define WASM__WASI_ERRNO_INTR 27u
#define WASM__WASI_ERRNO_ISCONN 30u
#define WASM__WASI_ERRNO_LOOP 32u
#define WASM__WASI_ERRNO_MFILE 33u
#define WASM__WASI_ERRNO_MLINK 34u
#define WASM__WASI_ERRNO_MSGSIZE 35u
#define WASM__WASI_ERRNO_MULTIHOP 36u
#define WASM__WASI_ERRNO_NAMETOOLONG 37u
#define WASM__WASI_ERRNO_NETDOWN 38u
#define WASM__WASI_ERRNO_NETRESET 39u
#define WASM__WASI_ERRNO_NETUNREACH 40u
#define WASM__WASI_ERRNO_NFILE 41u
#define WASM__WASI_ERRNO_NOBUFS 42u
#define WASM__WASI_ERRNO_NODEV 43u
#define WASM__WASI_ERRNO_NOEXEC 45u
#define WASM__WASI_ERRNO_NOLCK 46u
#define WASM__WASI_ERRNO_NOLINK 47u
#define WASM__WASI_ERRNO_NOMSG 49u
#define WASM__WASI_ERRNO_NOPROTOOPT 50u
#define WASM__WASI_ERRNO_NOTCONN 53u
#define WASM__WASI_ERRNO_NOTRECOVERABLE 56u
#define WASM__WASI_ERRNO_NOTSOCK 57u
#define WASM__WASI_ERRNO_NOTTY 59u
#define WASM__WASI_ERRNO_NXIO 60u
#define WASM__WASI_ERRNO_OVERFLOW 61u
#define WASM__WASI_ERRNO_OWNERDEAD 62u
#define WASM__WASI_ERRNO_PROTO 65u
#define WASM__WASI_ERRNO_PROTONOSUPPORT 66u
#define WASM__WASI_ERRNO_PROTOTYPE 67u
#define WASM__WASI_ERRNO_RANGE 68u
#define WASM__WASI_ERRNO_ROFS 69u
#define WASM__WASI_ERRNO_SRCH 71u
#define WASM__WASI_ERRNO_STALE 72u
#define WASM__WASI_ERRNO_TIMEDOUT 73u
#define WASM__WASI_ERRNO_TXTBSY 74u
#define WASM__WASI_ERRNO_XDEV 75u
#define WASM__WASI_FILETYPE_UNKNOWN 0u
#define WASM__WASI_FILETYPE_BLOCK_DEVICE 1u
#define WASM__WASI_FILETYPE_DIRECTORY 3u
#define WASM__WASI_FILETYPE_SOCKET_DGRAM 5u
#define WASM__WASI_FILETYPE_SOCKET_STREAM 6u
#define WASM__WASI_FILETYPE_SYMBOLIC_LINK 7u
#define WASM__WASI_PREOPENTYPE_DIR 0u
#define WASM__WASI_RIGHT_FD_DATASYNC (UINT64_C(1) << 0)
#define WASM__WASI_RIGHT_FD_READ (UINT64_C(1) << 1)
#define WASM__WASI_RIGHT_FD_SEEK (UINT64_C(1) << 2)
#define WASM__WASI_RIGHT_FD_FDSTAT_SET_FLAGS (UINT64_C(1) << 3)
#define WASM__WASI_RIGHT_FD_SYNC (UINT64_C(1) << 4)
#define WASM__WASI_RIGHT_FD_TELL (UINT64_C(1) << 5)
#define WASM__WASI_RIGHT_FD_WRITE (UINT64_C(1) << 6)
#define WASM__WASI_RIGHT_FD_ADVISE (UINT64_C(1) << 7)
#define WASM__WASI_RIGHT_FD_ALLOCATE (UINT64_C(1) << 8)
#define WASM__WASI_RIGHT_PATH_CREATE_DIRECTORY (UINT64_C(1) << 9)
#define WASM__WASI_RIGHT_PATH_CREATE_FILE (UINT64_C(1) << 10)
#define WASM__WASI_RIGHT_PATH_LINK_SOURCE (UINT64_C(1) << 11)
#define WASM__WASI_RIGHT_PATH_LINK_TARGET (UINT64_C(1) << 12)
#define WASM__WASI_RIGHT_PATH_OPEN (UINT64_C(1) << 13)
#define WASM__WASI_RIGHT_FD_READDIR (UINT64_C(1) << 14)
#define WASM__WASI_RIGHT_PATH_READLINK (UINT64_C(1) << 15)
#define WASM__WASI_RIGHT_PATH_RENAME_SOURCE (UINT64_C(1) << 16)
#define WASM__WASI_RIGHT_PATH_RENAME_TARGET (UINT64_C(1) << 17)
#define WASM__WASI_RIGHT_PATH_FILESTAT_GET (UINT64_C(1) << 18)
#define WASM__WASI_RIGHT_PATH_FILESTAT_SET_SIZE (UINT64_C(1) << 19)
#define WASM__WASI_RIGHT_PATH_FILESTAT_SET_TIMES (UINT64_C(1) << 20)
#define WASM__WASI_RIGHT_FD_FILESTAT_GET (UINT64_C(1) << 21)
#define WASM__WASI_RIGHT_FD_FILESTAT_SET_SIZE (UINT64_C(1) << 22)
#define WASM__WASI_RIGHT_FD_FILESTAT_SET_TIMES (UINT64_C(1) << 23)
#define WASM__WASI_RIGHT_PATH_SYMLINK (UINT64_C(1) << 24)
#define WASM__WASI_RIGHT_PATH_REMOVE_DIRECTORY (UINT64_C(1) << 25)
#define WASM__WASI_RIGHT_PATH_UNLINK_FILE (UINT64_C(1) << 26)
#define WASM__WASI_RIGHT_POLL_FD_READWRITE (UINT64_C(1) << 27)
#define WASM__WASI_RIGHT_SOCK_SHUTDOWN (UINT64_C(1) << 28)
#define WASM__WASI_RIGHT_SOCK_ACCEPT (UINT64_C(1) << 29)
#define WASM__WASI_RIGHTS_ALL ((UINT64_C(1) << 30) - 1u)
#define WASM__WASI_FDFLAG_APPEND 0x1u
#define WASM__WASI_FDFLAG_DSYNC 0x2u
#define WASM__WASI_FDFLAG_NONBLOCK 0x4u
#define WASM__WASI_FDFLAG_RSYNC 0x8u
#define WASM__WASI_FDFLAG_SYNC 0x10u
#define WASM__WASI_FSTFLAG_ATIM 0x1u
#define WASM__WASI_FSTFLAG_ATIM_NOW 0x2u
#define WASM__WASI_FSTFLAG_MTIM 0x4u
#define WASM__WASI_FSTFLAG_MTIM_NOW 0x8u
#define WASM__WASI_MAX_FDS 64u

typedef struct wasm__wasi_fd_entry_t {
    int used;
    int host_fd;
    int owns_host_fd;
    int is_preopen;
    int can_path; /* directory reached from a preopen; only these accept path operations */
    uint8_t filetype;
    uint16_t fdflags;
    uint64_t rights_base;
    uint64_t rights_inheriting;
    char* host_path;
    char* preopen_path;
    char* root_path; /* on Windows, the host path of the preopen a directory was reached from, or NULL for a preopen */
} wasm__wasi_fd_entry_t;

/* Strings a guest reads through args_get or environ_get. Until the host sets a list, the
 * WASM_WASI_ARG_* or WASM_WASI_ENV_* macros supply it. */
typedef struct wasm__wasi_strings_t {
    char** items;
    uint32_t count;
    int is_set;
} wasm__wasi_strings_t;

struct wasm__wasi_state_t {
    wasm__wasi_fd_entry_t fds[WASM__WASI_MAX_FDS];
    wasm__wasi_strings_t args;
    wasm__wasi_strings_t env;
};

#if defined(_WIN32)
/* What the host reports of a file: `_stat64`'s fields, with the volume serial number and file index of
 * GetFileInformationByHandle as device and inode, and times in nanoseconds since 1970. */
typedef struct wasm__wasi_host_stat_t {
    uint64_t st_dev;
    uint64_t st_ino;
    int st_mode;
    uint64_t st_nlink;
    int64_t st_size;
    int64_t st_atime;
    int64_t st_mtime;
    int64_t st_ctime;
} wasm__wasi_host_stat_t;
#else
typedef struct stat wasm__wasi_host_stat_t;
#endif

WASM_PRIVATE char* wasm__wasi_strdup(const wasm_allocator_t* a, const char* text);

WASM_PRIVATE int wasm__wasi_host_close(int fd);

WASM_PRIVATE uint8_t wasm__wasi_filetype_from_mode(int mode);

WASM_PRIVATE void wasm__wasi_fd_entry_reset(const wasm_allocator_t* a, wasm__wasi_fd_entry_t* entry);

/* Sets entry to the standard stream host_fd, with the host's file type for it. Its rights lack seek and tell
 * when host_fd cannot seek, and a character device lacks them exactly when it is a terminal. */
WASM_PRIVATE void wasm__wasi_fd_entry_init_stdio(wasm__wasi_fd_entry_t* entry, int host_fd);

WASM_PRIVATE void wasm__wasi_strings_free(const wasm_allocator_t* a, wasm__wasi_strings_t* strings);

/* Replaces strings with copies of values; on failure strings is unchanged. */
WASM_PRIVATE wasm_error_t wasm__wasi_strings_set(const wasm_allocator_t* a, wasm__wasi_strings_t* strings, uint32_t count,
                                                 const char* const* values);

WASM_PRIVATE void wasm__wasi_state_destroy(wasm_runtime_t* rt);

/* Takes ownership of host_fd when owns_host_fd is set, and closes it on failure. */
WASM_PRIVATE wasm_error_t wasm__wasi_state_add_fd(wasm_runtime_t* rt,
                                            int host_fd,
                                            int owns_host_fd,
                                            uint8_t filetype,
                                            uint64_t rights_base,
                                            uint64_t rights_inheriting,
                                            const char* host_path,
                                            const char* preopen_path,
                                            uint32_t* out_fd);

/* Opens host_path, which must be a directory, as a preopen the guest sees as guest_path.
 * Returns WASM_ERR_MALFORMED when host_path is missing or not a directory. */
WASM_PRIVATE wasm_error_t wasm__wasi_state_preopen_dir(wasm_runtime_t* rt, const char* host_path,
                                                      const char* guest_path);

WASM_PRIVATE wasm_error_t wasm__wasi_state_ensure(wasm_runtime_t* rt);

WASM_PRIVATE wasm__wasi_fd_entry_t* wasm__wasi_fd_entry(wasm_runtime_t* rt, uint32_t fd);

/* The rights that apply to a file of type filetype. */
WASM_PRIVATE uint64_t wasm__wasi_filetype_rights(uint8_t filetype);

/* Sets *out_entry to guest descriptor fd when it is open and has all of rights; returns a WASI errno. */
WASM_PRIVATE uint32_t wasm__wasi_fd_lookup(wasm_runtime_t* rt, uint32_t fd, uint64_t rights,
                                           wasm__wasi_fd_entry_t** out_entry);

/* As wasm__wasi_fd_lookup, for a descriptor with a host descriptor. */
WASM_PRIVATE uint32_t wasm__wasi_host_fd_lookup(wasm_runtime_t* rt, uint32_t fd, uint64_t rights,
                                                wasm__wasi_fd_entry_t** out_entry);

/* As wasm__wasi_fd_lookup, for a directory that accepts path operations. */
WASM_PRIVATE uint32_t wasm__wasi_dir_lookup(wasm_runtime_t* rt, uint32_t fd, uint64_t rights,
                                            wasm__wasi_fd_entry_t** out_entry);

WASM_PRIVATE int wasm__wasi_read_guest_string(const wasm_allocator_t* a, wasm_memory_t* memory,
                                        uint64_t mem_size,
                                        uint32_t ptr,
                                        uint32_t len,
                                        char** out_text);

/* Walks the components of a guest path starting `depth` levels below a
   preopen root. Fails for absolute paths and when `..` would leave the root. */
WASM_PRIVATE int wasm__wasi_path_walk(const char* path, uint32_t depth, uint32_t* out_depth);

/* Reads a guest path that must stay beneath its directory; returns a WASI errno. */
WASM_PRIVATE uint32_t wasm__wasi_read_guest_path(const wasm_allocator_t* a, wasm_memory_t* memory,
                                           uint64_t mem_size,
                                           uint32_t ptr,
                                           uint32_t len,
                                           char** out_path);

WASM_PRIVATE const char* wasm__wasi_entry_host_path(const wasm__wasi_fd_entry_t* entry);

WASM_PRIVATE int wasm__wasi_entry_has_host(const wasm__wasi_fd_entry_t* entry);

WASM_PRIVATE int wasm__wasi_entry_can_path(const wasm__wasi_fd_entry_t* entry);

WASM_PRIVATE int wasm__wasi_host_read(int fd, void* buf, size_t len, size_t* out_count);

WASM_PRIVATE int wasm__wasi_host_write(int fd, const void* buf, size_t len, size_t* out_count);

WASM_PRIVATE int wasm__wasi_host_seek(int fd, int64_t offset, int whence, uint64_t* out_offset);

WASM_PRIVATE int wasm__wasi_host_sync(int fd);

WASM_PRIVATE int wasm__wasi_host_datasync(int fd);

WASM_PRIVATE int wasm__wasi_host_fstat(int fd, wasm__wasi_host_stat_t* st);

WASM_PRIVATE int wasm__wasi_host_ftruncate(int fd, uint64_t size);

/* Whether flags is a valid set of FSTFLAG bits. */
WASM_PRIVATE int wasm__wasi_fstflags_valid(uint32_t flags);

#if WASM__PLATFORM_POSIX
/* Sets times to the access and modification times that flags asks for, for futimens or utimensat. */
WASM_PRIVATE void wasm__wasi_timespecs(struct timespec times[2], uint64_t atim, uint64_t mtim, uint32_t flags);
#endif

WASM_PRIVATE int wasm__wasi_host_pread(int fd, void* buf, size_t len, uint64_t offset, size_t* out_count);

WASM_PRIVATE int wasm__wasi_host_pwrite(int fd, const void* buf, size_t len, uint64_t offset, size_t* out_count);

#if defined(_WIN32)
WASM_PRIVATE int wasm__wasi_windows_utf8_to_wide(const wasm_allocator_t* a, const char* text, wchar_t** out_wide);

WASM_PRIVATE int wasm__wasi_windows_wide_to_utf8(const wasm_allocator_t* a, const wchar_t* text, char** out_text);

WASM_PRIVATE int wasm__wasi_windows_path_is_absolute(const char* path);

WASM_PRIVATE int wasm__wasi_windows_join_path(const wasm_allocator_t* a, const char* base, const char* path, char** out_path);

WASM_PRIVATE int wasm__wasi_windows_stat_path(const wasm_allocator_t* a, const char* path, wasm__wasi_host_stat_t* st);

WASM_PRIVATE int wasm__wasi_windows_open_path(const wasm_allocator_t* a, const char* path, int oflags);

WASM_PRIVATE uint32_t wasm__wasi_windows_error_to_wasi(DWORD error_code);

/* Sets the times that flags asks for on handle, which needs FILE_WRITE_ATTRIBUTES access; returns a WASI errno. */
WASM_PRIVATE uint32_t wasm__wasi_windows_set_handle_times(HANDLE handle, uint64_t atim, uint64_t mtim, uint32_t flags);

/* As wasm__wasi_windows_set_handle_times, for the file at path, or the final link itself without follow. */
WASM_PRIVATE uint32_t wasm__wasi_windows_set_path_times(const wasm_allocator_t* a, const char* path, int follow,
                                                        uint64_t atim, uint64_t mtim, uint32_t flags);

/* Returns NOTCAPABLE when path, with links followed, does not lie beneath the directory root, or a WASI errno when either
 * cannot be opened. */
WASM_PRIVATE uint32_t wasm__wasi_windows_check_beneath(const wasm_allocator_t* a, const char* root, const char* path);

/* Whether path is a symbolic link, junction, or other reparse point. */
WASM_PRIVATE int wasm__wasi_windows_is_link(const wasm_allocator_t* a, const char* path);

/* Returns NOTCAPABLE when entry, a directory without a host descriptor, has been replaced by a link out of its preopen,
 * or a WASI errno when it cannot be opened. */
WASM_PRIVATE uint32_t wasm__wasi_windows_check_entry(const wasm_allocator_t* a, const wasm__wasi_fd_entry_t* entry);

WASM_PRIVATE uint8_t wasm__wasi_windows_filetype_from_attributes(DWORD attributes);

/* Sets *out_target to the target of the symbolic link or junction at the host path `path`: a relative target with `/`
 * separators, or an absolute one as the guest of rt sees it through its preopens. Returns a WASI errno, INVAL when
 * `path` is neither. */
WASM_PRIVATE uint32_t wasm__wasi_windows_readlink_path(wasm_runtime_t* rt, const char* path, char** out_target);

#endif

WASM_PRIVATE void wasm__wasi_store_filestat(uint8_t* dst, const wasm__wasi_host_stat_t* st);

WASM_PRIVATE int wasm__wasi_entry_stat(const wasm_allocator_t* a, const wasm__wasi_fd_entry_t* entry, wasm__wasi_host_stat_t* st);
#endif

#endif /* WASM_PLATFORM_WASI_STATE_H */
