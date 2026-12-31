// The caller validates the descriptor's file type before measuring its length.
#ifndef LAB_FILE_LENGTH_H
#define LAB_FILE_LENGTH_H
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

static inline off_t lab_file_length(int fd, const struct stat *info) {
#if defined(__ORBIS__) || defined(LAB_FILE_SIZE_SEEK)
    // Console evidence: both stat and fstat reported 8 for a 5-byte file.
    // Use only with private descriptors, positional I/O or O_APPEND.
    (void)info;
    off_t size;
    do { size = lseek(fd, 0, SEEK_END); } while (size < 0 && errno == EINTR);
    return size;
#else
    (void)fd;
    if (info->st_size < 0) errno = EOVERFLOW;
    return info->st_size;
#endif
}
#endif
