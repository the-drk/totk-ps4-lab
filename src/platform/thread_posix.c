// Original, deliberately partial implementation of the pinned platform contract.
// No Linux-only APIs, priority changes, affinity guesses or signal interruption.
#include "platform.h"
#include <pthread.h>
#include <limits.h>
#include <stdlib.h>

struct PlatThread {
    pthread_t native;
    PlatThreadFn fn;
    void *arg;
};

static void *thread_entry(void *raw) {
    PlatThread *thread = raw;
    thread->fn(thread->arg);
    return NULL;
}

PlatThread *plat_thread_new_ex(PlatThreadFn fn, void *arg, const char *name, size_t stack) {
    // Portable POSIX has no thread-name API. Naming is diagnostic, not simulated.
    (void)name;
    if (!fn) return NULL;
    // The kit may clamp tiny stacks up to its own minimum. Reject malformed
    // explicit requests here so host and console contract behavior agrees.
    if (stack && stack < PTHREAD_STACK_MIN) return NULL;
    PlatThread *thread = calloc(1, sizeof(*thread));
    if (!thread) return NULL;
    thread->fn = fn;
    thread->arg = arg;
    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0) {
        free(thread);
        return NULL;
    }
    int result = pthread_attr_setstacksize(&attr, stack ? stack : PLAT_STACK_DEFAULT);
    if (result == 0) result = pthread_create(&thread->native, &attr, thread_entry, thread);
    pthread_attr_destroy(&attr);
    if (result != 0) {
        free(thread);
        return NULL;
    }
    return thread;
}

PlatThread *plat_thread_new(PlatThreadFn fn, void *arg, const char *name) {
    return plat_thread_new_ex(fn, arg, name, 0);
}

void plat_thread_join(PlatThread *thread) {
    // Contract requires a valid, uniquely owned, joinable handle. A failed join
    // must not free storage a running callback may still access.
    if (!thread || pthread_join(thread->native, NULL) != 0) abort();
    free(thread);
}

void plat_once(PlatOnce *once, void (*fn)(void *), void *arg) {
    // 0: not started, 1: callback running, 2: callback returned. Acquire/release
    // publishes ordinary callback writes to every caller. Callback cannot exit
    // its thread or recursively call the same once object.
    int32_t expected = 0;
    if (__atomic_compare_exchange_n(&once->state, &expected, 1, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        fn(arg);
        __atomic_store_n(&once->state, 2, __ATOMIC_RELEASE);
        return;
    }
    while (__atomic_load_n(&once->state, __ATOMIC_ACQUIRE) != 2) {
        // Block rather than hold a Jaguar core in a priority-sensitive spin.
        // Prototype only: replace with tested Orbis blocking synchronization
        // before using this on runtime hot paths.
        plat_sleep_ms(1);
    }
}
