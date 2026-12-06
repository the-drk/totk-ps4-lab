// Original read-only positional I/O subset. No game files or save mutations.
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct PlatFile { int fd; };

PlatFile *plat_file_open(const char *path) {
    if (!path) return NULL;
    size_t length = strlen(path);
    if (length >= PLAT_PATH_MAX) return NULL;
    char normalized[PLAT_PATH_MAX];
    for (size_t i = 0; i <= length; ++i) normalized[i] = path[i] == '\\' ? '/' : path[i];
    int fd;
    do { fd = open(normalized, O_RDONLY | O_CLOEXEC); } while (fd < 0 && errno == EINTR);
    if (fd < 0) return NULL;
    struct stat info;
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) {
        close(fd);
        return NULL;
    }
    PlatFile *file = malloc(sizeof(*file));
    if (!file) { close(fd); return NULL; }
    file->fd = fd;
    return file;
}

void plat_file_close(PlatFile *file) {
    if (!file) return;
    // Do not retry close after EINTR: platforms differ on whether fd is still
    // open, and a concurrent open could reuse the descriptor. No concurrent close
    // is permitted while another caller is reading this handle.
    (void)close(file->fd);
    free(file);
}

int64_t plat_file_pread(PlatFile *file, void *buffer, uint32_t count, uint64_t offset) {
    _Static_assert(sizeof(off_t) == 8, "64-bit file offsets required");
    if (!file || offset > INT64_MAX || count > (uint64_t)INT64_MAX - offset) return -1;
    if (!count) return 0;
    ssize_t result;
    do { result = pread(file->fd, buffer, count, (off_t)offset); } while (result < 0 && errno == EINTR);
    if (result < 0) return errno == EFAULT ? -2 : -1;
    return result; // Short reads are returned, not hidden; caller owns retry policy.
}
