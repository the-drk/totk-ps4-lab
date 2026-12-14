// Original same-directory replacement. Parent descriptor anchors all mutations.
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int barrier(int fd) {
    int result;
    do { result = fsync(fd); } while (result < 0 && errno == EINTR);
    return result == 0;
}

int plat_file_write_atomic(const char *path, const void *data, size_t bytes) {
    if (!path || (!data && bytes)) return 0;
    char normalized[PLAT_PATH_MAX], temporary[PLAT_PATH_MAX];
    size_t length = strnlen(path, sizeof(normalized));
    if (!length || length == sizeof(normalized)) return 0;
    for (size_t i = 0; i <= length; ++i) normalized[i] = path[i] == '\\' ? '/' : path[i];
    char *name = strrchr(normalized, '/');
    const char *parent = ".";
    if (name) {
        *name++ = 0;
        parent = *normalized ? normalized : "/";
    } else name = normalized;
    if (!*name || !strcmp(name, ".") || !strcmp(name, "..")) return 0;
    int count = snprintf(temporary, sizeof(temporary), "%s.%u.%u.tmp",
        name, plat_process_id(), plat_thread_id());
    if (count < 0 || (size_t)count >= sizeof(temporary)) return 0;
    int directory, fd;
    do { directory = open(parent, O_RDONLY | O_DIRECTORY | O_CLOEXEC); }
    while (directory < 0 && errno == EINTR);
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
