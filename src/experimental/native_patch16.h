// Explicit native-page protected write transaction over LabNativeVm16 and
// LabVmEpoch. Preserves neighboring permissions and excludes concurrent readers.
#ifndef LAB_NATIVE_PATCH16_H
#define LAB_NATIVE_PATCH16_H
#include "native_vm16.h"
#include "vm_epoch.h"
#include <stddef.h>

typedef struct {
    size_t offset;
    const void *data;
    size_t bytes;
} LabPatch16Span;

// Acquires exclusive quiescence (lab_vm_epoch_begin) around the batch,
// validates all intersecting native pages as committed (LAB_VM16_READ or
// LAB_VM16_RW, never LAB_VM16_NONE or LAB_VM16_RESERVED), opens READ pages to
// RW, writes every span, and reseals READ pages before releasing readers.
// Empty batches succeed. Validation or open failure leaves bytes and
// permissions unchanged. Failure to reseal aborts while admission stays closed.
// Do not call while holding an epoch lease or an outer coordinator epoch.
int lab_patch16_apply(LabNativeVm16 *vm, LabVmEpoch *epoch,
    const LabPatch16Span *spans, size_t count);
#endif
