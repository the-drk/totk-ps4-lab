// Real synthetic file integration plus deterministic staged-read fault injection.
#include "platform/lab_stream.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { BYTES = 262144, REGION = 1048576 };
static unsigned char source[BYTES], observed[REGION];
static int fault, calls, identities, fail_alloc;
static LabGuestMemory *shared;
static PlatFile *file;
static volatile int32_t worker_failures;
void *__real_malloc(size_t);
void *__wrap_malloc(size_t n) {
    if (fail_alloc) { fail_alloc = 0; return NULL; }
    return __real_malloc(n);
}
int __real_plat_file_id(PlatFile *, PlatFileId *);
int __wrap_plat_file_id(PlatFile *f, PlatFileId *id) {
    if (fault) ++identities;
    if (fault == 4 || (fault == 5 && identities == 2)) return 0;
    int result = __real_plat_file_id(f, id);
    if (result && fault == 6 && identities == 2) ++id->write_time;
    return result;
}
int64_t __real_plat_file_pread(PlatFile *, void *, uint32_t, uint64_t);
int64_t __wrap_plat_file_pread(PlatFile *f, void *out, uint32_t n, uint64_t offset) {
    // Fault controls are immutable zero while workers run; counters are not
    // touched in that mode, keeping instrumentation itself race-free.
    if (fault) {
        ++calls;
        if (fault == 1 && calls == 2) return 0;
        if (fault == 2 && calls == 2) return -1;
        if (fault == 3 && calls == 2) return (int64_t)n + 1;
        if (n > 113) n = 113;
    }
    return __real_plat_file_pread(f, out, n, offset);
}
// Identity counters must also be disabled before concurrent execution.
static void worker(void *raw) {
    uintptr_t id = (uintptr_t)raw;
    for (unsigned i = 0; i < 40; ++i) {
        if (lab_stream_read(file, 0, shared, id * BYTES, BYTES) != LAB_STREAM_OK)
            plat_inc32(&worker_failures);
    }
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static int unchanged(void) {
    unsigned char dirty[REGION / 4096];
    if (!lab_guest_read(shared, 0, observed, REGION)
        || !lab_guest_dirty_snapshot(shared, dirty, sizeof(dirty), 0)) return 0;
    for (size_t i = 0; i < REGION; ++i) if (observed[i] != 0xa5) return 0;
    for (size_t i = 0; i < sizeof(dirty); ++i) if (dirty[i]) return 0;
    return 1;
}
int main(void) {
    char path[] = "/tmp/totk-stream-XXXXXX";
    int fd = mkstemp(path);
    REQUIRE(fd >= 0);
    for (size_t i = 0; i < BYTES; ++i) source[i] = (unsigned char)(i * 29 + i / 4096);
    size_t done = 0;
    while (done < BYTES) {
        ssize_t n = write(fd, source + done, BYTES - done);
        REQUIRE(n > 0); done += (size_t)n;
    }
    REQUIRE(!close(fd));
    file = plat_file_open(path);
    shared = lab_guest_new(REGION);
    REQUIRE(file && shared && lab_guest_protect(shared, 0, REGION, LAB_GUEST_RW));
    memset(observed, 0xa5, sizeof(observed));
    unsigned char dirty[REGION / 4096];
    REQUIRE(lab_guest_write(shared, 0, observed, REGION)
        && lab_guest_dirty_snapshot(shared, dirty, sizeof(dirty), 1));
    const LabStreamResult expected[] = {LAB_STREAM_OK, LAB_STREAM_EOF, LAB_STREAM_IO,
        LAB_STREAM_IO, LAB_STREAM_IO, LAB_STREAM_IO, LAB_STREAM_CHANGED};
    for (fault = 1; fault <= 6; ++fault) {
        calls = identities = 0;
        REQUIRE(lab_stream_read(file, 0, shared, 4095, BYTES) == expected[fault]);
        REQUIRE(unchanged());
    }
    fault = 0; fail_alloc = 1;
    REQUIRE(lab_stream_read(file, 0, shared, 0, BYTES) == LAB_STREAM_MEMORY && unchanged());
    REQUIRE(lab_stream_read(file, BYTES - 1, shared, 0, 2) == LAB_STREAM_EOF && unchanged());
    REQUIRE(lab_stream_read(NULL, 0, shared, 0, 1) == LAB_STREAM_INVALID);
    REQUIRE(lab_stream_read(file, 0, NULL, 0, 1) == LAB_STREAM_INVALID);
    REQUIRE(lab_stream_read(file, 0, shared, 0, 0) == LAB_STREAM_INVALID);
    REQUIRE(lab_stream_read(file, 0, shared, 0, REGION + 1) == LAB_STREAM_INVALID);
    REQUIRE(lab_stream_read(file, INT64_MAX, shared, 0, 1) == LAB_STREAM_INVALID);
    REQUIRE(lab_stream_read(file, 0, shared, UINT64_MAX, 1) == LAB_STREAM_INVALID);
    REQUIRE(lab_stream_read(file, 0, shared, REGION, 1) == LAB_STREAM_DENIED && unchanged());
    REQUIRE(lab_guest_protect(shared, 4096, 4096, LAB_GUEST_READ));
    REQUIRE(lab_stream_read(file, 0, shared, 4095, 2) == LAB_STREAM_DENIED && unchanged());
    REQUIRE(lab_guest_protect(shared, 4096, 4096, LAB_GUEST_RW));
    fault = 7; calls = identities = 0; // forced short reads, otherwise successful
    REQUIRE(lab_stream_read(file, 13, shared, 4095, 8194) == LAB_STREAM_OK);
    REQUIRE(lab_guest_read(shared, 4095, observed, 8194) && !memcmp(observed, source + 13, 8194));
    REQUIRE(lab_guest_dirty_snapshot(shared, dirty, sizeof(dirty), 1));
    for (size_t i = 0; i < sizeof(dirty); ++i) REQUIRE(dirty[i] == (i <= 3));
    fault = 0;
    // Seeded independent transfer oracle: preserve untouched bytes and compute
    // touched-page dirtiness without consulting implementation internals.
    unsigned char *model = malloc(REGION);
    REQUIRE(model && lab_guest_read(shared, 0, model, REGION));
    uint32_t seed = 0x4173;
    for (unsigned step = 0; step < 1000; ++step) {
        seed = seed * 1664525u + 1013904223u;
        size_t bytes = 1 + seed % 8192;
        seed = seed * 1664525u + 1013904223u;
        size_t from = seed % (BYTES - bytes + 1);
        seed = seed * 1664525u + 1013904223u;
        size_t to = seed % (REGION - bytes + 1);
        REQUIRE(lab_stream_read(file, from, shared, to, bytes) == LAB_STREAM_OK);
        memcpy(model + to, source + from, bytes);
        REQUIRE(lab_guest_dirty_snapshot(shared, dirty, sizeof(dirty), 1));
        for (size_t page = 0; page < sizeof(dirty); ++page)
            REQUIRE(dirty[page] == (page >= to / 4096 && page <= (to + bytes - 1) / 4096));
    }
    REQUIRE(lab_guest_read(shared, 0, observed, REGION) && !memcmp(observed, model, REGION));
    free(model);
    // A stream commit is an instrumented write: it invalidates outstanding
    // software exclusives even when streaming back the same bytes.
    LabGuestMonitor monitor = {0};
    uint64_t value;
    int stored = 9;
    REQUIRE(lab_guest_exclusive_load64(shared, 0, &monitor, &value));
    REQUIRE(lab_stream_read(file, 0, shared, 0, 8) == LAB_STREAM_OK);
    REQUIRE(lab_guest_exclusive_store64(shared, 0, &monitor, value, &stored) && !stored);
    PlatThread *threads[4];
    for (uintptr_t i = 0; i < 4; ++i) {
        threads[i] = plat_thread_new(worker, (void *)i, "file-stream");
        REQUIRE(threads[i]);
    }
    for (unsigned i = 0; i < 4; ++i) plat_thread_join(threads[i]);
    REQUIRE(!worker_failures && lab_guest_read(shared, 0, observed, REGION));
    for (unsigned i = 0; i < 4; ++i) REQUIRE(!memcmp(observed + i * BYTES, source, BYTES));
    REQUIRE(lab_guest_dirty_snapshot(shared, dirty, sizeof(dirty), 0));
    for (size_t i = 0; i < sizeof(dirty); ++i) REQUIRE(dirty[i] == 1);
    REQUIRE(lab_guest_free(shared));
    plat_file_close(file);
    REQUIRE(!unlink(path));
    puts("PASS staged streaming, all-or-nothing faults, 1000-transfer oracle, exclusive invalidation, 160 concurrent transfers");
    return 0;
}
