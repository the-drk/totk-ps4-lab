#include "save_recovery.h"

#include <string.h>

void lab_save_tx_init(LabSaveTransaction *tx) {
    if (!tx) return;
    memset(tx, 0, sizeof(*tx));
}

LabSaveTxResult lab_save_tx_add_snapshot(LabSaveTransaction *tx,
    uint32_t generation, const uint8_t *progress, size_t bytes,
    uint8_t marker, bool protected_slot) {
    if (!tx || !progress || bytes == 0 || bytes > LAB_SAVE_RECOVERY_MAX
        || generation == 0)
        return LAB_SAVE_RECOVERY_INVALID;
    if (tx->snapshot_count == LAB_SAVE_RECOVERY_SLOTS)
        return LAB_SAVE_RECOVERY_FULL;
    if (tx->snapshot_count
        && generation <= tx->snapshots[tx->snapshot_count - 1].generation)
        return LAB_SAVE_RECOVERY_INVALID;
    LabSaveSnapshot *slot = &tx->snapshots[tx->snapshot_count++];
    memset(slot, 0, sizeof(*slot));
    slot->generation = generation;
    slot->progress_bytes = bytes;
    memcpy(slot->progress, progress, bytes);
    slot->marker = marker;
    slot->protected_slot = protected_slot;
    return LAB_SAVE_RECOVERY_OK;
}

LabSaveTxResult lab_save_tx_write_work(LabSaveTransaction *tx,
    const uint8_t *progress, size_t bytes, uint8_t marker) {
    if (!tx || !progress || bytes == 0 || bytes > LAB_SAVE_RECOVERY_MAX)
        return LAB_SAVE_RECOVERY_INVALID;
    memcpy(tx->work_progress, progress, bytes);
    tx->work_bytes = bytes;
    tx->work_marker = marker;
    tx->has_work = true;
    return LAB_SAVE_RECOVERY_OK;
}

LabSaveTxResult lab_save_tx_commit(LabSaveTransaction *tx) {
    if (!tx || !tx->has_work) return LAB_SAVE_RECOVERY_INVALID;
    memcpy(tx->committed_progress, tx->work_progress, tx->work_bytes);
    tx->committed_bytes = tx->work_bytes;
    tx->committed_marker = tx->work_marker;
    tx->has_committed = true;
    return LAB_SAVE_RECOVERY_OK;
}

LabSaveTxResult lab_save_tx_recover(LabSaveTransaction *tx,
    bool allow_protected_removal, LabSaveRecoveryReport *report) {
    if (!tx || !report) return LAB_SAVE_RECOVERY_INVALID;
    memset(report, 0, sizeof(*report));

    int active = -1;
    for (uint32_t index = 0; index < tx->snapshot_count; index++) {
        if (!tx->snapshots[index].payload_removed) active = (int)index;
    }
    if (active >= 0) {
        const LabSaveSnapshot *source = &tx->snapshots[active];
        memcpy(tx->work_progress, source->progress, source->progress_bytes);
        tx->work_bytes = source->progress_bytes;
        tx->work_marker = source->marker;
        tx->has_work = true;
    }

    // Remove each snapshot payload and compact the list. A protected snapshot
    // stays only while its directory removal is not allowed.
    uint32_t kept = 0;
    for (uint32_t index = 0; index < tx->snapshot_count; index++) {
        LabSaveSnapshot *slot = &tx->snapshots[index];
        if (!slot->payload_removed) {
            memset(slot->progress, 0, sizeof(slot->progress));
            slot->progress_bytes = 0;
            slot->payload_removed = true;
        }
        if (slot->protected_slot && !allow_protected_removal) {
            if (kept != index) tx->snapshots[kept] = *slot;
            kept++;
        }
    }
    tx->snapshot_count = kept;
    report->stale_snapshots = kept;

    if (active >= 0) {
        report->outcome = LAB_SAVE_RECOVERY_RECOVERED;
    } else if (kept > 0) {
        report->outcome = LAB_SAVE_RECOVERY_STALE;
    } else if (tx->has_work) {
        memcpy(tx->committed_progress, tx->work_progress, tx->work_bytes);
        tx->committed_bytes = tx->work_bytes;
        tx->committed_marker = tx->work_marker;
        tx->has_committed = true;
        report->outcome = LAB_SAVE_RECOVERY_COMMITTED;
    } else {
        report->outcome = LAB_SAVE_RECOVERY_EMPTY;
    }
    return LAB_SAVE_RECOVERY_OK;
}
