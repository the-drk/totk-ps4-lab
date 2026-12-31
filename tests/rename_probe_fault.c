// Inject independent directory sync and moved-file metadata failures.
#include <errno.h>
#include <stdlib.h>
#include <string.h>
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
