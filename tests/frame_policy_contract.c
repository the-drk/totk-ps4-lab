#include "frame_policy.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"frame policy line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(void) {
    LabFramePolicy policy;
    lab_frame_policy_init(&policy);
    CHECK(policy.width == 1280 && policy.height == 720);
    for (unsigned i = 0; i < 7; ++i) CHECK(!lab_frame_policy_update(&policy, 40, 1));
    CHECK(!lab_frame_policy_update(&policy, 40, 0));
    for (unsigned i = 0; i < 7; ++i) CHECK(!lab_frame_policy_update(&policy, 40, 1));
    CHECK(lab_frame_policy_update(&policy, 40, 1));
    CHECK(policy.width == 1152 && policy.height == 648);
    for (unsigned i = 0; i < 7; ++i) CHECK(!lab_frame_policy_update(&policy, 40, 1));
    CHECK(lab_frame_policy_update(&policy, 40, 1));
    CHECK(policy.width == 960 && policy.height == 540);
    for (unsigned i = 0; i < 100; ++i) CHECK(!lab_frame_policy_update(&policy, 40, 1));
    CHECK(!policy.pressure_frames && !policy.recovery_frames);
    for (unsigned i = 0; i < 44; ++i) CHECK(!lab_frame_policy_update(&policy, 28, 1));
    CHECK(!lab_frame_policy_update(&policy, 41, 0));
    for (unsigned i = 0; i < 44; ++i) CHECK(!lab_frame_policy_update(&policy, 28, 0));
    CHECK(!lab_frame_policy_update(&policy, 29, 1));
    for (unsigned i = 0; i < 44; ++i) CHECK(!lab_frame_policy_update(&policy, 28, 0));
    CHECK(lab_frame_policy_update(&policy, 28, 0));
    CHECK(policy.width == 1152 && policy.height == 648);
    for (unsigned i = 0; i < 44; ++i) CHECK(!lab_frame_policy_update(&policy, 25, 1));
    CHECK(lab_frame_policy_update(&policy, 25, 1));
    CHECK(policy.width == 1280 && policy.height == 720);
    CHECK(policy.ui_width == 1920 && policy.ui_height == 1080);
    for (unsigned i = 0; i < 8; ++i) CHECK(!lab_frame_policy_update(&policy, 1000.0 / 30, 1));
    puts("PASS frame policy tier transitions, GPU pressure, recovery and UI invariant");
    return 0;
}
