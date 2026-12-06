// Isolated fail-closed misuse/initialization tests, host subprocesses only.
#include "platform.h"
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

static int stage;
static PlatRMutex mutex = PLAT_RMUTEX_INIT;
void *__real_malloc(size_t);
void *__wrap_malloc(size_t n) { return stage == 1 ? NULL : __real_malloc(n); }
int __real_pthread_mutexattr_init(pthread_mutexattr_t *);
int __wrap_pthread_mutexattr_init(pthread_mutexattr_t *attr) {
    return stage == 2 ? EAGAIN : __real_pthread_mutexattr_init(attr);
}
int __real_pthread_mutexattr_settype(pthread_mutexattr_t *, int);
int __wrap_pthread_mutexattr_settype(pthread_mutexattr_t *attr, int type) {
    return stage == 3 ? EINVAL : __real_pthread_mutexattr_settype(attr, type);
}
int __real_pthread_mutex_init(pthread_mutex_t *, const pthread_mutexattr_t *);
int __wrap_pthread_mutex_init(pthread_mutex_t *p, const pthread_mutexattr_t *attr) {
    return stage == 4 ? EAGAIN : __real_pthread_mutex_init(p, attr);
}
static void *wrong_owner(void *raw) { (void)raw; plat_rmutex_unlock(&mutex); return NULL; }
static void child(int mode) {
    struct rlimit no_core = {0, 0};
    if (setrlimit(RLIMIT_CORE, &no_core)) _exit(90);
    if (mode <= 4) { stage = mode; plat_rmutex_lock(&mutex); }
    else if (mode == 5) plat_rmutex_unlock(&mutex);
    else if (mode == 6) {
        plat_rmutex_lock(&mutex); plat_rmutex_unlock(&mutex); plat_rmutex_unlock(&mutex);
    } else {
        plat_rmutex_lock(&mutex);
        pthread_t thread;
        if (pthread_create(&thread, NULL, wrong_owner, NULL) || pthread_join(thread, NULL)) _exit(91);
    }
    _exit(92); // Unexpected success must never satisfy the negative control.
}
int main(void) {
    for (int mode = 1; mode <= 7; ++mode) {
        pid_t pid = fork();
        if (pid < 0) return 1;
        if (!pid) child(mode);
        int status = 0;
        if (waitpid(pid, &status, 0) != pid || !WIFSIGNALED(status) || WTERMSIG(status) != SIGABRT) {
            fprintf(stderr, "FAIL recursive negative control %d status=%d\n", mode, status);
            return 1;
        }
    }
    puts("PASS recursive mutex fail-closed: four initialization faults, unowned/double/wrong-owner unlock");
    return 0;
}
