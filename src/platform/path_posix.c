// Original lexical paths and descriptor-relative directory services. Not a sandbox.
#include "platform.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int normalize(const char *path, char out[PLAT_PATH_MAX]) {
    if (!path || !*path) { errno = EINVAL; return 0; }
    size_t length = strnlen(path, PLAT_PATH_MAX);
    if (length == PLAT_PATH_MAX) { errno = ENAMETOOLONG; return 0; }
    for (size_t i = 0; i <= length; ++i) out[i] = path[i] == '\\' ? '/' : path[i];
    return 1;
}

int plat_full_path(const char *path, char *out, size_t cap) {
    char normalized[PLAT_PATH_MAX], absolute[PLAT_PATH_MAX];
    if (!out || !cap || !normalize(path, normalized)) return 0;
    if (normalized[0] == '/') {
        size_t bytes = strlen(normalized) + 1;
        if (bytes > cap) return 0;
        memmove(out, normalized, bytes);
        return 1;
    }
    if (!getcwd(absolute, sizeof(absolute))) return 0;
    size_t cwd = strlen(absolute), length = strlen(normalized);
    int separator = cwd && absolute[cwd - 1] != '/';
    if (cwd + (size_t)separator + length + 1 > sizeof(absolute)
        || cwd + (size_t)separator + length + 1 > cap) return 0;
    if (separator) absolute[cwd++] = '/';
    memcpy(absolute + cwd, normalized, length + 1);
    memmove(out, absolute, cwd + length + 1);
    return 1;
}

static int open_directory(int parent, const char *name) {
    int fd;
    do { fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW); }
    while (fd < 0 && errno == EINTR);
    return fd;
}

void plat_file_mkdir_p(const char *path) {
    char normalized[PLAT_PATH_MAX];
    if (!normalize(path, normalized)) return;
    int directory = open_directory(AT_FDCWD, normalized[0] == '/' ? "/" : ".");
    if (directory < 0) return;
    char *cursor = normalized;
    while (*cursor) {
        while (*cursor == '/') ++cursor;
        if (!*cursor) break;
        char *name = cursor;
        while (*cursor && *cursor != '/') ++cursor;
        if (*cursor) *cursor++ = 0;
        int next = open_directory(directory, name);
        if (next < 0 && errno == ENOENT) {
            int result;
            do { result = mkdirat(directory, name, 0755); } while (result < 0 && errno == EINTR);
            if (!result || errno == EEXIST) next = open_directory(directory, name);
        }
        if (next < 0) { int saved = errno; close(directory); errno = saved; return; }
        if (close(directory)) { int saved = errno; close(next); errno = saved; return; }
        directory = next;
    }
    (void)close(directory);
}

void plat_file_delete(const char *path) {
    char normalized[PLAT_PATH_MAX];
    if (!normalize(path, normalized)) return;
    // No retry on ambiguous namespace mutation failure. Never removes directories.
    (void)unlink(normalized);
}

int plat_file_list(const char *path, const char *extension,
    int (*callback)(const char *, void *), void *context) {
    char normalized[PLAT_PATH_MAX];
    if (!callback || !extension || !normalize(path, normalized)) return 0;
    size_t suffix = strnlen(extension, PLAT_PATH_MAX);
    if (suffix == PLAT_PATH_MAX) return 0;
    int fd = open_directory(AT_FDCWD, normalized);
    if (fd < 0) return 0;
    DIR *directory = fdopendir(fd);
    if (!directory) { int saved = errno; close(fd); errno = saved; return 0; }
    int error = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(directory);
        if (!entry) {
            if (errno == EINTR) continue;
            error = errno; break;
        }
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        size_t length = strlen(entry->d_name);
        if (length < suffix || memcmp(entry->d_name + length - suffix, extension, suffix)) continue;
        struct stat info;
        int result;
        do { result = fstatat(fd, entry->d_name, &info, AT_SYMLINK_NOFOLLOW); }
        while (result < 0 && errno == EINTR);
        if (result) { error = errno; break; }
        if (!S_ISREG(info.st_mode)) continue;
        if (!callback(entry->d_name, context)) break;
    }
    if (closedir(directory) && !error) error = errno;
    if (error) errno = error;
    return !error;
}
