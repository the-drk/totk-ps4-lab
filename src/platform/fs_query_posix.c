// Original runtime filesystem queries and directory mutations. Not a sandbox.
#include "platform.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#if defined(LAB_FS_RENAME_SERIALIZED)
#include <pthread.h>
#endif
#include <limits.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <stdlib.h>
#include "file_internal.h"
#include "file_length.h"
#if defined(__linux__) && !defined(__ORBIS__)
#include <sys/syscall.h>
#endif

// Opt-in candidate for targets without renameat2 (PS4). The destination check
// and rename() are serialized only against this file's own namespace creators.
// rename() would still replace a file or empty directory made by anyone else.
#if defined(LAB_FS_RENAME_SERIALIZED)
static pthread_mutex_t names = PTHREAD_MUTEX_INITIALIZER;
static void names_lock(void) { if (pthread_mutex_lock(&names)) abort(); }
static void names_unlock(void) { if (pthread_mutex_unlock(&names)) abort(); }
#else
static void names_lock(void) {}
static void names_unlock(void) {}
#endif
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
static PlatFile *open_file(const char *path, int flags, int *error) {
    char normalized[PLAT_PATH_MAX];
    if (!path_copy(path, normalized)) { if (error) *error = failed(last_error); return NULL; }
    int fd;
    if (flags & O_CREAT) names_lock();
    do { fd = open(normalized, flags | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW, 0644); }
    while (fd < 0 && errno == EINTR);
    if (flags & O_CREAT) { int reason = errno; names_unlock(); errno = reason; }
    if (fd < 0) { int reason = failed(errno); if (error) *error = reason; return NULL; }
    struct stat info;
    int rc;
    do { rc = fstat(fd, &info); } while (rc < 0 && errno == EINTR);
    int saved = rc < 0 ? errno : !S_ISREG(info.st_mode) ? ENOTSUP : 0;
    PlatFile *file = saved ? NULL : malloc(sizeof(*file));
    if (!file && !saved) saved = ENOMEM;
    if (saved) {
        (void)close(fd);
        int reason = failed(saved);
        if (error) *error = reason;
        return NULL;
    }
    file->fd = fd;
    if (error) *error = PLAT_FS_OK;
    return file;
}
PlatFile *plat_fs_open(const char *path, int write, int *error) {
    return open_file(path, write ? O_RDWR : O_RDONLY, error);
}
PlatFile *plat_fs_create(const char *path, int *error) {
    return open_file(path, O_RDWR | O_CREAT | O_EXCL, error);
}
int plat_file_set_size(PlatFile *file, uint64_t size) {
    if (!file || size > INT64_MAX) return failed(EINVAL);
    int result;
    do { result = ftruncate(file->fd, (off_t)size); } while (result < 0 && errno == EINTR);
    return result == 0 ? PLAT_FS_OK : failed(errno);
}
int plat_fs_mkdir(const char *path) {
    char normalized[PLAT_PATH_MAX];
    if (!path_copy(path, normalized)) return failed(last_error);
    names_lock();
    int error = mkdir(normalized, 0755) ? errno : 0;
    names_unlock();
    return error ? failed(error) : PLAT_FS_OK;
}
int plat_fs_unlink(const char *path) {
    char normalized[PLAT_PATH_MAX];
    if (!path_copy(path, normalized)) return failed(last_error);
    return unlink(normalized) == 0 ? PLAT_FS_OK : failed(errno);
}
int plat_fs_rmdir(const char *path) {
    char normalized[PLAT_PATH_MAX];
    if (!path_copy(path, normalized)) return failed(last_error);
    struct stat info;
    if (lstat(normalized, &info)) return failed(errno);
    if (S_ISLNK(info.st_mode)) {
        if (stat(normalized, &info)) return failed(errno);
        if (!S_ISDIR(info.st_mode)) return failed(ENOTDIR);
        return unlink(normalized) == 0 ? PLAT_FS_OK : failed(errno);
    }
    return rmdir(normalized) == 0 ? PLAT_FS_OK : failed(errno);
}
int plat_fs_link(const char *existing, const char *path) {
    char from[PLAT_PATH_MAX], to[PLAT_PATH_MAX];
    if (!path_copy(existing, from) || !path_copy(path, to)) return failed(last_error);
    names_lock();
    int error = link(from, to) ? errno : 0;
    names_unlock();
    return error ? failed(error) : PLAT_FS_OK;
}
static int rename_noreplace(const char *from, const char *to) {
#if defined(LAB_FS_RENAME_SERIALIZED)
    struct stat info;
    names_lock();
    int error = !lstat(to, &info) ? EEXIST : errno != ENOENT ? errno : 0;
    if (!error && rename(from, to)) error = errno;
    names_unlock();
    return error;
#elif defined(SYS_renameat2) && !defined(__ORBIS__)
    // No check-then-rename fallback: that would overwrite a concurrent destination.
    return syscall(SYS_renameat2, AT_FDCWD, from, AT_FDCWD, to, 1u) ? errno : 0;
#else
    (void)from; (void)to;
    return ENOTSUP; // Native atomic no-replace operation must be verified.
#endif
}
static int sync_directory(const char *path) {
    int fd;
    do { fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC); } while (fd < 0 && errno == EINTR);
    if (fd < 0) return failed(errno);
    int result;
    do { result = fsync(fd); } while (result < 0 && errno == EINTR);
    int error = result < 0 ? errno : 0;
    if (close(fd) && !error) error = errno;
    return error ? failed(error) : PLAT_FS_OK;
}
void plat_fs_sync_dir(const char *path) {
    char normalized[PLAT_PATH_MAX];
    if (path_copy(path, normalized)) (void)sync_directory(normalized);
}
static int sync_parent(char *path) {
    char *last = strrchr(path, '/');
    if (!last) return sync_directory(".");
    if (last == path) last[1] = 0;
    else *last = 0;
    return sync_directory(path);
}
int plat_fs_rename(const char *from_path, const char *to_path, int durable) {
    char from[PLAT_PATH_MAX], to[PLAT_PATH_MAX];
    if (!path_copy(from_path, from) || !path_copy(to_path, to)) return failed(last_error);
    int error = rename_noreplace(from, to);
    if (error) return failed(error);
    if (durable) {
        // The rename has already changed both directory entries.
        int destination_result = sync_parent(to);
        int destination_error = last_error;
        int source_result = sync_parent(from);
        if (destination_result != PLAT_FS_OK) {
            last_error = destination_error;
            return destination_result;
        }
        return source_result;
    }
    return PLAT_FS_OK;
}
void plat_fs_busy_reason(const char *dir, char *out, size_t cap) {
    (void)dir;
    if (out && cap) out[0] = 0; // Contract specifies empty on non-Windows platforms.
}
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
        uint64_t bytes = 0;
#if defined(__ORBIS__) || defined(LAB_FILE_SIZE_SEEK)
        if (type == PLAT_FS_FILE) {
            int child;
            do { child = openat(fd, entry->d_name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC); }
            while (child < 0 && errno == EINTR);
            if (child < 0) { error = errno; break; }
            struct stat current;
            do { rc = fstat(child, &current); } while (rc < 0 && errno == EINTR);
            off_t size = -1;
            if (rc < 0) error = errno;
            else if (!S_ISREG(current.st_mode) || current.st_dev != info.st_dev
                     || current.st_ino != info.st_ino) error = EAGAIN;
            else {
                size = lab_file_length(child, &current);
                if (size < 0) error = errno;
            }
            if (close(child) && !error) error = errno;
            if (error) break;
            bytes = (uint64_t)size;
        }
#else
        if (info.st_size < 0) { error = EOVERFLOW; break; }
        if (type == PLAT_FS_FILE) bytes = (uint64_t)info.st_size;
#endif
        if (!callback(entry->d_name, type, bytes, context)) break;
    }
    // The stream owns fd. Never retry close: the descriptor may be reused.
    if (closedir(directory) < 0 && !error) error = errno;
    return error ? failed(error) : PLAT_FS_OK;
}
