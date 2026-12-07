// Original host file-system adapter: the plat_fs_* set, positional writes and the whole-file writer from the
// pinned runtime's platform.h. Read-side handles live in file_posix.c; both files share `struct PlatFile`.
// Contract: tests/fs_contract.c.
//
// Known gaps, all unverified on the console: Orbis may lack statvfs, renameat2, hard links or fsync on some
// mounts. A failure is reported as PLAT_FS_ERROR / 0, never faked. Without renameat2 (any non-Linux or kit
// build) "rename never replaces" is a check-then-rename and therefore racy against another process.
#define _GNU_SOURCE
#include "platform.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#if defined(__linux__) && !defined(TOTK_LAB_PS4)
#include <sys/syscall.h>
#endif

struct PlatFile { int fd; };   // must match file_posix.c

static __thread int last_os_error;

static int norm(const char *path, char out[PLAT_PATH_MAX]) {
    if (!path) { errno = EINVAL; return 0; }
    size_t n = strnlen(path, PLAT_PATH_MAX);
    if (!n || n >= PLAT_PATH_MAX) { errno = n ? ENAMETOOLONG : ENOENT; return 0; }
    for (size_t i = 0; i <= n; ++i) out[i] = path[i] == '\\' ? '/' : path[i];
    return 1;
}

static int fail(void) {   // records errno and maps it to a PLAT_FS_* reason
    const int e = errno;
    last_os_error = e;
    switch (e) {
    case ENOENT: case ENOTDIR: return PLAT_FS_NOT_FOUND;
    case EEXIST: return PLAT_FS_EXISTS;
    case ENOTEMPTY: return PLAT_FS_NOT_EMPTY;
    case EBUSY: case ETXTBSY: return PLAT_FS_BUSY;
    default: return PLAT_FS_ERROR;
    }
}

int plat_fs_os_error(void) { return last_os_error; }

int plat_fs_kind(const char *path) {
    char p[PLAT_PATH_MAX];
    struct stat st;
    if (!norm(path, p) || lstat(p, &st) != 0) { last_os_error = errno; return PLAT_FS_MISSING; }
    if (S_ISREG(st.st_mode)) return PLAT_FS_FILE;
    if (S_ISDIR(st.st_mode)) return PLAT_FS_DIR;
    return PLAT_FS_LINK;   // a symbolic link, or a device/FIFO/socket: never followed, never opened
}

int plat_fs_mkdir(const char *path) {
    char p[PLAT_PATH_MAX];
    if (!norm(path, p)) return fail();
    return mkdir(p, 0755) == 0 ? PLAT_FS_OK : fail();
}

int plat_fs_rmdir(const char *path) {
    char p[PLAT_PATH_MAX];
    struct stat st, target;
    if (!norm(path, p)) return fail();
    if (lstat(p, &st) == 0 && S_ISLNK(st.st_mode)) {   // a link to a directory goes, the directory stays
        if (stat(p, &target) != 0 || !S_ISDIR(target.st_mode)) { errno = ENOTDIR; return fail(); }
        return unlink(p) == 0 ? PLAT_FS_OK : fail();
    }
    return rmdir(p) == 0 ? PLAT_FS_OK : fail();
}

int plat_fs_unlink(const char *path) {
    char p[PLAT_PATH_MAX];
    struct stat st;
    if (!norm(path, p)) return fail();
    if (lstat(p, &st) != 0) return fail();
    if (S_ISDIR(st.st_mode)) { errno = EISDIR; return fail(); }
    return unlink(p) == 0 ? PLAT_FS_OK : fail();
}

static void sync_parent(const char *p) {
    char dir[PLAT_PATH_MAX];
    strncpy(dir, p, sizeof dir - 1);
    dir[sizeof dir - 1] = 0;
    char *slash = strrchr(dir, '/');
    if (!slash) strcpy(dir, ".");
    else if (slash == dir) dir[1] = 0;
    else *slash = 0;
    plat_fs_sync_dir(dir);
}

