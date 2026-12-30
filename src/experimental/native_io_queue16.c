#include "native_io_queue16.h"
#include "platform.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>

typedef struct {
    LabIo16Ticket ticket;
    PlatFile *file;
    LabNativeVm16 *vm;
    LabVmEpoch *epoch;
    uint64_t file_offset;
    size_t offset;
    uint32_t bytes;
    LabIo16Status status;
} Request;

struct LabIoQueue16 {
    pthread_mutex_t lock;
    pthread_cond_t changed;
    pthread_t worker;
    Request slots[LAB_IO16_CAPACITY];
    LabIo16Ticket next;
    int closing;
};

static void checked(int rc) { if (rc) abort(); }

static int terminal(const Request *r) {
    return r->status.state == LAB_IO16_DONE || r->status.state == LAB_IO16_CANCELLED;
}

static Request *find(LabIoQueue16 *q, LabIo16Ticket ticket) {
    if (!ticket) return NULL;
    for (size_t i = 0; i < LAB_IO16_CAPACITY; ++i)
        if (q->slots[i].ticket == ticket) return &q->slots[i];
    return NULL;
}

static void *run(void *raw) {
    LabIoQueue16 *q = raw;
    checked(pthread_mutex_lock(&q->lock));
    for (;;) {
        Request *next = NULL;
        for (size_t i = 0; i < LAB_IO16_CAPACITY; ++i) {
            Request *r = &q->slots[i];
            if (r->ticket && r->status.state == LAB_IO16_QUEUED
                && (!next || r->ticket < next->ticket)) next = r;
        }
        if (!next) {
            if (q->closing) break;
            checked(pthread_cond_wait(&q->changed, &q->lock));
            continue;
        }
        next->status.state = LAB_IO16_RUNNING;
        PlatFile *file = next->file;
        LabNativeVm16 *vm = next->vm;
        LabVmEpoch *epoch = next->epoch;
        uint64_t file_offset = next->file_offset;
        size_t offset = next->offset;
        uint32_t bytes = next->bytes;
        checked(pthread_cond_broadcast(&q->changed));
        checked(pthread_mutex_unlock(&q->lock));
        int64_t result = -1;
        if (lab_vm16_prepare_write(vm, offset, bytes))
            result = plat_file_pread(file, (unsigned char *)lab_vm16_base(vm) + offset,
                bytes, file_offset);
        plat_file_close(file);
        lab_vm_epoch_leave(epoch);
        checked(pthread_mutex_lock(&q->lock));
        next->file = NULL;
        next->epoch = NULL;
        next->status = (LabIo16Status){LAB_IO16_DONE, result};
        checked(pthread_cond_broadcast(&q->changed));
    }
    checked(pthread_mutex_unlock(&q->lock));
    return NULL;
}

LabIoQueue16 *lab_io16_queue_new(void) {
    LabIoQueue16 *q = calloc(1, sizeof(*q));
    if (!q) return NULL;
    if (pthread_mutex_init(&q->lock, NULL)) { free(q); return NULL; }
    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr)) goto failed_mutex;
    int rc = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    if (!rc) rc = pthread_cond_init(&q->changed, &attr);
    checked(pthread_condattr_destroy(&attr));
    if (rc) goto failed_mutex;
    pthread_attr_t thread_attr;
    if (pthread_attr_init(&thread_attr)) goto failed_condition;
    rc = pthread_attr_setstacksize(&thread_attr, PLAT_STACK_DEFAULT);
    if (!rc) rc = pthread_create(&q->worker, &thread_attr, run, q);
    checked(pthread_attr_destroy(&thread_attr));
    if (rc) goto failed_condition;
    return q;
failed_condition:
    checked(pthread_cond_destroy(&q->changed));
failed_mutex:
    checked(pthread_mutex_destroy(&q->lock));
    free(q);
    return NULL;
}

