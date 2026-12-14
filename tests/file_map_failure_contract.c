#define _GNU_SOURCE
#include "platform.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
static unsigned fault, calls, maps;
int __real_fstat(int, struct stat *);
int __wrap_fstat(int fd, struct stat *info) {
    if (fault == 1) { errno = EIO; return -1; }
    if (fault == 2 && !calls++) { errno = EINTR; return -1; }
    int result = __real_fstat(fd, info);
    if (!result && fault == 3) info->st_size = -1;
    if (!result && fault == 4) info->st_mode = S_IFDIR | 0700;
    return result;
}
void *__real_mmap(void *, size_t, int, int, int, off_t);
void *__wrap_mmap(void *address, size_t bytes, int protection, int flags, int fd, off_t offset) {
    ++maps;
    if (fault == 5) { errno = ENOMEM; return MAP_FAILED; }
    return __real_mmap(address, bytes, protection, flags, fd, offset);
}
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    char root[] = "/tmp/rpl-map-failure-XXXXXX", path[PLAT_PATH_MAX];
    check(mkdtemp(root) != NULL && snprintf(path, sizeof(path), "%s/data", root) > 0);
    FILE *file = fopen(path, "wb"); check(file && fwrite("safe", 1, 4, file) == 4 && !fclose(file));
    PlatFile *handle = plat_file_open(path); check(handle != NULL);
    for (fault = 1; fault <= 5; ++fault) {
        calls = maps = 0;
        const void *view = plat_file_map(handle);
        if (fault == 2) check(view && !memcmp(view, "safe", 4) && calls > 0 && maps == 1);
        else check(!view && maps == (fault == 5));
    }
    fault = 0;
    char actual[4]; check(plat_file_pread(handle, actual, 4, 0) == 4 && !memcmp(actual, "safe", 4));
    plat_file_close(handle); check(!unlink(path) && !rmdir(root));
    puts("PASS file map failures: metadata error/EINTR/invalid kind/size, native mmap failure and handle preservation");
    return 0;
}
