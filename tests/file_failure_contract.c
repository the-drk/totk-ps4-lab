// Deterministic syscall faults; wrappers do not replace production behavior.
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int alloc_fail, read_mode, stat_mode, stat_calls, open_interrupt, path_interrupt;
static unsigned reads;
void *__real_malloc(size_t);
void *__wrap_malloc(size_t n) {
    if (alloc_fail && !--alloc_fail) return NULL;
    return __real_malloc(n);
}
int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...) {
    if (open_interrupt) { open_interrupt = 0; errno = EINTR; return -1; }
    return __real_open(path, flags);
}
int __real_stat(const char *, struct stat *);
int __wrap_stat(const char *path, struct stat *info) {
    if (path_interrupt) { path_interrupt = 0; errno = EINTR; return -1; }
    return __real_stat(path, info);
}
int __real_fstat(int, struct stat *);
int __wrap_fstat(int fd, struct stat *info) {
    ++stat_calls;
    if (stat_mode == 1) { stat_mode = 0; errno = EINTR; return -1; }
    if (stat_mode == 2 || (stat_mode == 3 && stat_calls == 3)) { errno = EIO; return -1; }
    int result = __real_fstat(fd, info);
    if (!result && stat_mode == 4 && stat_calls == 3) ++info->st_mtim.tv_nsec;
    return result;
}
ssize_t __real_pread(int, void *, size_t, off_t);
ssize_t __wrap_pread(int fd, void *out, size_t n, off_t offset) {
    ++reads;
    if (read_mode == 1 && reads == 1) { errno = EINTR; return -1; }
    if (read_mode == 2 && reads == 2) return 0;
    if (read_mode == 3 && reads == 2) { errno = EIO; return -1; }
    if (read_mode == 4) { errno = EFAULT; return -1; }
    if (n > 7) n = 7;
    return __real_pread(fd, out, n, offset);
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    char path[] = "/tmp/totk-file-fault-XXXXXX";
    int fd = mkstemp(path);
    unsigned char source[257];
    for (unsigned i = 0; i < sizeof(source); ++i) source[i] = (unsigned char)i;
    REQUIRE(fd >= 0 && write(fd, source, sizeof(source)) == sizeof(source) && !close(fd));
    open_interrupt = path_interrupt = 1;
    REQUIRE(plat_file_exists(path) && !path_interrupt);
    stat_mode = 1;
    PlatFile *file = plat_file_open(path);
    REQUIRE(file && !open_interrupt && !stat_mode);
    PlatFileId id, saved;
    memset(&id, 0xa5, sizeof(id)); saved = id;
    stat_mode = 2;
    REQUIRE(!plat_file_id(file, &id) && !memcmp(&id, &saved, sizeof(id)));
    stat_mode = 0;
    read_mode = 4;
    REQUIRE(plat_file_pread(file, source, 1, 0) == -2);
    plat_file_close(file);
    for (int mode = 0; mode <= 4; ++mode) {
        read_mode = mode; reads = 0;
        uint64_t size = 999;
        unsigned char *data = plat_file_read(path, &size);
        if (mode < 2) {
            REQUIRE(data && size == sizeof(source) && !memcmp(data, source, sizeof(source)) && data[size] == 0);
        } else REQUIRE(!data && size == 999);
        free(data);
    }
    read_mode = 0;
    for (int mode = 2; mode <= 4; ++mode) {
        stat_mode = mode; stat_calls = 0;
        uint64_t size = 999;
        REQUIRE(!plat_file_read(path, &size) && size == 999);
    }
    stat_mode = 0;
    for (int allocation = 1; allocation <= 2; ++allocation) {
        alloc_fail = allocation;
        uint64_t size = 999;
        REQUIRE(!plat_file_read(path, &size) && size == 999 && !alloc_fail);
    }
    REQUIRE(!unlink(path));
    puts("PASS partial reads, EINTR retry, EOF/I/O/EFAULT, identity and allocation failures");
    return 0;
}
