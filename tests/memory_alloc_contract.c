// Native pointer access, protection faults, ownership and concurrent publication.
#include "platform.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
static size_t page;
static void *worker(void *raw) {
    uintptr_t id = (uintptr_t)raw;
    for (unsigned n = 0; n < 32; ++n) {
        unsigned char *p = plat_mem_alloc(page + 1);
        if (!p) return (void *)1;
        for (size_t i = 0; i < 2 * page; ++i) if (p[i]) return (void *)1;
        p[0] = (unsigned char)id; p[page] = (unsigned char)n;
        if (!plat_mem_protect((uintptr_t)p, page, PLAT_PROT_READ)
            || p[0] != (unsigned char)id || p[page] != (unsigned char)n
            || !plat_mem_protect((uintptr_t)p, page, PLAT_PROT_RW)) return (void *)1;
        p[0]++;
    }
    return NULL;
}
static int faults(unsigned char *p, int access) {
    pid_t pid = fork();
    if (pid < 0) return 0;
    if (!pid) {
        struct rlimit no_core = {0, 0};
        if (setrlimit(RLIMIT_CORE, &no_core)) _exit(90);
        // Native faults must be observed by the parent, not translated by an
        // ASan handler into its own exit status. Other suites retain sanitizers.
        if (signal(SIGSEGV, SIG_DFL) == SIG_ERR || signal(SIGBUS, SIG_DFL) == SIG_ERR) _exit(91);
        if (access) *(volatile unsigned char *)p = 9;
        else { volatile unsigned char value = *p; (void)value; }
        _exit(92);
    }
    int status = 0;
    return waitpid(pid, &status, 0) == pid && WIFSIGNALED(status)
        && (WTERMSIG(status) == SIGSEGV || WTERMSIG(status) == SIGBUS);
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    page = (size_t)sysconf(_SC_PAGESIZE);
    REQUIRE(page && !plat_mem_alloc(0) && !plat_mem_alloc(SIZE_MAX));
    unsigned char *p = plat_mem_alloc(page + 1);
    REQUIRE(p && !((uintptr_t)p % page));
    for (size_t i = 0; i < 2 * page; ++i) REQUIRE(!p[i]);
    p[0] = 41; p[page] = 73;
    REQUIRE(!plat_mem_protect((uintptr_t)p + 1, page, PLAT_PROT_READ));
    REQUIRE(!plat_mem_protect((uintptr_t)p, page - 1, PLAT_PROT_READ));
    REQUIRE(!plat_mem_protect((uintptr_t)p, 3 * page, PLAT_PROT_READ));
    REQUIRE(!plat_mem_protect((uintptr_t)p, page, 99));
    REQUIRE(!plat_mem_protect(UINT64_MAX - page + 1, page, PLAT_PROT_READ));
    void *foreign = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    REQUIRE(foreign != MAP_FAILED && !plat_mem_protect((uintptr_t)foreign, page, PLAT_PROT_READ));
    REQUIRE(!munmap(foreign, page));
    REQUIRE(plat_mem_protect((uintptr_t)p, page, PLAT_PROT_READ) && p[0] == 41);
    REQUIRE(faults(p, 1));
    p[page] = 74; // neighboring native page was not silently sealed
    REQUIRE(plat_mem_protect((uintptr_t)p, page, PLAT_PROT_NONE));
    REQUIRE(faults(p, 0) && faults(p, 1));
    REQUIRE(plat_mem_protect((uintptr_t)p, page, PLAT_PROT_RW) && p[0] == 41 && p[page] == 74);
    p[0] = 42;
    double a = 0, b = 0, c = 0;
    plat_commit_info(&a, &b, &c); REQUIRE(a == -1 && b == -1 && c == -1);
    plat_commit_info(NULL, NULL, NULL);
    pthread_t threads[8];
    for (uintptr_t i = 0; i < 8; ++i) REQUIRE(!pthread_create(&threads[i], NULL, worker, (void *)i));
    for (unsigned i = 0; i < 8; ++i) { void *result; REQUIRE(!pthread_join(threads[i], &result) && !result); }
    puts("PASS native runtime allocation: zero pages, owned-range protection, real denied accesses, neighbor isolation, 256 concurrent allocations");
    return 0;
}
