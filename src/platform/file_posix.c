// Original positional I/O subset. Handles are shared by read/write entry points.
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>

#include "file_internal.h"
#include "file_length.h"

int plat_file_write(const char *path, const void *data, size_t count) {
    char normalized[PLAT_PATH_MAX];
    if ((!data && count) || !path) return 0;
    size_t length = strnlen(path, sizeof(normalized));
    if (!length || length == sizeof(normalized)) return 0;
    for (size_t i = 0; i <= length; ++i) normalized[i] = path[i] == '\\' ? '/' : path[i];
    int fd;
    // Do not truncate until descriptor type is known; never block opening FIFOs.
    do { fd = open(normalized, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0644); }
    while (fd < 0 && errno == EINTR);
    if (fd < 0) return 0;
    struct stat info;
    int result;
    do { result = fstat(fd, &info); } while (result < 0 && errno == EINTR);
    int ok = result == 0 && S_ISREG(info.st_mode);
    if (ok) {
        do { result = ftruncate(fd, 0); } while (result < 0 && errno == EINTR);
        ok = result == 0;
    }
    size_t done = 0;
    while (ok && done < count) {
        size_t bytes = count - done;
        if (bytes > 1024 * 1024) bytes = 1024 * 1024;
        ssize_t written = write(fd, (const unsigned char *)data + done, bytes);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) { ok = 0; break; }
        done += (size_t)written;
    }
    if (close(fd)) ok = 0;
    return ok;
}
int plat_file_set_readonly(const char *path, int on) {
    // Pin the inode with a descriptor rather than a stat/chmod pathname race.
    char normalized[PLAT_PATH_MAX];
    if (!path) return 0;
    size_t length = strnlen(path, sizeof(normalized));
    if (!length || length == sizeof(normalized)) return 0;
    for (size_t i = 0; i <= length; ++i) normalized[i] = path[i] == '\\' ? '/' : path[i];
    int fd;
    do { fd = open(normalized, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK); }
    while (fd < 0 && errno == EINTR);
    if (fd < 0) return 0;
    struct stat info;
    int result;
    do { result = fstat(fd, &info); } while (result < 0 && errno == EINTR);
    int ok = result == 0 && S_ISREG(info.st_mode);
    if (ok) {
        mode_t mode = info.st_mode & 0777;
        mode = on ? mode & ~(S_IWUSR | S_IWGRP | S_IWOTH) : mode | S_IWUSR;
        do { result = fchmod(fd, mode); } while (result < 0 && errno == EINTR);
        ok = result == 0;
    }
    if (close(fd)) ok = 0;
    return ok;
}

int64_t plat_file_pwrite(PlatFile *file, const void *buffer, uint32_t count, uint64_t offset) {
    _Static_assert(sizeof(off_t) == 8, "64-bit file offsets required");
    if (!file || (!buffer && count) || offset > INT64_MAX
        || count > (uint64_t)INT64_MAX - offset) return -1;
    if (!count) return 0;
    ssize_t result;
    do { result = pwrite(file->fd, buffer, count, (off_t)offset); } while (result < 0 && errno == EINTR);
    return result; // Caller must handle short writes, just as for pread.
}
int plat_file_fsync(PlatFile *file) {
    if (!file) return 0;
    int result;
    do { result = fsync(file->fd); } while (result < 0 && errno == EINTR);
    return result == 0;
}

static int normalize(const char *path, char normalized[PLAT_PATH_MAX]) {
    if (!path) return 0;
    size_t length = strnlen(path, PLAT_PATH_MAX);
    if (!length || length >= PLAT_PATH_MAX) return 0;
    for (size_t i = 0; i <= length; ++i) normalized[i] = path[i] == '\\' ? '/' : path[i];
    return 1;
}

static int path_info(const char *path, struct stat *info) {
    char normalized[PLAT_PATH_MAX];
    if (!normalize(path, normalized)) return 0;
    int result;
    do { result = stat(normalized, info); } while (result < 0 && errno == EINTR);
    return result == 0;
}

int plat_file_sync(FILE *file) {
    if (!file || fflush(file)) return 0;
    int fd = fileno(file), result;
    if (fd < 0) return 0;
    do { result = fsync(fd); } while (result < 0 && errno == EINTR);
    return result == 0;
}

// Refuse links and non-regular objects before changing contents or flushing.
static int open_regular(const char *path, int flags) {
    char normalized[PLAT_PATH_MAX];
    if (!normalize(path, normalized)) return -1;
    int fd, result;
    do { fd = open(normalized, flags | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK); }
    while (fd < 0 && errno == EINTR);
    if (fd < 0) return -1;
    struct stat info;
    do { result = fstat(fd, &info); } while (result < 0 && errno == EINTR);
    if (result || !S_ISREG(info.st_mode)) { close(fd); return -1; }
    return fd;
}

int plat_file_flush(const char *path) {
    int fd = open_regular(path, O_WRONLY), result;
    if (fd < 0) return 0;
    do { result = fsync(fd); } while (result < 0 && errno == EINTR);
    int ok = result == 0;
    if (close(fd)) ok = 0;
    return ok;
}

