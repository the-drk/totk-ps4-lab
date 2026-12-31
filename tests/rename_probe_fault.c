// Makes directory fsync fail, as an unsupporting filesystem might.
#include <errno.h>
#include <sys/stat.h>
int __real_fsync(int fd);
int __wrap_fsync(int fd) {
    struct stat info;
    if (!fstat(fd, &info) && S_ISDIR(info.st_mode)) { errno = EINVAL; return -1; }
    return __real_fsync(fd);
}
