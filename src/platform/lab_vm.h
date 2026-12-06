// Original bounded mapping experiment, NOT the upstream guest VM API.
#ifndef TOTK_LAB_VM_H
#define TOTK_LAB_VM_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct LabVm LabVm;
typedef enum { LAB_VM_NONE, LAB_VM_READ, LAB_VM_RW } LabVmPermission;
enum { LAB_VM_MAX_BYTES = 1024 * 1024 };
// Anonymous, non-executable, non-fixed mappings only. May be eagerly backed by
// the kit. No promise of physical decommit, aliasing or 4 KiB guest permissions.
LabVm *lab_vm_new(size_t bytes);
void *lab_vm_base(const LabVm *region);
size_t lab_vm_size(const LabVm *region);
size_t lab_vm_granule(const LabVm *region);
// Single-owner API; no access may race protect/free. Mixed/sub-granule guest
// permissions are rejected, never silently widened. Returns 1 on success.
int lab_vm_protect(LabVm *region, size_t offset, size_t bytes, LabVmPermission permission);
int lab_vm_query(const LabVm *region, size_t offset, LabVmPermission *permission);
// On munmap failure retains ownership and metadata for caller investigation.
int lab_vm_free(LabVm *region);
#ifdef __cplusplus
}
#endif
#endif
