#ifndef WASM_PLATFORM_WASI_RESOLVE_H
#define WASM_PLATFORM_WASI_RESOLVE_H

#include "../internal/config.h"
#include "host.h"
#include "wasi_state.h"

#if WASM_ENABLE_PLATFORM
#if WASM__PLATFORM_POSIX
/* Where a guest path leads: the entry `name` of the host directory dir_fd. */
typedef struct wasm__wasi_target_t {
    int dir_fd;
    int owns_dir_fd;
    int must_be_dir; /* the path ended in a slash */
    const char* name;
    char* storage;
} wasm__wasi_target_t;

/* Sets *target to where path leads from entry, which must accept path operations; returns a WASI errno, NOTCAPABLE when
 * the path leaves entry's directory other than through an absolute symbolic link into a preopen with at least entry's
 * rights. A final symbolic link is followed with `follow` or before a trailing slash. The caller must pass
 * AT_SYMLINK_NOFOLLOW or O_NOFOLLOW with target->name, and release target also after a failure. */
WASM_PRIVATE uint32_t wasm__wasi_resolve(wasm_runtime_t* rt, const wasm__wasi_fd_entry_t* entry, const char* path,
                                         int follow, wasm__wasi_target_t* target);

WASM_PRIVATE void wasm__wasi_target_release(wasm_runtime_t* rt, wasm__wasi_target_t* target);

/* Returns NOTDIR when target's path ended in a slash and it is not a directory, or a WASI errno when it is missing. */
WASM_PRIVATE uint32_t wasm__wasi_target_check_dir(const wasm__wasi_target_t* target);

/* Whether the absolute host path `path` lies beneath the host directory of one of rt's preopens. */
WASM_PRIVATE int wasm__wasi_path_in_preopen(wasm_runtime_t* rt, const char* path);
#elif WASM__PLATFORM_WINDOWS
/* Sets *out_path to the host path of the guest path `path` beneath entry; returns a WASI errno, NOTCAPABLE when a
 * symbolic link or junction leads it out of entry's preopen. `follow` also checks where a final link leads. */
WASM_PRIVATE uint32_t wasm__wasi_windows_resolve_path(wasm_runtime_t* rt, const wasm__wasi_fd_entry_t* entry,
                                                      const char* path, int follow, char** out_path);
#endif
#endif

#endif /* WASM_PLATFORM_WASI_RESOLVE_H */
