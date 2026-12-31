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
    state->window = (LabGyroWindow){0};
    clear_rumble(state);
}

void lab_pad_motion_disconnect(LabPadMotionState *state) {
    if (!state) return;
    state->connected = false;
    state->window = (LabGyroWindow){0};
    clear_rumble(state);
}

bool lab_pad_bias_begin(LabPadMotionState *state, uint64_t now_ms) {
    if (!state || !state->connected) return false;
    state->window = (LabGyroWindow){.active = true, .start_ms = now_ms};
    return true;
}

LabBiasResult lab_pad_bias_feed(LabPadMotionState *state,
    const LabPadMotionRaw *raw, uint64_t now_ms) {
    if (!state || !state->connected || !state->window.active)
        return LAB_BIAS_INACTIVE;
    LabGyroWindow *w = &state->window;
    if (now_ms < w->start_ms) return LAB_BIAS_WAITING;
    if (now_ms - w->start_ms >= 2000) {
        w->active = false;
        return LAB_BIAS_TIMEOUT;
    }
    if (!raw || (w->count && now_ms <= w->last_ms)) return LAB_BIAS_WAITING;

    if (!raw->accel[0] && !raw->accel[1] && !raw->accel[2]) return LAB_BIAS_WAITING;

    // Synthetic stationary fixture: gravity within 1/8 g of 1 g. An empty
    // accelerometer report is missing data, even if all gyro axes are zero.
    int64_t magnitude2 = 0;
    for (unsigned i = 0; i < 3; ++i) {
        int64_t a = (int64_t)raw->accel[i] - state->calibration.accel_bias[i];
        magnitude2 += a * a;
    }
    if (!magnitude2) return LAB_BIAS_WAITING;
    if (magnitude2 < 7168 * 7168 || magnitude2 > 9216 * 9216) {
        w->active = false;
        return LAB_BIAS_MOVED;
    }
    // Do not combine windows separated by a sensor outage.
    if (w->count && now_ms - w->last_ms > 50)
        *w = (LabGyroWindow){.active = true, .start_ms = w->start_ms};
    w->last_ms = now_ms;
    for (unsigned i = 0; i < 3; ++i) {
        int16_t v = raw->gyro[i];
        if (!w->count || v < w->low[i]) w->low[i] = v;
        if (!w->count || v > w->high[i]) w->high[i] = v;
        if (v < -256 || v > 256 || w->high[i] - w->low[i] > 32) {
            w->active = false;
            return LAB_BIAS_MOVED;
        }
        w->sum[i] += v;
    }
    if (++w->count < LAB_PAD_BIAS_SAMPLES) return LAB_BIAS_WAITING;
    for (unsigned i = 0; i < 3; ++i)
        state->calibration.gyro_bias[i] = (int16_t)(w->sum[i] / LAB_PAD_BIAS_SAMPLES);
    w->active = false;
    return LAB_BIAS_APPLIED;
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
