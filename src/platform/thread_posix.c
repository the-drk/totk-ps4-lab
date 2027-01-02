// Original, deliberately partial implementation of the pinned platform contract.
// No Linux-only APIs, priority changes, affinity guesses or signal interruption.
#include "platform.h"
#include <pthread.h>
#include <limits.h>
#include <errno.h>
#include <stdlib.h>

struct PlatThread {
    pthread_t native;
    PlatThreadFn fn;
    void *arg;
    pthread_mutex_t lock;
    pthread_cond_t completed;
    int done;
    unsigned references;
};

static void checked(int result) { if (result) abort(); }

static void release(PlatThread *thread) {
    // The native callback and the uniquely owned public handle each hold a
    // reference. A detached callback may finish before or after handle release.
    if (__atomic_sub_fetch(&thread->references, 1, __ATOMIC_ACQ_REL) == 0) {
        checked(pthread_cond_destroy(&thread->completed));
        checked(pthread_mutex_destroy(&thread->lock));
        free(thread);
    }
}

static void *thread_entry(void *raw) {
    PlatThread *thread = raw;
    thread->fn(thread->arg);
    checked(pthread_mutex_lock(&thread->lock));
    thread->done = 1;
    checked(pthread_cond_broadcast(&thread->completed));
    checked(pthread_mutex_unlock(&thread->lock));
    release(thread);
    return NULL;
}

PlatThread *plat_thread_new_ex(PlatThreadFn fn, void *arg, const char *name, size_t stack) {
    // Portable POSIX has no thread-name API. Naming is diagnostic, not simulated.
    (void)name;
    if (!fn) return NULL;
    // The kit may clamp tiny stacks up to its own minimum. Reject malformed
    // explicit requests here so host and console contract behavior agrees.
    if (stack && stack < (size_t)PTHREAD_STACK_MIN) return NULL;
    PlatThread *thread = calloc(1, sizeof(*thread));
    if (!thread) return NULL;
    thread->fn = fn;
    thread->arg = arg;
    thread->references = 2;
    if (pthread_mutex_init(&thread->lock, NULL)) { free(thread); return NULL; }
    pthread_condattr_t condition;
    if (pthread_condattr_init(&condition)) {
        checked(pthread_mutex_destroy(&thread->lock));
        free(thread);
        return NULL;
    }
    int result = pthread_condattr_setclock(&condition, CLOCK_MONOTONIC);
    if (!result) result = pthread_cond_init(&thread->completed, &condition);
    checked(pthread_condattr_destroy(&condition));
    if (result) {
        checked(pthread_mutex_destroy(&thread->lock));
        free(thread);
        return NULL;
    }
    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0) {
        thread->references = 1;
        release(thread);
        return NULL;
    }
    result = pthread_attr_setstacksize(&attr, stack ? stack : PLAT_STACK_DEFAULT);
    if (result == 0) result = pthread_create(&thread->native, &attr, thread_entry, thread);
    pthread_attr_destroy(&attr);
    if (result != 0) {
        thread->references = 1;
        release(thread);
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
    release(thread);
}

int plat_thread_join_ns(PlatThread *thread, uint64_t ns) {
    if (!thread) abort();
    struct timespec deadline;
    checked(clock_gettime(CLOCK_MONOTONIC, &deadline));
    _Static_assert(sizeof(time_t) == 8, "64-bit time_t required");
    uint64_t seconds = ns / UINT64_C(1000000000);
    if (seconds > (uint64_t)INT64_MAX - (uint64_t)deadline.tv_sec - 1) abort();
    deadline.tv_sec += (time_t)seconds;
    deadline.tv_nsec += (long)(ns % UINT64_C(1000000000));
    if (deadline.tv_nsec >= 1000000000L) {
        ++deadline.tv_sec;
        deadline.tv_nsec -= 1000000000L;
    }
    checked(pthread_mutex_lock(&thread->lock));
    int result = 0;
    while (!thread->done && result != ETIMEDOUT) {
        result = pthread_cond_timedwait(&thread->completed, &thread->lock, &deadline);
        if (result && result != ETIMEDOUT) abort();
    }
    int done = thread->done;
    checked(pthread_mutex_unlock(&thread->lock));
    if (!done) return 0;
    // Completion is published immediately before callback teardown; portable
    // pthreads still requires a join to reap the native thread. That final join
    // has no strict duration bound (as with any scheduler-dependent deadline).
    plat_thread_join(thread);
    return 1;
}

void plat_thread_detach(PlatThread *thread) {
    if (!thread) abort();
    checked(pthread_detach(thread->native));
    release(thread);
}

int plat_thread_spawn(PlatThreadFn fn, void *arg, const char *name, size_t stack) {
    PlatThread *thread = plat_thread_new_ex(fn, arg, name, stack);
    if (!thread) return 0;
    plat_thread_detach(thread);
    return 1;
}

static pthread_mutex_t once_gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t once_changed = PTHREAD_COND_INITIALIZER;

void plat_once(PlatOnce *once, void (*fn)(void *), void *arg) {
    // 0: not started, 1: callback running, 2: callback returned. Acquire/release
    // publishes ordinary callback writes to every caller. Callback cannot exit
    // its thread or recursively call the same once object.
    if (__atomic_load_n(&once->state, __ATOMIC_ACQUIRE) == 2) return;
    int32_t expected = 0;
    if (__atomic_compare_exchange_n(&once->state, &expected, 1, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        fn(arg);
        checked(pthread_mutex_lock(&once_gate));
        __atomic_store_n(&once->state, 2, __ATOMIC_RELEASE);
        checked(pthread_cond_broadcast(&once_changed));
        checked(pthread_mutex_unlock(&once_gate));
        return;
    }
    if (__atomic_load_n(&once->state, __ATOMIC_ACQUIRE) == 2) return;
    checked(pthread_mutex_lock(&once_gate));
    while (__atomic_load_n(&once->state, __ATOMIC_ACQUIRE) != 2) {
        // Sleep on publication, not repeated timer wakeups. The completing
        // callback takes the same gate before publishing/broadcasting, so no
        // transition can be lost between the predicate and native wait.
        checked(pthread_cond_wait(&once_changed, &once_gate));
    }
    checked(pthread_mutex_unlock(&once_gate));
}
