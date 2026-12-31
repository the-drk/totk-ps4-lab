#include "pad_motion.h"

#include <math.h>
#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "pad motion contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static int near(float value, float expected) {
    return fabsf(value - expected) < 0.01f;
}

int main(void) {
    LabPadMotionState state;
    LabPadMotion motion;
    LabPadMotionRaw raw = {{16384, 0, -8192}, {8192, 0, -8192}};
    const int16_t zero_bias[3] = {0, 0, 0};

    lab_pad_motion_init(&state);
    CHECK(!state.connected);
    CHECK(!lab_pad_motion_sample(&state, &raw, &motion));
    CHECK(near(motion.gyro_dps[0], 0.0f) && near(motion.accel_g[0], 0.0f));
    CHECK(!lab_pad_rumble_set(&state, 64, 128, 100));

    // Calibration rejects missing inputs and stores explicit device biases.
    CHECK(!lab_pad_calibration_set(NULL, zero_bias, zero_bias));
    CHECK(!lab_pad_calibration_set(&state.calibration, NULL, zero_bias));
    CHECK(!lab_pad_calibration_set(&state.calibration, zero_bias, NULL));
    lab_pad_motion_connect(&state);
    CHECK(state.connected);
    CHECK(lab_pad_calibration_set(&state.calibration, zero_bias, zero_bias));
    CHECK(lab_pad_motion_sample(&state, &raw, &motion));
    CHECK(near(motion.gyro_dps[0], 1000.0f) && near(motion.gyro_dps[2], -500.0f));
    CHECK(near(motion.accel_g[0], 1.0f) && near(motion.accel_g[2], -1.0f));
    CHECK(!lab_pad_motion_sample(&state, NULL, &motion));
    CHECK(!lab_pad_motion_sample(NULL, &raw, &motion));
    CHECK(!lab_pad_motion_sample(&state, &raw, NULL));
    puts("PASS pad motion identity calibration and null refusal");

    // Bias removal uses signed differences and clamps at full scale.
    const int16_t gyro_bias[3] = {4096, 0, -4096};
    const int16_t accel_bias[3] = {4096, 0, -4096};
    CHECK(lab_pad_calibration_set(&state.calibration, gyro_bias, accel_bias));
    raw = (LabPadMotionRaw){{12288, 0, 0}, {12288, 0, 0}};
    CHECK(lab_pad_motion_sample(&state, &raw, &motion));
    CHECK(near(motion.gyro_dps[0], 500.0f) && near(motion.gyro_dps[1], 0.0f));
    CHECK(near(motion.gyro_dps[2], 250.0f));
    CHECK(near(motion.accel_g[0], 1.0f) && near(motion.accel_g[1], 0.0f));
    CHECK(near(motion.accel_g[2], 0.5f));
    const int16_t low_bias[3] = {-32768, 0, 0};
    const int16_t high_bias[3] = {32767, 0, 0};
    CHECK(lab_pad_calibration_set(&state.calibration, low_bias, high_bias));
    raw = (LabPadMotionRaw){{32767, 0, 0}, {-32768, 0, 0}};
    CHECK(lab_pad_motion_sample(&state, &raw, &motion));
    CHECK(near(motion.gyro_dps[0], 2000.0f));
    CHECK(near(motion.accel_g[0], -4.0f));
    puts("PASS pad motion bias removal and full-scale clamp");

    // Rumble rejects invalid values without changing the active command.
    CHECK(lab_pad_rumble_set(&state, 64, 128, 100));
    CHECK(!lab_pad_rumble_set(&state, 256, 128, 100));
    CHECK(!lab_pad_rumble_set(&state, 64, 256, 100));
    CHECK(!lab_pad_rumble_set(&state, 64, 128, 0));
    CHECK(state.rumble_small == 64 && state.rumble_large == 128
        && state.rumble_remaining_ms == 100);
    lab_pad_rumble_tick(&state, 40);
    CHECK(state.rumble_small == 64 && state.rumble_large == 128
        && state.rumble_remaining_ms == 60);
    lab_pad_rumble_tick(&state, 0);
    CHECK(state.rumble_remaining_ms == 60);
    lab_pad_rumble_tick(&state, 60);
    CHECK(!state.rumble_small && !state.rumble_large && !state.rumble_remaining_ms);
    lab_pad_rumble_tick(&state, 1000);
    CHECK(!state.rumble_small && !state.rumble_large && !state.rumble_remaining_ms);
    puts("PASS pad rumble bounds and duration expiry");

    // Disconnect clears vibration and samples; reconnect keeps calibration.
    CHECK(lab_pad_rumble_set(&state, 10, 20, 500));
    lab_pad_motion_disconnect(&state);
    CHECK(!state.connected && !state.rumble_small && !state.rumble_large
        && !state.rumble_remaining_ms);
    raw = (LabPadMotionRaw){{16384, 0, 0}, {8192, 0, 0}};
    CHECK(!lab_pad_motion_sample(&state, &raw, &motion));
    CHECK(near(motion.gyro_dps[0], 0.0f) && near(motion.accel_g[0], 0.0f));
    CHECK(!lab_pad_rumble_set(&state, 1, 1, 10));
    lab_pad_rumble_tick(&state, 100);
    CHECK(!state.rumble_small && !state.rumble_large && !state.rumble_remaining_ms);
    lab_pad_motion_connect(&state);
    CHECK(lab_pad_motion_sample(&state, &raw, &motion));
    CHECK(near(motion.gyro_dps[0], 2000.0f));
    CHECK(state.calibration.gyro_bias[0] == -32768
        && state.calibration.accel_bias[0] == 32767);
    puts("PASS pad motion disconnect clear and reconnect calibration");

    printf("PASS pad motion and rumble contract: gyro_dps=%d accel_g=%d "
        "disconnect_zero=1 rejected=1 rumble_ms=60\n",
        LAB_PAD_GYRO_RANGE_DPS, LAB_PAD_ACCEL_RANGE_G);
    return 0;
}
