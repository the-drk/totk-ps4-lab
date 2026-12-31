#include "frame_policy.h"
#include <math.h>
#include <stdlib.h>

static const struct { int width, height; } tiers[] = {{1280, 720}, {1152, 648}, {960, 540}};
enum { TIER_COUNT = sizeof(tiers) / sizeof(*tiers), PRESSURE_FRAMES = 8, RECOVERY_FRAMES = 45 };

void lab_frame_policy_init(LabFramePolicy *policy) {
    if (!policy) abort();
    *policy = (LabFramePolicy){
        .width = tiers[0].width, .height = tiers[0].height, .ui_width = 1920, .ui_height = 1080,
    };
}

int lab_frame_policy_update(LabFramePolicy *policy, double frame_ms, int gpu_bound) {
    if (!policy || policy->tier >= TIER_COUNT || !isfinite(frame_ms) ||
        frame_ms <= 0 || (gpu_bound != 0 && gpu_bound != 1)) abort();

    unsigned tier = policy->tier;
    if (gpu_bound && frame_ms > 1000.0 / 30 && tier + 1 < TIER_COUNT) {
        policy->recovery_frames = 0;
        if (++policy->pressure_frames == PRESSURE_FRAMES) ++tier;
    } else if (frame_ms <= 28.0 && tier > 0) {
        policy->pressure_frames = 0;
        if (++policy->recovery_frames == RECOVERY_FRAMES) --tier;
    } else {
        policy->pressure_frames = 0;
        policy->recovery_frames = 0;
    }

    if (tier == policy->tier) return 0;
    policy->tier = tier;
    policy->width = tiers[tier].width;
    policy->height = tiers[tier].height;
    policy->pressure_frames = 0;
    policy->recovery_frames = 0;
    return 1;
}
