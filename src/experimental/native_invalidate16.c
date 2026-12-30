#include "native_invalidate16.h"
#include "native_dirty16.h"
#include <stdlib.h>

int lab_native_invalidate16(LabNativeVm16 *vm, LabVmEpoch *epoch,
    LabInvalidate16 accept, void *context) {
    if (!vm || !epoch || !accept) return 0;
    enum { BATCH = 16, LOGICAL = BATCH * (LAB_VM16_PAGE / 4096) };
    uintptr_t native[BATCH], logical[LOGICAL];
    int success = 0;
    lab_vm_epoch_begin(epoch);
    uintptr_t base = (uintptr_t)lab_vm16_base(vm);
    size_t bytes = lab_vm16_size(vm);
    size_t offset = 0;
    while (offset < bytes) {
        uint64_t count = lab_vm16_written(vm, offset, bytes - offset, native, BATCH, 0);
        if (count > BATCH) goto done;
        if (!count) break;
        uint64_t expanded = lab_native_dirty16_expand(native, count, base, bytes, logical, LOGICAL);
        if (expanded != count * (LAB_VM16_PAGE / 4096) || !accept(context, logical, expanded))
            goto done;
        // Under exclusive ownership the same range must report the same pages.
        size_t first = native[0] - base;
        offset = native[count - 1] - base + LAB_VM16_PAGE;
        if (lab_vm16_written(vm, first, offset - first, native, count, 1) != count) abort();
    }
    success = 1;
done:
    lab_vm_epoch_end(epoch);
    return success;
}
