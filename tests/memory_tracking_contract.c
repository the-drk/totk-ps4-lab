// Original instrumented-memory tests, not ARM hardware monitor conformance.
#include "platform/lab_guest_memory.h"
#include "platform.h"
#include <stdio.h>
#include <string.h>

static LabGuestMemory *shared;
static volatile int32_t worker_failures;
static void increment(void *raw) {
    (void)raw;
    for (unsigned i = 0; i < 1000; ++i) {
        unsigned retry;
        for (retry = 0; retry < 100000; ++retry) {
            uint64_t value;
            int stored;
            LabGuestMonitor monitor = {0};
            if (!lab_guest_exclusive_load64(shared, 0, &monitor, &value)
                || !lab_guest_exclusive_store64(shared, 0, &monitor, value + 1, &stored)) {
                plat_inc32(&worker_failures);
                return;
            }
            if (stored) break;
        }
        if (retry == 100000) { plat_inc32(&worker_failures); return; }
    }
}

static int check(int ok, const char *name) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    return !ok;
}

static uint32_t random_next(uint32_t *state) {
    *state = *state * 1664525u + 1013904223u;
    return *state;
}

static int oracle(void) {
    // Independent byte-array/permission oracle: no implementation pointers,
    // no native atomic helpers, deterministic seed for reproducible failures.
    LabGuestMemory *memory = lab_guest_new(16384);
    if (!memory) return 0;
    unsigned char model[16384] = {0}, dirty[4] = {0}, observed_dirty[4];
    LabGuestPermission permissions[4] = {0};
    uint32_t seed = 0x51a7;
    int ok = 1;
    for (unsigned step = 0; step < 10000 && ok; ++step) {
        unsigned op = random_next(&seed) % 5;
        unsigned page = random_next(&seed) % 4;
        if (op == 0) {
            LabGuestPermission permission = (LabGuestPermission)(random_next(&seed) % 3);
            ok &= lab_guest_protect(memory, page * 4096, 4096, permission);
            permissions[page] = permission;
        } else if (op == 1 || op == 2) {
            size_t offset = random_next(&seed) % 16384;
            size_t count = 1 + random_next(&seed) % 32;
            unsigned char input[32], output[32], expected[32];
            memset(input, (int)(random_next(&seed) & 255), sizeof(input));
            memset(output, 0xa5, sizeof(output));
            memset(expected, 0xa5, sizeof(expected));
            int permitted = count <= 16384 - offset;
            if (permitted) {
                for (size_t p = offset / 4096; p <= (offset + count - 1) / 4096; ++p)
                    permitted &= op == 1 ? permissions[p] == LAB_GUEST_RW : permissions[p] != LAB_GUEST_NONE;
            }
            if (op == 1) {
                ok &= lab_guest_write(memory, offset, input, count) == permitted;
                if (permitted) {
                    memcpy(model + offset, input, count);
                    for (size_t p = offset / 4096; p <= (offset + count - 1) / 4096; ++p) dirty[p] = 1;
                }
            } else {
                if (permitted) memcpy(expected, model + offset, count);
                ok &= lab_guest_read(memory, offset, output, count) == permitted;
                ok &= !memcmp(expected, output, sizeof(output));
            }
        } else if (op == 3) {
            int clear = (int)(random_next(&seed) & 1);
            ok &= lab_guest_dirty_snapshot(memory, observed_dirty, 4, clear);
            ok &= !memcmp(dirty, observed_dirty, 4);
            if (clear) memset(dirty, 0, 4);
        } else {
            size_t offset = (random_next(&seed) % (16384 / 8)) * 8;
            uint64_t actual = 0;
            for (unsigned b = 0; b < 8; ++b) actual |= (uint64_t)model[offset + b] << (8 * b);
            uint64_t expected = random_next(&seed) & 1 ? actual : ~actual;
            uint64_t initial = expected, desired = random_next(&seed);
            int exchanged = 9;
            int permitted = permissions[offset / 4096] == LAB_GUEST_RW;
            ok &= lab_guest_compare_exchange64(memory, offset, &expected, desired, &exchanged) == permitted;
            if (!permitted) ok &= expected == initial && exchanged == 9;
            else if (initial != actual) ok &= expected == actual && !exchanged;
            else {
                ok &= exchanged == 1;
                for (unsigned b = 0; b < 8; ++b) model[offset + b] = (unsigned char)(desired >> (8 * b));
                dirty[offset / 4096] = 1;
            }
        }
    }
    ok &= lab_guest_protect(memory, 0, 16384, LAB_GUEST_READ);
    unsigned char final[16384];
    ok &= lab_guest_read(memory, 0, final, sizeof(final)) && !memcmp(final, model, sizeof(final));
    ok &= lab_guest_dirty_snapshot(memory, observed_dirty, 4, 0) && !memcmp(dirty, observed_dirty, 4);
    ok &= lab_guest_free(memory);
    return ok;
}

