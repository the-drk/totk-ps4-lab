#include "save_recovery.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "save recovery contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static const uint8_t first[5] = {'f', 'i', 'r', 's', 't'};
static const uint8_t second[6] = {'s', 'e', 'c', 'o', 'n', 'd'};
static const uint8_t third[5] = {'t', 'h', 'i', 'r', 'd'};
static const uint8_t blob[LAB_SAVE_RECOVERY_MAX + 1] = {1};

static int work_is(const LabSaveTransaction *tx, const uint8_t *text, size_t bytes,
    uint8_t marker) {
    return tx->has_work && tx->work_bytes == bytes && tx->work_marker == marker
        && !memcmp(tx->work_progress, text, bytes);
}

static int committed_is(const LabSaveTransaction *tx, const uint8_t *text,
    size_t bytes, uint8_t marker) {
    return tx->has_committed && tx->committed_bytes == bytes
        && tx->committed_marker == marker
        && !memcmp(tx->committed_progress, text, bytes);
}

int main(void) {
    LabSaveTransaction tx;
    LabSaveRecoveryReport report;
    unsigned rejected = 0;

    lab_save_tx_init(&tx);
    CHECK(lab_save_tx_add_snapshot(NULL, 1, first, sizeof(first), 1, false)
        == LAB_SAVE_RECOVERY_INVALID);
    CHECK(lab_save_tx_add_snapshot(&tx, 0, first, sizeof(first), 1, false)
        == LAB_SAVE_RECOVERY_INVALID);
    CHECK(lab_save_tx_add_snapshot(&tx, 1, NULL, sizeof(first), 1, false)
        == LAB_SAVE_RECOVERY_INVALID);
    CHECK(lab_save_tx_add_snapshot(&tx, 1, first, 0, 1, false)
        == LAB_SAVE_RECOVERY_INVALID);
    CHECK(lab_save_tx_add_snapshot(&tx, 1, blob, sizeof(blob), 1, false)
        == LAB_SAVE_RECOVERY_INVALID);
    CHECK(lab_save_tx_add_snapshot(&tx, 1, first, sizeof(first), 1, false)
        == LAB_SAVE_RECOVERY_OK);
    CHECK(lab_save_tx_add_snapshot(&tx, 1, second, sizeof(second), 2, false)
        == LAB_SAVE_RECOVERY_INVALID);
    CHECK(lab_save_tx_commit(&tx) == LAB_SAVE_RECOVERY_INVALID);
    CHECK(lab_save_tx_recover(&tx, false, NULL) == LAB_SAVE_RECOVERY_INVALID);
    rejected += 8;
    CHECK(lab_save_tx_add_snapshot(&tx, 2, second, sizeof(second), 2, false)
        == LAB_SAVE_RECOVERY_OK);
    for (uint32_t generation = 3; generation <= 4; generation++) {
        CHECK(lab_save_tx_add_snapshot(&tx, generation, third, sizeof(third),
            (uint8_t)generation, false) == LAB_SAVE_RECOVERY_OK);
    }
    CHECK(lab_save_tx_add_snapshot(&tx, 5, third, sizeof(third), 5, false)
        == LAB_SAVE_RECOVERY_FULL);
    puts("PASS save recovery snapshot validation");

    // Start over with the partial-removal fixture from the upstream pattern:
    // an older protected snapshot and a newer removable snapshot.
    lab_save_tx_init(&tx);
    CHECK(lab_save_tx_add_snapshot(&tx, 1, first, sizeof(first), 1, true)
        == LAB_SAVE_RECOVERY_OK);
    CHECK(lab_save_tx_add_snapshot(&tx, 2, second, sizeof(second), 2, false)
        == LAB_SAVE_RECOVERY_OK);
    CHECK(lab_save_tx_recover(&tx, false, &report) == LAB_SAVE_RECOVERY_OK);
    CHECK(report.outcome == LAB_SAVE_RECOVERY_RECOVERED
        && report.stale_snapshots == 1);
    CHECK(work_is(&tx, second, sizeof(second), 2));
    CHECK(tx.snapshot_count == 1
        && tx.snapshots[0].generation == 1
        && tx.snapshots[0].payload_removed
        && tx.snapshots[0].progress_bytes == 0);
    puts("PASS save recovery promotes newer snapshot and keeps protected stale slot");

    // A repeated recovery must not restore the stale payload over the work copy.
    CHECK(lab_save_tx_recover(&tx, false, &report) == LAB_SAVE_RECOVERY_OK);
    CHECK(report.outcome == LAB_SAVE_RECOVERY_STALE
        && report.stale_snapshots == 1);
    CHECK(work_is(&tx, second, sizeof(second), 2));
    puts("PASS save recovery stale slot does not overwrite new work");

    // Commit new progress, then remove the stale slot on the next startup.
    CHECK(lab_save_tx_write_work(&tx, third, sizeof(third), 2)
        == LAB_SAVE_RECOVERY_OK);
    CHECK(lab_save_tx_commit(&tx) == LAB_SAVE_RECOVERY_OK);
    CHECK(committed_is(&tx, third, sizeof(third), 2));
    CHECK(lab_save_tx_recover(&tx, true, &report) == LAB_SAVE_RECOVERY_OK);
    CHECK(report.outcome == LAB_SAVE_RECOVERY_COMMITTED
        && report.stale_snapshots == 0 && tx.snapshot_count == 0);
    CHECK(committed_is(&tx, third, sizeof(third), 2)
        && work_is(&tx, third, sizeof(third), 2));
    puts("PASS save recovery cleans stale slot and commits third progress");

    // Load-only restart finalizes the working copy without a new commit.
    LabSaveTransaction load_tx;
    lab_save_tx_init(&load_tx);
    CHECK(lab_save_tx_add_snapshot(&load_tx, 1, first, sizeof(first), 1, true)
        == LAB_SAVE_RECOVERY_OK);
    CHECK(lab_save_tx_add_snapshot(&load_tx, 2, second, sizeof(second), 2, false)
        == LAB_SAVE_RECOVERY_OK);
    CHECK(lab_save_tx_recover(&load_tx, false, &report) == LAB_SAVE_RECOVERY_OK);
    CHECK(report.outcome == LAB_SAVE_RECOVERY_RECOVERED
        && work_is(&load_tx, second, sizeof(second), 2));
    CHECK(lab_save_tx_recover(&load_tx, true, &report) == LAB_SAVE_RECOVERY_OK);
    CHECK(report.outcome == LAB_SAVE_RECOVERY_COMMITTED
        && report.stale_snapshots == 0 && load_tx.snapshot_count == 0);
    CHECK(committed_is(&load_tx, second, sizeof(second), 2));
    puts("PASS save recovery load-only restart commits second progress");

    // A fresh profile with no transaction or work data reports empty.
    LabSaveTransaction empty_tx;
    lab_save_tx_init(&empty_tx);
    CHECK(lab_save_tx_recover(&empty_tx, false, &report) == LAB_SAVE_RECOVERY_OK);
    CHECK(report.outcome == LAB_SAVE_RECOVERY_EMPTY
        && report.stale_snapshots == 0 && !empty_tx.has_committed);
    printf("PASS save recovery contract: snapshots=2 recovered=1 stale=1 "
        "committed=2 rejected=%u\n", rejected);
    return 0;
}
