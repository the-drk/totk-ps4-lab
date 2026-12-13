// Original read-only runtime filesystem queries. No save mutations or sandbox.
#include "platform.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

// Preserve the calling thread's last failed query across success and callbacks.
static _Thread_local int last_error;
static int failed(int error) {
    last_error = error;
    if (error == ENOENT || error == ENOTDIR) return PLAT_FS_NOT_FOUND;
    if (error == EEXIST) return PLAT_FS_EXISTS;
    if (error == ENOTEMPTY) return PLAT_FS_NOT_EMPTY;
    if (error == EBUSY) return PLAT_FS_BUSY;
    return PLAT_FS_ERROR;
}
static int path_copy(const char *path, char out[PLAT_PATH_MAX]) {
    if (!path || !*path) { failed(EINVAL); return 0; }
    size_t n = strnlen(path, PLAT_PATH_MAX);
    if (n == PLAT_PATH_MAX) { failed(ENAMETOOLONG); return 0; }
    for (size_t i = 0; i <= n; ++i) out[i] = path[i] == '\\' ? '/' : path[i];
    // A trailing slash must not turn a final symlink into a followed directory.
    while (n > 1 && out[n - 1] == '/') out[--n] = 0;
    return 1;
}
static int metadata(const char *path, struct stat *out) {
    char normalized[PLAT_PATH_MAX];
    if (!path_copy(path, normalized)) return 0;
    int rc;
    do { rc = lstat(normalized, out); } while (rc < 0 && errno == EINTR);
    if (rc < 0) { failed(errno); return 0; }
    return 1;
}
static int kind(const struct stat *info) {
    if (S_ISLNK(info->st_mode)) return PLAT_FS_LINK;
    if (S_ISDIR(info->st_mode)) return PLAT_FS_DIR;
    if (S_ISREG(info->st_mode)) return PLAT_FS_FILE;
    // The upstream enumeration has no FIFO/socket/device category. Do not claim
    // these can be treated as ordinary files by runtime copy/listing operations.
    return PLAT_FS_MISSING;
}
int plat_fs_os_error(void) { return last_error; }
int plat_fs_kind(const char *path) {
    struct stat info;
    if (!metadata(path, &info)) return PLAT_FS_MISSING;
    int value = kind(&info);
    if (value == PLAT_FS_MISSING) failed(ENOTSUP);
    return value;
}
int plat_fs_links(const char *path) {
    struct stat info;
    if (!metadata(path, &info)) return 0;
    // OpenOrbis nlink_t is 16-bit, Linux nlink_t is wider than int. Widen
    // explicitly so both targets retain the overflow check without a tautology.
    const uintmax_t links = (uintmax_t)info.st_nlink;
    if (links > INT_MAX) { failed(EOVERFLOW); return 0; }
    return (int)info.st_nlink;
}
int plat_fs_mtime(const char *path, int64_t *out) {
    if (!out) { failed(EINVAL); return 0; }
    struct stat info;
    if (!metadata(path, &info)) return 0;
    _Static_assert(sizeof(time_t) == 8, "64-bit timestamps required");
    *out = (int64_t)info.st_mtim.tv_sec;
    return 1;
}
int plat_fs_space(const char *path, uint64_t *free_bytes, uint64_t *total_bytes) {
    if (!free_bytes || !total_bytes || free_bytes == total_bytes) { failed(EINVAL); return 0; }
    char normalized[PLAT_PATH_MAX];
    if (!path_copy(path, normalized)) return 0;
    struct statvfs info;
    int rc;
    do { rc = statvfs(normalized, &info); } while (rc < 0 && errno == EINTR);
    if (rc < 0) { failed(errno); return 0; }
    uint64_t unit = info.f_frsize ? info.f_frsize : info.f_bsize;
    if (!unit || info.f_bavail > UINT64_MAX / unit || info.f_blocks > UINT64_MAX / unit) {
        failed(EOVERFLOW); return 0;
    }
    *free_bytes = (uint64_t)info.f_bavail * unit;
    *total_bytes = (uint64_t)info.f_blocks * unit;
    return 1;
}
int plat_fs_list(const char *path,
    int (*callback)(const char *, int, uint64_t, void *), void *context) {
    if (!callback) return failed(EINVAL);
    char normalized[PLAT_PATH_MAX];
    if (!path_copy(path, normalized)) return failed(last_error);
    int fd;
    do { fd = open(normalized, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC); }
    while (fd < 0 && errno == EINTR);
    if (fd < 0) return failed(errno);
    DIR *directory = fdopendir(fd);
    if (!directory) {
        int error = errno;
        (void)close(fd);
        return failed(error);
    }
    int error = 0;
    for (;;) {
        // A callback may change errno or recursively enumerate another directory.
        errno = 0;
        struct dirent *entry = readdir(directory);
        if (!entry) {
            if (errno == EINTR) continue;
            error = errno;
            break;
        }
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        struct stat info;
        int rc;
        do { rc = fstatat(fd, entry->d_name, &info, AT_SYMLINK_NOFOLLOW); }
        while (rc < 0 && errno == EINTR);
        if (rc < 0) { error = errno; break; }
        int type = kind(&info);
        if (type == PLAT_FS_MISSING) { error = ENOTSUP; break; }
        if (info.st_size < 0) { error = EOVERFLOW; break; }
        uint64_t bytes = type == PLAT_FS_FILE ? (uint64_t)info.st_size : 0;
        if (!callback(entry->d_name, type, bytes, context)) break;
    }
    // The stream owns fd. Never retry close: the descriptor may be reused.
    if (closedir(directory) < 0 && !error) error = errno;
    return error ? failed(error) : PLAT_FS_OK;
}
