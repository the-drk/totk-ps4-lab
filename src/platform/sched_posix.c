// Original scheduling-primitive adapter: yield, thread identity, priority and CPU-time accounting
// from the pinned runtime's platform.h. Contract: docs/SCHEDULER-CONTRACT.md, section P.
//
// What is deliberately NOT done, and why:
// - Priority is not applied. The guest scheduler is virtual and the runtime must work when every
//   priority call is skipped (platform.h says the Linux backend skips them too). Mapping the seven
//   levels onto an Orbis scheduling API needs that API verified on the kit first (risk R7), and
//   a wrong mapping could starve threads. plat_thread_priority_get reports the one level that is
//   actually in force.
// - CPU time is reported as unknown (0). The runtime handles 0 as "unknown"; it must never be
//   fabricated from wall-clock time.
#include "platform.h"
#include <sched.h>
#include <stdint.h>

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
