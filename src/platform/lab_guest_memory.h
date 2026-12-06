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
enum { LAB_GUEST_MAX_SEGMENTS = 16 };
typedef struct { uint64_t offset; const void *data; size_t bytes; } LabGuestWrite;
// Validate every segment under one access lock before mutating any bytes or
// tracking state. Overlapping segments are allowed: later entries win. Caller
// buffers/descriptors must remain immutable and cannot alias private backing.
int lab_guest_writev(LabGuestMemory *memory, const LabGuestWrite *writes, size_t count);
// Snapshot page dirtiness under the access lock. One byte per 4 KiB page, in
// offset order. An undersized buffer fails without copying or clearing state.
// clear=1 starts a new tracking interval atomically with the snapshot.
int lab_guest_dirty_snapshot(LabGuestMemory *memory, unsigned char *out, size_t capacity, int clear);
size_t lab_guest_page_count(const LabGuestMemory *memory);
// Checked, little-endian, naturally aligned 64-bit operations. These are
// serialized by the same lock as copies/protection, not native guest atomics.
int lab_guest_load64(LabGuestMemory *memory, uint64_t offset, uint64_t *value);
int lab_guest_compare_exchange64(LabGuestMemory *memory, uint64_t offset,
                                  uint64_t *expected, uint64_t desired, int *exchanged);
typedef struct {
    uintptr_t owner;
    uint64_t offset, generation, epoch;
    int valid;
} LabGuestMonitor;
// Monitor storage belongs to one caller. Every write touching its 4 KiB page,
// including same-value writes, and every permission update invalidate it.
// A store consumes a valid monitor on every attempt, even permission failure.
int lab_guest_exclusive_load64(LabGuestMemory *memory, uint64_t offset,
                               LabGuestMonitor *monitor, uint64_t *value);
int lab_guest_exclusive_store64(LabGuestMemory *memory, uint64_t offset,
                                LabGuestMonitor *monitor, uint64_t value, int *stored);
// The caller must exclude ALL API users before destruction.
int lab_guest_free(LabGuestMemory *memory);
#ifdef __cplusplus
}
#endif
#endif
