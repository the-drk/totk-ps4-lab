#define _GNU_SOURCE
#include "platform.h"
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    char root[] = "/tmp/rpl-map-XXXXXX", path[PLAT_PATH_MAX];
    check(mkdtemp(root) != NULL && snprintf(path, sizeof(path), "%s/data", root) > 0);
    enum { BYTES = 16384 + 37 };
    unsigned char expected[BYTES];
    for (unsigned i = 0; i < BYTES; ++i) expected[i] = (unsigned char)(i * 37u + 11u);
    FILE *file = fopen(path, "wb"); check(file && !fclose(file));
    PlatFile *handle = plat_file_open(path); check(handle && !plat_file_map(handle));
    plat_file_close(handle);
    file = fopen(path, "wb"); check(file && fwrite(expected, 1, BYTES, file) == BYTES && !fclose(file));
    handle = plat_file_open(path); check(handle != NULL);
    const unsigned char *view = plat_file_map(handle); check(view && !memcmp(view, expected, BYTES));
    plat_file_close(handle);
    check(!unlink(path)); // View owns native mapping lifetime independently of fd/name.
    check(!memcmp(view, expected, BYTES) && !plat_file_map(NULL));
    pid_t child = fork(); check(child >= 0);
    if (!child) {
        signal(SIGSEGV, SIG_DFL); signal(SIGBUS, SIG_DFL);
        *(volatile unsigned char *)view = 42;
        _Exit(71);
    }
    int status; check(waitpid(child, &status, 0) == child);
    check(WIFSIGNALED(status) && (WTERMSIG(status) == SIGSEGV || WTERMSIG(status) == SIGBUS));
    check(!memcmp(view, expected, BYTES) && !rmdir(root));
    puts("PASS file mapping: native page tail, read-only hardware fault, handle close and unlink lifetime");
    return 0;
}
