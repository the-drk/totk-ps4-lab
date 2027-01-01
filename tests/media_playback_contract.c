#include "media_pcm.h"
#include "pad_motion.h"
#include "pad_report.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "media playback line %d: %s\n", __LINE__, #x); return 1; } } while (0)

// Accelerated media time. Never send these synthetic PCM samples to a speaker.
int main(void) {
    enum { FRAMES = 480, TICKS = 180000, VIDEO_STEP = LAB_MEDIA_RATE / 30 };
    LabMediaPcm pcm = {0};
    LabAudioBuffer buffer;
    int16_t input[2 * FRAMES] = {0};
    LabPadMotionState motion;
    LabPadState pad = {0};
    LabPadMotionRaw raw = {{8, 0, 0}, {0, 0, 8192}};
    lab_pad_motion_init(&motion);
    lab_pad_motion_connect(&motion);
    CHECK(lab_pad_bias_begin(&motion, 0));
    CHECK(!lab_pcm_enqueue(&pcm, NULL, FRAMES));
    CHECK(!lab_pcm_enqueue(&pcm, input, LAB_MEDIA_MAX_BUFFER + 1));
    uint64_t stale = lab_pcm_enqueue(&pcm, input, FRAMES);
    CHECK(stale);
    lab_media_reset(&pcm.clock);
    unsigned video = 0, presses = 0, releases = 0;
    for (unsigned tick = 0; tick < TICKS; ++tick) {
        bool connected = tick % 1000 != 501;
        uint8_t report[8] = {tick % 1000 == 500 ? LAB_PAD_BUTTON_CROSS : 0,
            8, 128, 128, 128, 128, 0, 0};
        LabPadSample sample;
        CHECK(lab_pad_decode_report(report, connected, &sample));
        lab_pad_update(&pad, sample);
        if (!connected) {
            lab_pad_motion_disconnect(&motion);
            CHECK(!motion.rumble_remaining_ms && pad.released == LAB_PAD_BUTTON_CROSS);
            ++releases;
        } else {
            if (!motion.connected) lab_pad_motion_connect(&motion);
            if (tick < LAB_PAD_BIAS_SAMPLES)
                CHECK(lab_pad_bias_feed(&motion, &raw, tick * 10) ==
                    (tick + 1 == LAB_PAD_BIAS_SAMPLES ? LAB_BIAS_APPLIED : LAB_BIAS_WAITING));
            LabPadMotion reading;
            CHECK(lab_pad_motion_sample(&motion, &raw, &reading));
            if (tick >= LAB_PAD_BIAS_SAMPLES) CHECK(reading.gyro_dps[0] == 0);
            if (pad.pressed) {
                CHECK(lab_pad_rumble_set(&motion, 10, 20, 60));
                ++presses;
            }
            lab_pad_rumble_tick(&motion, 10);
        }

        if (!(tick % 1000)) {
            CHECK(!lab_media_complete(&pcm.clock, 0));
            pcm.clock.paused = true;
            CHECK(!lab_pcm_enqueue(&pcm, input, FRAMES) && !lab_media_video_due(&pcm.clock, 0));
            pcm.clock.paused = false;
        }
        // Refill two independent buffers, then overwrite producer storage.
        if (!(tick % 2)) {
            for (unsigned i = 0; i < 2; ++i) {
                input[0] = (int16_t)((tick + i) % 30000 + 1);
                input[2 * FRAMES - 1] = -input[0];
                CHECK(lab_pcm_enqueue(&pcm, input, FRAMES) > stale);
            }
            memset(input, 0, sizeof(input));
            CHECK(!lab_pcm_enqueue(&pcm, input, FRAMES));
        }
        const int16_t *front = lab_pcm_front(&pcm, &buffer);
        CHECK(front && buffer.frames == FRAMES && front[0] == (int)(tick % 30000 + 1));
        CHECK(front[2 * FRAMES - 1] == -front[0]);
        CHECK(!lab_media_complete(&pcm.clock, stale));
        CHECK(lab_media_complete(&pcm.clock, buffer.token));
        stale = buffer.token;
        if (lab_media_video_due(&pcm.clock, (video + 1) * VIDEO_STEP)) {
            ++video;
            CHECK(pcm.clock.played_frames - video * VIDEO_STEP < FRAMES);
        }
    }
    CHECK(presses == 180 && releases == presses && video == 54000);
    CHECK(pcm.clock.played_frames == 86400000 && pcm.clock.underruns == 180);
    CHECK(!lab_pcm_front(&pcm, &buffer) && !buffer.token && !buffer.frames);
    lab_pad_motion_disconnect(&motion);
    lab_media_reset(&pcm.clock);
    CHECK(!lab_media_complete(&pcm.clock, stale) && !pcm.clock.played_frames);
    puts("PASS simulated 1800s stereo playback, 54000 video deadlines and 180 reconnects");
    return 0;
}
