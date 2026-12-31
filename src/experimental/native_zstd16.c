#include "native_zstd16.h"
#include <stdlib.h>
#include <zstd.h>

LabNativeImage16 *lab_native_zstd16_load(uintptr_t exact, const void *input,
    size_t compressed_bytes, size_t decoded_bytes) {
    if (!input || !compressed_bytes || compressed_bytes > LAB_ZSTD16_MAX_BYTES ||
        !decoded_bytes || decoded_bytes > LAB_ZSTD16_MAX_BYTES ||
        exact % LAB_VM16_PAGE) return NULL;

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
