#include "pipeline_cache_store.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "pipeline cache store contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static const LabPipelineCacheIdentity identity = {0x1111, 0x2222, 0x3333};

static int publish(LabPipelineCacheStore *store, const uint8_t *blob, size_t blob_bytes) {
    uint8_t artifact[LAB_CACHE_STORE_MAX];
    size_t bytes = lab_pipeline_cache_encode(artifact, sizeof(artifact), &identity,
        blob, blob_bytes);
    if (!bytes) return 0;
    if (lab_cache_store_begin(store, artifact, bytes) != LAB_CACHE_STORE_OK) return 0;
    if (lab_cache_store_write(store, bytes) != LAB_CACHE_STORE_OK) return 0;
    if (lab_cache_store_flush(store, true) != LAB_CACHE_STORE_OK) return 0;
    if (lab_cache_store_sync(store, true) != LAB_CACHE_STORE_OK) return 0;
    if (lab_cache_store_close(store, true) != LAB_CACHE_STORE_OK) return 0;
    return lab_cache_store_rename(store, true) == LAB_CACHE_STORE_OK;
}

int main(void) {
    LabPipelineCacheStore store;
    const uint8_t *published = NULL;
    size_t published_bytes = 0;
    const uint8_t first_blob[32] = {1, 3, 5, 7, 9};
    const uint8_t second_blob[48] = {2, 4, 6, 8, 10, 12};
    uint8_t artifact[LAB_CACHE_STORE_MAX];
    unsigned failures = 0, rejected = 0;

    lab_cache_store_init(&store);
    CHECK(lab_cache_store_published(&store, &published, &published_bytes)
        == LAB_CACHE_STORE_NOT_FOUND && !published && !published_bytes);
    CHECK(lab_cache_store_begin(NULL, artifact, 1) == LAB_CACHE_STORE_INVALID);
    CHECK(lab_cache_store_begin(&store, NULL, 1) == LAB_CACHE_STORE_INVALID);
    CHECK(lab_cache_store_begin(&store, artifact, 0) == LAB_CACHE_STORE_INVALID);
    CHECK(lab_cache_store_begin(&store, artifact, LAB_CACHE_STORE_MAX + 1)
        == LAB_CACHE_STORE_INVALID);
    CHECK(lab_cache_store_published(&store, NULL, &published_bytes)
        == LAB_CACHE_STORE_INVALID);
    rejected += 6;
    puts("PASS pipeline cache store initial state and argument checks");

    CHECK(publish(&store, first_blob, sizeof(first_blob)));
    CHECK(lab_cache_store_published(&store, &published, &published_bytes)
        == LAB_CACHE_STORE_OK);
    const uint8_t *decoded = NULL;
    size_t decoded_bytes = 0;
    CHECK(lab_pipeline_cache_decode(published, published_bytes, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_OK);
    CHECK(decoded_bytes == sizeof(first_blob)
        && !memcmp(decoded, first_blob, sizeof(first_blob)));
    puts("PASS pipeline cache store first publication");

    uint8_t first_artifact[LAB_CACHE_STORE_MAX];
    size_t first_bytes = lab_pipeline_cache_encode(first_artifact, sizeof(first_artifact),
        &identity, first_blob, sizeof(first_blob));
    size_t second_bytes = lab_pipeline_cache_encode(artifact, sizeof(artifact), &identity,
        second_blob, sizeof(second_blob));
    CHECK(first_bytes && second_bytes);
    uint8_t second[LAB_CACHE_STORE_MAX];
    memcpy(second, artifact, second_bytes);

    // Begin a second publication and inject each failure in turn.
    CHECK(lab_cache_store_begin(&store, second, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_begin(&store, second, second_bytes) == LAB_CACHE_STORE_INVALID);
    CHECK(lab_cache_store_write(&store, 0) == LAB_CACHE_STORE_INVALID);
    CHECK(lab_cache_store_write(&store, second_bytes + 1) == LAB_CACHE_STORE_INVALID);
    rejected += 3;
    CHECK(lab_cache_store_write(&store, second_bytes / 2) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_flush(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_sync(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_close(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_rename(&store, true) == LAB_CACHE_STORE_INVALID);
    rejected++;
    CHECK(lab_cache_store_abort(&store) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_abort(&store) == LAB_CACHE_STORE_INVALID);
    rejected++;
    CHECK(lab_cache_store_published(&store, &published, &published_bytes)
        == LAB_CACHE_STORE_OK && published_bytes == first_bytes
        && !memcmp(published, first_artifact, first_bytes));
    puts("PASS pipeline cache store short write preserves previous artifact");

    CHECK(lab_cache_store_begin(&store, second, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_write(&store, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_write(&store, 1) == LAB_CACHE_STORE_INVALID);
    rejected++;
    CHECK(lab_cache_store_flush(&store, false) == LAB_CACHE_STORE_IO);
    failures++;
    CHECK(lab_cache_store_sync(&store, true) == LAB_CACHE_STORE_INVALID);
    CHECK(lab_cache_store_rename(&store, true) == LAB_CACHE_STORE_INVALID);
    rejected += 2;
    CHECK(lab_cache_store_abort(&store) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_published(&store, &published, &published_bytes)
        == LAB_CACHE_STORE_OK);
    CHECK(lab_pipeline_cache_decode(published, published_bytes, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_OK
        && decoded_bytes == sizeof(first_blob)
        && !memcmp(decoded, first_blob, sizeof(first_blob)));
    puts("PASS pipeline cache store failed flush preserves previous artifact");

    CHECK(lab_cache_store_begin(&store, second, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_write(&store, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_flush(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_sync(&store, false) == LAB_CACHE_STORE_IO);
    failures++;
    CHECK(lab_cache_store_close(&store, true) == LAB_CACHE_STORE_INVALID);
    rejected++;
    CHECK(lab_cache_store_abort(&store) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_published(&store, &published, &published_bytes)
        == LAB_CACHE_STORE_OK && published_bytes == first_bytes);
    puts("PASS pipeline cache store failed sync preserves previous artifact");

    CHECK(lab_cache_store_begin(&store, second, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_write(&store, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_flush(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_close(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_rename(&store, true) == LAB_CACHE_STORE_INVALID);
    rejected++;
    CHECK(lab_cache_store_abort(&store) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_published(&store, &published, &published_bytes)
        == LAB_CACHE_STORE_OK && published_bytes == first_bytes);
    puts("PASS pipeline cache store skipped sync preserves previous artifact");

    CHECK(lab_cache_store_begin(&store, second, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_write(&store, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_flush(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_sync(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_close(&store, false) == LAB_CACHE_STORE_IO);
    failures++;
    CHECK(lab_cache_store_abort(&store) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_published(&store, &published, &published_bytes)
        == LAB_CACHE_STORE_OK && published_bytes == first_bytes);
    puts("PASS pipeline cache store failed close preserves previous artifact");

    CHECK(lab_cache_store_begin(&store, second, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_write(&store, second_bytes) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_flush(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_sync(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_close(&store, true) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_rename(&store, false) == LAB_CACHE_STORE_IO);
    failures++;
    CHECK(lab_cache_store_published(&store, &published, &published_bytes)
        == LAB_CACHE_STORE_OK && published_bytes == first_bytes);
    CHECK(lab_cache_store_abort(&store) == LAB_CACHE_STORE_OK);
    CHECK(lab_cache_store_published(&store, &published, &published_bytes)
        == LAB_CACHE_STORE_OK && published_bytes == first_bytes);
    puts("PASS pipeline cache store failed rename preserves previous artifact");

    CHECK(publish(&store, second_blob, sizeof(second_blob)));
    CHECK(lab_cache_store_published(&store, &published, &published_bytes)
        == LAB_CACHE_STORE_OK);
    CHECK(lab_pipeline_cache_decode(published, published_bytes, &identity,
        &decoded, &decoded_bytes) == LAB_PIPELINE_CACHE_OK);
    CHECK(decoded_bytes == sizeof(second_blob)
        && !memcmp(decoded, second_blob, sizeof(second_blob)));
    printf("PASS pipeline cache store contract: failures=%u rejected=%u published=%zu\n",
        failures, rejected, published_bytes);
    return 0;
}
