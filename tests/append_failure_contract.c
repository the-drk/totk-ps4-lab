#define _GNU_SOURCE
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
static unsigned fault, calls;
int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list args; va_start(args, flags); mode = (mode_t)va_arg(args, int); va_end(args);
    }
    if (fault == 6) { errno = EMFILE; return -1; }
    if (fault == 7 && !calls++) { errno = EINTR; return -1; }
    return flags & O_CREAT ? __real_open(path, flags, mode) : __real_open(path, flags);
}
int __real_ftruncate(int, off_t);
int __wrap_ftruncate(int fd, off_t bytes) {
    if (fault == 8) { errno = ENOSPC; return -1; }
    if (fault == 9 && !calls++) { errno = EINTR; return -1; }
    return __real_ftruncate(fd, bytes);
}
ssize_t __real_write(int, const void *, size_t);
ssize_t __wrap_write(int fd, const void *data, size_t bytes) {
    if (fault == 1 && !calls++) { errno = EINTR; return -1; }
    if (fault == 2 && bytes > 1) bytes = 1;
    if (fault == 3) return 0;
    if (fault == 4) { errno = ENOSPC; return -1; }
    if (fault == 5) {
        if (calls++) { errno = ENOSPC; return -1; }
        bytes = 1;
    }
    return __real_write(fd, data, bytes);
}
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    char root[] = "/tmp/rpl-append-failure-XXXXXX", path[PLAT_PATH_MAX];
    check(mkdtemp(root) != NULL && snprintf(path, sizeof(path), "%s/data", root) > 0);
    for (unsigned scenario = 1; scenario <= 5; ++scenario) {
        pid_t child = fork(); check(child >= 0);
        if (!child) {
            PlatAppend *stream = plat_append_open(path); check(stream != NULL);
            fault = scenario; calls = 0;
            check(plat_append_write(stream, "record", 6) == (scenario <= 2));
            fault = 0; check(plat_append_write(stream, "end", 3));
            _Exit(0);
        }
        int status; check(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
        FILE *file = fopen(path, "rb"); check(file != NULL);
        char actual[16] = {0}; size_t bytes = fread(actual, 1, sizeof(actual), file);
        const char *expected = scenario <= 2 ? "recordend" : scenario == 5 ? "rend" : "end";
        check(bytes == strlen(expected) && !strcmp(actual, expected) && !ferror(file) && !fclose(file));
    }
    for (unsigned scenario = 6; scenario <= 9; ++scenario) {
        FILE *file = fopen(path, "wb"); check(file && fwrite("keep", 1, 4, file) == 4 && !fclose(file));
        pid_t child = fork(); check(child >= 0);
        if (!child) {
            fault = scenario; calls = 0;
            PlatAppend *stream = plat_append_open(path);
            check((stream != NULL) == (scenario == 7 || scenario == 9));
            if (stream) { fault = 0; check(plat_append_write(stream, "new", 3)); }
            _Exit(0);
        }
        int status; check(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
        char actual[8] = {0}; file = fopen(path, "rb"); check(file != NULL);
        size_t bytes = fread(actual, 1, sizeof(actual), file);
        const char *expected = scenario == 7 || scenario == 9 ? "new" : "keep";
        check(bytes == strlen(expected) && !strcmp(actual, expected) && !ferror(file) && !fclose(file));
    }
    check(!unlink(path) && !rmdir(root));
    puts("PASS append failures: short/EINTR/zero/ENOSPC writes, visible partial failure and unlock recovery");
    return 0;
}
