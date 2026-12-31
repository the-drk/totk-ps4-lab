#include "native_zstd16.h"
#include "platform/file_read_internal.h"
#include <stdlib.h>
#include <zstd.h>

static int valid_bounds(uintptr_t exact, size_t compressed_bytes, size_t decoded_bytes) {
    return compressed_bytes && compressed_bytes <= LAB_ZSTD16_MAX_BYTES &&
        decoded_bytes && decoded_bytes <= LAB_ZSTD16_MAX_BYTES &&
        exact % LAB_VM16_PAGE == 0;
}

LabNativeImage16 *lab_native_zstd16_load(uintptr_t exact, const void *input,
    size_t compressed_bytes, size_t decoded_bytes) {
    if (!input || !valid_bounds(exact, compressed_bytes, decoded_bytes)) return NULL;

    unsigned long long declared = ZSTD_getFrameContentSize(input, compressed_bytes);
    if (declared == ZSTD_CONTENTSIZE_ERROR ||
        (declared != ZSTD_CONTENTSIZE_UNKNOWN && declared != decoded_bytes)) return NULL;

    // The one-shot decoder also accepts concatenated and skippable frames.
    // Require the first frame to span the entire input before allocating output.
    size_t frame_bytes = ZSTD_findFrameCompressedSize(input, compressed_bytes);
    if (ZSTD_isError(frame_bytes) || frame_bytes != compressed_bytes ||
        ZSTD_getDictID_fromFrame(input, compressed_bytes)) return NULL;

    void *decoded = malloc(decoded_bytes);
    if (!decoded) return NULL;
    // The one-shot decoder uses the destination itself as history. Its output
    // capacity bounds the decode even if the frame omits the content size.
    size_t result = ZSTD_decompress(decoded, decoded_bytes, input, compressed_bytes);
    LabNativeImage16 *image = NULL;
    if (!ZSTD_isError(result) && result == decoded_bytes) {
        size_t mapped_bytes = (decoded_bytes + LAB_VM16_PAGE - 1) /
            LAB_VM16_PAGE * LAB_VM16_PAGE;
        LabNativeImageSegment16 segment = {
            .segment = {0, mapped_bytes, LAB_VM16_READ},
            .data = decoded,
            .data_bytes = decoded_bytes,
        };
        image = lab_native_image16_new(exact, mapped_bytes, &segment, 1);
    }
    free(decoded);
    return image;
}

LabNativeImage16 *lab_native_zstd16_load_file(uintptr_t exact, PlatFile *file,
    uint64_t offset, size_t compressed_bytes, size_t decoded_bytes) {
    if (!file || !valid_bounds(exact, compressed_bytes, decoded_bytes) ||
        offset > INT64_MAX || compressed_bytes > (uint64_t)INT64_MAX - offset)
        return NULL;
    PlatFileId before, after;
    if (!plat_file_id(file, &before) || offset > before.size ||
        compressed_bytes > before.size - offset) return NULL;

    unsigned char *staging = malloc(compressed_bytes);
    if (!staging) return NULL;
    LabNativeImage16 *image = NULL;
    if (lab_file_read_exact(file, offset, staging, compressed_bytes) == LAB_FILE_READ_OK &&
        plat_file_id(file, &after) && lab_file_id_equal(&before, &after))
        image = lab_native_zstd16_load(exact, staging, compressed_bytes, decoded_bytes);
    free(staging);
    return image;
}
