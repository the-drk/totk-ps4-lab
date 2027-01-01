#ifndef LAB_SAVE_RECOVERY_H
#define LAB_SAVE_RECOVERY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Hosted model for save transaction recovery after a partial snapshot removal,
// based on the upstream MIT save recovery test pattern. Pending snapshots are
// promoted to the working copy, their payloads are removed, and a protected
// snapshot can remain as a stale entry until a later recovery removes it.
// This is not the guest filesystem, a transaction worker or a console save
// implementation.
enum {
    LAB_SAVE_RECOVERY_SLOTS = 4,
    LAB_SAVE_RECOVERY_MAX = 48,
};

typedef enum {
    LAB_SAVE_RECOVERY_OK,
    LAB_SAVE_RECOVERY_INVALID,
    LAB_SAVE_RECOVERY_FULL,
} LabSaveTxResult;

typedef enum {
    LAB_SAVE_RECOVERY_EMPTY,
    LAB_SAVE_RECOVERY_RECOVERED,
    LAB_SAVE_RECOVERY_STALE,
    LAB_SAVE_RECOVERY_COMMITTED,
} LabSaveRecoveryOutcome;

typedef struct {
    uint32_t generation;
    size_t progress_bytes;
    uint8_t progress[LAB_SAVE_RECOVERY_MAX];
    uint8_t marker;
    bool protected_slot;
    bool payload_removed;
} LabSaveSnapshot;

typedef struct {
    bool has_committed;
    size_t committed_bytes;
    uint8_t committed_progress[LAB_SAVE_RECOVERY_MAX];
    uint8_t committed_marker;
    bool has_work;
    size_t work_bytes;
    uint8_t work_progress[LAB_SAVE_RECOVERY_MAX];
    uint8_t work_marker;
    LabSaveSnapshot snapshots[LAB_SAVE_RECOVERY_SLOTS];
    uint32_t snapshot_count;
} LabSaveTransaction;

typedef struct {
    LabSaveRecoveryOutcome outcome;
    uint32_t stale_snapshots;
} LabSaveRecoveryReport;

void lab_save_tx_init(LabSaveTransaction *tx);

// Add a ready snapshot. Generations must strictly increase. Progress must be
// nonempty and bounded.
LabSaveTxResult lab_save_tx_add_snapshot(LabSaveTransaction *tx,
    uint32_t generation, const uint8_t *progress, size_t bytes,
    uint8_t marker, bool protected_slot);

// Write the working copy, as a guest commit writes its progress file.
LabSaveTxResult lab_save_tx_write_work(LabSaveTransaction *tx,
    const uint8_t *progress, size_t bytes, uint8_t marker);

// Publish the working copy as the committed save.
LabSaveTxResult lab_save_tx_commit(LabSaveTransaction *tx);

// Run startup recovery. A snapshot that still holds a payload becomes the
// working copy and all snapshot payloads are removed. A protected snapshot
// stays as a stale entry while allow_protected_removal is false. Without a
// remaining snapshot the working copy becomes the committed save.
LabSaveTxResult lab_save_tx_recover(LabSaveTransaction *tx,
    bool allow_protected_removal, LabSaveRecoveryReport *report);

#endif
