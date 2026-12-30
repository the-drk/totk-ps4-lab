// Original blocking implementation of the pinned reader/writer + condition API.
// Mutex backing has process lifetime. Conditions borrow live waiter storage.
#include "platform.h"
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>

typedef struct {
    pthread_mutex_t gate;
    pthread_cond_t changed;
    unsigned readers;
    unsigned waiting_writers;
    int writer;
} Lock;

// PlatCond has no destruction hook. A guest thread can disappear as soon
// as its handle closes. Keep a FIFO of stack-owned native waits, with no
// retained allocation or pointer once the final waiter is gone.
typedef struct Waiter {
    struct Waiter *next, *prev;
    pthread_cond_t native;
} Waiter;
static pthread_mutex_t queue_gate = PTHREAD_MUTEX_INITIALIZER;

static void checked(int result) { if (result != 0) abort(); }

static void monotonic_condition(pthread_cond_t *native) {
    pthread_condattr_t attributes;
    checked(pthread_condattr_init(&attributes));
    // Refuse unsupported clocks instead of confusing realtime and monotonic time.
    checked(pthread_condattr_setclock(&attributes, CLOCK_MONOTONIC));
    checked(pthread_cond_init(native, &attributes));
    checked(pthread_condattr_destroy(&attributes));
}

