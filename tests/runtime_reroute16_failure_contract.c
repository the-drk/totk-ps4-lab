// Link-time protection injection is confined to this executable. Check actual
// mapping permissions as well as the requests made by the transaction.
#include "host.h"
#include "platform.h"
#include "native_reroute16.h"
#include "native_vm16.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "reroute failure line %d: %s\n", __LINE__, #x); abort(); } } while (0)
enum { PAGE = LAB_VM16_PAGE };
static const uint64_t pcs[] = {0x100024, 0x101024, 0x104024, 0x108024};
static void first(Cpu *cpu) { cpu->x[0] = 1; }
static void second(Cpu *cpu) { cpu->x[0] = 2; }
static const GuestFn functions[] = {first, first, first, second};
static const RtModule module = {"failure", 0x100000, 0x9000, pcs, functions, 4};
static LabReroute16 batch[3];
static unsigned calls, fail_at;
static volatile unsigned char *base;
static int inspect, report_fd = -1;

extern int lab_rt16_table_protect(uint64_t addr, uint64_t bytes, int prot);
extern int __real_lab_vm16_protect(LabNativeVm16 *vm, size_t offset, size_t bytes, int perm);

static void denied(size_t offset) {
    pid_t child = fork();
    CHECK(child >= 0);
    if (!child) {
        signal(SIGSEGV, SIG_DFL);
        signal(SIGBUS, SIG_DFL);
        base[offset] = 0;
        _Exit(90);
    }
    int status;
    CHECK(waitpid(child, &status, 0) == child);
    CHECK(WIFSIGNALED(status) && (WTERMSIG(status) == SIGSEGV || WTERMSIG(status) == SIGBUS));
}

int __wrap_lab_vm16_protect(LabNativeVm16 *vm, size_t offset, size_t bytes, int perm) {
    ++calls;
    if (!base) {
        CHECK(!offset && bytes == 65536 && perm == LAB_VM16_READ);
        base = lab_vm16_base(vm);
    } else {
        CHECK(bytes == PAGE && offset == ((calls - 1) % 2) * PAGE);
        CHECK(perm == (calls <= 2 ? LAB_VM16_RW : LAB_VM16_READ));
    }
    if (calls == fail_at) {
        if (report_fd >= 0) CHECK(write(report_fd, &calls, sizeof(calls)) == sizeof(calls));
        return 0;
    }
    int ok = __real_lab_vm16_protect(vm, offset, bytes, perm);
    if (inspect && perm == LAB_VM16_RW) denied(2 * PAGE);
    return ok;
}

static void expect_fatal(unsigned failure) {
    int report[2];
    CHECK(!pipe(report));
    pid_t child = fork();
    CHECK(child >= 0);
    if (!child) {
        CHECK(!close(report[0]));
        report_fd = report[1];
        calls = 0;
        fail_at = failure;
        if (failure == 1) rt_dispatch_init(&module, 1);
        else (void)lab_reroute16_apply(batch, 3);
        _Exit(91);
    }
    int status;
    CHECK(waitpid(child, &status, 0) == child);
    // A crash before the intended protection call must not count as a pass.
    unsigned injected;
    CHECK(!close(report[1]));
    CHECK(read(report[0], &injected, sizeof(injected)) == sizeof(injected) && injected == failure);
    CHECK(!close(report[0]));
    if (failure == 1) CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 70);
    else CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
}

int main(void) {
    for (size_t i = 0; i < 3; ++i) batch[i] = (LabReroute16){pcs[i], first, second};
    expect_fatal(1);
    rt_dispatch_init(&module, 1);
    CHECK(base && calls == 1);
    CHECK(!lab_rt16_table_protect((uintptr_t)base, 4096, PLAT_PROT_RW));
    CHECK(!lab_rt16_table_protect((uintptr_t)base, PAGE, PLAT_PROT_RW));
    denied(0);
    for (fail_at = 1; fail_at <= 2; ++fail_at) {
        calls = 0;
        CHECK(!lab_reroute16_apply(batch, 3));
        CHECK(calls == (fail_at == 1 ? 1u : 3u));
        CHECK(lab_reroute16_try_enter());
        for (size_t i = 0; i < 3; ++i) CHECK(rt_dispatch_lookup(pcs[i]) == first);
        lab_reroute16_leave();
        denied(0);
        denied(PAGE);
    }
    expect_fatal(3);
    expect_fatal(4);
    calls = fail_at = 0;
    inspect = 1;
    CHECK(lab_reroute16_apply(batch, 3));
    CHECK(calls == 4); // three logical transitions, two distinct native pages
    for (size_t i = 0; i < 4; ++i) CHECK(rt_dispatch_lookup(pcs[i]) == second);
    denied(0);
    denied(4096);
    denied(PAGE);
    puts("PASS pinned dispatch protection: partial open rollback, fatal reseal, sealed neighbor and page grouping");
}
