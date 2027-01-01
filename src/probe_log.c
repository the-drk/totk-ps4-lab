#include "probe_log.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

enum { LOG_LIMIT = 1024 * 1024, MESSAGE_LIMIT = 1024 };
static int log_fd = -1;
static size_t log_bytes;

void lab_probe_log_close(void) {
    if (log_fd < 0) return;
    int result;
    do { result = fsync(log_fd); } while (result < 0 && errno == EINTR);
    if (close(log_fd) || result) fputs("probe log flush failed\n", stderr);
    log_fd = -1;
}

static void mirror(const char *bytes, size_t size) {
    if (log_fd < 0) return;
    if (size <= LOG_LIMIT - log_bytes) {
        while (size) {
            ssize_t written = write(log_fd, bytes, size);
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) break;
            log_bytes += (size_t)written;
            bytes += written;
            size -= (size_t)written;
        }
        if (!size) return;
    }
    fputs("probe log write failed or exceeded its limit\n", stderr);
    lab_probe_log_close();
}

void lab_probe_log_start(const char *name) {
#if defined(TOTK_LAB_PS4) || defined(__ORBIS__)
    const char *directory = "/data/totk-ps4-lab";
#else
    const char *directory = getenv("TOTK_LAB_PROBE_LOG_DIR");
    if (!directory || !*directory) return;
#endif
    struct stat info;
    char path[512];
    int length = snprintf(path, sizeof(path), "%s/%s", directory, name);
    if (length <= 0 || (size_t)length >= sizeof(path) ||
        (mkdir(directory, 0700) && errno != EEXIST) ||
        lstat(directory, &info) || !S_ISDIR(info.st_mode)) {
        fputs("probe log directory unavailable\n", stderr);
        return;
    }

    int fd = open(path, O_WRONLY | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
    if (fd < 0 || fstat(fd, &info) || !S_ISREG(info.st_mode) || ftruncate(fd, 0)) {
        if (fd >= 0) (void)close(fd);
        fprintf(stderr, "cannot open probe log %s\n", path);
        return;
    }
    log_fd = fd;
    log_bytes = 0;
    if (atexit(lab_probe_log_close)) fputs("cannot register probe log flush\n", stderr);
    lab_probe_printf("probe_log schema=1 file=%s\n", name);
}

static int log_vprintf(FILE *stream, const char *format, va_list args) {
    if (log_fd < 0) return vfprintf(stream, format, args);
    va_list copy;
    va_copy(copy, args);
    char message[MESSAGE_LIMIT];
    int size = vsnprintf(message, sizeof(message), format, copy);
    va_end(copy);
    if (size >= 0 && (size_t)size < sizeof(message)) {
        mirror(message, (size_t)size);
        return fputs(message, stream) == EOF ? -1 : size;
    }
    const char marker[] = "probe log message exceeded its format buffer\n";
    mirror(marker, sizeof(marker) - 1);
    return vfprintf(stream, format, args);
}

int lab_probe_printf(const char *format, ...) {
    va_list args;
    va_start(args, format);
    int result = log_vprintf(stdout, format, args);
    va_end(args);
    return result;
}

int lab_probe_fprintf(FILE *stream, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int result = log_vprintf(stream, format, args);
    va_end(args);
    return result;
}

int lab_probe_puts(const char *line) {
    return lab_probe_printf("%s\n", line);
}
