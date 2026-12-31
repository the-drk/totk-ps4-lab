#ifndef LAB_NATIVE_ZSTD16_H
#define LAB_NATIVE_ZSTD16_H

#include "native_image16.h"

enum { LAB_ZSTD16_MAX_BYTES = 16 * 1024 * 1024 };

/* Decode one dictionary-free Zstandard frame into a read-only image. The
 * caller supplies the expected decoded length from its resource metadata.
 * The input must remain readable and immutable until the call returns. */
LabNativeImage16 *lab_native_zstd16_load(uintptr_t exact, const void *input,
    size_t compressed_bytes, size_t decoded_bytes);

#endif
