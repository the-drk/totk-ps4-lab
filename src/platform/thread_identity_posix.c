// Native identity, not a synthetic registry index. No affinity or priorities.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "platform.h"
#include <sched.h>
#include <stdlib.h>
#if defined(__ORBIS__)
// The installed SDK exports this symbol without a typed header declaration.
extern int32_t lab_native_thread_id(void) __asm__("scePthreadGetthreadid");
#elif defined(__linux__)
#include <sys/syscall.h>
#include <unistd.h>
#else
#error Native thread identity has not been reviewed for this platform
#endif

// No cached TLS address or value can survive a migratable fiber switch. Query
// the actual executing thread each call; caching is not needed for bring-up.
__attribute__((noinline)) uint32_t plat_thread_id(void) {
#if defined(__ORBIS__)
    int64_t value = lab_native_thread_id();
#else
    int64_t value = syscall(SYS_gettid);
#endif
    if (value <= 0 || (uint64_t)value > UINT32_MAX) abort();
    return (uint32_t)value;
}

void plat_yield(void) {
    if (sched_yield() != 0) abort();
}
