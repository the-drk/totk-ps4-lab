// Explicit data-image consumer. Does not parse NSOs or relocate guest addresses.
#ifndef LAB_NATIVE_IMAGE16_H
#define LAB_NATIVE_IMAGE16_H
#include "native_layout16.h"
#include "native_vm16.h"
#include <stddef.h>
#include <stdint.h>
typedef struct LabNativeImage16 LabNativeImage16;
typedef struct {
    LabNativeSegment16 segment;
    const void *data;
    size_t data_bytes; // remaining segment bytes are zero-filled
} LabNativeImageSegment16;
// Validates ownership/permissions before reservation; exact address is never
// replaced. Input data must remain readable and immutable through this call.
// The image is private until fully copied/sealed; any failure discards it.
LabNativeImage16 *lab_native_image16_new(uintptr_t exact, size_t bytes,
    const LabNativeImageSegment16 *segments, size_t count);
// Apply packed ELF64 RELR entries before sealing a private data image.
// Target offsets are image-relative and the supported encoding advances
// monotonically. Guest load bias can differ from the hosted mapping address.
LabNativeImage16 *lab_native_image16_new_relr(uintptr_t exact, size_t bytes,
    const LabNativeImageSegment16 *segments, size_t count, uint64_t bias,
    const uint64_t *entries, size_t entry_count);
// Same layout rules, but return sole ownership of a watched VM for native
// consumers. Initialization is clean. Use prepare_write before kernel writes
// or route first-store faults. Quiesce users before reset and lab_vm16_free.
LabNativeVm16 *lab_native_image16_load_watched(uintptr_t exact, size_t bytes,
    const LabNativeImageSegment16 *segments, size_t count);
const void *lab_native_image16_base(const LabNativeImage16 *image);
// No leases: caller must own lifetime and exclude every user before free.
void lab_native_image16_free(LabNativeImage16 *image);
#endif
