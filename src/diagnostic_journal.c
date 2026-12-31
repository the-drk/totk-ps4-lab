// Private diagnostic records only. Not a general file or game-save API.
#include "diagnostic_journal.h"
#include "platform/file_length.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static int fail(LabJournal *journal) { journal->failed = 1; return 0; }
static int open_journal(LabJournal *journal, const char *path, int extra_flags) {
    if (journal->fd >= 0 || journal->failed || !path || !*path) return fail(journal);
    int fd;
    do { fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | extra_flags, 0600); }
    while (fd < 0 && errno == EINTR);
    if (fd < 0) return fail(journal);
    struct stat info;
    int rc;
    do { rc = fstat(fd, &info); } while (rc < 0 && errno == EINTR);
    off_t size = rc == 0 && S_ISREG(info.st_mode) ? lab_file_length(fd, &info) : -1;
    if (size < 0 || (uint64_t)size > LAB_JOURNAL_LIMIT) {
        (void)close(fd); // Never retry close: the descriptor may have been reused.
        return fail(journal);
    }
    journal->fd = fd;
    journal->bytes = (size_t)size;
    return 1;
}
int lab_journal_open(LabJournal *journal, const char *path) {
    return open_journal(journal, path, 0);
}
int lab_journal_open_new(LabJournal *journal, const char *path) {
    return open_journal(journal, path, O_EXCL);
}
int lab_journal_append(LabJournal *journal, const char *line) {
    if (journal->failed || journal->fd < 0 || !line) return fail(journal);
    char buffer[512];
    size_t size = strnlen(line, sizeof(buffer));
    if (size >= sizeof(buffer) || journal->bytes > LAB_JOURNAL_LIMIT
        || size + 1 > LAB_JOURNAL_LIMIT - journal->bytes) return fail(journal);
    memcpy(buffer, line, size);
    buffer[size++] = '\n';
    size_t written = 0;
    while (written < size) {
        ssize_t count = write(journal->fd, buffer + written, size - written);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return fail(journal);
        written += (size_t)count;
        journal->bytes += (size_t)count;
    }
    return 1;
}
int lab_journal_flush(LabJournal *journal) {
    if (journal->fd < 0 || journal->failed) return fail(journal);
    int rc;
    do { rc = fsync(journal->fd); } while (rc < 0 && errno == EINTR);
    return rc ? fail(journal) : 1;
}
int lab_journal_close(LabJournal *journal) {
    if (journal->fd < 0) return !journal->failed;
    if (!journal->failed) (void)lab_journal_flush(journal);
    int fd = journal->fd;
    journal->fd = -1;
    if (close(fd)) return fail(journal);
    return !journal->failed;
}
