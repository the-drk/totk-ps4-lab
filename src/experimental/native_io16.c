#include "native_io16.h"

int64_t lab_native_io16_read(PlatFile *file, uint64_t file_offset,
    LabNativeVm16 *vm, LabVmEpoch *epoch, size_t offset, uint32_t bytes) {
    if (!file || !vm || !epoch || !bytes || file_offset > INT64_MAX
        || bytes > (uint64_t)INT64_MAX - file_offset) return -1;
    lab_vm_epoch_enter(epoch);
    int64_t result = -1;
    if (lab_vm16_prepare_write(vm, offset, bytes))
        result = plat_file_pread(file, (unsigned char *)lab_vm16_base(vm) + offset,
            bytes, file_offset);
    lab_vm_epoch_leave(epoch);
    return result;
}
