// Contract tests for the host file-system adapter (src/platform/fs_posix.c), run inside a private temp dir.
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(c) do { if (!(c)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char root[PLAT_PATH_MAX];
static char *at(char *out, const char *name) {
    const size_t r = strlen(root), n = strlen(name);
    if (r + 1 + n >= PLAT_PATH_MAX) abort();
    memcpy(out, root, r);
    out[r] = '/';
    memcpy(out + r + 1, name, n + 1);
    return out;
}

typedef struct { int files, dirs, others; uint64_t size_of_a; int stop_after; int seen; } Listing;
static int on_entry(const char *name, int kind, uint64_t size, void *ctx) {
    Listing *l = ctx;
    ++l->seen;
    if (kind == PLAT_FS_FILE) { ++l->files; if (!strcmp(name, "a.bin")) l->size_of_a = size; }
    else if (kind == PLAT_FS_DIR) ++l->dirs;
    else ++l->others;
    return !(l->stop_after && l->seen >= l->stop_after);
}

int main(void) {
    char tmpl[] = "/tmp/totk-fs-XXXXXX";
    if (!mkdtemp(tmpl)) { puts("FAIL cannot make temp dir"); return 1; }
    strcpy(root, tmpl);
    char p[PLAT_PATH_MAX], q[PLAT_PATH_MAX];
    int err = -1;

    // kinds, mkdir, rmdir
    CHECK(plat_fs_kind(at(p, "nope")) == PLAT_FS_MISSING);
    CHECK(plat_fs_mkdir(at(p, "d")) == PLAT_FS_OK && plat_fs_kind(p) == PLAT_FS_DIR);
    CHECK(plat_fs_mkdir(p) == PLAT_FS_EXISTS);
    CHECK(plat_fs_mkdir(at(q, "x/y")) == PLAT_FS_NOT_FOUND && plat_fs_os_error() != 0);
    CHECK(plat_fs_rmdir(p) == PLAT_FS_OK && plat_fs_kind(p) == PLAT_FS_MISSING);
    CHECK(plat_fs_rmdir(p) == PLAT_FS_NOT_FOUND);

    // create / write / read back / size
    PlatFile *f = plat_fs_create(at(p, "a.bin"), &err);
    CHECK(f && err == PLAT_FS_OK);
    CHECK(!plat_fs_create(p, &err) && err == PLAT_FS_EXISTS);
    CHECK(plat_file_pwrite(f, "hello world", 11, 0) == 11);
    CHECK(plat_file_pwrite(f, "!!", 2, 20) == 2);   // a hole is zero-filled
    CHECK(plat_file_pwrite(f, NULL, 0, 0) == 0);
    CHECK(plat_file_fsync(f));
    PlatFileId id;
    CHECK(plat_file_id(f, &id) && id.size == 22);
    CHECK(plat_file_set_size(f, 5) == PLAT_FS_OK && plat_file_id(f, &id) && id.size == 5);
    CHECK(plat_file_set_size(f, 9) == PLAT_FS_OK && plat_file_id(f, &id) && id.size == 9);
    char buf[16] = {0};
    CHECK(plat_file_pread(f, buf, 9, 0) == 9 && !memcmp(buf, "hello\0\0\0\0", 9));
    plat_file_close(f);
    CHECK(plat_fs_kind(p) == PLAT_FS_FILE && plat_file_size(p) == 9);

    // open: read-only vs write, missing, a directory
    f = plat_fs_open(p, 0, &err);
    CHECK(f && err == PLAT_FS_OK);
    CHECK(plat_file_pwrite(f, "x", 1, 0) == -1);   // opened read-only
    plat_file_close(f);
    f = plat_fs_open(p, 1, &err);
    CHECK(f && plat_file_pwrite(f, "J", 1, 0) == 1);
    plat_file_close(f);
    CHECK(!plat_fs_open(at(q, "missing"), 0, &err) && err == PLAT_FS_NOT_FOUND);
    CHECK(plat_fs_mkdir(at(q, "dir")) == PLAT_FS_OK);
    CHECK(!plat_fs_open(q, 0, &err) && err == PLAT_FS_ERROR);   // not a regular file
    CHECK(plat_fs_open(NULL, 0, &err) == NULL);

    // whole-file write, read-only attribute
    CHECK(plat_file_write(at(q, "w.txt"), "abc", 3) && plat_file_size(q) == 3);
    CHECK(plat_file_write(q, "", 0) && plat_file_size(q) == 0);   // truncates
    CHECK(plat_file_write(q, "abc", 3));
    if (geteuid() != 0) {   // root ignores permission bits
        CHECK(plat_file_set_readonly(q, 1));
        CHECK(!plat_file_write(q, "zzz", 3) && plat_file_size(q) == 3);
        CHECK(plat_file_set_readonly(q, 0) && plat_file_write(q, "zzz", 3));
    } else CHECK(plat_file_set_readonly(q, 1) && plat_file_set_readonly(q, 0));
    CHECK(!plat_file_set_readonly(at(q, "absent"), 1));

    // rename never replaces
    CHECK(plat_fs_rename(at(p, "w.txt"), at(q, "a.bin"), 0) == PLAT_FS_EXISTS && plat_fs_kind(at(p, "w.txt")) == PLAT_FS_FILE);
    CHECK(plat_fs_rename(at(p, "w.txt"), at(q, "moved.txt"), 1) == PLAT_FS_OK);
    CHECK(plat_fs_kind(p) == PLAT_FS_MISSING && plat_fs_kind(q) == PLAT_FS_FILE);
    char tmp[PLAT_PATH_MAX];
    CHECK(plat_fs_rename(at(p, "w.txt"), at(tmp, "again"), 0) == PLAT_FS_NOT_FOUND);

    // hard links
    CHECK(plat_fs_links(q) == 1);
    CHECK(plat_fs_link(q, at(p, "hard.txt")) == PLAT_FS_OK && plat_fs_links(q) == 2 && plat_fs_links(p) == 2);
    CHECK(plat_fs_link(q, p) == PLAT_FS_EXISTS);
    CHECK(plat_fs_unlink(p) == PLAT_FS_OK && plat_fs_links(q) == 1);
    CHECK(plat_fs_links(at(p, "absent")) == 0);

    // symbolic links are reported, not followed
    char target[PLAT_PATH_MAX], linkp[PLAT_PATH_MAX];
    at(target, "dir"); at(linkp, "dirlink");
    CHECK(symlink(target, linkp) == 0 && plat_fs_kind(linkp) == PLAT_FS_LINK);
    CHECK(plat_fs_rmdir(linkp) == PLAT_FS_OK && plat_fs_kind(target) == PLAT_FS_DIR);   // the link goes, the target stays
    at(linkp, "filelink");
    CHECK(symlink(at(q, "moved.txt"), linkp) == 0 && plat_fs_rmdir(linkp) != PLAT_FS_OK);   // a link to a file is no dir
    CHECK(plat_fs_unlink(linkp) == PLAT_FS_OK && plat_fs_kind(at(q, "moved.txt")) == PLAT_FS_FILE);

    // unlink refuses directories; rmdir refuses non-empty ones
    CHECK(plat_fs_unlink(at(p, "dir")) != PLAT_FS_OK && plat_fs_kind(p) == PLAT_FS_DIR);
    CHECK(plat_file_write(at(q, "dir/inner"), "1", 1));
    CHECK(plat_fs_rmdir(at(p, "dir")) == PLAT_FS_NOT_EMPTY);

    // listing
    Listing l = {0};
    CHECK(plat_fs_list(root, on_entry, &l) == PLAT_FS_OK);
    CHECK(l.files == 2 && l.dirs == 1 && l.others == 0 && l.size_of_a == 9);   // a.bin, moved.txt; dir
    Listing one = {0};
    one.stop_after = 1;
    CHECK(plat_fs_list(root, on_entry, &one) == PLAT_FS_OK && one.seen == 1);   // the callback stops it
    CHECK(plat_fs_list(at(p, "absent"), on_entry, &l) == PLAT_FS_NOT_FOUND);

    // space, mtime, sync, busy reason, backslashes
    uint64_t fr = 0, tot = 0;
    CHECK(plat_fs_space(root, &fr, &tot) && tot > 0 && fr <= tot);
    CHECK(!plat_fs_space(at(p, "absent"), &fr, &tot));
    int64_t mt = 0;
    CHECK(plat_fs_mtime(at(p, "a.bin"), &mt) && mt > 1600000000);
    CHECK(!plat_fs_mtime(at(p, "absent"), &mt));
    plat_fs_sync_dir(root);
    plat_fs_sync_dir(at(p, "absent"));
    char why[8] = "x";
    plat_fs_busy_reason(root, why, sizeof why);
    CHECK(why[0] == 0);
    strcpy(q, root);
    strcat(q, "\\dir\\inner");
    CHECK(plat_fs_kind(q) == PLAT_FS_FILE);

    // cleanup
    plat_fs_unlink(at(p, "dir/inner")); plat_fs_rmdir(at(p, "dir")); plat_fs_unlink(at(p, "a.bin"));
    plat_fs_unlink(at(p, "moved.txt")); plat_fs_unlink(at(p, "hard.txt")); plat_fs_rmdir(root);
    CHECK(plat_fs_kind(root) == PLAT_FS_MISSING);

    printf("%s file-system adapter: kinds, mkdir/rmdir, create/open/write, rename, links, list, space; failures=%d\n",
           failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}
