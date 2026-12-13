// Two real runtime units: hostfn.c + dispatch.c. Only synthetic guest functions.
#include "host.h"
#include "dispatch.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern int lab_dispatch_mode, lab_dispatch_ab;
// Loader-private interface, declared locally in the pinned loader.c as well.
uint64_t hostfn_register_observer(const char *name, GuestFn fn, uint64_t original);
extern _Thread_local int lab_away, lab_back, lab_left;
static uint64_t normal_address, blocking_address, observer_address;
static void sum(Cpu *c) {
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value += (i + 1) * c->x[i];
    c->x[0] = value;
}
static void increment(Cpu *c) { c->x[0] += 17; }
static void observe(Cpu *c) { c->x[0] = rt_original(c) + 100; }
static void nested(Cpu *c) {
    uint64_t pc = c->pc, lr = c->x[30];
    uint64_t value = rt_call(c, normal_address, 1, c->x[0]);
    if (c->pc != pc || c->x[30] != lr) abort();
    c->x[0] = value + 200;
}
static void tracked(Cpu *c) {
    int *state = c->thread;
    if (kern_host_track && state) {
        if (state[1] != 1) abort();
        state[0] = 1; // request a callback on host-depth returning to zero
    }
    c->x[0] += 29;
}
HOST_OVERRIDE("lab.sum", sum);
HOST_OVERRIDE("lab.increment", increment);
HOST_OBSERVER("lab.observer", observe);
static const uint64_t starts[] = {0x100000, 0x100010};
static const GuestFn functions[] = {sum, increment};
int rt_linked_modules(RtModule *out, int max) {
    if (max < 1) abort();
    out[0] = (RtModule){"synthetic-host-calls", 0x100000, 0x1000, starts, functions, 2};
    return 1;
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static void *reader(void *unused) {
    (void)unused;
    Cpu cpu = {0};
    cpu.pc = 0xabcdef; cpu.x[30] = 0x1234;
    for (unsigned i = 0; i < 10000; ++i) {
        if (rt_call(&cpu, normal_address, 1, (uint64_t)i) != i + 17u
            || cpu.pc != 0xabcdef || cpu.x[30] != 0x1234) return (void *)1;
    }
    return NULL;
}
int main(int argc, char **argv) {
    lab_dispatch_mode = argc > 1 ? atoi(argv[1]) : 0;
    REQUIRE(lab_dispatch_mode >= 0 && lab_dispatch_mode <= 2);
    REQUIRE(hostfn_table_size(0) == 3 && hostfn_table_size(1) == 2);
    REQUIRE(hostfn_override("lab.sum") == sum && hostfn_override("lab.increment") == increment);
    REQUIRE(hostfn_observer("lab.observer") == observe && !hostfn_override("missing"));
    REQUIRE(!hostfn_table_name(0, 3) && !hostfn_table_name(1, 2));
    for (int i = 0; i < 3; ++i) REQUIRE(hostfn_override(hostfn_table_name(0, i)));
    for (int i = 0; i < 2; ++i) REQUIRE(hostfn_observer(hostfn_table_name(1, i)));
    Cpu linked = {0};
    GuestFn foreign = hostfn_override("lab.foreign");
    REQUIRE(foreign);
    foreign(&linked); REQUIRE(linked.x[0] == 313);
    foreign = hostfn_observer("lab.foreign-observer"); REQUIRE(foreign);
    foreign(&linked); REQUIRE(linked.x[0] == 1032);
    hostfn_add_override("lab.sum", increment);
    REQUIRE(hostfn_override("lab.sum") == increment); // dynamic override precedes linked entries
    normal_address = hostfn_register("lab.increment", increment);
    REQUIRE(hostfn_register("lab.increment", increment) == normal_address);
    blocking_address = hostfn_register("_ZN2nn2fs_lab_synthetic", tracked);
    uint64_t tracked_address = hostfn_register("lab.tracked", tracked);
    observer_address = hostfn_register_observer("lab.observer", observe, starts[1]);
    uint64_t nested_address = hostfn_register("lab.nested", nested);
    REQUIRE(!strcmp(hostfn_name(normal_address), "lab.increment") && !hostfn_name(normal_address + 1));
    REQUIRE(!strcmp(hostfn_name(RT_RET_HOST), "<return to host>"));
    Cpu cpu = {0};
    cpu.pc = 0xabc; cpu.x[30] = 0xdef; cpu.sp = 0x123456;
    for (unsigned i = 19; i < 30; ++i) cpu.x[i] = UINT64_C(0xfedc0000) + i;
    cpu.tpidr = 0x7654;
    REQUIRE(rt_call(&cpu, starts[0], 8, UINT64_C(1), UINT64_C(2), UINT64_C(3), UINT64_C(4),
        UINT64_C(5), UINT64_C(6), UINT64_C(7), UINT64_C(8)) == 204);
    REQUIRE(cpu.pc == 0xabc && cpu.x[30] == 0xdef && cpu.sp == 0x123456);
    cpu.x[0] = 20;
    REQUIRE(rt_call(&cpu, starts[1], 0) == 37); // no argument writes; preserve incoming x0
    hostfn_seal(); // idempotent; first rt_call already sealed
    REQUIRE(rt_dispatch_stats().host_fns == 6 && rt_dispatch_stats().functions == 2);
    REQUIRE(rt_call(&cpu, nested_address, 1, UINT64_C(9)) == 226);
    REQUIRE(cpu.pc == 0xabc && cpu.x[30] == 0xdef && cpu.sp == 0x123456 && cpu.tpidr == 0x7654);
    for (unsigned i = 19; i < 30; ++i) REQUIRE(cpu.x[i] == UINT64_C(0xfedc0000) + i);
    for (int ab = 0; ab < 2; ++ab) {
        lab_dispatch_ab = ab;
        REQUIRE(rt_call(&cpu, observer_address, 1, UINT64_C(5)) == 122);
        REQUIRE(cpu.pc == 0xabc && cpu.x[30] == 0xdef);
    }
    REQUIRE(hostfn_calls() == 0);
    hostfn_count(1);
    pthread_t threads[8];
    for (unsigned i = 0; i < 8; ++i) REQUIRE(!pthread_create(&threads[i], NULL, reader, NULL));
    for (unsigned i = 0; i < 8; ++i) { void *result; REQUIRE(!pthread_join(threads[i], &result) && !result); }
    REQUIRE(hostfn_calls() == 80000);
    hostfn_count(0);
    REQUIRE(rt_call(&cpu, normal_address, 1, UINT64_C(3)) == 20 && hostfn_calls() == 80000);
    int state[2] = {0, 0}; cpu.thread = state;
    kern_host_track = 1;
    REQUIRE(rt_call(&cpu, tracked_address, 1, UINT64_C(2)) == 31);
    REQUIRE(!state[0] && !state[1] && lab_left == 1 && !lab_away && !lab_back);
    REQUIRE(rt_call(&cpu, blocking_address, 1, UINT64_C(4)) == 33);
    REQUIRE(!state[0] && !state[1] && lab_left == 2 && lab_away == 1 && lab_back == 1);
    cpu.thread = NULL; kern_host_track = 0;
    REQUIRE(rt_call(&cpu, blocking_address, 1, UINT64_C(6)) == 35 && lab_away == 2 && lab_back == 2);
    rt_trace = RT_TRACE_HOSTCALL;
    REQUIRE(rt_call(&cpu, normal_address, 1, UINT64_C(7)) == 24);
    rt_trace = 0;
    REQUIRE(hostfn_calls() == 80001);
    hostfn_report();
    puts("PASS real host registry + dispatcher: linker tables, call/observer restoration, 80000 concurrent counted calls, tracked/blocking callbacks");
    return 0;
}
