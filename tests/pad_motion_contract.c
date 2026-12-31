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
    // Empty sensor reports cannot dilute a measured bias. Zero angular
    // velocity with a gravity reading is valid on all three axes.
    LabPadMotionRaw empty = {0}, still = {{0, 0, 0}, {0, 0, 8192}};
    lab_pad_motion_disconnect(&state);
    CHECK(!lab_pad_bias_begin(&state, 0));
    lab_pad_motion_connect(&state);
    CHECK(lab_pad_calibration_set(&state.calibration, gyro_bias, zero_bias));
    CHECK(lab_pad_bias_begin(&state, 0));
    for (unsigned i = 0; i < LAB_PAD_BIAS_SAMPLES; ++i) {
        CHECK(lab_pad_bias_feed(&state, &empty, 4*i) == LAB_BIAS_WAITING);
        CHECK(state.calibration.gyro_bias[0] == 4096);
        CHECK(lab_pad_bias_feed(&state, &still, 4*i+1) ==
            (i+1 == LAB_PAD_BIAS_SAMPLES ? LAB_BIAS_APPLIED : LAB_BIAS_WAITING));
    }
    CHECK(state.calibration.gyro_bias[0] == 0);
    CHECK(lab_pad_bias_feed(&state, &still, 200) == LAB_BIAS_INACTIVE);

    CHECK(lab_pad_bias_begin(&state, 200));
    CHECK(lab_pad_bias_feed(&state, &still, 200) == LAB_BIAS_WAITING);
    CHECK(lab_pad_bias_feed(&state, &still, 200) == LAB_BIAS_WAITING);
    CHECK(lab_pad_bias_feed(&state, &still, 199) == LAB_BIAS_WAITING);
    CHECK(state.window.count == 1);
    for (unsigned i = 0; i < LAB_PAD_BIAS_SAMPLES; ++i) {
        still.gyro[0] = (i % 2) ? -51 : -49;
        still.gyro[2] = 80;
        CHECK(lab_pad_bias_feed(&state, &still, 300+4*i) ==
            (i+1 == LAB_PAD_BIAS_SAMPLES ? LAB_BIAS_APPLIED : LAB_BIAS_WAITING));
    }
    CHECK(state.calibration.gyro_bias[0] == -50 && state.calibration.gyro_bias[2] == 80);
    still.gyro[0] = -50;
    CHECK(lab_pad_motion_sample(&state, &still, &motion));
    CHECK(near(motion.gyro_dps[0], 0) && near(motion.gyro_dps[2], 0));

    CHECK(lab_pad_bias_begin(&state, 500));
    CHECK(lab_pad_bias_feed(&state, &still, 500) == LAB_BIAS_WAITING);
    still.gyro[2] += 33;
    CHECK(lab_pad_bias_feed(&state, &still, 504) == LAB_BIAS_MOVED);
    CHECK(lab_pad_bias_begin(&state, 600));
    CHECK(lab_pad_bias_feed(&state, &empty, 2600) == LAB_BIAS_TIMEOUT);
    CHECK(lab_pad_bias_begin(&state, 2700));
    CHECK(lab_pad_bias_feed(&state, &still, 2700) == LAB_BIAS_WAITING);
    lab_pad_motion_disconnect(&state);
    lab_pad_motion_connect(&state);
    CHECK(lab_pad_bias_feed(&state, &still, 2704) == LAB_BIAS_INACTIVE);
    CHECK(state.calibration.gyro_bias[0] == -50 && state.calibration.gyro_bias[2] == 80);
    puts("PASS stationary gyro bias, missing reports, movement, timeout and reconnect");


    printf("PASS pad motion and rumble contract: gyro_dps=%d accel_g=%d "
        "disconnect_zero=1 rejected=1 rumble_ms=60\n",
        LAB_PAD_GYRO_RANGE_DPS, LAB_PAD_ACCEL_RANGE_G);
    return 0;
}
