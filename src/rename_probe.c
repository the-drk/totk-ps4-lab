// Asset-free check of the directory operations save commits depend on. It only
// creates and removes its own entries. It cannot show power-loss durability.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "diagnostic_journal.h"
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef TOTK_LAB_PS4
#include "ps4_kit.h"
#define PROBE_ROOT "/data/totk-ps4-lab"
#endif

static LabJournal journal = LAB_JOURNAL_INIT;
static int journal_ok = 1;

static void record(const char *format, ...) {
    char line[400];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    puts(line);
    fflush(stdout);
    // Flush each line so a crash leaves the last completed step on disk.
    if (!lab_journal_append(&journal, line) || !lab_journal_flush(&journal)) journal_ok = 0;
}

static int step(const char *name, int ok, int error) {
    record("step=%s ok=%d errno=%d", name, ok, ok ? 0 : error);
    return ok;
}

static int fs_step(const char *name, int result) {
    return step(name, result == PLAT_FS_OK, plat_fs_os_error());
}

static int sync_dir(const char *name, const char *path) {
    int fd = open(path, O_RDONLY | O_DIRECTORY);
    int error = fd < 0 ? errno : 0;
    if (fd >= 0) {
        if (fsync(fd)) error = errno;
        if (close(fd) && !error) error = errno;
    }
    return step(name, !error, error);
}

static const char payload[] = "probe";

static int check_size(const char *name, const char *path) {
    errno = 0;
    int64_t size = plat_file_size(path);
    int error = errno;
    record("observation=%s bytes=%" PRId64 " errno=%d", name, size, error);
    struct stat info;
    int rc;
    do { rc = stat(path, &info); } while (rc < 0 && errno == EINTR);
    record("metadata=%s stat_bytes=%" PRId64 " errno=%d", name,
        rc == 0 ? (int64_t)info.st_size : INT64_C(-1), rc == 0 ? 0 : errno);
    return step(name, size == (int64_t)(sizeof(payload) - 1), error);
}

static int check_source_missing(const char *path) {
    int kind = plat_fs_kind(path);
    int error = plat_fs_os_error();
    record("observation=source_missing kind=%d fs_errno=%d", kind, error);
    return step("source_missing", kind == PLAT_FS_MISSING && error == ENOENT, error);
}

static int check_moved_payload(const char *path) {
    // Read one extra byte to detect a wrong length independently of stat.
    char bytes[sizeof(payload)];
    int fd;
    do { fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK); } while (fd < 0 && errno == EINTR);
    if (fd < 0) return step("moved_payload", 0, errno);
    struct stat info;
    int rc;
    do { rc = fstat(fd, &info); } while (rc < 0 && errno == EINTR);
    record("metadata=moved_payload fstat_bytes=%" PRId64 " errno=%d",
        rc == 0 ? (int64_t)info.st_size : INT64_C(-1), rc == 0 ? 0 : errno);
    size_t total = 0;
    int error = 0;
    while (total < sizeof(bytes)) {
        ssize_t count = read(fd, bytes + total, sizeof(bytes) - total);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) error = errno;
        if (count <= 0) break;
        total += (size_t)count;
    }
    if (close(fd) && !error) error = errno;
    record("observation=moved_payload bytes_read=%zu errno=%d", total, error);
    return step("moved_payload", !error && total == sizeof(payload) - 1
                && !memcmp(bytes, payload, sizeof(payload) - 1), error);
}

static int join(char *out, const char *base, const char *leaf) {
    return snprintf(out, PLAT_PATH_MAX, "%s/%s", base, leaf) < PLAT_PATH_MAX;
}

static int probe(const char *root) {
    char run[PLAT_PATH_MAX], a[PLAT_PATH_MAX], b[PLAT_PATH_MAX], c[PLAT_PATH_MAX];
    char file[PLAT_PATH_MAX], moved[PLAT_PATH_MAX], alias[PLAT_PATH_MAX];
    int made = PLAT_FS_EXISTS;
    for (int i = 0; i < 1000 && made == PLAT_FS_EXISTS; ++i) {
        if (snprintf(run, sizeof(run), "%s/rename-probe-%d", root, i) >= (int)sizeof(run)) return 0;
        made = plat_fs_mkdir(run);
    }
    if (!fs_step("make_run_dir", made)) return 0;
    if (!join(a, run, "a") || !join(b, run, "b") || !join(c, run, "c") || !join(file, a, "data")
        || !join(moved, b, "data") || !join(alias, run, "alias")) return 0;

    int ok = fs_step("make_source_dir", plat_fs_mkdir(a));
    ok &= step("write_file", plat_file_write(file, payload, sizeof(payload) - 1), errno);
    ok &= step("sync_file", plat_file_flush(file), errno);
    ok &= check_size("source_size_before", file);
    // Non-durable first, so a failed directory sync cannot hide a working rename.
    ok &= fs_step("rename_dir", plat_fs_rename(a, b, 0));
    ok &= check_size("moved_size", moved);
    ok &= check_source_missing(a);
    ok &= check_moved_payload(moved);
    ok &= fs_step("make_occupied_dir", plat_fs_mkdir(c));
    ok &= step("refuse_existing", plat_fs_rename(b, c, 0) == PLAT_FS_EXISTS
               && plat_fs_kind(b) == PLAT_FS_DIR, plat_fs_os_error());
    ok &= sync_dir("sync_parent_dir", run);
    ok &= sync_dir("sync_child_dir", b);
    ok &= fs_step("rename_dir_durable", plat_fs_rename(b, a, 1));
    // Upstream copies the file when linking fails, so this does not gate usable.
    int linked = fs_step("hard_link", plat_fs_link(file, alias));

    if (linked) (void)plat_fs_unlink(alias);
    (void)plat_fs_unlink(file);
    (void)plat_fs_unlink(moved);
    (void)plat_fs_rmdir(a);
    (void)plat_fs_rmdir(b);
    (void)plat_fs_rmdir(c);
    fs_step("remove_run_dir", plat_fs_rmdir(run));
    return ok;
}

int main(int argc, char **argv) {
#ifdef TOTK_LAB_PS4
    (void)argc; (void)argv;
    const char *root = PROBE_ROOT;
    (void)plat_fs_mkdir(root);
#else
    if (argc != 2) { fprintf(stderr, "usage: %s DIRECTORY\n", argv[0]); return 2; }
    const char *root = argv[1];
#endif
    char path[PLAT_PATH_MAX];
    if (!join(path, root, "rename-probe.log") || !lab_journal_open(&journal, path)) journal_ok = 0;
    record("begin probe=rename schema=3");
    int usable = probe(root);
    record("summary usable=%d", usable);
    if (!lab_journal_close(&journal)) journal_ok = 0;
    int result = usable && journal_ok ? 0 : 1;
#ifdef TOTK_LAB_PS4
    ps4_kit_exit(result);
#else
    return result;
#endif
}