int main(void) {
    int failures = 0;
    failures += check(oracle(), "10000-operation independent permission/data/dirty/CAS oracle");
    LabGuestMemory *memory = lab_guest_new(16384);
    if (!memory) return 1;
    unsigned char dirty[4] = {9, 9, 9, 9};
    failures += check(lab_guest_page_count(memory) == 4 && !lab_guest_page_count(NULL)
        && lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 0)
        && !dirty[0] && !dirty[1] && !dirty[2] && !dirty[3], "tracking initially clean");
    failures += check(lab_guest_protect(memory, 0, 16384, LAB_GUEST_RW), "tracking permissions setup");
    unsigned char pair[2] = {0x5a, 0xa5};
    failures += check(lab_guest_write(memory, 4095, pair, sizeof(pair))
        && lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 0)
        && dirty[0] && dirty[1] && !dirty[2] && !dirty[3], "crossing write dirties both pages only");
    memset(dirty, 9, sizeof(dirty));
    failures += check(!lab_guest_dirty_snapshot(memory, dirty, 3, 1) && dirty[0] == 9
        && !lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 2)
        && lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1)
        && dirty[0] && dirty[1], "invalid snapshots neither copy nor clear");
    failures += check(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 0)
        && !dirty[0] && !dirty[1], "snapshot atomically begins clean tracking interval");
    failures += check(lab_guest_protect(memory, 4096, 4096, LAB_GUEST_READ)
        && !lab_guest_write(memory, 4095, pair, 2)
        && lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 0)
        && !dirty[0] && !dirty[1], "failed crossing write and permission updates do not dirty data");

    uint64_t value = UINT64_C(0x0123456789abcdef), expected = 0;
    int exchanged = 7;
    failures += check(lab_guest_compare_exchange64(memory, 0, &expected, value, &exchanged)
        && exchanged && lab_guest_load64(memory, 0, &expected) && expected == value,
        "checked CAS success and load");
    unsigned char bytes[8];
    failures += check(lab_guest_read(memory, 0, bytes, 8) && bytes[0] == 0xef && bytes[7] == 0x01,
                      "checked atomic encoding is little endian");
    (void)lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1);
    expected = 0;
    failures += check(lab_guest_compare_exchange64(memory, 0, &expected, 8, &exchanged)
        && !exchanged && expected == value
        && lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 0) && !dirty[0],
        "failed CAS returns observed value without dirtiness");
    expected = 0x123;
    exchanged = 7;
    failures += check(!lab_guest_compare_exchange64(memory, 4096, &expected, 1, &exchanged)
        && expected == 0x123 && exchanged == 7
        && !lab_guest_load64(memory, 1, &expected) && expected == 0x123,
        "invalid atomic requests preserve outputs");

    LabGuestMonitor monitor = {0};
    int stored = 0;
    failures += check(lab_guest_exclusive_load64(memory, 0, &monitor, &value)
        && lab_guest_exclusive_store64(memory, 0, &monitor, value + 1, &stored) && stored
        && lab_guest_exclusive_store64(memory, 0, &monitor, value + 2, &stored) && !stored,
        "exclusive success consumes monitor");
    failures += check(lab_guest_exclusive_load64(memory, 0, &monitor, &value), "ABA monitor setup");
    expected = value;
    failures += check(lab_guest_compare_exchange64(memory, 0, &expected, value + 1, &exchanged) && exchanged,
                      "ABA intervening change");
    expected = value + 1;
    failures += check(lab_guest_compare_exchange64(memory, 0, &expected, value, &exchanged) && exchanged
        && lab_guest_exclusive_store64(memory, 0, &monitor, 42, &stored) && !stored,
        "generation monitor rejects ABA unlike value-only CAS monitor");
    failures += check(lab_guest_exclusive_load64(memory, 0, &monitor, &value)
        && lab_guest_write(memory, 8, pair, 1)
        && lab_guest_exclusive_store64(memory, 0, &monitor, 42, &stored) && !stored,
        "other write within same software reservation page invalidates monitor");
    failures += check(lab_guest_exclusive_load64(memory, 0, &monitor, &value)
        && lab_guest_write(memory, 8192, pair, 1)
        && lab_guest_exclusive_store64(memory, 0, &monitor, value, &stored) && stored,
        "other-page writes do not invalidate page generation");
    failures += check(lab_guest_exclusive_load64(memory, 0, &monitor, &value)
        && lab_guest_read(memory, 0, bytes, sizeof(bytes))
        && lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1)
        && lab_guest_exclusive_store64(memory, 0, &monitor, value, &stored) && stored,
        "reads and dirty snapshot do not invalidate monitor");
    failures += check(lab_guest_exclusive_load64(memory, 0, &monitor, &value), "same-value monitor setup");
    expected = value;
    failures += check(lab_guest_compare_exchange64(memory, 0, &expected, value, &exchanged) && exchanged
        && lab_guest_exclusive_store64(memory, 0, &monitor, value, &stored) && !stored,
        "same-value successful CAS still invalidates monitor");
    failures += check(lab_guest_exclusive_load64(memory, 0, &monitor, &value)
        && lab_guest_protect(memory, 0, 4096, LAB_GUEST_RW)
        && lab_guest_exclusive_store64(memory, 0, &monitor, value, &stored) && !stored,
        "same-permission update invalidates monitor conservatively");
    failures += check(lab_guest_exclusive_load64(memory, 0, &monitor, &value)
        && lab_guest_protect(memory, 0, 4096, LAB_GUEST_READ)
        && !lab_guest_exclusive_store64(memory, 0, &monitor, value, &stored) && !monitor.valid
        && lab_guest_protect(memory, 0, 4096, LAB_GUEST_RW)
        && lab_guest_exclusive_store64(memory, 0, &monitor, value, &stored) && !stored,
        "permission failure consumes monitor and restored permission cannot revive it");
    failures += check(lab_guest_exclusive_load64(memory, 0, &monitor, &value)
        && lab_guest_exclusive_store64(memory, 8, &monitor, value, &stored) && !stored,
        "wrong-address store consumes monitor");
    failures += check(lab_guest_exclusive_load64(memory, 0, &monitor, &value), "lifetime epoch setup");
    failures += check(lab_guest_free(memory), "release monitored memory");
    memory = lab_guest_new(16384);
    if (!memory) return 1;
    failures += check(lab_guest_protect(memory, 0, 16384, LAB_GUEST_RW)
        && lab_guest_exclusive_store64(memory, 0, &monitor, 8, &stored) && !stored,
        "recreated region rejects stale lifetime monitor");
    failures += check(lab_guest_free(memory), "tracking test ownership cleanup");

    shared = lab_guest_new(16384);
    if (!shared) return 1;
    if (!lab_guest_protect(shared, 0, 16384, LAB_GUEST_RW)) return 1;
    PlatThread *threads[4] = {0};
    unsigned created = 0;
    for (; created < 4; ++created) {
        threads[created] = plat_thread_new(increment, NULL, "tracked-exclusive");
        if (!threads[created]) { ++failures; break; }
    }
    for (unsigned i = 0; i < created; ++i) plat_thread_join(threads[i]);
    failures += check(!worker_failures && lab_guest_load64(shared, 0, &value)
        && value == created * 1000, "concurrent generation exclusives preserve all increments");
    failures += check(lab_guest_dirty_snapshot(shared, dirty, sizeof(dirty), 1)
        && dirty[0] && !dirty[1] && !dirty[2] && !dirty[3], "exclusive writes participate in dirty snapshot");
    failures += check(lab_guest_free(shared), "concurrent tracking cleanup");
    return failures != 0;
}
