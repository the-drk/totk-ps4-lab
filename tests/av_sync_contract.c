#include "av_sync.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "av sync contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    LabAvSync sync;
    lab_av_sync_init(&sync);
    CHECK(lab_av_sync_record(NULL, &(LabAvFrame){0}, 0, 0) == LAB_AV_INVALID);
    CHECK(lab_av_sync_record(&sync, NULL, 0, 0) == LAB_AV_INVALID);
    CHECK(lab_av_sync_record(&sync, &(LabAvFrame){4800, 2400, 2400, 2400}, 4800, 0)
        == LAB_AV_INVALID);
    CHECK(sync.frames == 0);

    CHECK(lab_av_sync_record(&sync, &(LabAvFrame){2400, 4800, 4800, 4800}, 4800, 40)
        == LAB_AV_OK);
    CHECK(lab_av_sync_record(&sync, &(LabAvFrame){9600, 9600, 9520, 9600}, 4800, 40)
        == LAB_AV_OK);
    CHECK(lab_av_sync_record(&sync, &(LabAvFrame){7200, 14400, 14500, 14400}, 4800, 40)
        == LAB_AV_OK);
    CHECK(lab_av_sync_record(&sync, &(LabAvFrame){18000, 19200, 19200, 19200}, 4800, 40)
        == LAB_AV_OK);
    CHECK(sync.frames == LAB_AV_RING);
    puts("PASS av sync recording and budget classification");

    CHECK(lab_av_sync_record(&sync, &(LabAvFrame){18000, 18000, 18000, 18000}, 4800, 40)
        == LAB_AV_INVALID);
    CHECK(lab_av_sync_record(&sync, &(LabAvFrame){19200, 19200, 19200, 19200}, 4800, 40)
        == LAB_AV_INVALID);
    CHECK(lab_av_sync_record(&sync, &(LabAvFrame){19200, 24000, 24000, 24000}, 4800, 40)
        == LAB_AV_FULL);
    CHECK(sync.frames == LAB_AV_RING);

    uint64_t frames = 1, max_latency = 1, max_drift = 1, late = 1, drift = 1;
    CHECK(lab_av_sync_report(NULL, &frames, &max_latency, &max_drift, &late, &drift)
        == LAB_AV_INVALID);
    CHECK(lab_av_sync_report(&sync, &frames, &max_latency, &max_drift, &late, &drift)
        == LAB_AV_OK);
    CHECK(frames == 4 && max_latency == 7200 && max_drift == 100 && late == 1 && drift == 2);
    CHECK(lab_av_sync_report(&sync, NULL, NULL, NULL, NULL, NULL) == LAB_AV_OK);
    puts("PASS av sync bounds and report");

    lab_av_sync_init(&sync);
    CHECK(lab_av_sync_record(&sync, &(LabAvFrame){0, 0, 0, 0}, 0, 0) == LAB_AV_OK);
    CHECK(lab_av_sync_record(&sync, NULL, 0, 0) == LAB_AV_INVALID);
    puts("PASS av sync reset");

    printf("PASS av sync contract: frames=4 max_latency=7200 max_drift=100 "
        "late=1 drift_violations=2 full=1 rejected=5\n");
    return 0;
}
