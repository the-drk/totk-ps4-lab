// Native identity, not a synthetic registry index. No affinity or priorities.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "platform.h"
#include <sched.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#if defined(__ORBIS__)
// The installed SDK exports this symbol without a typed header declaration.
extern int32_t lab_native_thread_id(void) __asm__("scePthreadGetthreadid");
#elif defined(__linux__)
#include <sys/syscall.h>
#include <unistd.h>
#else
#error Native thread identity has not been reviewed for this platform
#endif

typedef struct CpuClock CpuClock;
struct CpuClock { uint32_t tid; clockid_t clock; CpuClock *next; };
static CpuClock *clocks;
static pthread_mutex_t clock_gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t clock_once = PTHREAD_ONCE_INIT;
static pthread_key_t clock_key;
static void checked(int rc) { if (rc) abort(); }
static void clock_remove(void *raw) {
    CpuClock *entry = raw;
    if (!entry) return;
    checked(pthread_mutex_lock(&clock_gate));
    CpuClock **link = &clocks;
    while (*link && *link != entry) link = &(*link)->next;
    if (*link) *link = entry->next;
    checked(pthread_mutex_unlock(&clock_gate));
    free(entry);
}
static void clock_init(void) { checked(pthread_key_create(&clock_key, clock_remove)); }
static void clock_register(uint32_t tid) {
    checked(pthread_once(&clock_once, clock_init));
    if (pthread_getspecific(clock_key)) return;
    CpuClock *entry = malloc(sizeof(*entry));
    if (!entry) return; // Accounting is explicitly allowed to be unknown.
    if (pthread_getcpuclockid(pthread_self(), &entry->clock)) { free(entry); return; }
    entry->tid = tid;
    if (pthread_setspecific(clock_key, entry)) { free(entry); return; }
    checked(pthread_mutex_lock(&clock_gate));
    entry->next = clocks;
    clocks = entry;
    checked(pthread_mutex_unlock(&clock_gate));
}

// No cached TLS address or value can survive a migratable fiber switch. Query
// the actual executing thread each call; caching is not needed for bring-up.
__attribute__((noinline)) uint32_t plat_thread_id(void) {
#if defined(__ORBIS__)
    int64_t value = lab_native_thread_id();
#else
    int64_t value = syscall(SYS_gettid);
#endif
    if (value <= 0 || (uint64_t)value > UINT32_MAX) abort();
    clock_register((uint32_t)value);
    return (uint32_t)value;
}

uint64_t plat_thread_cpu_ns(uint32_t tid) {
    uint64_t result = 0;
    checked(pthread_mutex_lock(&clock_gate));
    for (CpuClock *entry = clocks; entry; entry = entry->next) {
        if (entry->tid != tid) continue;
        struct timespec ts;
        // Hold the lifetime gate across the native query. The target's exit
        // destructor cannot retire its clock registration during this call.
        if (!clock_gettime(entry->clock, &ts) && ts.tv_sec >= 0 && ts.tv_nsec >= 0
            && ts.tv_nsec < 1000000000L && (uint64_t)ts.tv_sec <= UINT64_MAX / 1000000000u
            && (uint64_t)ts.tv_sec * 1000000000u <= UINT64_MAX - (uint64_t)ts.tv_nsec)
            result = (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
        break;
    }
    checked(pthread_mutex_unlock(&clock_gate));
    return result;
}
uint64_t plat_thread_cycles(uint32_t tid) { return plat_thread_cpu_ns(tid); }
void plat_thread_cycles_forget(uint32_t tid) {
    // No per-caller OS handles are cached. Registration belongs to the target
    // thread and is retired by its pthread-key destructor, not by observers.
    (void)tid;
}

void plat_yield(void) {
    if (sched_yield() != 0) abort();
}