static Lock *lock_get(PlatMutex *mutex) {
    Lock *lock = __atomic_load_n(&mutex->p, __ATOMIC_ACQUIRE);
    if (lock) return lock;
    Lock *candidate = calloc(1, sizeof(*candidate));
    if (!candidate) abort();
    checked(pthread_mutex_init(&candidate->gate, NULL));
    monotonic_condition(&candidate->changed);
    void *expected = NULL;
    if (__atomic_compare_exchange_n(&mutex->p, &expected, candidate, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return candidate;
    checked(pthread_cond_destroy(&candidate->changed));
    checked(pthread_mutex_destroy(&candidate->gate));
    free(candidate);
    return expected;
}

// queue_gate protects the list even for signals without the public mutex.
// A NULL next pointer means the waiter has already been selected.
static void enqueue(PlatCond *condition, Waiter *node) {
    Waiter *first = condition->p;
    if (!first) {
        node->next = node->prev = node;
        condition->p = node;
    } else {
        node->next = first;
        node->prev = first->prev;
        first->prev->next = node;
        first->prev = node;
    }
}

static void unlink_waiter(PlatCond *condition, Waiter *node) {
    if (condition->p == node) condition->p = node->next == node ? NULL : node->next;
    node->prev->next = node->next;
    node->next->prev = node->prev;
    node->next = NULL;
}

void plat_mutex_init(PlatMutex *mutex) { (void)lock_get(mutex); }
void plat_cond_init(PlatCond *condition) { condition->p = NULL; }

static void exclusive_acquire(Lock *lock) {
    if (lock->waiting_writers == UINT_MAX) abort();
    ++lock->waiting_writers;
    while (lock->writer || lock->readers) checked(pthread_cond_wait(&lock->changed, &lock->gate));
    --lock->waiting_writers;
    lock->writer = 1;
}

void plat_mutex_lock(PlatMutex *mutex) {
    Lock *lock = lock_get(mutex);
    checked(pthread_mutex_lock(&lock->gate));
    exclusive_acquire(lock);
    checked(pthread_mutex_unlock(&lock->gate));
}

int plat_mutex_trylock(PlatMutex *mutex) {
    Lock *lock = lock_get(mutex);
    checked(pthread_mutex_lock(&lock->gate));
    int acquired = !lock->writer && !lock->readers && !lock->waiting_writers;
    if (acquired) lock->writer = 1;
    checked(pthread_mutex_unlock(&lock->gate));
    return acquired;
}

void plat_mutex_unlock(PlatMutex *mutex) {
    Lock *lock = lock_get(mutex);
    checked(pthread_mutex_lock(&lock->gate));
    if (!lock->writer) abort();
    lock->writer = 0;
    checked(pthread_cond_broadcast(&lock->changed));
    checked(pthread_mutex_unlock(&lock->gate));
}

void plat_mutex_lock_shared(PlatMutex *mutex) {
    Lock *lock = lock_get(mutex);
    checked(pthread_mutex_lock(&lock->gate));
    while (lock->writer || lock->waiting_writers) checked(pthread_cond_wait(&lock->changed, &lock->gate));
    if (lock->readers == UINT_MAX) abort();
    ++lock->readers;
    checked(pthread_mutex_unlock(&lock->gate));
}

int plat_mutex_trylock_shared(PlatMutex *mutex) {
    Lock *lock = lock_get(mutex);
    checked(pthread_mutex_lock(&lock->gate));
    int acquired = !lock->writer && !lock->waiting_writers;
    if (acquired) {
        if (lock->readers == UINT_MAX) abort();
        ++lock->readers;
    }
    checked(pthread_mutex_unlock(&lock->gate));
    return acquired;
}

void plat_mutex_unlock_shared(PlatMutex *mutex) {
    Lock *lock = lock_get(mutex);
    checked(pthread_mutex_lock(&lock->gate));
    if (!lock->readers) abort();
    if (--lock->readers == 0) checked(pthread_cond_broadcast(&lock->changed));
    checked(pthread_mutex_unlock(&lock->gate));
}

static int condition_wait(PlatCond *condition, PlatMutex *mutex, const struct timespec *deadline) {
    Waiter node;
    monotonic_condition(&node.native);
    checked(pthread_mutex_lock(&queue_gate));
    enqueue(condition, &node);
    // Publish before giving up exclusive ownership. No signal can pass
    // between that release and pthread_cond_wait releasing queue_gate.
    plat_mutex_unlock(mutex);
    int result = deadline ? pthread_cond_timedwait(&node.native, &queue_gate, deadline)
                          : pthread_cond_wait(&node.native, &queue_gate);
    if (result != 0 && result != ETIMEDOUT) abort();
    // A concurrent signal can select us as the deadline expires. Give that
    // selection precedence so a notification cannot disappear on timeout.
    int selected = !node.next;
    if (!selected) unlink_waiter(condition, &node);
    checked(pthread_mutex_unlock(&queue_gate));
    checked(pthread_cond_destroy(&node.native));
    plat_mutex_lock(mutex);
    return selected || result != ETIMEDOUT;
}

void plat_cond_wait(PlatCond *condition, PlatMutex *mutex) { (void)condition_wait(condition, mutex, NULL); }

int plat_cond_wait_ns(PlatCond *condition, PlatMutex *mutex, uint64_t ns) {
    struct timespec deadline;
    checked(clock_gettime(CLOCK_MONOTONIC, &deadline));
    uint64_t seconds = ns / UINT64_C(1000000000);
    // This adapter targets 64-bit time_t, as required by the PS4 toolchain.
    _Static_assert(sizeof(time_t) == 8, "64-bit time_t required");
    if (seconds > (uint64_t)INT64_MAX - (uint64_t)deadline.tv_sec - 1) abort();
    deadline.tv_sec += (time_t)seconds;
    deadline.tv_nsec += (long)(ns % UINT64_C(1000000000));
    if (deadline.tv_nsec >= 1000000000L) {
        ++deadline.tv_sec;
        deadline.tv_nsec -= 1000000000L;
    }
    return condition_wait(condition, mutex, &deadline);
}

static void notify(PlatCond *condition, int all) {
    checked(pthread_mutex_lock(&queue_gate));
    while (condition->p) {
        Waiter *node = condition->p;
        unlink_waiter(condition, node);
        checked(pthread_cond_signal(&node->native));
        if (!all) break;
    }
    checked(pthread_mutex_unlock(&queue_gate));
}

void plat_cond_signal(PlatCond *condition) { notify(condition, 0); }
void plat_cond_broadcast(PlatCond *condition) { notify(condition, 1); }
