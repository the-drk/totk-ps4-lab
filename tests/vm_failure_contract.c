// Host-only linker fault injection: failures without accessing forbidden pages.
#include "platform/lab_vm.h"
#include <errno.h>
#include <stdio.h>
#include <sys/mman.h>

static int fail_protect, fail_unmap;
int __real_mprotect(void *address, size_t bytes, int protection);
int __real_munmap(void *address, size_t bytes);
int __wrap_mprotect(void *address, size_t bytes, int protection) {
    if (fail_protect) { errno = ENOMEM; return -1; }
    return __real_mprotect(address, bytes, protection);
}
int __wrap_munmap(void *address, size_t bytes) {
    if (fail_unmap) { errno = EBUSY; return -1; }
    return __real_munmap(address, bytes);
}

int main(void) {
    int failures = 0;
    LabVm *region = lab_vm_new(65536);
    if (!region) return 1;
    const size_t granule = lab_vm_granule(region);
    LabVmPermission state;
    fail_protect = 1;
    failures += lab_vm_protect(region, 0, granule, LAB_VM_RW) != 0;
    failures += !lab_vm_query(region, 0, &state) || state != LAB_VM_NONE;
    fail_protect = 0;
    failures += !lab_vm_protect(region, 0, granule, LAB_VM_RW);
    unsigned char *memory = lab_vm_base(region);
    memory[0] = 0x5a;
    fail_protect = 1;
    failures += lab_vm_protect(region, 0, granule, LAB_VM_READ) != 0;
    failures += !lab_vm_query(region, 0, &state) || state != LAB_VM_RW;
    failures += memory[0] != 0x5a;
    fail_protect = 0;
    fail_unmap = 1;
    failures += lab_vm_free(region) != 0;
    failures += lab_vm_base(region) != memory || lab_vm_size(region) != 65536;
    failures += !lab_vm_query(region, 0, &state) || state != LAB_VM_RW;
    fail_unmap = 0;
    failures += !lab_vm_free(region);
    printf("%s VM injected protect/unmap failures preserve ownership; failures=%d\n",
           failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}
