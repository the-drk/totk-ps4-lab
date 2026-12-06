// Independent scatter/gather byte oracle and late-segment rollback checks.
#include "platform/lab_stream.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { REGION = 65536 };
static unsigned char source[REGION], model[REGION], observed[REGION];
static int fault, reads;
int64_t __real_plat_file_pread(PlatFile *, void *, uint32_t, uint64_t);
int64_t __wrap_plat_file_pread(PlatFile *f, void *out, uint32_t bytes, uint64_t offset) {
    ++reads;
    if (fault && reads == 3) return fault == 1 ? -1 : 0;
    return __real_plat_file_pread(f, out, bytes, offset);
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static uint32_t next(uint32_t *seed) { *seed = *seed * 1664525u + 1013904223u; return *seed; }
int main(void) {
    char path[] = "/tmp/totk-scatter-XXXXXX";
    int fd = mkstemp(path);
    REQUIRE(fd >= 0);
    for (size_t i = 0; i < REGION; ++i) source[i] = (unsigned char)(i * 7 + i / 4096);
    REQUIRE(write(fd, source, REGION) == REGION && !close(fd));
    PlatFile *file = plat_file_open(path);
    LabGuestMemory *memory = lab_guest_new(REGION);
    REQUIRE(file && memory && lab_guest_protect(memory, 0, REGION, LAB_GUEST_RW));
    unsigned char dirty[16], expected_dirty[16];
    LabStreamSegment segments[LAB_GUEST_MAX_SEGMENTS];
    LabGuestWrite writes[LAB_GUEST_MAX_SEGMENTS];
    uint32_t seed = 0x617391;
    for (unsigned trial = 0; trial < 2000; ++trial) {
        size_t count = 1 + next(&seed) % LAB_GUEST_MAX_SEGMENTS;
        memset(expected_dirty, 0, sizeof(expected_dirty));
        for (size_t i = 0; i < count; ++i) {
            size_t bytes = 1 + next(&seed) % 1024;
            uint64_t from = next(&seed) % (REGION - bytes + 1);
            uint64_t to = next(&seed) % (REGION - bytes + 1);
            segments[i] = (LabStreamSegment){from, to, bytes};
            writes[i] = (LabGuestWrite){to, source + from, bytes};
            memcpy(model + to, source + from, bytes);
            for (size_t page = to / 4096; page <= (to + bytes - 1) / 4096; ++page) expected_dirty[page] = 1;
        }
        if (trial & 1) REQUIRE(lab_stream_readv(file, memory, segments, count) == LAB_STREAM_OK);
        else REQUIRE(lab_guest_writev(memory, writes, count));
        REQUIRE(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1)
            && !memcmp(dirty, expected_dirty, sizeof(dirty)));
        REQUIRE(lab_guest_read(memory, 0, observed, REGION) && !memcmp(observed, model, REGION));
    }
    // Fixed overlap order, crossing pages and a final inaccessible segment.
    segments[0] = (LabStreamSegment){0, 4095, 2};
    segments[1] = (LabStreamSegment){100, 4095, 2};
    segments[2] = (LabStreamSegment){200, 8192, 8};
    REQUIRE(lab_guest_protect(memory, 8192, 4096, LAB_GUEST_READ));
    LabGuestMonitor monitor = {0};
    uint64_t value;
    int stored;
    REQUIRE(lab_guest_exclusive_load64(memory, 4088, &monitor, &value));
    REQUIRE(lab_stream_readv(file, memory, segments, 3) == LAB_STREAM_DENIED);
    REQUIRE(lab_guest_read(memory, 0, observed, REGION) && !memcmp(observed, model, REGION));
    REQUIRE(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 0));
    for (unsigned i = 0; i < 16; ++i) REQUIRE(!dirty[i]);
    // A failed vector must not invalidate even a monitor on an earlier valid segment.
    REQUIRE(lab_guest_exclusive_store64(memory, 4088, &monitor, value, &stored) && stored);
    REQUIRE(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1));
    REQUIRE(lab_guest_protect(memory, 8192, 4096, LAB_GUEST_RW));
    for (fault = 1; fault <= 2; ++fault) {
        reads = 0;
        REQUIRE(lab_stream_readv(file, memory, segments, 3) == (fault == 1 ? LAB_STREAM_IO : LAB_STREAM_EOF));
        REQUIRE(lab_guest_read(memory, 0, observed, REGION) && !memcmp(observed, model, REGION));
        REQUIRE(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 0));
        for (unsigned i = 0; i < 16; ++i) REQUIRE(!dirty[i]);
    }
    fault = 0;
    REQUIRE(lab_stream_readv(file, memory, segments, 3) == LAB_STREAM_OK);
    memcpy(model + 4095, source + 100, 2); memcpy(model + 8192, source + 200, 8);
    REQUIRE(lab_guest_read(memory, 0, observed, REGION) && !memcmp(observed, model, REGION));
    REQUIRE(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1));
    for (unsigned i = 0; i < 16; ++i) REQUIRE(dirty[i] == (i <= 2));
    REQUIRE(!lab_guest_writev(memory, writes, 0) && !lab_guest_writev(memory, writes, LAB_GUEST_MAX_SEGMENTS + 1));
    writes[0] = (LabGuestWrite){0, source, 1}; writes[1] = (LabGuestWrite){REGION, source, 1};
    REQUIRE(!lab_guest_writev(memory, writes, 2));
    writes[1] = (LabGuestWrite){0, NULL, 1}; REQUIRE(!lab_guest_writev(memory, writes, 2));
    writes[1] = (LabGuestWrite){0, source, 0}; REQUIRE(!lab_guest_writev(memory, writes, 2));
    REQUIRE(lab_stream_readv(file, memory, NULL, 1) == LAB_STREAM_INVALID);
    REQUIRE(lab_stream_readv(file, memory, segments, 0) == LAB_STREAM_INVALID);
    REQUIRE(lab_stream_readv(file, memory, segments, LAB_GUEST_MAX_SEGMENTS + 1) == LAB_STREAM_INVALID);
    segments[1].file_offset = UINT64_MAX;
    REQUIRE(lab_stream_readv(file, memory, segments, 3) == LAB_STREAM_INVALID);
    segments[1].file_offset = REGION;
    REQUIRE(lab_stream_readv(file, memory, segments, 3) == LAB_STREAM_EOF);
    segments[0] = (LabStreamSegment){0, 0, 1048576};
    segments[1] = (LabStreamSegment){0, 0, 1};
    REQUIRE(lab_stream_readv(file, memory, segments, 2) == LAB_STREAM_INVALID);
    REQUIRE(lab_guest_read(memory, 0, observed, REGION) && !memcmp(observed, model, REGION));
    REQUIRE(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 0));
    for (unsigned i = 0; i < 16; ++i) REQUIRE(!dirty[i]);
    REQUIRE(lab_guest_free(memory)); plat_file_close(file); REQUIRE(!unlink(path));
    puts("PASS 2000 vector-transfer oracle, overlap order, late fault/permission rollback and monitor preservation");
    return 0;
}
