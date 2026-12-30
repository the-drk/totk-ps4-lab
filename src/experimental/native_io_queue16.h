// Bounded experimental async I/O queue over direct-pointer LabNativeVm16 and
// LabVmEpoch. Retains a task epoch lease from submission through completion or
// cancellation; never relies on user-space write faults during kernel reads.
#ifndef LAB_NATIVE_IO_QUEUE16_H
#define LAB_NATIVE_IO_QUEUE16_H
#include "native_vm16.h"
#include "vm_epoch.h"
#include <stddef.h>
#include <stdint.h>
typedef struct LabIoQueue16 LabIoQueue16;
typedef uint64_t LabIo16Ticket;
typedef enum {
    LAB_IO16_QUEUED,
    LAB_IO16_RUNNING,
    LAB_IO16_DONE,
    LAB_IO16_CANCELLED
} LabIo16State;
typedef struct {
    LabIo16State state;
    int64_t bytes_read; // >= 0 on positional read/EOF, -1 on denial/error/cancel
} LabIo16Status;
enum { LAB_IO16_CAPACITY = 8 };

LabIoQueue16 *lab_io16_queue_new(void);
// Opens a private read-only file handle and acquires a task lease on epoch before
// accepting the request. Returns 0 on invalid arguments, open failure, full
// queue or ticket exhaustion without mutating destination or retaining a lease.
// Do not call while holding an epoch lease or coordinator epoch (may deadlock).
// Preparation (lab_vm16_prepare_write) runs on the worker only when execution
// starts, so cancelled requests leave zero dirty bits and zero modified bytes.
LabIo16Ticket lab_io16_submit(LabIoQueue16 *queue, const char *path, uint64_t file_offset,
    LabNativeVm16 *vm, LabVmEpoch *epoch, size_t offset, uint32_t bytes);
int lab_io16_poll(LabIoQueue16 *queue, LabIo16Ticket ticket, LabIo16Status *out);
// Waits up to timeout_ns (CLOCK_MONOTONIC) for terminal state: 1 terminal,
// 0 timeout, -1 invalid ticket or arguments.
int lab_io16_wait(LabIoQueue16 *queue, LabIo16Ticket ticket, uint64_t timeout_ns, LabIo16Status *out);
// Cancels only queued requests (releases epoch lease and closes private handle);
// returns 0 for running, terminal or stale tickets.
int lab_io16_cancel(LabIoQueue16 *queue, LabIo16Ticket ticket);
int lab_io16_release(LabIoQueue16 *queue, LabIo16Ticket ticket);
// Exclusive ownership required during free: cancels queued requests, waits for
// any running request, joins worker thread and frees unconsumed slots.
void lab_io16_queue_free(LabIoQueue16 *queue);
#endif
