// Bounded host/PS4 synthetic I/O queue. Not the upstream guest scheduler.
#ifndef TOTK_LAB_IO_QUEUE_H
#define TOTK_LAB_IO_QUEUE_H
#include "lab_stream.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct LabIoQueue LabIoQueue;
typedef uint64_t LabIoTicket;
typedef enum { LAB_IO_QUEUED, LAB_IO_RUNNING, LAB_IO_DONE, LAB_IO_CANCELLED } LabIoState;
typedef struct { LabIoState state; LabStreamResult result; } LabIoStatus;
enum { LAB_IO_CAPACITY = 8 };
LabIoQueue *lab_io_queue_new(void);
// Opens a private read-only handle before accepting a request. Returns zero on
// invalid input, open failure, full queue or ticket exhaustion. No guest writes
// on rejection. Caller retains guest-memory ownership through terminal status.
LabIoTicket lab_io_submit(LabIoQueue *queue, const char *path, uint64_t file_offset,
    LabGuestMemory *memory, uint64_t guest_offset, size_t bytes);
// Descriptors are copied on successful submission; callers may immediately
// reuse their descriptor array. Same bounds/atomic commit as lab_stream_readv.
LabIoTicket lab_io_submitv(LabIoQueue *queue, const char *path, LabGuestMemory *memory,
    const LabStreamSegment *segments, size_t count);
// Output remains unchanged for invalid/stale tickets. Terminal slots remain
// occupied until released, bounding both pending requests and unconsumed results.
int lab_io_poll(LabIoQueue *queue, LabIoTicket ticket, LabIoStatus *out);
// Waits for terminal state, at most timeout_ns in the condition wait; returns
// 1 terminal, 0 timeout, -1 invalid. Mutex/scheduler latency is not hard realtime.
int lab_io_wait(LabIoQueue *queue, LabIoTicket ticket, uint64_t timeout_ns, LabIoStatus *out);
// Only queued requests can be cancelled; returns 0 for running/terminal/stale.
// Cancellation closes its private handle and guarantees no destination commit.
int lab_io_cancel(LabIoQueue *queue, LabIoTicket ticket);
int lab_io_release(LabIoQueue *queue, LabIoTicket ticket);
// Exclusive ownership required: no concurrent public API calls during free.
// Cancels queued requests, finishes any running transfer, joins worker, frees
// unconsumed results. All guest-memory lifetimes must extend until free returns.
void lab_io_queue_free(LabIoQueue *queue);
#ifdef __cplusplus
}
#endif
#endif
