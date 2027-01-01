#include "save_snapshot.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "save snapshot contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static int expect_snapshot(LabSaveSnapshotResult (*get)(const LabSaveSnapshot *,
    const uint8_t **, size_t *), const LabSaveSnapshot *state, const char *text) {
    const uint8_t *data = NULL;
    size_t bytes = 0;
    if (get(state, &data, &bytes) != LAB_SAVE_SNAPSHOT_OK) return 0;
    return data && bytes == strlen(text) && !memcmp(data, text, bytes);
}

int main(void) {
    LabSaveSnapshot state;
    const uint8_t *data = NULL;
    size_t bytes = 0;
    const uint8_t oversized[LAB_SAVE_SNAPSHOT_MAX + 1] = {1};
    unsigned rejected = 0;

    lab_save_snapshot_init(&state);
    CHECK(lab_save_snapshot_commit(&state) == LAB_SAVE_SNAPSHOT_INVALID);
    CHECK(lab_save_snapshot_set_working(&state, NULL, 1) == LAB_SAVE_SNAPSHOT_INVALID);
    CHECK(lab_save_snapshot_set_working(&state, (const uint8_t *)"", 0)
        == LAB_SAVE_SNAPSHOT_INVALID);
    CHECK(lab_save_snapshot_set_working(&state, oversized, sizeof(oversized))
        == LAB_SAVE_SNAPSHOT_INVALID);
    CHECK(lab_save_snapshot_committed(&state, &data, &bytes)
        == LAB_SAVE_SNAPSHOT_NOT_FOUND && !data && !bytes);
    CHECK(lab_save_snapshot_backup(&state, &data, &bytes)
        == LAB_SAVE_SNAPSHOT_NOT_FOUND && !data && !bytes);
    rejected += 6;
    puts("PASS save snapshot initial state and argument checks");

    CHECK(lab_save_snapshot_set_working(&state, (const uint8_t *)"save-v1", 7)
        == LAB_SAVE_SNAPSHOT_OK);
    CHECK(lab_save_snapshot_commit(&state) == LAB_SAVE_SNAPSHOT_OK);
    CHECK(state.commits == 1 && state.backups == 0 && state.unchanged == 0);
    CHECK(expect_snapshot(lab_save_snapshot_committed, &state, "save-v1"));
    CHECK(lab_save_snapshot_backup(&state, &data, &bytes)
        == LAB_SAVE_SNAPSHOT_NOT_FOUND && !data && !bytes);
    rejected++;
    puts("PASS first save snapshot commit creates no backup");

    // Re-committing identical bytes skips both the commit and the backup.
    CHECK(lab_save_snapshot_commit(&state) == LAB_SAVE_SNAPSHOT_UNCHANGED);
    CHECK(state.commits == 1 && state.backups == 0 && state.unchanged == 1);
    CHECK(lab_save_snapshot_set_working(&state, (const uint8_t *)"save-v1", 7)
        == LAB_SAVE_SNAPSHOT_OK);
    CHECK(lab_save_snapshot_commit(&state) == LAB_SAVE_SNAPSHOT_UNCHANGED);
    CHECK(state.commits == 1 && state.backups == 0 && state.unchanged == 2);
    puts("PASS equal commit snapshot skips duplicate backup churn");

    // A changed working copy backs up the previous committed snapshot once.
    CHECK(lab_save_snapshot_set_working(&state, (const uint8_t *)"save-v2", 7)
        == LAB_SAVE_SNAPSHOT_OK);
    CHECK(lab_save_snapshot_commit(&state) == LAB_SAVE_SNAPSHOT_OK);
    CHECK(state.commits == 2 && state.backups == 1 && state.unchanged == 2);
    CHECK(expect_snapshot(lab_save_snapshot_committed, &state, "save-v2"));
    CHECK(expect_snapshot(lab_save_snapshot_backup, &state, "save-v1"));
    puts("PASS changed save snapshot keeps the prior committed backup");

    // Repeating the current committed bytes does not replace the backup.
    CHECK(lab_save_snapshot_commit(&state) == LAB_SAVE_SNAPSHOT_UNCHANGED);
    CHECK(state.commits == 2 && state.backups == 1 && state.unchanged == 3);
    CHECK(expect_snapshot(lab_save_snapshot_backup, &state, "save-v1"));
    CHECK(lab_save_snapshot_committed(NULL, &data, &bytes)
        == LAB_SAVE_SNAPSHOT_INVALID && !data && !bytes);
    CHECK(lab_save_snapshot_backup(&state, NULL, &bytes)
        == LAB_SAVE_SNAPSHOT_INVALID);
    rejected += 2;
    CHECK(lab_save_snapshot_committed(&state, &data, NULL)
        == LAB_SAVE_SNAPSHOT_INVALID);
    rejected++;
    printf("PASS save snapshot contract: commits=%u backups=%u unchanged=%u rejected=%u\n",
        state.commits, state.backups, state.unchanged, rejected);
    return 0;
}
