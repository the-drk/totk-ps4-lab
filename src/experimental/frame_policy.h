#ifndef LAB_FRAME_POLICY_H
#define LAB_FRAME_POLICY_H
typedef struct { int width, height, ui_width, ui_height; unsigned pressure_frames, recovery_frames, pressure_limit, recovery_limit; } LabFramePolicy;
void lab_frame_policy_init(LabFramePolicy *policy);
int lab_frame_policy_update(LabFramePolicy *policy, double frame_ms, int gpu_bound);
#endif
