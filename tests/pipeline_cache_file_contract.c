#include "pipeline_cache_file.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "pipeline cache artifact contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static void put32(uint8_t *out, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) out[i] = (uint8_t)(value >> (8 * i));
}

static void put64(uint8_t *out, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) out[i] = (uint8_t)(value >> (8 * i));
}

int main(void) {
    const LabPipelineCacheIdentity identity = {
        UINT64_C(0x1111), UINT64_C(0x2222), UINT64_C(0x3333)};
    LabPipelineCacheIdentity other = identity;
    uint8_t blob[200];
    uint8_t encoded[LAB_PIPELINE_CACHE_HEADER_BYTES + 200 + 1];
    for (size_t i = 0; i < sizeof(blob); ++i) blob[i] = (uint8_t)(i + 1);
    CHECK(lab_pipeline_cache_checksum(blob, sizeof(blob))
        == lab_pipeline_cache_checksum(blob, sizeof(blob)));
    CHECK(lab_pipeline_cache_checksum(blob, sizeof(blob))
        != lab_pipeline_cache_checksum(blob, sizeof(blob) - 1));

    CHECK(!lab_pipeline_cache_encode(NULL, sizeof(encoded), &identity, blob, sizeof(blob)));
    CHECK(!lab_pipeline_cache_encode(encoded, sizeof(encoded), NULL, blob, sizeof(blob)));
    CHECK(!lab_pipeline_cache_encode(encoded, sizeof(encoded), &identity, NULL, sizeof(blob)));
    CHECK(!lab_pipeline_cache_encode(encoded, sizeof(encoded), &identity, blob, 0));
    CHECK(!lab_pipeline_cache_encode(encoded, LAB_PIPELINE_CACHE_HEADER_BYTES
        + sizeof(blob) - 1, &identity, blob, sizeof(blob)));
    uint8_t oversized[LAB_PIPELINE_CACHE_MAX_BLOB + 1] = {0};
    uint8_t large_out[LAB_PIPELINE_CACHE_HEADER_BYTES
        + LAB_PIPELINE_CACHE_MAX_BLOB + 1];
    CHECK(!lab_pipeline_cache_encode(large_out, sizeof(large_out), &identity,
        oversized, sizeof(oversized)));

    size_t total = lab_pipeline_cache_encode(encoded, sizeof(encoded),
        &identity, blob, sizeof(blob));
    CHECK(total == LAB_PIPELINE_CACHE_HEADER_BYTES + sizeof(blob));
    const uint8_t *decoded = NULL;
    size_t decoded_bytes = 0;
    CHECK(lab_pipeline_cache_decode(encoded, total, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_OK);
    CHECK(decoded == encoded + LAB_PIPELINE_CACHE_HEADER_BYTES);
    CHECK(decoded_bytes == sizeof(blob) && !memcmp(decoded, blob, sizeof(blob)));
    puts("PASS pipeline cache artifact round trip");

    // Every identity field is required for reuse.
    other = identity;
    other.build += 1;
    CHECK(lab_pipeline_cache_decode(encoded, total, &other, &decoded, &decoded_bytes)
        == LAB_PIPELINE_CACHE_STALE_BUILD);
    CHECK(!decoded && !decoded_bytes);
    other = identity;
    other.driver += 1;
    CHECK(lab_pipeline_cache_decode(encoded, total, &other, &decoded, &decoded_bytes)
        == LAB_PIPELINE_CACHE_STALE_DRIVER);
    other = identity;
    other.gpu += 1;
    CHECK(lab_pipeline_cache_decode(encoded, total, &other, &decoded, &decoded_bytes)
        == LAB_PIPELINE_CACHE_STALE_GPU);
    CHECK(!decoded && !decoded_bytes);
    puts("PASS pipeline cache artifact rejects stale build, driver and GPU");

    // Structural and content failures are distinct and clear outputs.
    CHECK(lab_pipeline_cache_decode(NULL, total, &identity, &decoded, &decoded_bytes)
        == LAB_PIPELINE_CACHE_INVALID);
    CHECK(lab_pipeline_cache_decode(encoded, total, &identity, NULL, &decoded_bytes)
        == LAB_PIPELINE_CACHE_INVALID);
    CHECK(lab_pipeline_cache_decode(encoded, total, &identity, &decoded, NULL)
        == LAB_PIPELINE_CACHE_INVALID);
    CHECK(lab_pipeline_cache_decode(encoded, LAB_PIPELINE_CACHE_HEADER_BYTES - 1,
        &identity, &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_TRUNCATED);
    CHECK(lab_pipeline_cache_decode(encoded, total - 1, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_TRUNCATED);
    CHECK(!decoded && !decoded_bytes);

    uint8_t buffer[sizeof(encoded)];
    memcpy(buffer, encoded, total);
    buffer[0] ^= 0xff;
    CHECK(lab_pipeline_cache_decode(buffer, total, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_BAD_MAGIC);
    memcpy(buffer, encoded, total);
    put32(buffer + 4, LAB_PIPELINE_CACHE_VERSION + 1);
    CHECK(lab_pipeline_cache_decode(buffer, total, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_BAD_VERSION);
    memcpy(buffer, encoded, total);
    put32(buffer + 8, LAB_PIPELINE_CACHE_HEADER_BYTES - 1);
    CHECK(lab_pipeline_cache_decode(buffer, total, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_BAD_HEADER);
    memcpy(buffer, encoded, total);
    buffer[16] ^= 1; // Header checksum catches altered identity bytes.
    CHECK(lab_pipeline_cache_decode(buffer, total, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_BAD_HEADER);
    memcpy(buffer, encoded, total);
    put32(buffer + 12, LAB_PIPELINE_CACHE_MAX_BLOB + 1);
    put64(buffer + 48, lab_pipeline_cache_checksum(buffer, 48));
    CHECK(lab_pipeline_cache_decode(buffer, total, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_BAD_LENGTH);

    // Trailing bytes and a changed payload are refused.
    memcpy(buffer, encoded, total);
    buffer[total] = 0;
    CHECK(lab_pipeline_cache_decode(buffer, total + 1, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_BAD_LENGTH);
    memcpy(buffer, encoded, total);
    buffer[LAB_PIPELINE_CACHE_HEADER_BYTES + 7] ^= 1;
    CHECK(lab_pipeline_cache_decode(buffer, total, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_BAD_BLOB);
    CHECK(!decoded && !decoded_bytes);
    puts("PASS pipeline cache artifact rejects corrupt and malformed data");

    // A valid artifact can be decoded again after failures.
    CHECK(lab_pipeline_cache_decode(encoded, total, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_OK);
    CHECK(decoded == encoded + LAB_PIPELINE_CACHE_HEADER_BYTES
        && decoded_bytes == sizeof(blob));
    printf("PASS pipeline cache artifact contract: header=%u blob=%zu "
        "stale_build=1 stale_driver=1 stale_gpu=1 bad_magic=1 bad_blob=1 truncated=1\n",
        (unsigned)LAB_PIPELINE_CACHE_HEADER_BYTES, sizeof(blob));
    return 0;
}
