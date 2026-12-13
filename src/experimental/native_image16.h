// Explicit data-image consumer. Does not parse NSOs or relocate guest addresses.
#ifndef LAB_NATIVE_IMAGE16_H
#define LAB_NATIVE_IMAGE16_H
#include "native_layout16.h"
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
const void *lab_native_image16_base(const LabNativeImage16 *image);
// No leases: caller must own lifetime and exclude every user before free.
void lab_native_image16_free(LabNativeImage16 *image);
#endif
