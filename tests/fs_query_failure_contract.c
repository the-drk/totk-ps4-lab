// Deterministic query failures and descriptor balance; no filesystem mutations.
#include "platform.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/resource.h>
#include <unistd.h>

static int fault, retries, opened, closed, open_error;
int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...) {
    if (fault == 1) { errno = EACCES; return -1; }
    if (fault == 19) { errno = open_error; return -1; }
    if (fault == 2 && !retries++) { errno = EINTR; return -1; }
    int fd = __real_open(path, flags);
    if (fd >= 0) ++opened;
    return fd;
}
int __real_close(int);
int __wrap_close(int fd) { ++closed; return __real_close(fd); }
DIR *__real_fdopendir(int);
DIR *__wrap_fdopendir(int fd) {
    if (fault == 3) { errno = EMFILE; return NULL; }
    return __real_fdopendir(fd);
}
int __real_closedir(DIR *);
int __wrap_closedir(DIR *d) {
    ++closed;
    int rc = __real_closedir(d);
    if (fault == 4 || fault == 18) { errno = EIO; return -1; }
    return rc;
}
struct dirent *__real_readdir(DIR *);
struct dirent *__wrap_readdir(DIR *d) {
    if (fault == 5 || fault == 18) { errno = fault == 18 ? EACCES : EIO; return NULL; }
    if (fault == 6 && !retries++) { errno = EINTR; return NULL; }
    return __real_readdir(d);
}
int __real_fstatat(int, const char *, struct stat *, int);
int __wrap_fstatat(int fd, const char *name, struct stat *out, int flags) {
    if (fault == 7) { errno = ENOENT; return -1; }
    if (fault == 8 && !retries++) { errno = EINTR; return -1; }
    int rc = __real_fstatat(fd, name, out, flags);
    if (!rc && fault == 16) out->st_size = -1;
    return rc;
}
int __real_lstat(const char *, struct stat *);
int __wrap_lstat(const char *path, struct stat *out) {
    if (fault == 9) { errno = EACCES; return -1; }
    if (fault == 10 && !retries++) { errno = EINTR; return -1; }
    int rc = __real_lstat(path, out);
    if (!rc && fault == 17) out->st_nlink = (uint64_t)INT_MAX + 1;
    return rc;
}
int __real_statvfs(const char *, struct statvfs *);
int __wrap_statvfs(const char *path, struct statvfs *out) {
    if (fault == 11) { errno = ENOSPC; return -1; }
    if (fault == 12 && !retries++) { errno = EINTR; return -1; }
    int rc = __real_statvfs(path, out);
    if (!rc && fault == 13) { out->f_frsize = 2; out->f_bavail = UINT64_MAX; }
    if (!rc && fault == 14) { out->f_frsize = 0; out->f_bsize = 0; }
    if (!rc && fault == 15) { out->f_frsize = 0; out->f_bsize = 4096; out->f_bavail = 3; out->f_blocks = 7; }
    return rc;
}
static int count(const char *name, int kind, uint64_t size, void *raw) {
    (void)name; (void)kind; (void)size;
    ++*(int *)raw;
    return 1;
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL fault %d line %d: %s\n", fault, __LINE__, #x); return 1; } } while (0)
int main(int argc, char **argv) {
    REQUIRE(argc == 2); // workflow supplies a controlled directory containing a file
    const char *path = argv[1];
    // Native open failures expose leaks even if wrapper accounting were wrong.
    // Limit only this test process; never change the runner's global limits.
    struct rlimit limit;
    REQUIRE(!getrlimit(RLIMIT_NOFILE, &limit));
    if (limit.rlim_cur > 64) limit.rlim_cur = 64;
    REQUIRE(!setrlimit(RLIMIT_NOFILE, &limit));
    const int errors[] = {0, EACCES, 0, EMFILE, EIO, EIO, 0, ENOENT, 0};
    for (fault = 1; fault <= 8; ++fault) {
        retries = 0;
        int calls = 0;
        int result = plat_fs_list(path, count, &calls);
        if (errors[fault]) REQUIRE(result != PLAT_FS_OK && plat_fs_os_error() == errors[fault]);
        else REQUIRE(result == PLAT_FS_OK && calls > 0 && retries > 0);
        REQUIRE(opened == closed);
    }
    fault = 9;
    int64_t seconds = 123;
    REQUIRE(!plat_fs_mtime(path, &seconds) && seconds == 123 && plat_fs_os_error() == EACCES);
    fault = 10; retries = 0;
    REQUIRE(plat_fs_kind(path) == PLAT_FS_DIR && retries > 0);
    for (fault = 11; fault <= 15; ++fault) {
        retries = 0;
        uint64_t available = 123, total = 456;
        int ok = plat_fs_space(path, &available, &total);
        if (fault == 12) REQUIRE(ok && retries > 0);
        else if (fault == 15) REQUIRE(ok && available == 12288 && total == 28672);
        else REQUIRE(!ok && available == 123 && total == 456
            && plat_fs_os_error() == (fault == 11 ? ENOSPC : EOVERFLOW));
    }
    fault = 16;
    int calls = 0;
    REQUIRE(plat_fs_list(path, count, &calls) == PLAT_FS_ERROR && !calls
        && plat_fs_os_error() == EOVERFLOW && opened == closed);
    fault = 17;
    REQUIRE(!plat_fs_links(path) && plat_fs_os_error() == EOVERFLOW);
    fault = 18;
    REQUIRE(plat_fs_list(path, count, &calls) == PLAT_FS_ERROR
        && plat_fs_os_error() == EACCES && opened == closed); // primary error wins over close failure
    for (unsigned iteration = 0; iteration < 2000; ++iteration) {
        fault = iteration % 3 == 0 ? 3 : iteration % 3 == 1 ? 5 : 0;
        calls = 0;
        int result = plat_fs_list(path, count, &calls);
        if (!fault) REQUIRE(result == PLAT_FS_OK && calls > 0);
        else REQUIRE(result == PLAT_FS_ERROR && !calls);
        REQUIRE(opened == closed);
    }
    fault = 19;
    const int native_errors[] = {ENOENT, ENOTDIR, EEXIST, ENOTEMPTY, EBUSY, EPERM};
    const int platform_errors[] = {PLAT_FS_NOT_FOUND, PLAT_FS_NOT_FOUND, PLAT_FS_EXISTS,
        PLAT_FS_NOT_EMPTY, PLAT_FS_BUSY, PLAT_FS_ERROR};
    for (unsigned i = 0; i < sizeof(native_errors) / sizeof(native_errors[0]); ++i) {
        open_error = native_errors[i];
        REQUIRE(plat_fs_list(path, count, &calls) == platform_errors[i]
            && plat_fs_os_error() == open_error && opened == closed);
    }
    puts("PASS filesystem query native faults, EINTR retries, output preservation, overflow and descriptor balance");
    return 0;
}
