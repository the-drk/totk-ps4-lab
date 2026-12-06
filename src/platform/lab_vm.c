#include "lab_vm.h"
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

struct LabVm {
    void *base;
    size_t bytes, granule;
    LabVmPermission permissions[LAB_VM_MAX_BYTES / 16384];
};

LabVm *lab_vm_new(size_t bytes) {
    long native = sysconf(_SC_PAGESIZE);
    if (native <= 0) return NULL;
    size_t granule = (size_t)native;
    if ((granule & (granule - 1)) || granule > LAB_VM_MAX_BYTES) return NULL;
    if (granule < 16384) granule = 16384;
    if (!bytes || bytes > LAB_VM_MAX_BYTES || bytes % granule) return NULL;
    LabVm *region = calloc(1, sizeof(*region));
    if (!region) return NULL;
    void *base = mmap(NULL, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) { free(region); return NULL; }
    region->base = base;
    region->bytes = bytes;
    region->granule = granule;
    return region;
}

void *lab_vm_base(const LabVm *region) { return region ? region->base : NULL; }
size_t lab_vm_size(const LabVm *region) { return region ? region->bytes : 0; }
size_t lab_vm_granule(const LabVm *region) { return region ? region->granule : 0; }

int lab_vm_protect(LabVm *region, size_t offset, size_t bytes, LabVmPermission permission) {
    if (!region || !bytes || offset % region->granule || bytes % region->granule
        || offset >= region->bytes || bytes > region->bytes - offset) return 0;
    int native;
    switch (permission) {
    case LAB_VM_NONE: native = PROT_NONE; break;
    case LAB_VM_READ: native = PROT_READ; break;
    case LAB_VM_RW: native = PROT_READ | PROT_WRITE; break;
    default: return 0;
    }
    if (mprotect((unsigned char *)region->base + offset, bytes, native) != 0) return 0;
    // Publish bookkeeping only after the OS call succeeds. No concurrent access
    // is allowed, and an OS failure must be treated as fatal by a future runtime:
    // this experiment cannot guarantee OS rollback after a partial failure.
    for (size_t i = offset / region->granule; i < (offset + bytes) / region->granule; ++i)
        region->permissions[i] = permission;
    return 1;
}

int lab_vm_query(const LabVm *region, size_t offset, LabVmPermission *permission) {
    if (!region || !permission || offset >= region->bytes) return 0;
    *permission = region->permissions[offset / region->granule];
    return 1;
}

int lab_vm_free(LabVm *region) {
    if (!region) return 1;
    if (munmap(region->base, region->bytes) != 0) return 0;
    free(region);
    return 1;
}
