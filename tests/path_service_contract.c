#define _GNU_SOURCE
#include "platform.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static void check(int ok) { if (!ok) abort(); }
typedef struct { unsigned count; int stop; const char *original, *moved; } Visits;
static int visit(const char *name, void *raw) {
    Visits *visits = raw;
    check(!strcmp(name, "one.in") || !strcmp(name, "two.in"));
    ++visits->count; errno = EACCES;
    if (visits->original && visits->count == 1) {
        check(!rename(visits->original, visits->moved) && !mkdir(visits->original, 0700));
        char replacement[PLAT_PATH_MAX];
        check(snprintf(replacement, sizeof(replacement), "%s/one.in", visits->original) > 0 && !mkdir(replacement, 0700));
        check(snprintf(replacement, sizeof(replacement), "%s/two.in", visits->original) > 0 && !mkdir(replacement, 0700));
    }
    return !visits->stop;
}
static void create(const char *path) { FILE *f = fopen(path, "wb"); check(f && !fclose(f)); }
int main(void) {
    char root[] = "/tmp/rpl-path-XXXXXX"; check(mkdtemp(root) != NULL);
    char directory[PLAT_PATH_MAX], nested[PLAT_PATH_MAX], path[PLAT_PATH_MAX], output[PLAT_PATH_MAX];
    check(snprintf(directory, sizeof(directory), "%s/dir", root) > 0);
    check(snprintf(nested, sizeof(nested), "%s/dir//child/grand/", root) > 0);
    plat_file_mkdir_p(nested); plat_file_mkdir_p(nested);
    struct stat info; check(!stat(nested, &info) && S_ISDIR(info.st_mode));
    check(plat_full_path("not-existing/../leaf", output, sizeof(output)));
    char cwd[PLAT_PATH_MAX], expected[PLAT_PATH_MAX]; check(getcwd(cwd, sizeof(cwd)) != NULL);
    check(snprintf(expected, sizeof(expected), "%s/not-existing/../leaf", cwd) > 0);
    check(!strcmp(output, expected));
    strcpy(output, "keep"); check(!plat_full_path(directory, output, 1) && !strcmp(output, "keep"));
    strcpy(output, "relative\\leaf"); check(plat_full_path(output, output, sizeof(output)));
    check(strstr(output, "/relative/leaf") != NULL);
    check(!plat_full_path(NULL, output, sizeof(output)) && !plat_full_path("", output, sizeof(output)));
    const char *names[] = {"one.in", "two.in", "skip.out", "sub.in", "link.in", "pipe.in"};
    for (unsigned i = 0; i < 6; ++i) {
        check(snprintf(path, sizeof(path), "%s/%s", directory, names[i]) > 0);
        if (i < 3) create(path);
        else if (i == 3) check(!mkdir(path, 0700));
        else if (i == 4) check(!symlink("one.in", path));
        else check(!mkfifo(path, 0600));
    }
    Visits visits = {0}; check(plat_file_list(directory, ".in", visit, &visits) && visits.count == 2);
    visits = (Visits){.stop = 1}; check(plat_file_list(directory, ".in", visit, &visits) && visits.count == 1);
    check(!plat_file_list(directory, NULL, visit, &visits) && !plat_file_list(directory, ".in", NULL, &visits));
    // A symlink component must not cause mkdir_p to mutate the linked target.
    check(snprintf(path, sizeof(path), "%s/link", root) > 0 && !symlink(directory, path));
    check(snprintf(output, sizeof(output), "%s/link/forbidden", root) > 0); plat_file_mkdir_p(output);
    check(snprintf(output, sizeof(output), "%s/forbidden", directory) > 0 && stat(output, &info) < 0);
    plat_file_delete(path); check(lstat(path, &info) < 0);
    char moved[PLAT_PATH_MAX]; check(snprintf(moved, sizeof(moved), "%s/moved", root) > 0);
    visits = (Visits){.original = directory, .moved = moved};
    check(plat_file_list(directory, ".in", visit, &visits) && visits.count == 2);
    check(snprintf(path, sizeof(path), "%s/one.in", directory) > 0 && !rmdir(path));
    check(snprintf(path, sizeof(path), "%s/two.in", directory) > 0 && !rmdir(path));
    check(!rmdir(directory) && !rename(moved, directory));
    for (unsigned i = 0; i < 6; ++i) {
        check(snprintf(path, sizeof(path), "%s/%s", directory, names[i]) > 0);
        if (i == 3) { plat_file_delete(path); check(!stat(path, &info)); check(!rmdir(path)); }
        else { plat_file_delete(path); check(lstat(path, &info) < 0); }
    }
    check(!rmdir(nested));
    check(snprintf(path, sizeof(path), "%s/child", directory) > 0 && !rmdir(path));
    check(!rmdir(directory) && !rmdir(root));
    puts("PASS lexical full paths, recursive directory ownership, filtered callbacks and unlink-only deletion");
    return 0;
}
