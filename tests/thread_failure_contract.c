// Host-only native lifecycle fault injection; exercises cleanup under ASan.
#include "platform.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>

static int stage, callbacks;
int __real_pthread_mutex_init(pthread_mutex_t *, const pthread_mutexattr_t *);
int __real_pthread_cond_init(pthread_cond_t *, const pthread_condattr_t *);
int __real_pthread_attr_init(pthread_attr_t *);
int __real_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);

int __wrap_pthread_mutex_init(pthread_mutex_t *lock, const pthread_mutexattr_t *attr) {
    return stage == 1 ? EAGAIN : __real_pthread_mutex_init(lock, attr);
}
int __wrap_pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr) {
    return stage == 2 ? EAGAIN : __real_pthread_cond_init(cond, attr);
}
int __wrap_pthread_attr_init(pthread_attr_t *attr) {
    return stage == 3 ? EAGAIN : __real_pthread_attr_init(attr);
}
int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                          void *(*fn)(void *), void *arg) {
    return stage == 4 ? EAGAIN : __real_pthread_create(thread, attr, fn, arg);
}
static void callback(void *arg) { (void)arg; ++callbacks; }

int main(void) {
    int failures = 0;
    for (unsigned round = 0; round < 64; ++round) {
        for (stage = 1; stage <= 4; ++stage) {
            PlatThread *thread = plat_thread_new(callback, NULL, "injected-failure");
            if (thread) { ++failures; plat_thread_join(thread); }
            failures += plat_thread_spawn(callback, NULL, "injected-spawn", 0) != 0;
        }
        stage = 0;
        PlatThread *thread = plat_thread_new(callback, NULL, "recovery");
        if (!thread) ++failures;
        else plat_thread_join(thread);
    }
    failures += callbacks != 64;
    printf("%s thread allocation/native-init/create failure cleanup; failures=%d\n",
           failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}
