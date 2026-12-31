// Inject independent directory sync and moved-file metadata failures.
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
int __real_fsync(int fd);
int __real_stat(const char *path, struct stat *info);

int __wrap_fsync(int fd) {
    struct stat info;
    const char *fault = getenv("LAB_RENAME_PROBE_FAULT");
    if (fault && !strcmp(fault, "dirsync") && !fstat(fd, &info) && S_ISDIR(info.st_mode)) {
        errno = EINVAL;
        return -1;
    }
    return __real_fsync(fd);
}

#ifdef LAB_FILE_SIZE_SEEK
int __real_fstat(int fd, struct stat *info);
int __real_fstatat(int dir, const char *path, struct stat *info, int flags);
void *__real_mmap(void *address, size_t length, int prot, int flags, int fd, off_t offset);

int __wrap_fstat(int fd, struct stat *info) {
    int result = __real_fstat(fd, info);
    if (!result && S_ISREG(info->st_mode)) info->st_size = 8;
    return result;
}

int __wrap_fstatat(int dir, const char *path, struct stat *info, int flags) {
    int result = __real_fstatat(dir, path, info, flags);
    if (!result && S_ISREG(info->st_mode)) info->st_size = 8;
    return result;
}

void *__wrap_mmap(void *address, size_t length, int prot, int flags, int fd, off_t offset) {
    if (length != 5) {
        errno = EINVAL;
        return MAP_FAILED;
    }
    return __real_mmap(address, length, prot, flags, fd, offset);
}
#endif

int __wrap_stat(const char *path, struct stat *info) {
    int result = __real_stat(path, info);
    const char *fault = getenv("LAB_RENAME_PROBE_FAULT");
    const char suffix[] = "/b/data";
    size_t length = strlen(path);
    if (!result && fault && !strcmp(fault, "size") && length >= sizeof(suffix) - 1
        && !strcmp(path + length - (sizeof(suffix) - 1), suffix))
        info->st_size = 8;
    return result;
}
