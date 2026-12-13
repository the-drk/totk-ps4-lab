// Executes unmodified pinned dispatch.c with original synthetic guest functions.
#include "host.h"
#include "dispatch.h"
#include "platform/platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int lab_dispatch_mode, lab_dispatch_ab, lab_dispatch_checkpoints;
extern int *lab_dispatch_pending;
static const uint64_t starts_a[] = {0x100000, 0x100010, 0x1000fc};
static const uint64_t starts_b[] = {0x120000, 0x120100};
static void first(Cpu *cpu) { cpu->x[0] += 3; }
static void second(Cpu *cpu) { cpu->x[0] ^= UINT64_C(0x615718); }
static void third(Cpu *cpu) { cpu->x[0] *= 7; }
static void host(Cpu *cpu) { cpu->x[0] += 91; }
static void other_host(Cpu *cpu) { cpu->x[0] += 173; }
static void chain(Cpu *cpu) {
    if (!cpu->x[1]) return;
    --cpu->x[1];
    ++cpu->x[2];
    cpu->pc = starts_b[1];
    __attribute__((musttail)) return rt_dispatch(cpu);
}
static const GuestFn functions_a[] = {first, second, third};
static const GuestFn functions_b[] = {first, chain};
// Intentionally reversed modules: the runtime must sort its pointer index.
static const RtModule modules[] = {
    {"synthetic-b", 0x120000, 0x1000, starts_b, functions_b, 2},
    {"synthetic-a", 0x100000, 0x1000, starts_a, functions_a, 3}
};
static GuestFn oracle(uint64_t address) {
    for (unsigned i = 0; i < 3; ++i) if (address == starts_a[i]) return functions_a[i];
    for (unsigned i = 0; i < 2; ++i) if (address == starts_b[i]) return functions_b[i];
    if (address == 0x900000) return other_host;
    if (address >= RT_HOSTFN_BASE && address < RT_HOSTFN_BASE + 64 && !(address & 15)) return host;
    return NULL;
}
static void *reader(void *raw) {
    uintptr_t id = (uintptr_t)raw;
    Cpu cpu = {0};
    for (unsigned i = 0; i < 10000; ++i) {
        uint64_t address = (i & 1) ? starts_a[id % 3] : RT_HOSTFN_BASE + 16 * (id % 4);
        if (rt_dispatch_lookup(address) != oracle(address)) return (void *)1;
        cpu.pc = address;
        uint64_t before = cpu.x[0];
        rt_dispatch(&cpu);
        uint64_t expected = (address >= RT_HOSTFN_BASE) ? before + 91
            : id % 3 == 0 ? before + 3 : id % 3 == 1 ? before ^ UINT64_C(0x615718) : before * 7;
        if (cpu.x[0] != expected) return (void *)1;
    }
    return NULL;
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(int argc, char **argv) {
    lab_dispatch_mode = argc > 1 ? atoi(argv[1]) : 0;
    REQUIRE(lab_dispatch_mode >= 0 && lab_dispatch_mode <= 2);
    rt_register_host(0x900000, other_host);
    for (unsigned i = 0; i < 4; ++i) rt_register_host(RT_HOSTFN_BASE + i * 16, host);
    REQUIRE(!rt_dispatch_lookup(starts_a[0]));
    rt_dispatch_init(modules, 2);
    RtDispatchStats stats = rt_dispatch_stats();
    REQUIRE(stats.lo == starts_a[0] && stats.hi == starts_b[1] + 4
        && stats.slots == (stats.hi - stats.lo) / 4 && stats.functions == 5
        && stats.host_fns == 5 && stats.table_bytes == 196608);
    // Exhaustively compare holes, all misalignments and module gaps.
    for (uint64_t address = 0xffff0; address < 0x121010; ++address)
        REQUIRE(rt_dispatch_lookup(address) == oracle(address));
    const uint64_t bad[] = {0, UINT64_MAX, UINT64_MAX - 3, RT_HOSTFN_BASE - 1,
        RT_HOSTFN_BASE + 1, RT_HOSTFN_BASE + 64, 0x900001};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) REQUIRE(!rt_dispatch_lookup(bad[i]));
    char name[128];
    REQUIRE(strstr(rt_guest_name(0x100010, name, sizeof(name)), "synthetic-a+0x10"));
    Cpu cpu = {0};
    for (unsigned ab = 0; ab < 2; ++ab) {
        lab_dispatch_ab = (int)ab;
        cpu.pc = RT_HOSTFN_BASE + 16; cpu.x[0] = 0;
        rt_dispatch(&cpu); REQUIRE(cpu.x[0] == 91);
    }
    // Frozen mode/AB fixtures while concurrent readers execute.
    pthread_t threads[8];
    for (uintptr_t i = 0; i < 8; ++i) REQUIRE(!pthread_create(&threads[i], NULL, reader, (void *)i));
    for (unsigned i = 0; i < 8; ++i) { void *result; REQUIRE(!pthread_join(threads[i], &result) && !result); }
    // Pending flag enters the real dispatcher checkpoint branch exactly once.
    int pending = 1;
    lab_dispatch_pending = &pending;
    cpu.thread = &pending; cpu.pc = starts_a[0]; cpu.x[0] = 0;
    rt_dispatch(&cpu);
    REQUIRE(!pending && lab_dispatch_checkpoints == 1 && cpu.x[0] == 3);
    cpu.thread = NULL; lab_dispatch_pending = NULL;
    // One million tail dispatches must work even under a small native stack.
    cpu.pc = starts_b[1]; cpu.x[1] = 1000000; cpu.x[2] = 0;
    rt_dispatch(&cpu);
    REQUIRE(!cpu.x[1] && cpu.x[2] == 1000000);
    // Rerouting is pre-execution/quiescent-only; never race table permissions.
    REQUIRE(!rt_dispatch_reroute(starts_a[0] + 1, second));
    REQUIRE(!rt_dispatch_reroute(starts_a[0] + 4, second));
    REQUIRE(!rt_dispatch_reroute(starts_a[0], NULL));
    // A registered function is guaranteed to fit the runtime's anchor window;
    // an unregistered fixture can be linked below that window on ELF hosts.
#ifdef LAB_NATIVE_PAGE_16K
    // The pinned rerouter requests 4 KiB even on a 16 KiB host. Reject that
    // request without changing any slot; never widen neighboring permissions.
    REQUIRE(!rt_dispatch_reroute(starts_a[0], second));
    for (uint64_t address = 0xffff0; address < 0x121010; ++address)
        REQUIRE(rt_dispatch_lookup(address) == oracle(address));
    cpu.pc = starts_a[0]; cpu.x[0] = 0;
    rt_dispatch(&cpu); REQUIRE(cpu.x[0] == 3);
    puts("PASS real pinned dispatcher on hosted 16 KiB model: lookup, concurrent calls, tail chain, reroute rejected without slot mutation");
#else
    REQUIRE(rt_dispatch_reroute(starts_a[0], second));
    REQUIRE(rt_dispatch_lookup(starts_a[0]) == second);
    cpu.pc = starts_a[0]; cpu.x[0] = 0;
    rt_dispatch(&cpu); REQUIRE(cpu.x[0] == UINT64_C(0x615718));
    puts("PASS real pinned dispatcher: exhaustive address oracle, host modes, 80000 concurrent calls, checkpoint branch, million-call tail chain, protected reroute");
#endif
    return 0;
}
