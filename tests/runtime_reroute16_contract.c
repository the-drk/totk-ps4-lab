// Exercise the actual pinned host registry, flat-table rerouter and dispatcher.
// All guest functions and module addresses are synthetic.
#include "host.h"
#include "platform.h"
#include "native_reroute16.h"
#include "runtime_reroute16_io.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "reroute16 line %d: %s\n", __LINE__, #x); abort(); } } while (0)
extern int lab_dispatch_mode;
enum { LO = 0x100034, MID = LO + 0x1000, LAST = LO + 0x3ffc, NEXT = LO + 0x4000,
       GAP = LO + 0x8000, FAR = LO + 0x10000, MIGRATE = FAR + 4, SPARE = FAR + 8 };
static uint64_t host_address;
static void old_route(Cpu *c) { c->x[0] += 11; }
static void new_route(Cpu *c) { c->x[0] += 37; }
static void host(Cpu *c) { c->x[0] += 100; }

static PlatFiber *fiber;
static _Thread_local PlatFiber *home;
__attribute__((noinline)) static PlatFiber *current_home(void) { return home; }
static uint32_t owners[2];

static void suspended_call(Cpu *c) {
    owners[0] = plat_thread_id();
    migration_io_write(c);
    CHECK(rt_call(c, LO, 1, UINT64_C(5)) == 16);
    plat_fiber_switch(current_home());
    owners[1] = plat_thread_id();
    migration_io_read(c);
    // A coordinator closed admission while this call was suspended. Nested
    // calls reuse the task's lease, including on the new native thread.
    CHECK(rt_call(c, NEXT, 1, UINT64_C(8)) == 19);
    CHECK(rt_call(c, host_address, 1, UINT64_C(9)) == 109);
    CHECK(c->pc == MIGRATE);
    c->x[0] = 73;
}

static const uint64_t first[] = {LO, MID, LAST, NEXT};
static const GuestFn first_fns[] = {old_route, old_route, old_route, old_route};
static const uint64_t second[] = {FAR, MIGRATE, SPARE};
static const GuestFn second_fns[] = {old_route, suspended_call, new_route};
int rt_linked_modules(RtModule *out, int max) {
    CHECK(max >= 2);
    out[0] = (RtModule){"far", FAR, 0x1000, second, second_fns, 3};
    out[1] = (RtModule){"near", LO, 0x5000, first, first_fns, 4};
    return 2;
}

static int replace(GuestFn from, GuestFn to) {
    LabReroute16 changes[] = {
        {FAR, from, to}, {LAST, from, to}, {NEXT, from, to}, {LO, from, to}, {MID, from, to}
    };
    return lab_reroute16_apply(changes, 5);
}

// One task must see one complete generation, including lookups and execution.
static GuestFn verify_task(void) {
    Cpu cpu = {0};
    cpu.pc = 0xabc;
    cpu.x[30] = 0xdef;
    lab_reroute16_enter();
    GuestFn fn = rt_dispatch_lookup(LO);
    CHECK(fn == old_route || fn == new_route);
    uint64_t delta = fn == old_route ? 11 : 37;
    const uint64_t pcs[] = {LO, MID, LAST, NEXT, FAR};
    for (size_t i = 0; i < sizeof(pcs) / sizeof(*pcs); ++i) {
        CHECK(rt_dispatch_lookup(pcs[i]) == fn);
        CHECK(rt_call(&cpu, pcs[i], 1, (uint64_t)i) == i + delta);
        CHECK(cpu.pc == 0xabc && cpu.x[30] == 0xdef);
    }
    CHECK(rt_dispatch_lookup(SPARE) == new_route && !rt_dispatch_lookup(LO + 4));
    CHECK(rt_call(&cpu, GAP, 1, UINT64_C(3)) == 103);
    lab_reroute16_leave();
    return fn;
}

static void fiber_body(void *unused) {
    (void)unused;
    Cpu cpu = {0};
    cpu.pc = 0x123;
    cpu.x[30] = 0x456;
    lab_reroute16_enter();
    CHECK(rt_call(&cpu, MIGRATE, 0) == 73);
    CHECK(cpu.pc == 0x123 && cpu.x[30] == 0x456);
    lab_reroute16_leave();
    plat_fiber_switch(current_home());
    abort();
}

static void *resume(void *unused) {
    (void)unused;
    home = plat_fiber_self();
    CHECK(home);
    plat_fiber_switch(fiber);
    plat_fiber_unself();
    return NULL;
}

