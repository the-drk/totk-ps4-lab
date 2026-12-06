// Checked-copy laboratory memory, NOT cpu.h direct-pointer guest addressing.
#ifndef TOTK_LAB_GUEST_MEMORY_H
#define TOTK_LAB_GUEST_MEMORY_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct LabGuestMemory LabGuestMemory;
typedef enum { LAB_GUEST_NONE, LAB_GUEST_READ, LAB_GUEST_RW } LabGuestPermission;
// At most 1 MiB, whole 16 KiB backing units, 4 KiB software permissions.
// Guest addresses are offsets only. No host pointer or executable view escapes.
LabGuestMemory *lab_guest_new(size_t bytes);
int lab_guest_protect(LabGuestMemory *memory, uint64_t offset, uint64_t bytes,
                      LabGuestPermission permission);
int lab_guest_read(LabGuestMemory *memory, uint64_t offset, void *out, size_t bytes);
int lab_guest_write(LabGuestMemory *memory, uint64_t offset, const void *in, size_t bytes);
// The caller must exclude ALL API users before destruction.
int lab_guest_free(LabGuestMemory *memory);
#ifdef __cplusplus
}
#endif
#endif
