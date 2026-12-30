// Experimental bindings for the pinned runtime's basic ReadFile and WriteFile calls.
#ifndef LAB_NATIVE_FS16_H
#define LAB_NATIVE_FS16_H
#include "host.h"
#include "native_vm16.h"
#include "vm_epoch.h"

#define LAB_FS16_READ "_ZN2nn2fs8ReadFileEPmNS0_10FileHandleElPvm"
#define LAB_FS16_READ_EXACT "_ZN2nn2fs8ReadFileENS0_10FileHandleElPvm"
#define LAB_FS16_WRITE "_ZN2nn2fs9WriteFileENS0_10FileHandleElPKvmRKNS0_11WriteOptionE"

typedef struct {
    LabNativeVm16 *vm;
    LabVmEpoch *epoch;
    GuestFn counted, exact, write;
} LabFs16;

// Resolve the original overrides before invoking guest wrappers. Keep this
// binding immutable and alive until every caller has stopped. The runtime's
// mem_thaw callback must forward these reads to lab_fs16_thaw using this binding.
int lab_fs16_init(LabFs16 *fs, LabNativeVm16 *vm, LabVmEpoch *epoch);
// Called inside the read lease. The pinned void hook cannot return an error,
// so an unexpected range or protection failure is fatal before the syscall.
void lab_fs16_thaw(const LabFs16 *fs, uint64_t address, uint64_t bytes);
// GuestFn bodies. Acquire a task lease, so callers must hold no lease or
// coordinator lock. Caller excludes close, overlapping writers and teardown.
void lab_fs16_read(const LabFs16 *fs, Cpu *cpu);
void lab_fs16_read_exact(const LabFs16 *fs, Cpu *cpu);
void lab_fs16_write(const LabFs16 *fs, Cpu *cpu);
#endif