int plat_fs_rename(const char *from, const char *to, int durable) {
    char a[PLAT_PATH_MAX], b[PLAT_PATH_MAX];
    if (!norm(from, a) || !norm(to, b)) return fail();
    int done = 0;
#if defined(SYS_renameat2)
    if (syscall(SYS_renameat2, AT_FDCWD, a, AT_FDCWD, b, 1u /* RENAME_NOREPLACE */) == 0) done = 1;
    else if (errno != ENOSYS && errno != EINVAL) return fail();
#endif
    if (!done) {   // no atomic no-replace rename here: check, then rename (racy, see the header comment)
        struct stat st;
        if (lstat(b, &st) == 0) { errno = EEXIST; return fail(); }
        if (rename(a, b) != 0) return fail();
    }
    if (durable) { sync_parent(b); sync_parent(a); }
    return PLAT_FS_OK;
}

int plat_fs_link(const char *existing, const char *path) {
    char a[PLAT_PATH_MAX], b[PLAT_PATH_MAX];
    if (!norm(existing, a) || !norm(path, b)) return fail();
    return link(a, b) == 0 ? PLAT_FS_OK : fail();
}

int plat_fs_links(const char *path) {
    char p[PLAT_PATH_MAX];
    struct stat st;
    if (!norm(path, p) || lstat(p, &st) != 0) return 0;
    return st.st_nlink > 0 && st.st_nlink < INT32_MAX ? (int)st.st_nlink : 0;
}

void plat_fs_sync_dir(const char *path) {
    char p[PLAT_PATH_MAX];
    if (!norm(path, p)) return;
    int fd = open(p, O_RDONLY | O_CLOEXEC | O_DIRECTORY);
    if (fd < 0) return;
    (void)fsync(fd);   // as far as the file system allows: errors are not reported
    (void)close(fd);
}

void plat_fs_busy_reason(const char *dir, char *out, size_t cap) {
    (void)dir;
    if (out && cap) out[0] = 0;   // only Windows refuses to rename a directory with files open under it
}

int plat_fs_list(const char *dir, int (*cb)(const char *name, int kind, uint64_t size, void *ctx), void *ctx) {
    char p[PLAT_PATH_MAX];
    if (!cb || !norm(dir, p)) return fail();
    DIR *d = opendir(p);
    if (!d) return fail();
    const size_t base = strlen(p);
    int result = PLAT_FS_OK;
    for (;;) {
        errno = 0;
        struct dirent *e = readdir(d);
        if (!e) { if (errno) result = fail(); break; }
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char full[PLAT_PATH_MAX];
        const size_t n = strlen(e->d_name);
        if (base + 1 + n >= sizeof full) continue;   // cannot be opened through this API anyway
        memcpy(full, p, base);
        full[base] = '/';
        memcpy(full + base + 1, e->d_name, n + 1);
        struct stat st;
        if (lstat(full, &st) != 0) continue;   // removed meanwhile
        const int kind = S_ISREG(st.st_mode) ? PLAT_FS_FILE : S_ISDIR(st.st_mode) ? PLAT_FS_DIR : PLAT_FS_LINK;
        if (!cb(e->d_name, kind, kind == PLAT_FS_FILE ? (uint64_t)st.st_size : 0, ctx)) break;
    }
    closedir(d);
    return result;
}

int plat_fs_space(const char *path, uint64_t *free_bytes, uint64_t *total_bytes) {
    char p[PLAT_PATH_MAX];
    struct statvfs v;
    if (!norm(path, p) || statvfs(p, &v) != 0) { last_os_error = errno; return 0; }
    if (free_bytes) *free_bytes = (uint64_t)v.f_bavail * (uint64_t)v.f_frsize;
    if (total_bytes) *total_bytes = (uint64_t)v.f_blocks * (uint64_t)v.f_frsize;
    return 1;
}

