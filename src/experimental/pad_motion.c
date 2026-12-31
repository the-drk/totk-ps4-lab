#include "pad_motion.h"

#include <stddef.h>

static float scale_clamped(int32_t raw, int16_t bias, float range) {
    float value = (float)(raw - bias) * range / 32768.0f;
    if (value > range) return range;
    if (value < -range) return -range;
    return value;
}

static void clear_rumble(LabPadMotionState *state) {
    state->rumble_small = 0;
    state->rumble_large = 0;
    state->rumble_remaining_ms = 0;
}

void lab_pad_motion_init(LabPadMotionState *state) {
    if (!state) return;
    *state = (LabPadMotionState){0};
}

bool lab_pad_calibration_set(LabPadCalibration *calibration,
    const int16_t gyro_bias[3], const int16_t accel_bias[3]) {
    if (!calibration || !gyro_bias || !accel_bias) return false;
    for (unsigned axis = 0; axis < 3; ++axis) {
        calibration->gyro_bias[axis] = gyro_bias[axis];
        calibration->accel_bias[axis] = accel_bias[axis];
    }
    return true;
}

void lab_pad_motion_connect(LabPadMotionState *state) {
    if (!state) return;
    state->connected = true;
    clear_rumble(state);
}

void lab_pad_motion_disconnect(LabPadMotionState *state) {
    if (!state) return;
    state->connected = false;
    clear_rumble(state);
}

bool lab_pad_motion_sample(const LabPadMotionState *state,
    const LabPadMotionRaw *raw, LabPadMotion *out) {
    if (!out) return false;
    if (!state || !raw || !state->connected) {
        if (out) *out = (LabPadMotion){0};
        return false;
    }
    for (unsigned axis = 0; axis < 3; ++axis) {
        out->gyro_dps[axis] = scale_clamped(raw->gyro[axis],
            state->calibration.gyro_bias[axis], (float)LAB_PAD_GYRO_RANGE_DPS);
        out->accel_g[axis] = scale_clamped(raw->accel[axis],
            state->calibration.accel_bias[axis], (float)LAB_PAD_ACCEL_RANGE_G);
    }
    return true;
}

bool lab_pad_rumble_set(LabPadMotionState *state,
    unsigned small, unsigned large, unsigned duration_ms) {
    if (!state || !state->connected || small > LAB_PAD_RUMBLE_MAX
        || large > LAB_PAD_RUMBLE_MAX || !duration_ms) return false;
    state->rumble_small = small;
    state->rumble_large = large;
    state->rumble_remaining_ms = duration_ms;
    return true;
}

void lab_pad_rumble_tick(LabPadMotionState *state, unsigned elapsed_ms) {
    if (!state) return;
    if (!state->connected || !state->rumble_remaining_ms) {
        clear_rumble(state);
        return;
    }
    if (elapsed_ms >= state->rumble_remaining_ms) {
        clear_rumble(state);
        return;
    }
    state->rumble_remaining_ms -= elapsed_ms;
}
