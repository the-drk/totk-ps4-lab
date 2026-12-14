#ifndef LAB_NATIVE_IO16_H
#define LAB_NATIVE_IO16_H
#include "platform.h"
#include "native_vm16.h"
#include "vm_epoch.h"
// Explicit native-memory positional read. Holds a task lease through the native
// syscall's completion; caller owns file/vm/epoch lifetimes and excludes close.
// Validates/prepares the entire destination before IO. One positional read:
// short reads and EOF are returned unchanged, -1 indicates rejection/IO error.
// Preparation conservatively dirties the whole requested range even on failure.
// Not transactional: a short/erroring native read may leave modified bytes.
// Acquires its own lease: do not call with a lease or coordinator epoch held;
// nested admission can deadlock against a coordinator waiting for the outer task.
int64_t lab_native_io16_read(PlatFile *file, uint64_t file_offset,
    LabNativeVm16 *vm, LabVmEpoch *epoch, size_t offset, uint32_t bytes);
#endif
