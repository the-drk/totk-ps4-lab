#ifndef LAB_SAVE_ATOMIC_H
#define LAB_SAVE_ATOMIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Hosted model for publishing a save artifact through a temporary file,
// flush, sync, close and link-or-rename, based on the upstream MIT atomic
// write check pattern. The caller drives each step and reports its outcome.
// This is not a file API, a filesystem adapter or a console save path.
enum {
    LAB_SAVE_ATOMIC_MAX = 256,
};

typedef enum {
    LAB_SAVE_ATOMIC_OK,
    LAB_SAVE_ATOMIC_INVALID,
    LAB_SAVE_ATOMIC_IO,
    LAB_SAVE_ATOMIC_NOT_FOUND,
} LabSaveAtomicResult;

typedef struct {
    bool has_published;
    size_t published_bytes;
    uint8_t published[LAB_SAVE_ATOMIC_MAX];
    bool temp_open;
    bool flushed;
    bool synced;
    size_t temp_bytes;
    size_t written;
    uint8_t temp[LAB_SAVE_ATOMIC_MAX];
    bool temp_present;
} LabSaveAtomic;

void lab_save_atomic_init(LabSaveAtomic *state);

// Create the temporary file with the complete new contents. Fails while a
// temporary file is still present or when the size is zero or too large.
LabSaveAtomicResult lab_save_atomic_begin(LabSaveAtomic *state,
    const uint8_t *data, size_t bytes);

// Account for an accepted partial or complete write. Zero-byte writes, writes
// past the staged size and writes after close fail.
LabSaveAtomicResult lab_save_atomic_write(LabSaveAtomic *state, size_t bytes);

// Report each step result. A failed flush, sync or close discards the
// temporary file and leaves the published artifact unchanged.
LabSaveAtomicResult lab_save_atomic_flush(LabSaveAtomic *state, bool ok);
LabSaveAtomicResult lab_save_atomic_sync(LabSaveAtomic *state, bool ok);
LabSaveAtomicResult lab_save_atomic_close(LabSaveAtomic *state, bool ok);

// Publish the closed temporary file. A supported link must succeed. An
// unsupported link falls back to rename. A failed publish discards the
// temporary file and keeps the previous artifact readable.
LabSaveAtomicResult lab_save_atomic_publish(LabSaveAtomic *state,
    bool link_supported, bool link_ok, bool rename_ok);

// Discard the temporary file without changing the published artifact.
// Fails when there is no temporary file to discard.
LabSaveAtomicResult lab_save_atomic_abort(LabSaveAtomic *state);

// Return the currently readable artifact.
LabSaveAtomicResult lab_save_atomic_published(const LabSaveAtomic *state,
    const uint8_t **data, size_t *bytes);

#endif