int plat_fs_mtime(const char *path, int64_t *posix_seconds) {
    char p[PLAT_PATH_MAX];
    struct stat st;
    if (!norm(path, p) || stat(p, &st) != 0) { last_os_error = errno; return 0; }
    if (posix_seconds) *posix_seconds = (int64_t)st.st_mtime;
    return 1;
}

static PlatFile *wrap(int fd, int *err) {
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        if (err) *err = PLAT_FS_ERROR;
        close(fd);
        return NULL;
    }
    PlatFile *f = malloc(sizeof *f);
    if (!f) { errno = ENOMEM; if (err) *err = fail(); close(fd); return NULL; }
    f->fd = fd;
    if (err) *err = PLAT_FS_OK;
    return f;
}

PlatFile *plat_fs_open(const char *path, int write, int *err) {
    char p[PLAT_PATH_MAX];
    if (!norm(path, p)) { if (err) *err = fail(); return NULL; }
    int fd;
    do fd = open(p, (write ? O_RDWR : O_RDONLY) | O_CLOEXEC | O_NONBLOCK);   // no hang on a FIFO
    while (fd < 0 && errno == EINTR);
    if (fd < 0) { const int r = fail(); if (err) *err = r; return NULL; }
    return wrap(fd, err);
}

PlatFile *plat_fs_create(const char *path, int *err) {
    char p[PLAT_PATH_MAX];
    if (!norm(path, p)) { if (err) *err = fail(); return NULL; }
    int fd;
    do fd = open(p, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    while (fd < 0 && errno == EINTR);
    if (fd < 0) { const int r = fail(); if (err) *err = r; return NULL; }
    return wrap(fd, err);
}

int64_t plat_file_pwrite(PlatFile *f, const void *buf, uint32_t n, uint64_t off) {
    if (!f || (!buf && n) || off > INT64_MAX || n > (uint64_t)INT64_MAX - off) return -1;
    uint32_t done = 0;
    while (done < n) {
        ssize_t r = pwrite(f->fd, (const uint8_t *)buf + done, n - done, (off_t)(off + done));
        if (r < 0) { if (errno == EINTR) continue; last_os_error = errno; return -1; }
        if (r == 0) break;
        done += (uint32_t)r;
    }
    return done;
}

int plat_file_set_size(PlatFile *f, uint64_t size) {
    if (!f || size > INT64_MAX) { errno = EINVAL; return fail(); }
    int r;
    do r = ftruncate(f->fd, (off_t)size); while (r < 0 && errno == EINTR);
    return r == 0 ? PLAT_FS_OK : fail();
}

int plat_file_fsync(PlatFile *f) {
    if (!f) return 0;
    int r;
    do r = fsync(f->fd); while (r < 0 && errno == EINTR);
    if (r < 0) last_os_error = errno;
    return r == 0;
}

int plat_file_set_readonly(const char *path, int on) {
    char p[PLAT_PATH_MAX];
    struct stat st;
    if (!norm(path, p) || stat(p, &st) != 0) { last_os_error = errno; return 0; }
    mode_t m = st.st_mode & 07777;
    m = on ? (mode_t)(m & ~(S_IWUSR | S_IWGRP | S_IWOTH)) : (mode_t)(m | S_IWUSR);
    if (chmod(p, m) != 0) { last_os_error = errno; return 0; }
    return 1;
}

int plat_file_write(const char *path, const void *data, size_t n) {
    char p[PLAT_PATH_MAX];
    if (!norm(path, p) || (!data && n)) return 0;
    int fd;
    do fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644); while (fd < 0 && errno == EINTR);
    if (fd < 0) { last_os_error = errno; return 0; }
    size_t done = 0;
    int ok = 1;
    while (done < n) {
        ssize_t r = write(fd, (const uint8_t *)data + done, n - done);
        if (r < 0) { if (errno == EINTR) continue; last_os_error = errno; ok = 0; break; }
        if (r == 0) { ok = 0; break; }
        done += (size_t)r;
    }
    if (close(fd) != 0) ok = 0;
    return ok;
}
