// Original scheduling-primitive adapter: yield, thread identity, priority and CPU-time accounting
// from the pinned runtime's platform.h. Contract: docs/SCHEDULER-CONTRACT.md, section P.
//
// plat_cpu_usable feeds behaviour, not only pool sizing: the runtime turns its wait-spin on at six or
// more CPUs and sizes the ASTC decode pool as that count minus two. So it must never report more CPUs
// than the process can run on. What the console OS reports as usable is unverified (risk R8), hence the
// compile-time cap TOTK_LAB_USABLE_CPU_CAP (0 = none) for a kit build to apply once the number is known.
//
// What is deliberately NOT done, and why:
// - Priority is not applied. The guest scheduler is virtual and the runtime must work when every
//   priority call is skipped (platform.h says the Linux backend skips them too). Mapping the seven
//   levels onto an Orbis scheduling API needs that API verified on the kit first (risk R7), and
//   a wrong mapping could starve threads. plat_thread_priority_get reports the one level that is
//   actually in force.
// - CPU time is reported as unknown (0). The runtime handles 0 as "unknown"; it must never be
//   fabricated from wall-clock time.
#define _GNU_SOURCE
#include "platform.h"
#include <sched.h>
#include <stdint.h>
#include <unistd.h>

void plat_yield(void) { sched_yield(); }

static uint32_t next_thread_id;
static __thread uint32_t tl_thread_id;

// Non-zero (the kernel treats 0 as "no thread"), stable for the life of the thread, and distinct
// between threads that are alive at the same time. Not an OS thread id.
uint32_t plat_thread_id(void) {
    uint32_t id = tl_thread_id;
    if (!id) {
        do id = __atomic_add_fetch(&next_thread_id, 1, __ATOMIC_RELAXED);
        while (!id);   // a wrapped counter skips 0
        tl_thread_id = id;
    }
    return id;
}

void plat_thread_priority(int prio) { (void)prio; }
void plat_thread_set_priority(PlatThread *t, int prio) { (void)t, (void)prio; }
int plat_thread_priority_get(void) { return PLAT_PRIO_NORMAL; }

uint64_t plat_thread_cycles(uint32_t tid) { (void)tid; return 0; }
void plat_thread_cycles_forget(uint32_t tid) { (void)tid; }
uint64_t plat_thread_cpu_ns(uint32_t tid) { (void)tid; return 0; }

uint32_t plat_process_id(void) {
    const long id = (long)getpid();
    return id > 0 ? (uint32_t)id : 1;   // used in unique temporary file names, so never 0
}

#ifndef TOTK_LAB_USABLE_CPU_CAP
#define TOTK_LAB_USABLE_CPU_CAP 0
#endif

uint32_t plat_cpu_usable(void) {
    long n = 0;
#if defined(__linux__) && !defined(TOTK_LAB_PS4)
    cpu_set_t set;   // the affinity mask is the truth on a host: it can be smaller than the online count
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof set, &set) == 0) n = CPU_COUNT(&set);
#endif
    if (n < 1) n = sysconf(_SC_NPROCESSORS_ONLN);   // online, not necessarily usable: see R8
    if (n < 1) n = 1;
    if (TOTK_LAB_USABLE_CPU_CAP > 0 && n > TOTK_LAB_USABLE_CPU_CAP) n = TOTK_LAB_USABLE_CPU_CAP;
    return (uint32_t)n;
}
