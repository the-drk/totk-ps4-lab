// Constructor rollback and handle balance under deterministic native failures.
#include "platform/lab_io_queue.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static int stage, live_mutexes, live_conditions, live_condattrs, live_threadattrs;
static int files_opened, files_closed, fail_open;
void *__real_calloc(size_t, size_t);
void *__wrap_calloc(size_t n, size_t bytes) {
    if (stage == 1) return NULL;
    return __real_calloc(n, bytes);
}
int __real_pthread_mutex_init(pthread_mutex_t *, const pthread_mutexattr_t *);
int __wrap_pthread_mutex_init(pthread_mutex_t *p, const pthread_mutexattr_t *a) {
    if (stage == 2) return EAGAIN;
    int rc = __real_pthread_mutex_init(p, a); if (!rc) ++live_mutexes; return rc;
}
int __real_pthread_mutex_destroy(pthread_mutex_t *);
int __wrap_pthread_mutex_destroy(pthread_mutex_t *p) {
    int rc = __real_pthread_mutex_destroy(p); if (!rc) --live_mutexes; return rc;
}
int __real_pthread_condattr_init(pthread_condattr_t *);
int __wrap_pthread_condattr_init(pthread_condattr_t *p) {
    if (stage == 3) return EAGAIN;
    int rc = __real_pthread_condattr_init(p); if (!rc) ++live_condattrs; return rc;
}
int __real_pthread_condattr_setclock(pthread_condattr_t *, clockid_t);
int __wrap_pthread_condattr_setclock(pthread_condattr_t *p, clockid_t clock) {
    return stage == 4 ? EINVAL : __real_pthread_condattr_setclock(p, clock);
}
int __real_pthread_condattr_destroy(pthread_condattr_t *);
int __wrap_pthread_condattr_destroy(pthread_condattr_t *p) {
    int rc = __real_pthread_condattr_destroy(p); if (!rc) --live_condattrs; return rc;
}
int __real_pthread_cond_init(pthread_cond_t *, const pthread_condattr_t *);
int __wrap_pthread_cond_init(pthread_cond_t *p, const pthread_condattr_t *a) {
    if (stage == 5) return EAGAIN;
    int rc = __real_pthread_cond_init(p, a); if (!rc) ++live_conditions; return rc;
}
int __real_pthread_cond_destroy(pthread_cond_t *);
int __wrap_pthread_cond_destroy(pthread_cond_t *p) {
    int rc = __real_pthread_cond_destroy(p); if (!rc) --live_conditions; return rc;
}
int __real_pthread_attr_init(pthread_attr_t *);
int __wrap_pthread_attr_init(pthread_attr_t *p) {
    if (stage == 6) return EAGAIN;
    // TSan's native thread startup also calls attr init/destroy through these
    // wrappers. Account atomically rather than racing the constructor thread.
    int rc = __real_pthread_attr_init(p);
    if (!rc) __atomic_add_fetch(&live_threadattrs, 1, __ATOMIC_SEQ_CST);
    return rc;
}
int __real_pthread_attr_setstacksize(pthread_attr_t *, size_t);
int __wrap_pthread_attr_setstacksize(pthread_attr_t *p, size_t bytes) {
    return stage == 7 ? EINVAL : __real_pthread_attr_setstacksize(p, bytes);
}
int __real_pthread_attr_destroy(pthread_attr_t *);
int __wrap_pthread_attr_destroy(pthread_attr_t *p) {
    int rc = __real_pthread_attr_destroy(p);
    if (!rc) __atomic_sub_fetch(&live_threadattrs, 1, __ATOMIC_SEQ_CST);
    return rc;
}
int __real_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int __wrap_pthread_create(pthread_t *p, const pthread_attr_t *a, void *(*fn)(void *), void *arg) {
    return stage == 8 ? EAGAIN : __real_pthread_create(p, a, fn, arg);
}
PlatFile *__real_plat_file_open(const char *);
PlatFile *__wrap_plat_file_open(const char *path) {
    if (fail_open) return NULL;
    PlatFile *file = __real_plat_file_open(path); if (file) ++files_opened; return file;
}
void __real_plat_file_close(PlatFile *);
void __wrap_plat_file_close(PlatFile *file) {
    if (file) __atomic_add_fetch(&files_closed, 1, __ATOMIC_SEQ_CST);
    __real_plat_file_close(file);
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    for (stage = 1; stage <= 8; ++stage) {
        REQUIRE(!lab_io_queue_new());
        REQUIRE(!live_mutexes && !live_conditions && !live_condattrs
            && !__atomic_load_n(&live_threadattrs, __ATOMIC_SEQ_CST));
    }
    stage = 0;
    char path[] = "/tmp/totk-queue-fault-XXXXXX";
    int fd = mkstemp(path);
    REQUIRE(fd >= 0 && write(fd, "synthetic", 9) == 9 && !close(fd));
    LabGuestMemory *memory = lab_guest_new(16384);
    REQUIRE(memory && lab_guest_protect(memory, 0, 16384, LAB_GUEST_RW));
    // Ignore guest-memory native mutex in the queue constructor accounting.
    int baseline = live_mutexes;
    for (unsigned cycle = 0; cycle < 100; ++cycle) {
        LabIoQueue *q = lab_io_queue_new(); REQUIRE(q);
        fail_open = 1;
        REQUIRE(!lab_io_submit(q, path, 0, memory, 0, 1));
        fail_open = 0;
        LabIoTicket tickets[LAB_IO_CAPACITY];
        for (unsigned i = 0; i < LAB_IO_CAPACITY; ++i) {
            tickets[i] = lab_io_submit(q, path, 0, memory, 0, 9); REQUIRE(tickets[i]);
        }
        REQUIRE(!lab_io_submit(q, path, 0, memory, 0, 9));
        // Mix successful cancellation, completed unconsumed results, and queued
        // shutdown; every accepted/rejected open must close exactly once.
        (void)lab_io_cancel(q, tickets[7]);
        LabIoStatus status;
        REQUIRE(lab_io_wait(q, tickets[0], UINT64_C(10000000000), &status) == 1);
        REQUIRE(status.state == LAB_IO_DONE && status.result == LAB_STREAM_OK);
        lab_io_queue_free(q);
        REQUIRE(files_opened == __atomic_load_n(&files_closed, __ATOMIC_SEQ_CST));
        REQUIRE(live_mutexes == baseline && !live_conditions && !live_condattrs
            && !__atomic_load_n(&live_threadattrs, __ATOMIC_SEQ_CST));
    }
    REQUIRE(lab_guest_free(memory) && !live_mutexes && !unlink(path));
    puts("PASS eight constructor failure stages and 100 full-queue teardown/handle-balance cycles");
    return 0;
}
