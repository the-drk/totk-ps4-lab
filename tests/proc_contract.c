// Contract tests for process and loader queries (src/platform/proc_posix.c). The binary runs itself as the
// child for plat_run_self, selected by the environment variable LAB_PROC_CHILD.
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(c) do { if (!(c)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int child_main(int argc, const char *mode) {
    if (!strcmp(mode, "echo")) { printf("out argc=%d\n", argc); fflush(stdout); fprintf(stderr, "err\n"); return 7; }
    if (!strcmp(mode, "spam")) { for (int i = 0; i < 20000; ++i) puts("0123456789012345678901234567890123456789"); return 0; }
    if (!strcmp(mode, "hang")) { for (;;) sleep(1); }
    if (!strcmp(mode, "crash")) abort();
    if (!strcmp(mode, "descendant")) {   // exits at once, leaving a process that keeps the output pipe open
        puts("parent done"); fflush(stdout);
        if (fork() == 0) { sleep(4); _exit(0); }
        return 0;
    }
    return 99;
}

int main(int argc, char **argv) {
    (void)argv;
    const char *mode = getenv("LAB_PROC_CHILD");
    if (mode) return child_main(argc, mode);

    char exe[4096], leaf[128];
    CHECK(plat_exe_path(exe, sizeof exe) && exe[0] == '/');
    CHECK(!plat_exe_path(exe, 2) && !plat_exe_path(NULL, 10));
    plat_exe_path(exe, sizeof exe);
    const char *slash = strrchr(exe, '/');
    const uintptr_t base = plat_exe_base();
    CHECK(base != 0 && base == plat_exe_base());
    uintptr_t mb = 0;
    CHECK(plat_module_of((uintptr_t)(void *)main, leaf, sizeof leaf, &mb) && !strcmp(leaf, slash + 1) && mb == base);
    uintptr_t lb = 0;
    char lib[128];
    CHECK(plat_module_of((uintptr_t)(void *)printf, lib, sizeof lib, &lb) && lib[0] && lb != 0 && lb != base);
    CHECK(!plat_module_of((uintptr_t)(void *)main, leaf, 2, &mb));   // name does not fit
    CHECK(!plat_module_of(0, leaf, sizeof leaf, &mb));

    double proc = 0, used = 0, limit = 0;
    plat_commit_info(&proc, &used, &limit);
    CHECK(proc >= -1 && used >= -1 && limit >= -1);
    CHECK(proc > 0);   // this process certainly has private memory on a host with /proc

    char out[256];
    CHECK(plat_run_self("LAB_PROC_CHILD", "echo", out, sizeof out, 10000) == 7);
    CHECK(strstr(out, "out argc=") && strstr(out, "err") && strstr(out, argc == 1 ? "argc=1" : "argc="));
    char tiny[8];
    CHECK(plat_run_self("LAB_PROC_CHILD", "echo", tiny, sizeof tiny, 10000) == 7 && strlen(tiny) == 7);   // truncated, NUL-ended
    CHECK(plat_run_self("LAB_PROC_CHILD", "spam", out, sizeof out, 20000) == 0 && strlen(out) == sizeof out - 1);   // rest discarded
    CHECK(plat_run_self("LAB_PROC_CHILD", "echo", NULL, 0, 10000) == 7);   // no buffer at all
    CHECK(plat_run_self("LAB_PROC_CHILD", "crash", out, sizeof out, 10000) == 128 + 6);
    CHECK(plat_run_self("LAB_PROC_CHILD", "other", out, sizeof out, 10000) == 99);

    uint64_t t0 = plat_now_ns();
    CHECK(plat_run_self("LAB_PROC_CHILD", "hang", out, sizeof out, 300) == 128 + 9);   // killed at the timeout
    CHECK(plat_now_ns() - t0 < UINT64_C(3000000000));
    t0 = plat_now_ns();
    CHECK(plat_run_self("LAB_PROC_CHILD", "descendant", out, sizeof out, 0) == 0 && strstr(out, "parent done"));
    CHECK(plat_now_ns() - t0 < UINT64_C(3000000000));   // did not wait for the descendant's 4 s
    CHECK(plat_run_self("", "x", out, sizeof out, 100) == -1 && plat_run_self("A=B", "x", out, sizeof out, 100) == -1);
    CHECK(getenv("LAB_PROC_CHILD") == NULL);   // our own environment was never changed

    printf("%s process queries: exe path/base, module lookup, commit info, run-self; failures=%d\n",
           failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}
