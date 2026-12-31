#ifndef LAB_PAD_MOTION_H
#define LAB_PAD_MOTION_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for DualShock 4 motion calibration and rumble state. It does
// not read hardware, define a HID adapter or claim PS4 device behavior.
enum {
    LAB_PAD_ACCEL_RANGE_G = 4,
    LAB_PAD_GYRO_RANGE_DPS = 2000,
    LAB_PAD_BIAS_SAMPLES = 32,
    LAB_PAD_RUMBLE_MAX = 255,
};

typedef struct {
    int16_t gyro[3];
    int16_t accel[3];
} LabPadMotionRaw;

typedef struct {
    int16_t gyro_bias[3];
    int16_t accel_bias[3];
} LabPadCalibration;

typedef struct {
    float gyro_dps[3];
    float accel_g[3];
} LabPadMotion;

typedef struct {
    uint64_t start_ms, last_ms;
    int32_t sum[3];
    int16_t low[3], high[3];
    unsigned count;
    bool active;
} LabGyroWindow;

typedef enum {
    LAB_BIAS_INACTIVE, LAB_BIAS_WAITING, LAB_BIAS_MOVED, LAB_BIAS_TIMEOUT, LAB_BIAS_APPLIED
} LabBiasResult;

typedef struct {
    LabPadCalibration calibration;
    LabGyroWindow window;
    unsigned rumble_small, rumble_large, rumble_remaining_ms;
    bool connected;
} LabPadMotionState;

// Clear state. The controller starts disconnected with zero calibration.
void lab_pad_motion_init(LabPadMotionState *state);

// Apply device calibration biases. Rejects null arguments.
bool lab_pad_calibration_set(LabPadCalibration *calibration,
    const int16_t gyro_bias[3], const int16_t accel_bias[3]);

// Mark the controller connected or disconnected. Disconnect clears rumble and
// samples; reconnect keeps the stored calibration.
void lab_pad_motion_connect(LabPadMotionState *state);
void lab_pad_motion_disconnect(LabPadMotionState *state);

// Begin a stationary measurement. Feed fresh timestamped reports until the
// result leaves WAITING. Only APPLIED replaces the stored gyro bias.
bool lab_pad_bias_begin(LabPadMotionState *state, uint64_t now_ms);
LabBiasResult lab_pad_bias_feed(LabPadMotionState *state,
    const LabPadMotionRaw *raw, uint64_t now_ms);

// Convert one raw sample with the stored calibration. Values are clamped to
// the configured full-scale ranges. Returns false and zeroes out when
// disconnected or given a null argument.
bool lab_pad_motion_sample(const LabPadMotionState *state,
    const LabPadMotionRaw *raw, LabPadMotion *out);

// Set both rumble motors for duration_ms. Rejects values above 255, zero
// duration, a disconnected controller or a null state without changing state.
bool lab_pad_rumble_set(LabPadMotionState *state,
    unsigned small, unsigned large, unsigned duration_ms);

// Advance rumble time. Remaining time and motor strengths clear when the
// duration expires.
void lab_pad_rumble_tick(LabPadMotionState *state, unsigned elapsed_ms);

#endif
