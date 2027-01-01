#ifndef LAB_SAVE_SNAPSHOT_H
#define LAB_SAVE_SNAPSHOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Hosted model for skipping a save commit and backup when the staged working
// copy already equals the committed snapshot, based on the save_tree
// commit-snapshot equality pattern from Weeping of the Empire (MIT).
// It is not a file API, a backup routine or a console save path.
enum {
    LAB_SAVE_SNAPSHOT_MAX = 256,
};

typedef enum {
    LAB_SAVE_SNAPSHOT_OK,
    LAB_SAVE_SNAPSHOT_INVALID,
    LAB_SAVE_SNAPSHOT_NOT_FOUND,
    LAB_SAVE_SNAPSHOT_UNCHANGED,
} LabSaveSnapshotResult;

typedef struct {
    bool has_working;
    size_t working_bytes;
    uint8_t working[LAB_SAVE_SNAPSHOT_MAX];
    bool has_committed;
    size_t committed_bytes;
    uint8_t committed[LAB_SAVE_SNAPSHOT_MAX];
    bool has_backup;
    size_t backup_bytes;
    uint8_t backup[LAB_SAVE_SNAPSHOT_MAX];
    unsigned commits;
    unsigned backups;
    unsigned unchanged;
} LabSaveSnapshot;

void lab_save_snapshot_init(LabSaveSnapshot *state);

// Stage the working copy that a commit would write. Rejects empty, too large
// and missing data.
LabSaveSnapshotResult lab_save_snapshot_set_working(LabSaveSnapshot *state,
    const uint8_t *data, size_t bytes);

// Commit the working copy. The first commit creates no backup. A later commit
// first copies the previous committed snapshot to the backup. When the working
// copy equals the committed snapshot, no commit or backup happens and
// LAB_SAVE_SNAPSHOT_UNCHANGED is returned.
LabSaveSnapshotResult lab_save_snapshot_commit(LabSaveSnapshot *state);

// Return the committed snapshot or the backup. Outputs stay cleared unless
// the requested snapshot exists.
LabSaveSnapshotResult lab_save_snapshot_committed(const LabSaveSnapshot *state,
    const uint8_t **data, size_t *bytes);
LabSaveSnapshotResult lab_save_snapshot_backup(const LabSaveSnapshot *state,
    const uint8_t **data, size_t *bytes);

#endif
