#include "native_zstd16.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zstd.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "native_zstd16 line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    enum { BYTES = 2 * LAB_VM16_PAGE + 13, MAPPED = 3 * LAB_VM16_PAGE };
    unsigned char data[BYTES];
    for (size_t i = 0; i < sizeof(data); ++i)
        data[i] = (unsigned char)((i * 31) ^ (i >> 7));
    size_t capacity = ZSTD_compressBound(sizeof(data));
    unsigned char *compressed = malloc(2 * capacity);
    ZSTD_CCtx *encoder = ZSTD_createCCtx();
    CHECK(compressed && encoder);
    CHECK(!ZSTD_isError(ZSTD_CCtx_setParameter(encoder, ZSTD_c_checksumFlag, 1)));
    for (int declared = 0; declared <= 1; ++declared) {
        CHECK(!ZSTD_isError(ZSTD_CCtx_setParameter(encoder, ZSTD_c_contentSizeFlag, declared)));
        size_t bytes = ZSTD_compress2(encoder, compressed, capacity, data, sizeof(data));
        CHECK(!ZSTD_isError(bytes));
        CHECK(ZSTD_getFrameContentSize(compressed, bytes) ==
              (declared ? BYTES : ZSTD_CONTENTSIZE_UNKNOWN));
        LabNativeImage16 *image = lab_native_zstd16_load(0, compressed, bytes, BYTES);
        CHECK(image);
        const unsigned char *base = lab_native_image16_base(image);
        uintptr_t address = (uintptr_t)base;
        CHECK(address && !(address % LAB_VM16_PAGE) && !memcmp(base, data, BYTES));
        for (size_t i = BYTES; i < MAPPED; ++i) CHECK(base[i] == 0);
        CHECK(!lab_native_zstd16_load(address, compressed, bytes, BYTES));
        CHECK(!memcmp(base, data, BYTES));
        lab_native_image16_free(image);
        CHECK(!lab_native_zstd16_load(address, compressed, bytes, BYTES - 1));
        CHECK(!lab_native_zstd16_load(address, compressed, bytes, BYTES + 1));
        CHECK(!lab_native_zstd16_load(address, compressed, bytes - 1, BYTES));
        compressed[bytes] = 0;
        CHECK(!lab_native_zstd16_load(address, compressed, bytes + 1, BYTES));
        memcpy(compressed + bytes, compressed, bytes);
        CHECK(!lab_native_zstd16_load(address, compressed, 2 * bytes, BYTES));
        compressed[bytes - 1] ^= 1; // checksum failure after decoding payload
        CHECK(!lab_native_zstd16_load(address, compressed, bytes, BYTES));
        compressed[bytes - 1] ^= 1;
        image = lab_native_zstd16_load(address, compressed, bytes, BYTES);
        CHECK(image && (uintptr_t)lab_native_image16_base(image) == address);
        lab_native_image16_free(image);
    }
    const unsigned char skippable[] = {0x50, 0x2a, 0x4d, 0x18, 0, 0, 0, 0};
    CHECK(!lab_native_zstd16_load(0, skippable, sizeof(skippable), 1));
    CHECK(!lab_native_zstd16_load(0, compressed, LAB_ZSTD16_MAX_BYTES + 1u, BYTES));
    CHECK(!lab_native_zstd16_load(0, compressed, 10, LAB_ZSTD16_MAX_BYTES + 1u));
    CHECK(!lab_native_zstd16_load(0, compressed, 10, 0));
    ZSTD_freeCCtx(encoder);
    free(compressed);
    printf("PASS bounded Zstandard image loading with libzstd %s\n", ZSTD_versionString());
    return 0;
}
