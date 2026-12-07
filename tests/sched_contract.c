// Asset-free contract tests for the scheduling-primitive adapter (docs/SCHEDULER-CONTRACT.md, section P).
// The checks describe the contract, not this implementation: a later adapter that really applies
// priorities or reports CPU time must still pass them.
#include "platform.h"
#include <stdint.h>
#include <stdio.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static const int levels[] = {PLAT_PRIO_IDLE, PLAT_PRIO_LOWEST, PLAT_PRIO_BELOW_NORMAL, PLAT_PRIO_NORMAL,
                             PLAT_PRIO_ABOVE_NORMAL, PLAT_PRIO_HIGHEST, PLAT_PRIO_TIME_CRITICAL};
static int is_level(int value) {
    for (unsigned i = 0; i < sizeof levels / sizeof *levels; ++i)
        if (levels[i] == value) return 1;
    return 0;
}

// ---- thread identity ---------------------------------------------------------------------------
enum { IDS = 16 };
static uint32_t seen[IDS], seen_again[IDS];
static uint32_t gate;
static void id_worker(void *arg) {
    const unsigned slot = (unsigned)(uintptr_t)arg;
    seen[slot] = plat_thread_id();
    while (!__atomic_load_n(&gate, __ATOMIC_ACQUIRE)) plat_yield();   // all workers alive together
    seen_again[slot] = plat_thread_id();
}

static void test_thread_id(void) {
    const uint32_t me = plat_thread_id();
    CHECK(me != 0);
    CHECK(plat_thread_id() == me);
    PlatThread *threads[IDS] = {0};
    for (unsigned i = 0; i < IDS; ++i) {
        threads[i] = plat_thread_new_ex(id_worker, (void *)(uintptr_t)i, "sched-id", 256 * 1024);
        CHECK(threads[i]);
    }
    __atomic_store_n(&gate, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < IDS; ++i)
        if (threads[i]) plat_thread_join(threads[i]);
    for (unsigned i = 0; i < IDS; ++i) {
        CHECK(seen[i] != 0);
        CHECK(seen[i] == seen_again[i]);   // stable for the life of the thread
        CHECK(seen[i] != me);
        for (unsigned j = i + 1; j < IDS; ++j) CHECK(seen[i] != seen[j]);   // distinct while alive together
    }
    CHECK(plat_thread_id() == me);
}

// ---- yield makes progress for a thread waiting on another ---------------------------------------
static uint32_t flag;
static void setter(void *arg) {
    (void)arg;
    plat_sleep_ms(20);
    __atomic_store_n(&flag, 1, __ATOMIC_RELEASE);
}

static void test_yield(void) {
    for (int i = 0; i < 100000; ++i) plat_yield();   // never blocks, never fails
    PlatThread *t = plat_thread_new_ex(setter, NULL, "sched-set", 256 * 1024);
    CHECK(t);
    if (!t) return;
    while (!__atomic_load_n(&flag, __ATOMIC_ACQUIRE)) plat_yield();   // the test's timeout bounds a hang
    plat_thread_join(t);
}

// ---- priority: a hint that may be skipped, but never lies or breaks the thread -----------------
static uint32_t release;
static int worker_level_ok;
static void prio_worker(void *arg) {
    (void)arg;
    while (!__atomic_load_n(&release, __ATOMIC_ACQUIRE)) plat_yield();
    worker_level_ok = is_level(plat_thread_priority_get());
}

static void test_priority(void) {
    const int original = plat_thread_priority_get();
    CHECK(is_level(original));
    for (unsigned i = 0; i < sizeof levels / sizeof *levels; ++i) {
        plat_thread_priority(levels[i]);
        CHECK(is_level(plat_thread_priority_get()));   // whatever is in force is one of the seven levels
    }
    plat_thread_priority(PLAT_PRIO_NORMAL);
    const int now = plat_thread_priority_get();
    plat_thread_priority(now);   // the runtime saves a level with _get and restores it with the setter
    CHECK(plat_thread_priority_get() == now);
    plat_thread_priority(original);

    PlatThread *t = plat_thread_new_ex(prio_worker, NULL, "sched-prio", 256 * 1024);
    CHECK(t);
    if (!t) return;
    for (unsigned i = 0; i < sizeof levels / sizeof *levels; ++i) plat_thread_set_priority(t, levels[i]);
    __atomic_store_n(&release, 1, __ATOMIC_RELEASE);
    plat_thread_join(t);
    CHECK(worker_level_ok);
}

// ---- CPU-time accounting: 0 means unknown; a real value never goes backwards -------------------
static void test_cpu_time(void) {
    const uint32_t me = plat_thread_id();
    const uint64_t ns0 = plat_thread_cpu_ns(me), cycles0 = plat_thread_cycles(me);
    volatile uint64_t sink = 0;
    for (uint64_t i = 0; i < 2000000; ++i) sink += i;
    const uint64_t ns1 = plat_thread_cpu_ns(me), cycles1 = plat_thread_cycles(me);
    CHECK(ns1 >= ns0 || ns0 == 0);
    CHECK(cycles1 >= cycles0 || cycles0 == 0);
    CHECK(plat_thread_cpu_ns(0xfffffff0u) == 0);   // a thread that never existed is unknown
    CHECK(plat_thread_cycles(0xfffffff0u) == 0);
    plat_thread_cycles_forget(me);   // harmless, repeatable, and valid for unknown ids
    plat_thread_cycles_forget(me);
    plat_thread_cycles_forget(0xfffffff0u);
    (void)sink;
}

// ---- process id and usable CPUs ------------------------------------------------------------------
static void test_process_and_cpus(void) {
    const uint32_t pid = plat_process_id();
    CHECK(pid != 0);
    CHECK(plat_process_id() == pid);
    const uint32_t cpus = plat_cpu_usable();
    CHECK(cpus >= 1 && cpus <= 4096);
    CHECK(plat_cpu_usable() == cpus);   // stable: the runtime reads it once and caches the decisions it drives
#ifdef TOTK_LAB_USABLE_CPU_CAP
    if (TOTK_LAB_USABLE_CPU_CAP > 0) CHECK(cpus <= (uint32_t)TOTK_LAB_USABLE_CPU_CAP);
#endif
    printf("INFO usable CPUs reported: %u (record this on the console; see R8)\n", cpus);
}

int main(void) {
    test_process_and_cpus();
    test_thread_id();
    test_yield();
    test_priority();
    test_cpu_time();
    printf("%s scheduling primitives: process id, usable CPUs, thread id, yield, priority, CPU-time; failures=%d\n",
           failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}
