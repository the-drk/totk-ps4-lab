#ifndef LAB_PIPELINE_CACHE_STORE_H
#define LAB_PIPELINE_CACHE_STORE_H

#include "pipeline_cache_file.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Hosted model for publishing a pipeline cache artifact while preserving the
// previously readable artifact on any failure. The caller drives each storage
// step and reports its success. This is not a file API, a driver cache store or
// a PS4 storage path.
enum {
    LAB_CACHE_STORE_MAX = LAB_PIPELINE_CACHE_HEADER_BYTES + LAB_PIPELINE_CACHE_MAX_BLOB,
};

typedef enum {
    LAB_CACHE_STORE_OK,
    LAB_CACHE_STORE_INVALID,
    LAB_CACHE_STORE_IO,
    LAB_CACHE_STORE_NOT_FOUND,
} LabCacheStoreResult;

typedef struct {
    bool has_published;
    size_t published_bytes;
    uint8_t published[LAB_CACHE_STORE_MAX];
    bool open;
    bool failed;
    bool flushed;
    bool synced;
    size_t staged_bytes;
    size_t written;
    uint8_t staged[LAB_CACHE_STORE_MAX];
} LabPipelineCacheStore;

void lab_cache_store_init(LabPipelineCacheStore *store);

// Start a staged publication of a complete artifact. Fails while another
// staged publication is open or when the artifact is empty or too large.
LabCacheStoreResult lab_cache_store_begin(LabPipelineCacheStore *store,
    const uint8_t *artifact, size_t bytes);

// Append an accepted write. A short write is modeled by calling again with the
// remaining bytes. Overwriting, zero-byte writes and writes after failure fail.
LabCacheStoreResult lab_cache_store_write(LabPipelineCacheStore *store, size_t bytes);

// Report the result of each publish step. A false result marks the transaction
// failed and returns IO. The published artifact never changes before a
// successful rename.
LabCacheStoreResult lab_cache_store_flush(LabPipelineCacheStore *store, bool ok);
LabCacheStoreResult lab_cache_store_sync(LabPipelineCacheStore *store, bool ok);
LabCacheStoreResult lab_cache_store_close(LabPipelineCacheStore *store, bool ok);

// Publish the staged artifact. Requires a closed, failed-free transaction with
// a complete staged write, a successful flush and a successful sync. A failed
// rename preserves the old published artifact.
LabCacheStoreResult lab_cache_store_rename(LabPipelineCacheStore *store, bool ok);

// Discard any open or failed transaction. The published artifact is unchanged.
LabCacheStoreResult lab_cache_store_abort(LabPipelineCacheStore *store);

// Return the currently readable artifact. A failed first publication leaves no
// artifact.
LabCacheStoreResult lab_cache_store_published(const LabPipelineCacheStore *store,
    const uint8_t **artifact, size_t *bytes);

#endif
