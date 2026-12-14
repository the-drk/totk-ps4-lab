// Original same-directory replacement. Parent descriptor anchors all mutations.
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int barrier(int fd) {
    int result;
    do { result = fsync(fd); } while (result < 0 && errno == EINTR);
    return result == 0;
}

// Both output buffers own their bytes; the basename points inside normalized.
static int split_path(const char *path, char normalized[PLAT_PATH_MAX], const char **parent, char **name) {
    if (!path) return 0;
    size_t length = strnlen(path, PLAT_PATH_MAX);
    if (!length || length == PLAT_PATH_MAX) return 0;
    for (size_t i = 0; i <= length; ++i) normalized[i] = path[i] == '\\' ? '/' : path[i];
    *name = strrchr(normalized, '/');
    *parent = ".";
    if (*name) {
        *(*name)++ = 0;
        *parent = *normalized ? normalized : "/";
    } else *name = normalized;
    return **name && strcmp(*name, ".") && strcmp(*name, "..");
}

static int parent_open(const char *parent) {
    int fd;
    do { fd = open(parent, O_RDONLY | O_DIRECTORY | O_CLOEXEC); } while (fd < 0 && errno == EINTR);
    return fd;
}

int plat_file_replace(const char *from, const char *to) {
    char source[PLAT_PATH_MAX], destination[PLAT_PATH_MAX];
    const char *source_parent, *destination_parent;
    char *source_name, *destination_name;
    if (!split_path(from, source, &source_parent, &source_name)
        || !split_path(to, destination, &destination_parent, &destination_name)) return 0;
    int source_directory = parent_open(source_parent);
    if (source_directory < 0) return 0;
    int destination_directory = parent_open(destination_parent);
    if (destination_directory < 0) { close(source_directory); return 0; }
    int fd;
    do { fd = openat(source_directory, source_name, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW); }
    while (fd < 0 && errno == EINTR);
    int ok = fd >= 0;
    if (ok) {
        struct stat info;
        int result;
        do { result = fstat(fd, &info); } while (result < 0 && errno == EINTR);
        ok = !result && S_ISREG(info.st_mode) && barrier(fd);
        if (close(fd)) ok = 0;
    }
    if (ok) ok = renameat(source_directory, source_name, destination_directory, destination_name) == 0;
    if (ok) {
        // Attempt both barriers even if the first fails; the rename has happened.
        int destination_ok = barrier(destination_directory);
        int source_ok = barrier(source_directory);
        ok = destination_ok && source_ok;
    }
    if (close(destination_directory)) ok = 0;
    if (close(source_directory)) ok = 0;
    return ok;
}

int plat_file_write_atomic(const char *path, const void *data, size_t bytes) {
    if (!data && bytes) return 0;
    char normalized[PLAT_PATH_MAX], temporary[PLAT_PATH_MAX];
    char *name;
    const char *parent;
    if (!split_path(path, normalized, &parent, &name)) return 0;
    int count = snprintf(temporary, sizeof(temporary), "%s.%u.%u.tmp",
        name, plat_process_id(), plat_thread_id());
    if (count < 0 || (size_t)count >= sizeof(temporary)) return 0;
    int directory = parent_open(parent), fd;
    if (directory < 0) return 0;
    // Never reuse/truncate a stale temporary file or follow an attacker's link.
    // Callers reconcile stale files after a crash; collisions fail unchanged.
    do { fd = openat(directory, temporary,
        O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0644); }
    while (fd < 0 && errno == EINTR);
    if (fd < 0) { close(directory); return 0; }
    int ok = 1, renamed = 0;
    size_t done = 0;
    while (done < bytes) {
        size_t chunk = bytes - done;
        if (chunk > 1024 * 1024) chunk = 1024 * 1024;
        ssize_t written = write(fd, (const unsigned char *)data + done, chunk);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) { ok = 0; break; }
        done += (size_t)written;
    }
    if (ok) ok = barrier(fd);
    // Close is not retried: another thread could already have reused the fd.
    if (close(fd)) ok = 0;
    if (ok) {
        // Do not retry rename on ambiguous failures. A false return is not a
        // promise that the namespace is unchanged after publication begins.
        renamed = renameat(directory, temporary, directory, name) == 0;
        ok = renamed && barrier(directory);
    }
    if (!renamed && unlinkat(directory, temporary, 0)) ok = 0;
    if (close(directory)) ok = 0;
    return ok;
}
