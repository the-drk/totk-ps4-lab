// Only host-created temporary fixtures; never runtime saves or game content.
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static char root[256], file[256];
typedef struct { unsigned seen, calls; int bad, nested; } Listing;
static int count(const char *name, int kind, uint64_t size, void *raw) {
    (void)kind; (void)size;
    int *n = raw;
    if (!strcmp(name, ".") || !strcmp(name, "..")) abort();
    ++*n;
    errno = EIO; // must not be mistaken for readdir failure
    return 1;
}
static int visit(const char *name, int kind, uint64_t size, void *raw) {
    Listing *l = raw;
    ++l->calls;
    const char *names[] = {"data", "hard", "sub", "link", "dangling", "dirlink"};
    unsigned index;
    for (index = 0; index < 6; ++index) if (!strcmp(name, names[index])) break;
    if (index == 6 || (l->seen & (1u << index))) { l->bad = 1; return 0; }
    l->seen |= 1u << index;
    int expected = index < 2 ? PLAT_FS_FILE : index == 2 ? PLAT_FS_DIR : PLAT_FS_LINK;
    if (kind != expected || size != (index < 2 ? 7u : 0u)) l->bad = 1;
    if (l->nested) {
        int n = 0;
        if (plat_fs_list(root, count, &n) != PLAT_FS_OK || n != 6) l->bad = 1;
    }
    errno = ENOSPC;
    return 1;
}
static int stop(const char *name, int kind, uint64_t size, void *raw) {
    (void)name; (void)kind; (void)size;
    ++*(int *)raw;
    return 0;
}
static int callback_failure(const char *name, int kind, uint64_t size, void *raw) {
    (void)name; (void)kind; (void)size; (void)raw;
    if (plat_fs_kind(NULL) != PLAT_FS_MISSING || plat_fs_os_error() != EINVAL) abort();
    return 0;
}
static void *worker(void *raw) {
    uintptr_t mode = (uintptr_t)raw;
    for (unsigned i = 0; i < 500; ++i) {
        if (mode) {
            if (plat_fs_kind(NULL) != PLAT_FS_MISSING || plat_fs_os_error() != EINVAL) return (void *)1;
        } else {
            if (plat_fs_kind("/no-such-totk-query-fixture") != PLAT_FS_MISSING
                || plat_fs_os_error() != ENOENT) return (void *)1;
        }
        Listing l = {0};
        if (plat_fs_list(root, visit, &l) || l.bad || l.seen != 63 || l.calls != 6) return (void *)1;
        if (plat_fs_os_error() != (mode ? EINVAL : ENOENT)) return (void *)1;
        if (plat_fs_kind(file) != PLAT_FS_FILE) return (void *)1;
    }
    return NULL;
}
int main(void) {
    char temp[] = "/tmp/totk-fs-query-XXXXXX";
    REQUIRE(mkdtemp(temp));
    snprintf(root, sizeof(root), "%s", temp);
    snprintf(file, sizeof(file), "%s/data", temp);
    const char *names[] = {"hard", "sub", "link", "dangling", "dirlink", "fifo"};
    char paths[6][256];
    for (unsigned i = 0; i < 6; ++i) snprintf(paths[i], sizeof(paths[i]), "%s/%s", temp, names[i]);
    int fd = open(file, O_CREAT | O_EXCL | O_WRONLY, 0600);
    REQUIRE(fd >= 0 && write(fd, "fixture", 7) == 7 && !close(fd));
    REQUIRE(!link(file, paths[0]) && !mkdir(paths[1], 0700));
    REQUIRE(!symlink("data", paths[2]) && !symlink("absent", paths[3]) && !symlink("sub", paths[4]));
    REQUIRE(plat_fs_kind(file) == PLAT_FS_FILE && plat_fs_kind(root) == PLAT_FS_DIR);
    for (unsigned i = 2; i < 5; ++i) REQUIRE(plat_fs_kind(paths[i]) == PLAT_FS_LINK);
    char slash[260];
    snprintf(slash, sizeof(slash), "%s///", paths[4]);
    REQUIRE(plat_fs_kind(slash) == PLAT_FS_LINK);
    REQUIRE(plat_fs_list(slash, count, NULL) != PLAT_FS_OK); // refuses final directory symlink
    REQUIRE(plat_fs_links(file) == 2 && plat_fs_links(paths[0]) == 2 && plat_fs_links(paths[2]) == 1);
    struct stat info;
    int64_t timestamp = INT64_MIN;
    REQUIRE(!lstat(file, &info) && plat_fs_mtime(file, &timestamp) && timestamp == info.st_mtim.tv_sec);
    REQUIRE(!lstat(paths[3], &info) && plat_fs_mtime(paths[3], &timestamp) && timestamp == info.st_mtim.tv_sec);
    timestamp = INT64_MIN;
    REQUIRE(!plat_fs_mtime("/no-such-totk-query-fixture", &timestamp) && timestamp == INT64_MIN);
    REQUIRE(plat_fs_os_error() == ENOENT && plat_fs_kind(file) == PLAT_FS_FILE && plat_fs_os_error() == ENOENT);
    uint64_t available = 111, total = 222;
    REQUIRE(!plat_fs_space("/no-such-totk-query-fixture", &available, &total) && available == 111 && total == 222);
    REQUIRE(!plat_fs_space(root, &available, &available) && available == 111 && plat_fs_os_error() == EINVAL);
    REQUIRE(plat_fs_space(root, &available, &total) && total > 0 && available <= total);
    Listing l = {.nested = 1};
    REQUIRE(plat_fs_list(root, visit, &l) == PLAT_FS_OK && !l.bad && l.seen == 63 && l.calls == 6);
    int calls = 0;
    REQUIRE(plat_fs_list(root, stop, &calls) == PLAT_FS_OK && calls == 1);
    REQUIRE(plat_fs_list(paths[1], count, &calls) == PLAT_FS_OK && calls == 1);
    REQUIRE(plat_fs_list(root, callback_failure, NULL) == PLAT_FS_OK && plat_fs_os_error() == EINVAL);
    char alternate[256];
    for (size_t i = 0; i <= strlen(file); ++i) alternate[i] = file[i] == '/' ? '\\' : file[i];
    REQUIRE(plat_fs_kind(alternate) == PLAT_FS_FILE);
    char too_long[PLAT_PATH_MAX + 1];
    memset(too_long, 'x', sizeof(too_long)); too_long[PLAT_PATH_MAX] = 0;
    REQUIRE(plat_fs_kind(too_long) == PLAT_FS_MISSING && plat_fs_os_error() == ENAMETOOLONG);
    REQUIRE(plat_fs_kind("") == PLAT_FS_MISSING && plat_fs_os_error() == EINVAL);
    REQUIRE(plat_fs_list(root, NULL, NULL) == PLAT_FS_ERROR && plat_fs_os_error() == EINVAL);
    pthread_t threads[8];
    for (uintptr_t i = 0; i < 8; ++i) REQUIRE(!pthread_create(&threads[i], NULL, worker, (void *)(i & 1)));
    for (unsigned i = 0; i < 8; ++i) { void *result; REQUIRE(!pthread_join(threads[i], &result) && !result); }
    REQUIRE(!mkfifo(paths[5], 0600));
    REQUIRE(plat_fs_kind(paths[5]) == PLAT_FS_MISSING && plat_fs_os_error() == ENOTSUP);
    calls = 0;
    REQUIRE(plat_fs_list(root, count, &calls) == PLAT_FS_ERROR && plat_fs_os_error() == ENOTSUP);
    REQUIRE(!unlink(paths[5]) && !unlink(paths[4]) && !unlink(paths[3]) && !unlink(paths[2]));
    REQUIRE(!rmdir(paths[1]) && !unlink(paths[0]) && !unlink(file) && !rmdir(root));
    puts("PASS read-only filesystem queries: nofollow kinds, links, mtime, space, recursive listing, 4000 concurrent listings/TLS errors");
    return 0;
}
