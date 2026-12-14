#define _GNU_SOURCE
#include "platform.h"
#include <dirent.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define check(ok) do { if (!(ok)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #ok); abort(); } } while (0)
static char target[PLAT_PATH_MAX];
static _Atomic int stop, observations;
enum { BYTES = 32768, ROUNDS = 100 };
static void *reader(void *unused) {
    (void)unused;
    unsigned char data[BYTES];
    while (!atomic_load(&stop)) {
        FILE *file = fopen(target, "rb"); check(file != NULL);
        check(fread(data, 1, BYTES, file) == BYTES && fgetc(file) == EOF && !ferror(file));
        check(!fclose(file));
        check(data[0] == 'A' || data[0] == 'B');
        for (size_t i = 1; i < BYTES; ++i) check(data[i] == data[0]);
        atomic_fetch_add(&observations, 1);
    }
    return NULL;
}
static void *writer(void *raw) {
    unsigned char data[BYTES];
    memset(data, *(const unsigned char *)raw, sizeof(data));
    for (unsigned round = 0; round < ROUNDS / 2; ++round)
        check(plat_file_write_atomic(target, data, sizeof(data)));
    return NULL;
}
int main(void) {
    char root[] = "/tmp/rpl-atomic-XXXXXX"; check(mkdtemp(root) != NULL);
    check(snprintf(target, sizeof(target), "%s/data", root) > 0);
    unsigned char data[BYTES]; memset(data, 'A', sizeof(data));
    check(plat_file_write_atomic(target, data, sizeof(data)));
    pthread_t readers[4];
    for (unsigned i = 0; i < 4; ++i) check(!pthread_create(&readers[i], NULL, reader, NULL));
    for (unsigned round = 0; round < ROUNDS; ++round) {
        memset(data, round % 2 ? 'A' : 'B', sizeof(data));
        check(plat_file_write_atomic(target, data, sizeof(data)));
    }
    pthread_t writers[2];
    const unsigned char values[] = {'A', 'B'};
    for (unsigned i = 0; i < 2; ++i) check(!pthread_create(&writers[i], NULL, writer, (void *)&values[i]));
    for (unsigned i = 0; i < 2; ++i) check(!pthread_join(writers[i], NULL));
    atomic_store(&stop, 1);
    for (unsigned i = 0; i < 4; ++i) check(!pthread_join(readers[i], NULL));
    check(atomic_load(&observations) > 0);
    char stale[PLAT_PATH_MAX];
    check(snprintf(stale, sizeof(stale), "%s.%u.%u.tmp", target, plat_process_id(), plat_thread_id()) > 0);
    FILE *file = fopen(stale, "wb"); check(file && fwrite("keep", 1, 4, file) == 4 && !fclose(file));
    check(!plat_file_write_atomic(target, "bad", 3));
    file = fopen(stale, "rb"); char keep[4];
    check(file && fread(keep, 1, 4, file) == 4 && !memcmp(keep, "keep", 4) && !fclose(file));
    check(!unlink(stale));
    check(!plat_file_write_atomic(target, NULL, 1));
    check(!plat_file_write_atomic(NULL, data, sizeof(data)));
    check(!plat_file_write_atomic("/", data, sizeof(data)));
    check(plat_file_write_atomic(target, NULL, 0));
    struct stat info; check(!stat(target, &info) && info.st_size == 0);
    // Subsequent fixtures must not occupy target's reserved temporary name.
    check(snprintf(stale, sizeof(stale), "%s/auxiliary", root) > 0);
    check(plat_file_write_atomic(stale, "replacement", 11));
    check(plat_file_replace(stale, target));
    check(stat(stale, &info) < 0 && !stat(target, &info) && info.st_size == 11);
    check(!plat_file_replace(stale, target));
    check(!plat_file_replace(root, target) && !plat_file_replace(NULL, target));
    check(!symlink(target, stale));
    check(!plat_file_replace(stale, target));
    check(!unlink(stale));
    // Cross-parent replace must publish the source and retire its old name.
    char other[PLAT_PATH_MAX], moved[PLAT_PATH_MAX];
    check(snprintf(other, sizeof(other), "%s/other", root) > 0 && !mkdir(other, 0700));
    check(snprintf(moved, sizeof(moved), "%s/source", other) > 0);
    check(plat_file_write_atomic(moved, "cross-parent", 12));
    check(plat_file_replace(moved, target) && stat(moved, &info) < 0);
    check(!stat(target, &info) && info.st_size == 12 && !rmdir(other));
    // Destination symlink is replaced rather than changing its target inode.
    check(plat_file_write_atomic(stale, "keep", 4));
    check(!unlink(target) && !symlink(stale, target));
    check(plat_file_write_atomic(moved, "new", 3) == 0); // removed parent never recreated
    check(plat_file_write_atomic(target, "new", 3));
    check(!lstat(target, &info) && S_ISREG(info.st_mode) && info.st_size == 3);
    check(!stat(stale, &info) && info.st_size == 4 && !unlink(stale));
    check(!symlink(target, stale));
    check(snprintf(moved, sizeof(moved), "%s/source", root) > 0);
    check(plat_file_write_atomic(moved, "replace-link", 12));
    check(plat_file_replace(moved, stale));
    check(!lstat(stale, &info) && S_ISREG(info.st_mode) && info.st_size == 12);
    check(!stat(target, &info) && info.st_size == 3 && !unlink(stale));
    check(!unlink(target));
    DIR *dir = opendir(root); check(dir != NULL);
    struct dirent *entry;
    while ((entry = readdir(dir))) check(!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."));
    check(!closedir(dir) && !rmdir(root));
    puts("PASS atomic replacement: complete concurrent reader snapshots, stale refusal, empty data and cleanup");
    return 0;
}
