#include "native_fs16.h"
#include "fs.h"
#include <stdlib.h>
#include <string.h>

int lab_fs16_init(LabFs16 *fs, LabNativeVm16 *vm, LabVmEpoch *epoch) {
    if (!fs || !vm || !epoch) return 0;
    GuestFn counted = hostfn_override(LAB_FS16_READ);
    GuestFn exact = hostfn_override(LAB_FS16_READ_EXACT);
    GuestFn write = hostfn_override(LAB_FS16_WRITE);
    if (!counted || !exact || !write) return 0;
    *fs = (LabFs16){vm, epoch, counted, exact, write};
    return 1;
}

void lab_fs16_thaw(const LabFs16 *fs, uint64_t address, uint64_t bytes) {
    uintptr_t base = (uintptr_t)lab_vm16_base(fs->vm);
    if (address < base || !lab_vm16_prepare_write(fs->vm, address - base, bytes)) abort();
}

static void read_guest(const LabFs16 *fs, Cpu *cpu, int counted) {
    // Counted: out, handle, offset, destination, size. Exact omits out.
    uint64_t out = arg_x(cpu, 0), handle = arg_x(cpu, counted);
    uint64_t offset = arg_x(cpu, counted + 1), dest = arg_x(cpu, counted + 2);
    uint64_t bytes = arg_x(cpu, counted + 3);
    lab_vm_epoch_enter(fs->epoch);
    uintptr_t base = (uintptr_t)lab_vm16_base(fs->vm);
    // Validate both guest outputs before either can be dirtied. The pinned
    // host reader can split the request, and cannot recover from pread errors.
    if (offset > INT64_MAX || bytes > INT64_MAX - offset ||
        (bytes && (dest < base || !lab_vm16_can_write(fs->vm, dest - base, bytes))) ||
        (counted && (out < base || out % sizeof(uint64_t) ||
                     !lab_vm16_can_write(fs->vm, out - base, sizeof(uint64_t))))) {
        ret_x(cpu, FS_R_INVALID_ARGUMENT);
        goto done;
    }

    // Host files thaw each actual syscall range. A RomFS backend may instead
    // use an ordinary copy without calling mem_thaw, so prepare it up front.
    if (bytes && romfs_handle(handle)) lab_fs16_thaw(fs, dest, bytes);
    if (counted) {
        // Stage just the scalar. An error must not write or dirty an unrelated
        // result page. Publish after the payload, even if the two alias.
        uint64_t got = 0;
        cpu->x[0] = (uintptr_t)&got;
        fs->counted(cpu);
        if (!arg_x(cpu, 0)) {
            lab_fs16_thaw(fs, out, sizeof(got));
            memcpy((void *)(uintptr_t)out, &got, sizeof(got));
        }
    } else {
        fs->exact(cpu);
    }
done:
    lab_vm_epoch_leave(fs->epoch);
}

void lab_fs16_read(const LabFs16 *fs, Cpu *cpu) { read_guest(fs, cpu, 1); }
void lab_fs16_read_exact(const LabFs16 *fs, Cpu *cpu) { read_guest(fs, cpu, 0); }

void lab_fs16_write(const LabFs16 *fs, Cpu *cpu) {
    uint64_t offset = arg_x(cpu, 1), src = arg_x(cpu, 2);
    uint64_t bytes = arg_x(cpu, 3), option = arg_x(cpu, 4);
    lab_vm_epoch_enter(fs->epoch);
    uintptr_t base = (uintptr_t)lab_vm16_base(fs->vm);
    // fs_host dereferences the optional flag *after* writing. Check it first
    // so a bad pointer cannot leave an otherwise successful write behind.
    if (offset > INT64_MAX || bytes > INT64_MAX - offset ||
        (bytes && (src < base || !lab_vm16_can_read(fs->vm, src - base, bytes))) ||
        (option && (option < base || option % sizeof(int32_t) ||
                    !lab_vm16_can_read(fs->vm, option - base, sizeof(int32_t))))) {
        ret_x(cpu, FS_R_INVALID_ARGUMENT);
    } else {
        // All readable pages are already committed. Keep them protected and
        // the mapping stable through every pwrite and any requested flush.
        fs->write(cpu);
    }
    lab_vm_epoch_leave(fs->epoch);
}
