// Original host-created fixtures and deterministic native persistence failures.
#include "diagnostic_journal.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
static int fault, retries, flushes, closes;
ssize_t __real_write(int, const void *, size_t);
ssize_t __wrap_write(int fd, const void *p, size_t n) {
    if (fault == 1 && !retries++) { errno = EINTR; return -1; }
    if (fault == 2) return __real_write(fd, p, n > 2 ? 2 : n);
    if (fault == 3) return 0;
    if (fault == 4) { errno = ENOSPC; return -1; }
    return __real_write(fd, p, n);
}
int __real_fsync(int);
int __wrap_fsync(int fd) {
    ++flushes;
    if (fault == 5 && !retries++) { errno = EINTR; return -1; }
    if (fault == 6) { errno = EIO; return -1; }
    return __real_fsync(fd);
}
int __real_close(int);
int __wrap_close(int fd) {
    ++closes;
    int rc = __real_close(fd);
    if (fault == 7) { errno = EINTR; return -1; }
    return rc;
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL fault %d line %d: %s\n", fault, __LINE__, #x); return 1; } } while (0)
int main(void) {
    char directory[] = "/tmp/totk-journal-XXXXXX";
    REQUIRE(mkdtemp(directory));
    char path[256], link[256], fifo[256];
    snprintf(path, sizeof(path), "%s/report", directory);
    snprintf(link, sizeof(link), "%s/link", directory);
    snprintf(fifo, sizeof(fifo), "%s/fifo", directory);
    LabJournal journal = LAB_JOURNAL_INIT;
    REQUIRE(lab_journal_open(&journal, path));
    REQUIRE(lab_journal_append(&journal, "first") && journal.bytes == 6);
    REQUIRE(lab_journal_flush(&journal) && lab_journal_close(&journal));
    REQUIRE(lab_journal_close(&journal)); // idempotent; no second native close
    struct stat info;
    REQUIRE(!stat(path, &info) && (info.st_mode & 0777) == 0600 && info.st_size == 6);
    REQUIRE(!symlink(path, link) && !mkfifo(fifo, 0600));
    const char *bad[] = {link, fifo, directory};
    for (unsigned i = 0; i < 3; ++i) {
        LabJournal rejected = LAB_JOURNAL_INIT;
        REQUIRE(!lab_journal_open(&rejected, bad[i]) && rejected.failed && rejected.fd == -1);
    }
    for (fault = 1; fault <= 7; ++fault) {
        LabJournal current = LAB_JOURNAL_INIT;
        retries = 0;
        REQUIRE(lab_journal_open(&current, path));
        if (fault == 3 || fault == 4) {
            REQUIRE(!lab_journal_append(&current, "failure") && current.failed);
            REQUIRE(!lab_journal_append(&current, "must not append"));
            REQUIRE(!lab_journal_close(&current) && current.fd == -1);
        } else {
            REQUIRE(lab_journal_append(&current, "complete"));
            if (fault == 6) REQUIRE(!lab_journal_flush(&current) && current.failed);
            else REQUIRE(lab_journal_flush(&current));
            int before = closes;
            REQUIRE(lab_journal_close(&current) == (fault != 6 && fault != 7));
            REQUIRE(closes == before + 1 && current.fd == -1);
        }
    }
    fault = 0;
    LabJournal full = LAB_JOURNAL_INIT;
    int fd = open(path, O_WRONLY);
    REQUIRE(fd >= 0 && !ftruncate(fd, LAB_JOURNAL_LIMIT - 2) && !close(fd));
    REQUIRE(lab_journal_open(&full, path) && lab_journal_append(&full, "x"));
    REQUIRE(full.bytes == LAB_JOURNAL_LIMIT && !lab_journal_append(&full, "overflow"));
    REQUIRE(!lab_journal_close(&full));
    REQUIRE(!stat(path, &info) && info.st_size == LAB_JOURNAL_LIMIT);
    LabJournal long_line = LAB_JOURNAL_INIT;
    REQUIRE(!truncate(path, 0) && lab_journal_open(&long_line, path));
    char text[512]; memset(text, 'a', sizeof(text)); // no terminator within limit
    REQUIRE(!lab_journal_append(&long_line, text) && !long_line.bytes);
    REQUIRE(!lab_journal_close(&long_line));
    REQUIRE(!truncate(path, 0));
    pid_t child = fork();
    REQUIRE(child >= 0);
    if (!child) {
        LabJournal progress = LAB_JOURNAL_INIT;
        if (!lab_journal_open(&progress, path)
            || !lab_journal_append(&progress, "suite_begin")
            || !lab_journal_flush(&progress)) _exit(90);
        _exit(23); // no close, destructor, final summary or stdio flush
    }
    int status;
    REQUIRE(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 23);
    fd = open(path, O_RDONLY);
    char recovered[32] = {0};
    REQUIRE(fd >= 0 && read(fd, recovered, sizeof(recovered)) == 12 && !close(fd));
    REQUIRE(!strcmp(recovered, "suite_begin\n"));
    REQUIRE(!unlink(fifo) && !unlink(link) && !unlink(path) && !rmdir(directory));
    REQUIRE(flushes >= 7);
    puts("PASS diagnostic journal: durable checkpoints, short writes/EINTR, failed flush/close, sticky errors, strict bounds and nofollow");
    return 0;
}
