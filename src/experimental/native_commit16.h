#ifndef LAB_NATIVE_COMMIT16_H
#define LAB_NATIVE_COMMIT16_H

#include "native_vm16.h"

// Select dedicated commit-capable reservations during quiescent startup.
// The caller owns the mappings and must clear the registry before freeing
// them. Serialize commits with the existing VM mapping and pointer leases.
enum { LAB_COMMIT16_MAX_REGIONS = 8 };
int lab_commit16_bind(LabNativeVm16 *const *regions, size_t count);
void lab_commit16_clear(void);

#endif
