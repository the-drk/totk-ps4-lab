#include "save_snapshot.h"

#include <string.h>

void lab_save_snapshot_init(LabSaveSnapshot *state) {
    if (!state) return;
    memset(state, 0, sizeof(*state));
}

LabSaveSnapshotResult lab_save_snapshot_set_working(LabSaveSnapshot *state,
    const uint8_t *data, size_t bytes) {
    if (!state || !data || bytes == 0 || bytes > LAB_SAVE_SNAPSHOT_MAX)
        return LAB_SAVE_SNAPSHOT_INVALID;
    memset(state->working, 0, sizeof(state->working));
    memcpy(state->working, data, bytes);
    state->working_bytes = bytes;
    state->has_working = true;
    return LAB_SAVE_SNAPSHOT_OK;
}

static bool same_payload(const uint8_t *data, size_t bytes,
    const uint8_t *other, size_t other_bytes) {
    return bytes == other_bytes && (bytes == 0 || memcmp(data, other, bytes) == 0);
}

LabSaveSnapshotResult lab_save_snapshot_commit(LabSaveSnapshot *state) {
    if (!state || !state->has_working)
        return LAB_SAVE_SNAPSHOT_INVALID;
    if (state->has_committed
        && same_payload(state->working, state->working_bytes,
            state->committed, state->committed_bytes)) {
        ++state->unchanged;
        return LAB_SAVE_SNAPSHOT_UNCHANGED;
    }
    if (state->has_committed) {
        memcpy(state->backup, state->committed, state->committed_bytes);
        state->backup_bytes = state->committed_bytes;
        state->has_backup = true;
        ++state->backups;
    }
    memcpy(state->committed, state->working, state->working_bytes);
    state->committed_bytes = state->working_bytes;
    state->has_committed = true;
    ++state->commits;
    return LAB_SAVE_SNAPSHOT_OK;
}

static LabSaveSnapshotResult snapshot_view(bool present, const uint8_t *payload,
    size_t payload_bytes, const uint8_t **data, size_t *bytes) {
    if (data) *data = NULL;
    if (bytes) *bytes = 0;
    if (!data || !bytes) return LAB_SAVE_SNAPSHOT_INVALID;
    if (!present) return LAB_SAVE_SNAPSHOT_NOT_FOUND;
    *data = payload;
    *bytes = payload_bytes;
    return LAB_SAVE_SNAPSHOT_OK;
}

LabSaveSnapshotResult lab_save_snapshot_committed(const LabSaveSnapshot *state,
    const uint8_t **data, size_t *bytes) {
    if (!state) {
        if (data) *data = NULL;
        if (bytes) *bytes = 0;
        return LAB_SAVE_SNAPSHOT_INVALID;
    }
    return snapshot_view(state->has_committed, state->committed,
        state->committed_bytes, data, bytes);
}

LabSaveSnapshotResult lab_save_snapshot_backup(const LabSaveSnapshot *state,
    const uint8_t **data, size_t *bytes) {
    if (!state) {
        if (data) *data = NULL;
        if (bytes) *bytes = 0;
        return LAB_SAVE_SNAPSHOT_INVALID;
    }
    return snapshot_view(state->has_backup, state->backup,
        state->backup_bytes, data, bytes);
}
