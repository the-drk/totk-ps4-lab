#ifndef LAB_NATIVE_INVALIDATE16_H
#define LAB_NATIVE_INVALIDATE16_H
#include "native_vm16.h"
#include "vm_epoch.h"

// Consume sorted 4 KiB cache invalidations synchronously. Return nonzero only
// after the whole batch is accepted. A rejected batch may be delivered again.
// Do not retain the array, mutate the VM or enter the same epoch in a callback.
typedef int (*LabInvalidate16)(void *context, const uintptr_t *logical, size_t count);

// Acquires exclusive access through the supplied task epoch. Caller holds no
// lease. On failure earlier accepted batches stay reset, the rejected batch
// and remaining pages stay dirty. Returns 1 when fully drained, 0 otherwise.
int lab_native_invalidate16(LabNativeVm16 *vm, LabVmEpoch *epoch,
    LabInvalidate16 accept, void *context);
#endif
