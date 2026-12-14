#define _GNU_SOURCE
#include "platform.h"
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
static unsigned fault, calls;
ssize_t __real_write(int, const void *, size_t);
ssize_t __wrap_write(int fd, const void *data, size_t count) {
    if (fault == 1) { errno = ENOSPC; return -1; }
    if (fault == 2) return 0;
    if (fault == 3 && !calls++) { errno = EINTR; return -1; }
    if (fault == 4 && count > 1) count = 1;
    return __real_write(fd, data, count);
}
int __real_fsync(int);
int __wrap_fsync(int fd) {
    if ((fault == 9 && ++calls == 1) || (fault == 10 && ++calls == 2)) _Exit(73);
    if ((fault == 5 && ++calls == 1) || (fault == 6 && ++calls == 2)
        || (fault == 11 && ++calls == 3)) { errno = EIO; return -1; }
    if (fault == 7 && !calls++) { errno = EINTR; return -1; }
    return __real_fsync(fd);
}
int __real_renameat(int, const char *, int, const char *);
int __wrap_renameat(int from, const char *name, int to, const char *target) {
    if (fault == 8) { errno = EACCES; return -1; }
    return __real_renameat(from, name, to, target);
}
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    char root[] = "/tmp/rpl-atomic-failure-XXXXXX", path[PLAT_PATH_MAX];
    check(mkdtemp(root) != NULL && snprintf(path, sizeof(path), "%s/data", root) > 0);
    for (unsigned scenario = 1; scenario <= 8; ++scenario) {
        fault = 0;
        FILE *file = fopen(path, "wb"); check(file && fwrite("old", 1, 3, file) == 3 && !fclose(file));
        calls = 0; fault = scenario;
        int result = plat_file_write_atomic(path, "new", 3);
        check(result == (scenario == 3 || scenario == 4 || scenario == 7));
        fault = 0;
        char actual[4] = {0}; file = fopen(path, "rb");
        check(file && fread(actual, 1, 3, file) == 3 && fgetc(file) == EOF && !fclose(file));
        // Directory fsync fails after rename: false does not mean old contents.
        check(!strcmp(actual, result || scenario == 6 ? "new" : "old"));
        DIR *dir = opendir(root); check(dir != NULL);
        struct dirent *entry;
        while ((entry = readdir(dir))) check(!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..") || !strcmp(entry->d_name, "data"));
        check(!closedir(dir));
    }
    // Abrupt process exit, not power-loss simulation: before rename leaves the
    // old target and private temp; after rename leaves the complete new target.
    for (unsigned scenario = 9; scenario <= 10; ++scenario) {
        FILE *file = fopen(path, "wb"); check(file && fwrite("old", 1, 3, file) == 3 && !fclose(file));
        pid_t child = fork(); check(child >= 0);
        if (!child) {
            calls = 0; fault = scenario;
            (void)plat_file_write_atomic(path, "new", 3);
            _Exit(74);
        }
        int status; check(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 73);
        char actual[4] = {0}; file = fopen(path, "rb");
        check(file && fread(actual, 1, 3, file) == 3 && fgetc(file) == EOF && !fclose(file));
        check(!strcmp(actual, scenario == 9 ? "old" : "new"));
        DIR *dir = opendir(root); check(dir != NULL);
        struct dirent *entry; unsigned leftovers = 0;
        while ((entry = readdir(dir))) {
            if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..") || !strcmp(entry->d_name, "data")) continue;
            char temporary[PLAT_PATH_MAX];
            check(snprintf(temporary, sizeof(temporary), "%s/%s", root, entry->d_name) > 0);
            check(!unlink(temporary)); ++leftovers;
        }
        check(leftovers == (scenario == 9) && !closedir(dir));
    }
    char from[PLAT_PATH_MAX]; check(snprintf(from, sizeof(from), "%s/source", root) > 0);
    const unsigned failures[] = {5, 6, 7, 8, 11};
    for (unsigned i = 0; i < sizeof(failures) / sizeof(failures[0]); ++i) {
        fault = 0;
        FILE *file = fopen(from, "wb"); check(file && fwrite("new", 1, 3, file) == 3 && !fclose(file));
        file = fopen(path, "wb"); check(file && fwrite("old", 1, 3, file) == 3 && !fclose(file));
        calls = 0; fault = failures[i];
        int result = plat_file_replace(from, path);
        check(result == (fault == 7));
        int published = fault == 6 || fault == 7 || fault == 11;
        fault = 0;
        char actual[4] = {0}; file = fopen(path, "rb");
        check(file && fread(actual, 1, 3, file) == 3 && !fclose(file));
        check(!strcmp(actual, published ? "new" : "old"));
        if (!published) check(!unlink(from));
        else check(access(from, F_OK) < 0);
    }
    check(!unlink(path) && !rmdir(root));
    puts("PASS atomic failures: write/flush/rename faults, cleanup and abrupt exit before/after publication");
    return 0;
}
