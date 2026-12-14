#define _GNU_SOURCE
#include "platform.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
enum { WRITERS = 4, RECORDS = 100, WIDTH = 4096 };
static void check(int ok) { if (!ok) abort(); }
typedef struct { PlatAppend *stream; unsigned id; } Worker;
static void *worker(void *raw) {
    Worker *w = raw;
    unsigned char record[WIDTH]; memset(record, 'A' + w->id, sizeof(record));
    for (unsigned i = 0; i < RECORDS; ++i) check(plat_append_write(w->stream, record, sizeof(record)));
    return NULL;
}
int main(void) {
    char root[] = "/tmp/rpl-append-XXXXXX", path[PLAT_PATH_MAX], link[PLAT_PATH_MAX];
    check(mkdtemp(root) != NULL);
    check(snprintf(path, sizeof(path), "%s/data", root) > 0);
    check(snprintf(link, sizeof(link), "%s/link", root) > 0);
    FILE *file = fopen(path, "wb"); check(file && fwrite("stale", 1, 5, file) == 5 && !fclose(file));
    check(!symlink(path, link));
    check(!plat_append_open(link) && !plat_append_open(root) && !plat_append_open(NULL));
    // Child owns process-lifetime handles. _Exit after success proves data did
    // not depend on userspace buffering or cleanup/atexit execution.
    pid_t child = fork(); check(child >= 0);
    if (!child) {
        PlatAppend *stream = plat_append_open(path); check(stream != NULL);
        check(!plat_append_write(NULL, "x", 1) && !plat_append_write(stream, NULL, 1));
        check(plat_append_write(stream, NULL, 0));
        Worker workers[WRITERS]; pthread_t threads[WRITERS];
        for (unsigned i = 0; i < WRITERS; ++i) {
            workers[i] = (Worker){stream, i};
            check(!pthread_create(&threads[i], NULL, worker, &workers[i]));
        }
        for (unsigned i = 0; i < WRITERS; ++i) check(!pthread_join(threads[i], NULL));
        _Exit(0);
    }
    int status; check(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
    unsigned counts[WRITERS] = {0}; unsigned char record[WIDTH];
    file = fopen(path, "rb"); check(file != NULL);
    for (unsigned i = 0; i < WRITERS * RECORDS; ++i) {
        check(fread(record, 1, sizeof(record), file) == sizeof(record));
        check(record[0] >= 'A' && record[0] < 'A' + WRITERS);
        ++counts[record[0] - 'A'];
        for (unsigned j = 1; j < WIDTH; ++j) check(record[j] == record[0]);
    }
    check(fgetc(file) == EOF && !ferror(file) && !fclose(file));
    for (unsigned i = 0; i < WRITERS; ++i) check(counts[i] == RECORDS);
    check(!unlink(link) && !unlink(path) && !rmdir(root));
    puts("PASS append: four serialized writers, complete records and immediate child-exit persistence");
    return 0;
}
