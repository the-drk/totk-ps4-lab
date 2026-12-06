// No deliberate faults, executable memory, fixed addresses or game bytes.
#include "platform/lab_vm.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int check(int ok, const char *name) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    return !ok;
}

int main(void) {
    int failures = 0;
    failures += check(!lab_vm_new(0) && !lab_vm_new(4096)
        && !lab_vm_new(SIZE_MAX) && !lab_vm_new(LAB_VM_MAX_BYTES + 16384),
        "VM rejects zero, sub-granule, overflow and over-budget requests");
    LabVm *region = lab_vm_new(LAB_VM_MAX_BYTES);
    if (!region) return 1;
    const size_t granule = lab_vm_granule(region);
    unsigned char *base = lab_vm_base(region);
    LabVmPermission permission = LAB_VM_RW;
    failures += check(base && granule >= 16384 && lab_vm_size(region) == LAB_VM_MAX_BYTES,
                      "VM bounded reservation and protection granule");
    failures += check(lab_vm_query(region, 0, &permission) && permission == LAB_VM_NONE,
                      "VM initially inaccessible bookkeeping");
    failures += check(!lab_vm_protect(region, 4096, 4096, LAB_VM_RW)
        && !lab_vm_protect(region, 0, 0, LAB_VM_RW)
        && !lab_vm_protect(region, 0, SIZE_MAX, LAB_VM_RW)
        && !lab_vm_protect(region, LAB_VM_MAX_BYTES, granule, LAB_VM_RW)
        && !lab_vm_protect(region, 0, granule, (LabVmPermission)99),
        "VM rejects partial-page widening and invalid ranges/states");
    failures += check(lab_vm_query(region, 0, &permission) && permission == LAB_VM_NONE,
                      "VM invalid requests preserve bookkeeping");
    int cycles_ok = 1;
    for (unsigned round = 0; round < 16; ++round) {
        for (size_t offset = 0; offset < LAB_VM_MAX_BYTES; offset += granule) {
            if (!lab_vm_protect(region, offset, granule, LAB_VM_RW)) { cycles_ok = 0; break; }
            memset(base + offset, (int)(round + 1), granule);
            if (!lab_vm_protect(region, offset, granule, LAB_VM_READ)) { cycles_ok = 0; break; }
            cycles_ok &= base[offset] == round + 1 && base[offset + granule - 1] == round + 1;
            cycles_ok &= lab_vm_query(region, offset + granule - 1, &permission)
                         && permission == LAB_VM_READ;
            if (!lab_vm_protect(region, offset, granule, LAB_VM_NONE)) { cycles_ok = 0; break; }
        }
        if (!cycles_ok) break;
    }
    failures += check(cycles_ok, "VM 16 full-range RW/read/none cycles with boundary readback");
    failures += check(!lab_vm_query(region, LAB_VM_MAX_BYTES, &permission)
        && !lab_vm_query(region, 0, NULL), "VM rejects invalid queries");
    failures += check(lab_vm_free(region), "VM releases reservation");
    failures += check(lab_vm_free(NULL) && !lab_vm_base(NULL) && !lab_vm_size(NULL)
        && !lab_vm_granule(NULL) && !lab_vm_protect(NULL, 0, 16384, LAB_VM_RW),
        "VM null ownership handling");
    return failures != 0;
}
