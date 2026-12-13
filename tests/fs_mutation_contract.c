#define _GNU_SOURCE
#include "platform.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    char root[] = "/tmp/rpl-mutation-XXXXXX";
    check(mkdtemp(root) != NULL);
    char directory[PLAT_PATH_MAX], from[PLAT_PATH_MAX], to[PLAT_PATH_MAX], alias[PLAT_PATH_MAX];
    check(snprintf(directory, sizeof(directory), "%s/dir", root) > 0);
    check(snprintf(from, sizeof(from), "%s/source", root) > 0);
    check(snprintf(to, sizeof(to), "%s/destination", root) > 0);
    check(snprintf(alias, sizeof(alias), "%s/alias", root) > 0);
    check(plat_fs_mkdir(directory) == PLAT_FS_OK);
    check(plat_fs_mkdir(directory) == PLAT_FS_EXISTS);
    int saved = plat_fs_os_error();
    check(plat_fs_kind(directory) == PLAT_FS_DIR && plat_fs_os_error() == saved);
    FILE *f = fopen(from, "wb"); check(f != NULL);
    check(fwrite("source", 1, 6, f) == 6 && !fclose(f));
    f = fopen(to, "wb"); check(f != NULL);
    check(fwrite("keep", 1, 4, f) == 4 && !fclose(f));
    check(plat_fs_rename(from, to, 0) == PLAT_FS_EXISTS);
    check(plat_file_size(from) == 6 && plat_file_size(to) == 4);
    check(plat_fs_unlink(to) == PLAT_FS_OK);
    check(plat_file_write(to, "whole", 5) && plat_file_size(to) == 5);
    check(plat_file_flush(to));
    check(plat_file_truncate(to, 8) && plat_file_size(to) == 8);
    f = fopen(to, "r+b"); check(f != NULL);
    unsigned char expanded[8];
    check(fread(expanded, 1, sizeof(expanded), f) == sizeof(expanded));
    check(!memcmp(expanded, "whole", 5) && !expanded[5] && !expanded[6] && !expanded[7]);
    check(fseek(f, 0, SEEK_SET) == 0 && fwrite("sync", 1, 4, f) == 4);
    check(plat_file_sync(f) && !fclose(f));
    check(!plat_file_sync(NULL));
    check(!plat_file_truncate(to, UINT64_MAX) && plat_file_size(to) == 8);
    check(!plat_file_flush(directory) && !plat_file_truncate(directory, 0));
    check(!symlink(to, alias));
    check(!plat_file_flush(alias) && !plat_file_truncate(alias, 0));
    check(plat_file_size(to) == 8 && !unlink(alias));
    check(!plat_file_truncate(alias, 0) && !plat_file_exists(alias));
    check(plat_file_write(to, NULL, 0) && plat_file_size(to) == 0);
    check(!plat_file_write(to, NULL, 1));
    check(plat_file_set_readonly(to, 1));
    struct stat info; check(!stat(to, &info) && !(info.st_mode & 0222));
    check(plat_file_set_readonly(to, 0));
    check(!stat(to, &info) && (info.st_mode & S_IWUSR));
    check(plat_fs_unlink(to) == PLAT_FS_OK);
    check(plat_fs_rename(from, to, 1) == PLAT_FS_OK);
    check(plat_fs_link(to, alias) == PLAT_FS_OK && plat_fs_links(to) == 2);
    check(plat_fs_unlink(alias) == PLAT_FS_OK);
    int error;
    PlatFile *handle = plat_fs_open(to, 1, &error);
    check(handle && error == PLAT_FS_OK);
    check(plat_file_pwrite(handle, "written", 7, 1) == 7);
    check(plat_file_set_size(handle, 20) == PLAT_FS_OK && plat_file_fsync(handle));
    unsigned char data[20];
    check(plat_file_pread(handle, data, sizeof(data), 0) == 20);
    check(!memcmp(data + 1, "written", 7));
    for (unsigned i = 8; i < 20; ++i) check(data[i] == 0);
    check(plat_file_set_size(handle, UINT64_MAX) == PLAT_FS_ERROR);
    check(plat_file_pwrite(handle, NULL, 1, 0) == -1);
    plat_file_close(handle);
    check(!plat_fs_create(to, &error) && error == PLAT_FS_EXISTS);
    handle = plat_fs_create(alias, &error); check(handle && error == PLAT_FS_OK);
    plat_file_close(handle);
    check(plat_fs_unlink(alias) == PLAT_FS_OK);
    check(!symlink(directory, alias));
    check(!plat_fs_open(alias, 0, &error));
    check(plat_fs_rmdir(alias) == PLAT_FS_OK && plat_fs_kind(directory) == PLAT_FS_DIR);
    check(plat_fs_unlink(to) == PLAT_FS_OK);
    check(plat_fs_unlink(to) == PLAT_FS_NOT_FOUND);
    check(plat_fs_unlink(directory) != PLAT_FS_OK);
    check(plat_fs_rmdir(directory) == PLAT_FS_OK);
    check(!rmdir(root));
    check(plat_fs_mkdir(NULL) == PLAT_FS_ERROR && plat_fs_os_error() == EINVAL);
    puts("PASS directory mutation: no-replace rename, durability, hard links, symlink removal and error preservation");
    return 0;
}