static int completed;
static void *patch_once(void *raw) {
    int *won = raw;
    *won = replace(old_route, new_route);
    __atomic_add_fetch(&completed, 1, __ATOMIC_RELEASE);
    return NULL;
}

static void migration(void) {
    fiber = plat_fiber_new(65536, fiber_body, NULL);
    CHECK(fiber);
    // Keep this owner alive until the second thread has resumed the fiber.
    resume(NULL);
    CHECK(owners[0] && !owners[1]);
    pthread_t writers[2], worker;
    int won[2] = {0};
    for (unsigned i = 0; i < 2; ++i) CHECK(!pthread_create(&writers[i], NULL, patch_once, &won[i]));
    // Observe actual closure instead of inferring it from a sleep.
    while (lab_reroute16_try_enter()) {
        lab_reroute16_leave();
        plat_yield();
    }
    CHECK(!__atomic_load_n(&completed, __ATOMIC_ACQUIRE));
    CHECK(!pthread_create(&worker, NULL, resume, NULL));
    CHECK(!pthread_join(worker, NULL));
    for (unsigned i = 0; i < 2; ++i) CHECK(!pthread_join(writers[i], NULL));
    CHECK(owners[1] && owners[0] != owners[1] && won[0] + won[1] == 1);
    CHECK(verify_task() == new_route);
    plat_fiber_free(fiber);
}

static unsigned ready, stop;
static void *reader(void *unused) {
    (void)unused;
    verify_task();
    __atomic_add_fetch(&ready, 1, __ATOMIC_RELEASE);
    do {
        verify_task();
    } while (!__atomic_load_n(&stop, __ATOMIC_ACQUIRE));
    return NULL;
}

int main(int argc, char **argv) {
    lab_dispatch_mode = argc == 2 ? atoi(argv[1]) : 0;
    CHECK(!lab_reroute16_try_enter() && !rt_dispatch_reroute(LO, new_route));
    host_address = hostfn_register("lab.host", host);
    rt_register_host(GAP, host);
    migration_io_register();
    hostfn_seal();
    RtDispatchStats stats = rt_dispatch_stats();
    CHECK(stats.lo == LO && stats.hi == SPARE + 4 && stats.table_bytes == 131072);
    CHECK(verify_task() == old_route);
    CHECK(lab_reroute16_apply(NULL, 0) && !lab_reroute16_apply(NULL, 1));
    CHECK(!rt_dispatch_reroute(LO - 4, new_route) && !rt_dispatch_reroute(LO + 1, new_route));
    CHECK(!rt_dispatch_reroute(LO + 4, new_route) && !rt_dispatch_reroute(GAP, new_route));
    CHECK(!rt_dispatch_reroute(stats.hi, new_route) && !rt_dispatch_reroute(LO, NULL));
    LabReroute16 bad[] = {{LO, old_route, new_route}, {LO, old_route, new_route}};
    CHECK(!lab_reroute16_apply(bad, 2));
    bad[1] = (LabReroute16){FAR, new_route, old_route};
    CHECK(!lab_reroute16_apply(bad, 2));
    bad[1] = (LabReroute16){FAR, old_route, (GuestFn)(uintptr_t)1};
    CHECK(!lab_reroute16_apply(bad, 2)); // pinned anchor rejection rolls back LO
    CHECK(verify_task() == old_route);
    CHECK(rt_dispatch_reroute(MID, new_route));
    CHECK(rt_dispatch_lookup(MID) == new_route && rt_dispatch_lookup(LO) == old_route);
    CHECK(rt_dispatch_reroute(MID, old_route));
    lab_reroute16_enter();
    migration_io_open();
    lab_reroute16_leave();
    migration();
    lab_reroute16_enter();
    migration_io_close();
    lab_reroute16_leave();

    pthread_t readers[4];
    for (unsigned i = 0; i < 4; ++i) CHECK(!pthread_create(&readers[i], NULL, reader, NULL));
    while (__atomic_load_n(&ready, __ATOMIC_ACQUIRE) != 4) plat_yield();
    for (unsigned i = 0; i < 200; ++i) {
        CHECK(i & 1 ? replace(old_route, new_route) : replace(new_route, old_route));
        CHECK(verify_task() == (i & 1 ? new_route : old_route));
    }
    __atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < 4; ++i) CHECK(!pthread_join(readers[i], NULL));
    puts("PASS pinned 16 KiB reroute: 200 five-slot transactions, competing coordinators and migrated filesystem calls");
}