LabIo16Ticket lab_io16_submit(LabIoQueue16 *q, const char *path, uint64_t file_offset,
    LabNativeVm16 *vm, LabVmEpoch *epoch, size_t offset, uint32_t bytes) {
    if (!q || !path || !vm || !epoch || !bytes || file_offset > INT64_MAX
        || bytes > (uint64_t)INT64_MAX - file_offset) return 0;
    PlatFile *file = plat_file_open(path);
    if (!file) return 0;
    // Acquire the task lease outside q->lock so a closed coordinator epoch
    // never blocks while another thread waits on q->lock to complete work.
    lab_vm_epoch_enter(epoch);
    checked(pthread_mutex_lock(&q->lock));
    Request *slot = NULL;
    for (size_t i = 0; i < LAB_IO16_CAPACITY; ++i)
        if (!q->slots[i].ticket) { slot = &q->slots[i]; break; }
    LabIo16Ticket ticket = 0;
    if (slot && !q->closing && q->next != UINT64_MAX) {
        ticket = ++q->next;
        slot->ticket = ticket;
        slot->file = file;
        slot->vm = vm;
        slot->epoch = epoch;
        slot->file_offset = file_offset;
        slot->offset = offset;
        slot->bytes = bytes;
        slot->status = (LabIo16Status){LAB_IO16_QUEUED, -1};
        checked(pthread_cond_broadcast(&q->changed));
    }
    checked(pthread_mutex_unlock(&q->lock));
    if (!ticket) {
        lab_vm_epoch_leave(epoch);
        plat_file_close(file);
    }
    return ticket;
}

int lab_io16_poll(LabIoQueue16 *q, LabIo16Ticket ticket, LabIo16Status *out) {
    if (!q || !out) return 0;
    checked(pthread_mutex_lock(&q->lock));
    Request *r = find(q, ticket);
    if (r) *out = r->status;
    checked(pthread_mutex_unlock(&q->lock));
    return r != NULL;
}

int lab_io16_wait(LabIoQueue16 *q, LabIo16Ticket ticket, uint64_t timeout_ns, LabIo16Status *out) {
    if (!q || !out) return -1;
    struct timespec deadline;
    checked(clock_gettime(CLOCK_MONOTONIC, &deadline));
    _Static_assert(sizeof(time_t) == 8, "64-bit time required");
    uint64_t seconds = timeout_ns / UINT64_C(1000000000);
    if (seconds > (uint64_t)INT64_MAX - (uint64_t)deadline.tv_sec - 1) return -1;
    deadline.tv_sec += (time_t)seconds;
    deadline.tv_nsec += (long)(timeout_ns % UINT64_C(1000000000));
    if (deadline.tv_nsec >= 1000000000L) { ++deadline.tv_sec; deadline.tv_nsec -= 1000000000L; }
    checked(pthread_mutex_lock(&q->lock));
    Request *r;
    int rc = 0, result = -1;
    while ((r = find(q, ticket)) && !terminal(r) && rc != ETIMEDOUT) {
        rc = pthread_cond_timedwait(&q->changed, &q->lock, &deadline);
        if (rc && rc != ETIMEDOUT) abort();
    }
    if (r) {
        result = terminal(r) ? 1 : 0;
        if (result) *out = r->status;
    }
    checked(pthread_mutex_unlock(&q->lock));
    return result;
}

static void cancel(Request *r) {
    plat_file_close(r->file);
    // Lock order: q->lock -> epoch->gate (lab_vm_epoch_leave is non-blocking).
    lab_vm_epoch_leave(r->epoch);
    r->file = NULL;
    r->epoch = NULL;
    r->status = (LabIo16Status){LAB_IO16_CANCELLED, -1};
}

int lab_io16_cancel(LabIoQueue16 *q, LabIo16Ticket ticket) {
    if (!q) return 0;
    checked(pthread_mutex_lock(&q->lock));
    Request *r = find(q, ticket);
    int ok = r && r->status.state == LAB_IO16_QUEUED;
    if (ok) { cancel(r); checked(pthread_cond_broadcast(&q->changed)); }
    checked(pthread_mutex_unlock(&q->lock));
    return ok;
}

int lab_io16_release(LabIoQueue16 *q, LabIo16Ticket ticket) {
    if (!q) return 0;
    checked(pthread_mutex_lock(&q->lock));
    Request *r = find(q, ticket);
    int ok = r && terminal(r);
    if (ok) *r = (Request){0};
    checked(pthread_cond_broadcast(&q->changed));
    checked(pthread_mutex_unlock(&q->lock));
    return ok;
}

void lab_io16_queue_free(LabIoQueue16 *q) {
    if (!q) return;
    checked(pthread_mutex_lock(&q->lock));
    q->closing = 1;
    for (size_t i = 0; i < LAB_IO16_CAPACITY; ++i)
        if (q->slots[i].ticket && q->slots[i].status.state == LAB_IO16_QUEUED) cancel(&q->slots[i]);
    checked(pthread_cond_broadcast(&q->changed));
    checked(pthread_mutex_unlock(&q->lock));
    checked(pthread_join(q->worker, NULL));
    checked(pthread_cond_destroy(&q->changed));
    checked(pthread_mutex_destroy(&q->lock));
    free(q);
}
