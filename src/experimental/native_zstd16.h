#ifndef LAB_NATIVE_ZSTD16_H
#define LAB_NATIVE_ZSTD16_H

#include "native_image16.h"
#include "platform.h"

enum { LAB_ZSTD16_MAX_BYTES = 16 * 1024 * 1024 };

/* Decode one dictionary-free Zstandard frame into a read-only image. The
 * caller supplies the expected decoded length from its resource metadata.
 * The input must remain readable and immutable until the call returns. */
LabNativeImage16 *lab_native_zstd16_load(uintptr_t exact, const void *input,
    size_t compressed_bytes, size_t decoded_bytes);

/* Stage a bounded frame from an open file with positional reads. The caller
 * retains the handle and must exclude close and concurrent writers. Metadata
 * checks detect observable changes during the read. */
LabNativeImage16 *lab_native_zstd16_load_file(uintptr_t exact, PlatFile *file,
    uint64_t offset, size_t compressed_bytes, size_t decoded_bytes);

#endif