int plat_file_truncate(const char *path, uint64_t bytes) {
    _Static_assert(sizeof(off_t) == 8, "64-bit file offsets required");
    if (bytes > INT64_MAX) return 0;
    int fd = open_regular(path, O_WRONLY), result;
    if (fd < 0) return 0;
    do { result = ftruncate(fd, (off_t)bytes); } while (result < 0 && errno == EINTR);
    int ok = result == 0;
    if (close(fd)) ok = 0;
    return ok;
}

int plat_file_exists(const char *path) {
    struct stat info;
    return path_info(path, &info) && S_ISREG(info.st_mode);
}

int plat_dir_exists(const char *path) {
    struct stat info;
    return path_info(path, &info) && S_ISDIR(info.st_mode);
}

static int open_readonly_regular(const char *path) {
    char normalized[PLAT_PATH_MAX];
    if (!normalize(path, normalized)) return -1;
    int fd;
    // O_NONBLOCK prevents a FIFO/device path hanging before regular-file type
    // validation. It has no effect on regular-file positional reads.
    do { fd = open(normalized, O_RDONLY | O_CLOEXEC | O_NONBLOCK); } while (fd < 0 && errno == EINTR);
    if (fd < 0) return -1;
    struct stat info;
    int result;
    do { result = fstat(fd, &info); } while (result < 0 && errno == EINTR);
    if (result != 0 || !S_ISREG(info.st_mode)) {
        int error = result != 0 ? errno : EINVAL;
        close(fd);
        errno = error;
        return -1;
    }
    return fd;
}

int64_t plat_file_size(const char *path) {
#if defined(__ORBIS__) || defined(LAB_FILE_SIZE_SEEK)
    // The PS4 probe observed correct content with an incorrect pathname st_size.
    // This private descriptor lets SEEK_END measure the logical byte length.
    _Static_assert(sizeof(off_t) == sizeof(int64_t), "64-bit file offsets required");
    int fd = open_readonly_regular(path);
    if (fd < 0) return -1;
    off_t size = lab_file_length(fd, NULL);
    int error = errno;
    int closed = close(fd);
    if (size < 0) errno = error;
    return closed || size < 0 ? -1 : (int64_t)size;
#else
    struct stat info;
    if (!path_info(path, &info) || !S_ISREG(info.st_mode) || info.st_size < 0) return -1;
    return (int64_t)info.st_size;
#endif
}

PlatFile *plat_file_open(const char *path) {
    int fd = open_readonly_regular(path);
    if (fd < 0) return NULL;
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

int plat_file_id(PlatFile *file, PlatFileId *out) {
    if (!file || !out) return 0;
    struct stat info;
    int result;
    do { result = fstat(file->fd, &info); } while (result < 0 && errno == EINTR);
    if (result != 0 || !S_ISREG(info.st_mode)) return 0;
    off_t size = lab_file_length(file->fd, &info);
    if (size < 0) return 0;
    // Opaque identity units only, not a UTC timestamp API. Unsigned arithmetic
    // keeps old/pre-epoch timestamps defined. No creation-time promise on POSIX.
    PlatFileId value = {(uint64_t)info.st_dev, (uint64_t)info.st_ino, (uint64_t)size,
        (uint64_t)info.st_mtim.tv_sec * UINT64_C(1000000000) + (uint64_t)info.st_mtim.tv_nsec,
        (uint64_t)info.st_ctim.tv_sec * UINT64_C(1000000000) + (uint64_t)info.st_ctim.tv_nsec};
    *out = value;
    return 1;
}

const void *plat_file_map(PlatFile *file) {
    if (!file) return NULL;
    struct stat info;
    int result;
    do { result = fstat(file->fd, &info); } while (result < 0 && errno == EINTR);
    if (result || !S_ISREG(info.st_mode)) return NULL;
    off_t size = lab_file_length(file->fd, &info);
    if (size <= 0 || (uintmax_t)size > SIZE_MAX) return NULL;
    // POSIX accepts a byte length; native mapping rounds the final page. Only
    // [base, base + file size) is owned by the caller. No 4 KiB policy is implied.
    void *view = mmap(NULL, (size_t)size, PROT_READ, MAP_PRIVATE, file->fd, 0);
    return view == MAP_FAILED ? NULL : view;
}

uint8_t *plat_file_read(const char *path, uint64_t *size) {
    PlatFile *file = plat_file_open(path);
    if (!file) return NULL;
    PlatFileId before, after;
    uint8_t *data = NULL;
    if (!plat_file_id(file, &before) || !before.size || before.size > (UINT64_C(1) << 30)) goto done;
    data = malloc((size_t)before.size + 1);
    if (!data) goto done;
    uint64_t offset = 0;
    while (offset < before.size) {
        uint32_t count = (uint32_t)(before.size - offset);
        if (count > 1024 * 1024) count = 1024 * 1024;
        int64_t result = plat_file_pread(file, data + offset, count, offset);
        if (result <= 0 || (uint64_t)result > count) goto failed;
        offset += (uint64_t)result;
    }
    if (!plat_file_id(file, &after) || before.volume != after.volume || before.file_id != after.file_id
        || before.size != after.size || before.write_time != after.write_time
        || before.create_time != after.create_time) goto failed;
    data[before.size] = 0;
    if (size) *size = before.size;
    goto done;
failed:
    free(data);
    data = NULL;
done:
    plat_file_close(file);
    return data;
}
