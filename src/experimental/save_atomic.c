#include "save_atomic.h"

#include <string.h>

static void discard_temp(LabSaveAtomic *state) {
    state->temp_open = false;
    state->flushed = false;
    state->synced = false;
    state->temp_bytes = 0;
    state->written = 0;
    state->temp_present = false;
}

void lab_save_atomic_init(LabSaveAtomic *state) {
    if (!state) return;
    memset(state, 0, sizeof(*state));
}

LabSaveAtomicResult lab_save_atomic_begin(LabSaveAtomic *state,
    const uint8_t *data, size_t bytes) {
    if (!state || !data || bytes == 0 || bytes > LAB_SAVE_ATOMIC_MAX
        || state->temp_present)
        return LAB_SAVE_ATOMIC_INVALID;
    memset(state->temp, 0, sizeof(state->temp));
    memcpy(state->temp, data, bytes);
    state->temp_bytes = bytes;
    state->written = 0;
    state->flushed = false;
    state->synced = false;
    state->temp_open = true;
    state->temp_present = true;
    return LAB_SAVE_ATOMIC_OK;
}

LabSaveAtomicResult lab_save_atomic_write(LabSaveAtomic *state, size_t bytes) {
    if (!state || !state->temp_open || bytes == 0
        || bytes > state->temp_bytes - state->written)
        return LAB_SAVE_ATOMIC_INVALID;
    state->written += bytes;
    return LAB_SAVE_ATOMIC_OK;
}

LabSaveAtomicResult lab_save_atomic_flush(LabSaveAtomic *state, bool ok) {
    if (!state || !state->temp_open) return LAB_SAVE_ATOMIC_INVALID;
    if (!ok) {
        discard_temp(state);
        return LAB_SAVE_ATOMIC_IO;
    }
    state->flushed = true;
    return LAB_SAVE_ATOMIC_OK;
}

LabSaveAtomicResult lab_save_atomic_sync(LabSaveAtomic *state, bool ok) {
    if (!state || !state->temp_open || !state->flushed)
        return LAB_SAVE_ATOMIC_INVALID;
    if (!ok) {
        discard_temp(state);
        return LAB_SAVE_ATOMIC_IO;
    }
    state->synced = true;
    return LAB_SAVE_ATOMIC_OK;
}

LabSaveAtomicResult lab_save_atomic_close(LabSaveAtomic *state, bool ok) {
    if (!state || !state->temp_open) return LAB_SAVE_ATOMIC_INVALID;
    if (!ok) {
        discard_temp(state);
        return LAB_SAVE_ATOMIC_IO;
    }
    state->temp_open = false;
    return LAB_SAVE_ATOMIC_OK;
}

LabSaveAtomicResult lab_save_atomic_publish(LabSaveAtomic *state,
    bool link_supported, bool link_ok, bool rename_ok) {
    if (!state || state->temp_open || !state->flushed || !state->synced
        || state->written != state->temp_bytes)
        return LAB_SAVE_ATOMIC_INVALID;
    bool published = link_supported ? link_ok : rename_ok;
    if (!published) {
        discard_temp(state);
        return LAB_SAVE_ATOMIC_IO;
    }
    memcpy(state->published, state->temp, state->temp_bytes);
    state->published_bytes = state->temp_bytes;
    state->has_published = true;
    discard_temp(state);
    return LAB_SAVE_ATOMIC_OK;
}

LabSaveAtomicResult lab_save_atomic_abort(LabSaveAtomic *state) {
    if (!state || !state->temp_present) return LAB_SAVE_ATOMIC_INVALID;
    discard_temp(state);
    return LAB_SAVE_ATOMIC_OK;
}

LabSaveAtomicResult lab_save_atomic_published(const LabSaveAtomic *state,
    const uint8_t **data, size_t *bytes) {
    if (data) *data = NULL;
    if (bytes) *bytes = 0;
    if (!state || !data || !bytes) return LAB_SAVE_ATOMIC_INVALID;
    if (!state->has_published) return LAB_SAVE_ATOMIC_NOT_FOUND;
    *data = state->published;
    *bytes = state->published_bytes;
    return LAB_SAVE_ATOMIC_OK;
}
