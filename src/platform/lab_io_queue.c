#include "lab_io_queue.h"
#include "lab_vm.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>

typedef struct {
    LabIoTicket ticket;
    PlatFile *file;
    LabGuestMemory *memory;
    LabStreamSegment segments[LAB_GUEST_MAX_SEGMENTS];
    size_t count;
    LabIoStatus status;
} Request;
struct LabIoQueue {
    pthread_mutex_t lock;
    pthread_cond_t changed;
    pthread_t worker;
    Request slots[LAB_IO_CAPACITY];
    LabIoTicket next;
    int closing;
};
static void checked(int rc) { if (rc) abort(); }
static int terminal(const Request *r) {
    return r->status.state == LAB_IO_DONE || r->status.state == LAB_IO_CANCELLED;
}
static Request *find(LabIoQueue *q, LabIoTicket ticket) {
    if (!ticket) return NULL;
    for (size_t i = 0; i < LAB_IO_CAPACITY; ++i)
        if (q->slots[i].ticket == ticket) return &q->slots[i];
    return NULL;
}
static void *run(void *raw) {
    LabIoQueue *q = raw;
    checked(pthread_mutex_lock(&q->lock));
    for (;;) {
        Request *next = NULL;
        for (size_t i = 0; i < LAB_IO_CAPACITY; ++i) {
            Request *r = &q->slots[i];
            if (r->ticket && r->status.state == LAB_IO_QUEUED
                && (!next || r->ticket < next->ticket)) next = r;
        }
        if (!next) {
            if (q->closing) break;
            checked(pthread_cond_wait(&q->changed, &q->lock));
            continue;
        }
        next->status.state = LAB_IO_RUNNING;
        checked(pthread_cond_broadcast(&q->changed));
        checked(pthread_mutex_unlock(&q->lock));
        LabStreamResult result;
        if (next->count == 1) {
            const LabStreamSegment *r = &next->segments[0];
            result = lab_stream_read(next->file, r->file_offset, next->memory, r->guest_offset, r->bytes);
        } else result = lab_stream_readv(next->file, next->memory, next->segments, next->count);
        plat_file_close(next->file);
        checked(pthread_mutex_lock(&q->lock));
        next->file = NULL;
        next->status = (LabIoStatus){LAB_IO_DONE, result};
        checked(pthread_cond_broadcast(&q->changed));
    }
    checked(pthread_mutex_unlock(&q->lock));
    return NULL;
}
LabIoQueue *lab_io_queue_new(void) {
    LabIoQueue *q = calloc(1, sizeof(*q));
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
LabIoTicket lab_io_submit(LabIoQueue *q, const char *path, uint64_t file_offset,
    LabGuestMemory *memory, uint64_t guest_offset, size_t bytes) {
    LabStreamSegment segment = {file_offset, guest_offset, bytes};
    return lab_io_submitv(q, path, memory, &segment, 1);
}
LabIoTicket lab_io_submitv(LabIoQueue *q, const char *path, LabGuestMemory *memory,
    const LabStreamSegment *segments, size_t count) {
    if (!q || !memory || !segments || !count || count > LAB_GUEST_MAX_SEGMENTS) return 0;
    LabStreamSegment requests[LAB_GUEST_MAX_SEGMENTS];
    size_t total = 0;
    for (size_t i = 0; i < count; ++i) {
        requests[i] = segments[i];
        const LabStreamSegment *r = &requests[i];
        if (!r->bytes || r->bytes > LAB_VM_MAX_BYTES - total || r->file_offset > INT64_MAX
            || r->bytes > (uint64_t)INT64_MAX - r->file_offset
            || r->guest_offset > UINT64_MAX - r->bytes) return 0;
        total += r->bytes;
    }
    PlatFile *file = plat_file_open(path);
    if (!file) return 0;
    checked(pthread_mutex_lock(&q->lock));
    Request *slot = NULL;
    for (size_t i = 0; i < LAB_IO_CAPACITY; ++i)
        if (!q->slots[i].ticket) { slot = &q->slots[i]; break; }
    LabIoTicket ticket = 0;
    if (slot && !q->closing && q->next != UINT64_MAX) {
        ticket = ++q->next;
        slot->ticket = ticket;
        slot->file = file;
        slot->memory = memory;
        slot->count = count;
        for (size_t i = 0; i < count; ++i) slot->segments[i] = requests[i];
        slot->status = (LabIoStatus){LAB_IO_QUEUED, LAB_STREAM_OK};
        checked(pthread_cond_broadcast(&q->changed));
    }
    checked(pthread_mutex_unlock(&q->lock));
    if (!ticket) plat_file_close(file);
    return ticket;
}
int lab_io_poll(LabIoQueue *q, LabIoTicket ticket, LabIoStatus *out) {
    if (!q || !out) return 0;
    checked(pthread_mutex_lock(&q->lock));
    Request *r = find(q, ticket);
    if (r) *out = r->status;
    checked(pthread_mutex_unlock(&q->lock));
    return r != NULL;
}
int lab_io_wait(LabIoQueue *q, LabIoTicket ticket, uint64_t timeout_ns, LabIoStatus *out) {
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
    r->file = NULL;
    r->status = (LabIoStatus){LAB_IO_CANCELLED, LAB_STREAM_OK};
}
int lab_io_cancel(LabIoQueue *q, LabIoTicket ticket) {
    if (!q) return 0;
    checked(pthread_mutex_lock(&q->lock));
    Request *r = find(q, ticket);
    int ok = r && r->status.state == LAB_IO_QUEUED;
    if (ok) { cancel(r); checked(pthread_cond_broadcast(&q->changed)); }
    checked(pthread_mutex_unlock(&q->lock));
    return ok;
}
int lab_io_release(LabIoQueue *q, LabIoTicket ticket) {
    if (!q) return 0;
    checked(pthread_mutex_lock(&q->lock));
    Request *r = find(q, ticket);
    int ok = r && terminal(r);
    if (ok) *r = (Request){0};
    checked(pthread_cond_broadcast(&q->changed));
    checked(pthread_mutex_unlock(&q->lock));
    return ok;
}
void lab_io_queue_free(LabIoQueue *q) {
    if (!q) return;
    checked(pthread_mutex_lock(&q->lock));
    q->closing = 1;
    for (size_t i = 0; i < LAB_IO_CAPACITY; ++i)
        if (q->slots[i].ticket && q->slots[i].status.state == LAB_IO_QUEUED) cancel(&q->slots[i]);
    checked(pthread_cond_broadcast(&q->changed));
    checked(pthread_mutex_unlock(&q->lock));
    checked(pthread_join(q->worker, NULL));
    checked(pthread_cond_destroy(&q->changed));
    checked(pthread_mutex_destroy(&q->lock));
    free(q);
}
