// Opt-in serialized no-replace rename: refusal cases and racing publishers.
#define _GNU_SOURCE
#include "platform.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "rename contract line %d: %s\n", __LINE__, #x); abort(); } } while (0)
enum { RACERS = 8, ROUNDS = 100 };

static char root[] = "/tmp/rpl-rename-XXXXXX";
static pthread_barrier_t start;
static int results[RACERS];

static void name(char *out, const char *leaf, int index) {
    CHECK(snprintf(out, PLAT_PATH_MAX, "%s/%s%d", root, leaf, index) < PLAT_PATH_MAX);
}

static void *publish(void *arg) {
    int i = (int)(intptr_t)arg;
    char from[PLAT_PATH_MAX], to[PLAT_PATH_MAX];
    name(from, "from", i);
    name(to, "to", 0);
    pthread_barrier_wait(&start);
    results[i] = plat_fs_rename(from, to, 1);
    return NULL;
}

static void refusals(void) {
    char a[PLAT_PATH_MAX], b[PLAT_PATH_MAX];
    name(a, "a", 0);
    name(b, "b", 0);
    CHECK(plat_fs_rename(a, b, 1) == PLAT_FS_NOT_FOUND);
    // Plain rename() would replace each of these destinations.
    CHECK(plat_fs_mkdir(a) == PLAT_FS_OK && plat_fs_mkdir(b) == PLAT_FS_OK);
    CHECK(plat_fs_rename(a, b, 1) == PLAT_FS_EXISTS && plat_fs_os_error() == EEXIST);
    CHECK(plat_fs_rmdir(a) == PLAT_FS_OK && plat_fs_rmdir(b) == PLAT_FS_OK);
    CHECK(plat_file_write(a, "new", 3) && plat_file_write(b, "keep", 4));
    CHECK(plat_fs_rename(a, b, 1) == PLAT_FS_EXISTS);
    CHECK(plat_file_size(a) == 3 && plat_file_size(b) == 4);
    CHECK(plat_fs_unlink(b) == PLAT_FS_OK && !symlink("missing", b));
    CHECK(plat_fs_rename(a, b, 1) == PLAT_FS_EXISTS && plat_fs_kind(b) == PLAT_FS_LINK);
    CHECK(plat_fs_unlink(a) == PLAT_FS_OK && plat_fs_unlink(b) == PLAT_FS_OK);
}

int main(void) {
    CHECK(mkdtemp(root));
    refusals();
    CHECK(!pthread_barrier_init(&start, NULL, RACERS));
    for (int round = 0; round < ROUNDS; ++round) {
        pthread_t threads[RACERS];
        char path[PLAT_PATH_MAX];
        for (int i = 0; i < RACERS; ++i) {
            name(path, "from", i);
            CHECK(plat_fs_mkdir(path) == PLAT_FS_OK);
        }
        for (int i = 0; i < RACERS; ++i)
            CHECK(!pthread_create(&threads[i], NULL, publish, (void *)(intptr_t)i));
        for (int i = 0; i < RACERS; ++i) CHECK(!pthread_join(threads[i], NULL));
        int winners = 0;
        for (int i = 0; i < RACERS; ++i) {
            name(path, "from", i);
            if (results[i] == PLAT_FS_OK) {
                ++winners;
                CHECK(plat_fs_kind(path) == PLAT_FS_MISSING);
            } else {
                CHECK(results[i] == PLAT_FS_EXISTS && plat_fs_rmdir(path) == PLAT_FS_OK);
            }
        }
        CHECK(winners == 1);
        name(path, "to", 0);
        CHECK(plat_fs_rmdir(path) == PLAT_FS_OK);
    }
    CHECK(!pthread_barrier_destroy(&start) && !rmdir(root));
    puts("PASS serialized rename: refusals and 100 rounds of 8 publishers");
    return 0;
}
