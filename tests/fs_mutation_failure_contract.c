#define _GNU_SOURCE
#include "platform.h"
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
static int fault;
static int write_fault, write_calls;
ssize_t __real_write(int, const void *, size_t);
ssize_t __wrap_write(int fd, const void *data, size_t count) {
    ++write_calls;
    if (write_fault == 1 && write_calls == 1) { errno = EINTR; return -1; }
    if (write_fault == 2) return 0;
    if (write_fault == 3) { errno = ENOSPC; return -1; }
    if (write_fault == 4 && count > 1) count = 1;
    return __real_write(fd, data, count);
}
int __real_fsync(int);
int __wrap_fsync(int fd) {
    if (fault == 1) { errno = EIO; return -1; }
    if (fault == 2) { fault = 0; errno = EINTR; return -1; }
    return __real_fsync(fd);
}
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    char root[] = "/tmp/rpl-mutation-failure-XXXXXX";
    check(mkdtemp(root) != NULL);
    char from[PLAT_PATH_MAX], to[PLAT_PATH_MAX];
    check(snprintf(from, sizeof(from), "%s/from", root) > 0);
    check(snprintf(to, sizeof(to), "%s/to", root) > 0);
    for (write_fault = 1; write_fault <= 4; ++write_fault) {
        write_calls = 0;
        int result = plat_file_write(from, "whole", 5);
        check(result == (write_fault == 1 || write_fault == 4));
        if (result) check(plat_file_size(from) == 5 && write_calls > 1);
        check(plat_fs_unlink(from) == PLAT_FS_OK);
    }
    write_fault = 0;
    int error;
    PlatFile *file = plat_fs_create(from, &error); check(file != NULL);
    check(plat_file_pwrite(file, "safe", 4, 0) == 4);
    fault = 1; check(!plat_file_fsync(file));
    fault = 2; check(plat_file_fsync(file) && !fault);
    plat_file_close(file);
    fault = 1; check(!plat_file_flush(from));
    fault = 2; check(plat_file_flush(from) && !fault);
    FILE *stream = fopen(from, "r+b"); check(stream != NULL);
    check(fwrite("safe", 1, 4, stream) == 4);
    fault = 1; check(!plat_file_sync(stream));
    fault = 2; check(plat_file_sync(stream) && !fault);
    check(!fclose(stream));
    fault = 1;
    // Rename may have happened even when the durability barrier fails. Never retry
    // blindly or report success; the caller must reconcile the actual namespace.
    check(plat_fs_rename(from, to, 1) == PLAT_FS_ERROR && plat_fs_os_error() == EIO);
    check(plat_file_size(to) == 4 && plat_file_size(from) == -1);
    plat_fs_sync_dir(root); check(plat_fs_os_error() == EIO);
    fault = 0;
    check(plat_fs_unlink(to) == PLAT_FS_OK && !rmdir(root));
    puts("PASS mutation failures: fsync rejection/retry, failed durability after rename exposes actual namespace");
    return 0;
}
