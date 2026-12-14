#define _GNU_SOURCE
#include "platform.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <unistd.h>
static unsigned fault, retries;
char *__real_getcwd(char *, size_t);
char *__wrap_getcwd(char *out, size_t cap) {
    if (fault == 7) { errno = EACCES; return NULL; }
    return __real_getcwd(out, cap);
}
int __real_mkdirat(int, const char *, mode_t);
int __wrap_mkdirat(int fd, const char *name, mode_t mode) {
    if (fault == 8) { errno = ENOSPC; return -1; }
    if (fault == 9 && !retries++) { errno = EINTR; return -1; }
    if (fault == 10) {
        // Another actor creates this component between openat and mkdirat.
        int result = __real_mkdirat(fd, name, mode);
        if (!result) { errno = EEXIST; return -1; }
        return result;
    }
    return __real_mkdirat(fd, name, mode);
}
DIR *__real_fdopendir(int);
DIR *__wrap_fdopendir(int fd) {
    if (fault == 1) { errno = EMFILE; return NULL; }
    return __real_fdopendir(fd);
}
struct dirent *__real_readdir(DIR *);
struct dirent *__wrap_readdir(DIR *dir) {
    if (fault == 2) { errno = EIO; return NULL; }
    if (fault == 3 && !retries++) { errno = EINTR; return NULL; }
    return __real_readdir(dir);
}
int __real_fstatat(int, const char *, struct stat *, int);
int __wrap_fstatat(int fd, const char *name, struct stat *info, int flags) {
    if (fault == 4) { errno = EACCES; return -1; }
    if (fault == 5 && !retries++) { errno = EINTR; return -1; }
    return __real_fstatat(fd, name, info, flags);
}
int __real_closedir(DIR *);
int __wrap_closedir(DIR *dir) {
    int result = __real_closedir(dir);
    if (fault == 6) { errno = EIO; return -1; }
    return result;
}
static void check(int ok) { if (!ok) abort(); }
static int count(const char *name, void *raw) {
    check(!strcmp(name, "entry.in")); ++*(unsigned *)raw; errno = ENOSPC; return 1;
}
int main(void) {
    char root[] = "/tmp/rpl-path-failure-XXXXXX", path[PLAT_PATH_MAX];
    check(mkdtemp(root) != NULL && snprintf(path, sizeof(path), "%s/entry.in", root) > 0);
    FILE *file = fopen(path, "wb"); check(file && !fclose(file));
    struct rlimit limit; check(!getrlimit(RLIMIT_NOFILE, &limit));
    if (limit.rlim_cur > 64) limit.rlim_cur = 64;
    check(!setrlimit(RLIMIT_NOFILE, &limit));
    for (unsigned iteration = 0; iteration < 1200; ++iteration) {
        fault = iteration % 7; retries = 0;
        unsigned visits = 0;
        int result = plat_file_list(root, ".in", count, &visits);
        check(result == (fault == 0 || fault == 3 || fault == 5));
        if (result) check(visits == 1);
        if (fault == 3 || fault == 5) check(retries > 0);
    }
    fault = 0;
    char output[PLAT_PATH_MAX] = "keep", child[PLAT_PATH_MAX];
    fault = 7;
    check(!plat_full_path("relative", output, sizeof(output)) && !strcmp(output, "keep"));
    check(snprintf(child, sizeof(child), "%s/child", root) > 0);
    fault = 8; plat_file_mkdir_p(child);
    struct stat info; check(stat(child, &info) < 0 && errno == ENOENT);
    fault = 9; retries = 0; plat_file_mkdir_p(child);
    check(retries > 0 && !stat(child, &info) && S_ISDIR(info.st_mode) && !rmdir(child));
    fault = 10; plat_file_mkdir_p(child);
    check(!stat(child, &info) && S_ISDIR(info.st_mode) && !rmdir(child));
    fault = 0;
    check(!unlink(path) && !rmdir(root));
    puts("PASS path listing: fdopendir/readdir/metadata/close faults, EINTR and repeated cleanup");
    return 0;
}
