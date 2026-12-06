// Original recursive-lock adapter. Private storage lives for the process;
// the pinned API has no destroy operation. Do not mix its embedded m with the
// ordinary PlatMutex API or inspect owner/depth (native ownership is authoritative).
#include "platform.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>

typedef struct { pthread_mutex_t native; } RecursiveLock;
static void checked(int rc) { if (rc) abort(); }
static RecursiveLock *get(PlatRMutex *mutex) {
    RecursiveLock *lock = __atomic_load_n(&mutex->m.p, __ATOMIC_ACQUIRE);
    if (lock) return lock;
    RecursiveLock *candidate = malloc(sizeof(*candidate));
    if (!candidate) abort();
    pthread_mutexattr_t attr;
    checked(pthread_mutexattr_init(&attr));
    checked(pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE));
    checked(pthread_mutex_init(&candidate->native, &attr));
    checked(pthread_mutexattr_destroy(&attr));
    void *expected = NULL;
    if (__atomic_compare_exchange_n(&mutex->m.p, &expected, candidate, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return candidate;
    checked(pthread_mutex_destroy(&candidate->native));
    free(candidate);
    return expected;
}
void plat_rmutex_lock(PlatRMutex *mutex) { checked(pthread_mutex_lock(&get(mutex)->native)); }
int plat_rmutex_trylock(PlatRMutex *mutex) {
    int rc = pthread_mutex_trylock(&get(mutex)->native);
    if (rc && rc != EBUSY && rc != EAGAIN) abort();
    return rc == 0;
}
void plat_rmutex_unlock(PlatRMutex *mutex) { checked(pthread_mutex_unlock(&get(mutex)->native)); }
