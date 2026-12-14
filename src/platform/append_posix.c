// Original unbuffered append stream. The pinned API owns handles until exit.
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct PlatAppend { int fd; pthread_mutex_t gate; };

PlatAppend *plat_append_open(const char *path) {
    if (!path || !*path) return NULL;
    char normalized[PLAT_PATH_MAX];
    size_t length = strnlen(path, sizeof(normalized));
    if (length == sizeof(normalized)) return NULL;
    for (size_t i = 0; i <= length; ++i) normalized[i] = path[i] == '\\' ? '/' : path[i];
    // Allocate and initialize before opening/truncating a caller's file.
    PlatAppend *stream = malloc(sizeof(*stream));
    if (!stream) return NULL;
    if (pthread_mutex_init(&stream->gate, NULL)) { free(stream); return NULL; }
    do { stream->fd = open(normalized, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW, 0644); }
    while (stream->fd < 0 && errno == EINTR);
    if (stream->fd < 0) goto failed;
    struct stat info;
    int result;
    do { result = fstat(stream->fd, &info); } while (result < 0 && errno == EINTR);
    if (result || !S_ISREG(info.st_mode)) goto close_failed;
    do { result = ftruncate(stream->fd, 0); } while (result < 0 && errno == EINTR);
    if (result) goto close_failed;
    return stream;
close_failed:
    (void)close(stream->fd);
failed:
    if (pthread_mutex_destroy(&stream->gate)) abort();
    free(stream);
    return NULL;
}

int plat_append_write(PlatAppend *stream, const void *data, size_t bytes) {
    if (!stream || (!data && bytes)) return 0;
    if (pthread_mutex_lock(&stream->gate)) abort();
    int ok = 1;
    size_t done = 0;
    while (done < bytes) {
        size_t chunk = bytes - done;
        if (chunk > 1024 * 1024) chunk = 1024 * 1024;
        ssize_t result = write(stream->fd, (const unsigned char *)data + done, chunk);
        if (result < 0 && errno == EINTR) continue;
        if (result <= 0) { ok = 0; break; }
        done += (size_t)result;
    }
    if (pthread_mutex_unlock(&stream->gate)) abort();
    return ok;
}
