// Optional hosted interoperability check. The caller supplies motion.h and
// motion.c from one reviewed upstream outside the lab source tree.
#include "motion.h"
#include "pad_motion.h"

#include <math.h>
#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "external motion line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    LabPadMotionState pad;
    lab_pad_motion_init(&pad);
    lab_pad_motion_connect(&pad);
    LabPadMotionRaw raw = {{11, -7, 38}, {0, 0, -8192}};
    CHECK(lab_pad_bias_begin(&pad, 0));
    for (unsigned i = 0; i < LAB_PAD_BIAS_SAMPLES; ++i) {
        LabBiasResult result = lab_pad_bias_feed(&pad, &raw, i * 5);
        CHECK(result == (i + 1 == LAB_PAD_BIAS_SAMPLES ? LAB_BIAS_APPLIED : LAB_BIAS_WAITING));
    }

    // Use the receiving API's axes directly. A physical pad needs a separate
    // axis/sign check. 2048 raw units = 125 degrees/s for the lab's range.
    for (int sign = -1; sign <= 1; sign += 2) {
        Motion fusion = {0};
        MotionState output;
        raw.gyro[2] = (int16_t)(38 + sign * 2048);
        for (int sample = 0; sample < 144; ++sample) {
            LabPadMotion m;
            CHECK(lab_pad_motion_sample(&pad, &raw, &m));
            float turns[3];
            for (unsigned i = 0; i < 3; ++i) turns[i] = m.gyro_dps[i] / 360.0f;
            motion_step(&fusion, m.accel_g, turns, 0.005f, 0, &output);
        }
        CHECK(fabsf(output.angle[2] - sign * 0.25f) < 0.0001f);
        CHECK(fabsf(output.direction[0]) < 0.0001f);
        CHECK(fabsf(output.direction[1] - sign) < 0.0001f);
        CHECK(fabsf(output.direction[8] - 1.0f) < 0.0001f);
    }
    puts("PASS external motion calibrated yaw +/-90 degrees");
    return 0;
}
