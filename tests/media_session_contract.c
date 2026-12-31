#include "experimental/media_session.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "media session line %d: %s\n", __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

static void test_completion(void) {
    LabMediaClock clock = {0};
    CHECK(!lab_media_submit(&clock, 0) && !lab_media_submit(&clock, LAB_MEDIA_MAX_BUFFER + 1));
    uint64_t first = lab_media_submit(&clock, 960);
    uint64_t second = lab_media_submit(&clock, 480);
    CHECK(first && second > first && !lab_media_submit(&clock, 960));
    CHECK(!lab_media_complete(&clock, second) && !lab_media_complete(&clock, 0));
    CHECK(clock.played_frames == 0 && clock.underruns == 0);
    CHECK(lab_media_complete(&clock, first) && !lab_media_complete(&clock, first));
    CHECK(lab_media_video_due(&clock, 960) && !lab_media_video_due(&clock, 961));
    clock.paused = true;
    CHECK(!lab_media_submit(&clock, 960) && !lab_media_video_due(&clock, 960));
    CHECK(lab_media_complete(&clock, second));
    CHECK(!lab_media_complete(&clock, 0) && clock.underruns == 0);
    clock.paused = false;
    CHECK(lab_media_video_due(&clock, 1440));
    CHECK(!lab_media_complete(&clock, 0) && clock.underruns == 1 && clock.played_frames == 1440);
    uint64_t old = lab_media_submit(&clock, 960);
    lab_media_reset(&clock);
    uint64_t fresh = lab_media_submit(&clock, 960);
    CHECK(fresh > old && !lab_media_complete(&clock, old));
    CHECK(clock.played_frames == 0 && lab_media_complete(&clock, fresh));
    CHECK(clock.played_frames == 960 && clock.underruns == 0);
}

static uint64_t video_pts(uint64_t frame) {
    // 30000/1001 fps, rounded up to the first tick at which the frame is due.
    return (frame * LAB_MEDIA_RATE * 1001u + 29999u) / 30000u;
}

static void replay_decoded_timeline(void) {
    uint64_t video_pts_ticks[128];
    unsigned count;
    CHECK(scanf("%u", &count) == 1 && count == 57);
    for (unsigned i = 0; i < count; ++i) {
        CHECK(scanf("%" SCNu64, &video_pts_ticks[i]) == 1);
        CHECK(i == 0 || video_pts_ticks[i] > video_pts_ticks[i - 1]);
    }
    LabMediaClock clock = {0};
    unsigned frames, next = 0;
    int read;
    while ((read = scanf("%u", &frames)) == 1) {
        uint64_t token = lab_media_submit(&clock, frames);
        CHECK(token && lab_media_complete(&clock, token));
        while (next < count && lab_media_video_due(&clock, video_pts_ticks[next])) {
            CHECK(clock.played_frames - video_pts_ticks[next] <= frames);
            ++next;
        }
    }
    CHECK(read == EOF && !ferror(stdin));
    CHECK(clock.played_frames == LAB_MEDIA_RATE * 2u && next == count && !clock.queued);
    printf("PASS decoded Opus/VP9 timeline: audio_frames=%" PRIu64 " video_frames=%u\n",
        clock.played_frames, next);
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--decoded-timeline")) {
        replay_decoded_timeline();
        return 0;
    }
    if (argc != 1) return 2;
    test_completion();
    enum { TICKS = 6000, FRAMES = LAB_MEDIA_RATE / 50, BUTTON = 1u };
    LabMediaClock clock = {0};
    LabPadState pad = {0};
    LabPadSample sample = {.connected = true, .lx = 255, .ly = 0, .rx = 136, .ry = 116,
        .l2 = 32, .r2 = 255};
    uint64_t pending = lab_media_submit(&clock, FRAMES);
    uint64_t next_frame = 0;
    unsigned presses = 0, releases = 0;
    for (unsigned tick = 0; tick < TICKS; ++tick) {
        uint64_t next = tick + 1 < TICKS ? lab_media_submit(&clock, FRAMES) : 0;
        CHECK(tick + 1 == TICKS || next);
        CHECK(lab_media_complete(&clock, pending));
        pending = next;
        // Disconnect while held, continue clocking, then reconnect with no buttons held.
        sample.connected = tick < 2500 || tick >= 2505;
        sample.buttons = tick >= 2400 && tick < 2505 ? BUTTON : 0;
        lab_pad_update(&pad, sample);
        presses += pad.pressed == BUTTON;
        releases += pad.released == BUTTON;
        if (sample.connected) {
            CHECK(pad.lx == 127 && pad.ly == 127 && pad.rx == 0 && pad.ry == 0);
            CHECK(pad.l2 == 32 && pad.r2 == 255);
        } else {
            CHECK(!pad.held && !pad.lx && !pad.ly && !pad.l2 && !pad.r2);
        }
        while (lab_media_video_due(&clock, video_pts(next_frame))) {
            CHECK(video_pts(next_frame) <= clock.played_frames);
            CHECK(clock.played_frames - video_pts(next_frame) <= FRAMES);
            ++next_frame;
        }
    }
    CHECK(clock.played_frames == LAB_MEDIA_RATE * 120u && !clock.queued && !clock.underruns);
    CHECK(presses == 1 && releases == 1 && pad.connected && !pad.held && next_frame == 3597);
    printf("PASS M8 simulated 120 seconds: audio_frames=%" PRIu64 " video_frames=%" PRIu64 "\n",
        clock.played_frames, next_frame);
    return 0;
}
