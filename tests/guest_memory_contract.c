// Original checked-access experiment, no faults or cpu.h raw host pointers.
#include "platform/lab_guest_memory.h"
#include "platform.h"
#include <stdio.h>
#include <string.h>

static LabGuestMemory *shared;
static volatile int32_t concurrent_failures;
static void worker(void *raw) {
    uintptr_t id = (uintptr_t)raw;
    unsigned char input[64], output[64];
    memset(input, (int)(id + 1), sizeof(input));
    uint64_t offset = id * 4096;
    for (unsigned i = 0; i < 500; ++i) {
        if (!lab_guest_write(shared, offset, input, sizeof(input))
            || !lab_guest_read(shared, offset, output, sizeof(output))
            || memcmp(input, output, sizeof(input))) plat_inc32(&concurrent_failures);
    }
}

static int check(int ok, const char *name) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    return !ok;
}

int main(void) {
    int failures = 0;
    LabGuestMemory *memory = lab_guest_new(65536);
    if (!memory) return 1;
    unsigned char input[8192], output[8192];
    memset(input, 0x5a, sizeof(input));
    memset(output, 0xa5, sizeof(output));
    failures += check(!lab_guest_read(memory, 0, output, 1) && output[0] == 0xa5,
                      "guest inaccessible read leaves destination untouched");
    failures += check(lab_guest_protect(memory, 0, 4096, LAB_GUEST_RW)
        && lab_guest_protect(memory, 4096, 4096, LAB_GUEST_READ),
        "guest mixed 4 KiB software permissions within 16 KiB host unit");
    failures += check(!lab_guest_write(memory, 0, input, sizeof(input)),
                      "guest cross-page write rejected before any mutation");
    failures += check(lab_guest_read(memory, 0, output, sizeof(output)),
                      "guest cross-page read permits readable mixed pages");
    int zero = 1;
    for (size_t i = 0; i < sizeof(output); ++i) zero &= output[i] == 0;
    failures += check(zero, "guest rejected write preserved complete backing");
    failures += check(lab_guest_write(memory, 0, input, 4096)
        && lab_guest_read(memory, 0, output, 4096) && !memcmp(input, output, 4096),
        "guest permitted checked copy roundtrip");
    memset(output, 0xa5, sizeof(output));
    failures += check(!lab_guest_read(memory, 4096, output, sizeof(output))
        && output[0] == 0xa5 && output[sizeof(output) - 1] == 0xa5,
        "guest cross-page inaccessible read is all-or-nothing");
    failures += check(!lab_guest_protect(memory, 1, 4096, LAB_GUEST_RW)
        && !lab_guest_protect(memory, 0, 0, LAB_GUEST_RW)
        && !lab_guest_protect(memory, 0, UINT64_MAX, LAB_GUEST_RW)
        && !lab_guest_protect(memory, 0, 4096, (LabGuestPermission)99)
        && !lab_guest_write(memory, UINT64_MAX, input, 2)
        && !lab_guest_read(memory, 65535, output, 2)
        && !lab_guest_read(memory, 0, NULL, 1)
        && !lab_guest_write(memory, 0, input, 0), "guest rejects invalid ranges and pointers");
    failures += check(lab_guest_protect(memory, 0, 4096, LAB_GUEST_NONE)
        && !lab_guest_read(memory, 0, output, 1), "guest revoke checked read permission");
    failures += check(lab_guest_protect(memory, 0, 4096, LAB_GUEST_READ)
        && lab_guest_read(memory, 0, output, 4096) && !memcmp(input, output, 4096),
        "guest protection does not pretend to decommit or discard data");
    int exhaustive = 1;
    // Exhaust 3^4 combinations within one shared 16 KiB backing unit.
    for (unsigned combination = 0; combination < 81; ++combination) {
        unsigned digits = combination;
        LabGuestPermission permissions[4];
        for (unsigned page = 0; page < 4; ++page) {
            permissions[page] = (LabGuestPermission)(digits % 3);
            digits /= 3;
            exhaustive &= lab_guest_protect(memory, page * 4096, 4096, permissions[page]);
        }
        for (unsigned page = 0; page < 4; ++page) {
            exhaustive &= lab_guest_read(memory, page * 4096, output, 1)
                == (permissions[page] != LAB_GUEST_NONE);
            exhaustive &= lab_guest_write(memory, page * 4096, input, 1)
                == (permissions[page] == LAB_GUEST_RW);
            if (page != 3) {
                exhaustive &= lab_guest_read(memory, page * 4096 + 4095, output, 2)
                    == (permissions[page] != LAB_GUEST_NONE && permissions[page + 1] != LAB_GUEST_NONE);
                exhaustive &= lab_guest_write(memory, page * 4096 + 4095, input, 2)
                    == (permissions[page] == LAB_GUEST_RW && permissions[page + 1] == LAB_GUEST_RW);
            }
        }
    }
    failures += check(exhaustive, "guest all 81 mixed 4 KiB permission combinations and crossing accesses");
    failures += check(lab_guest_free(memory), "guest releases backing");

    shared = lab_guest_new(16384);
    if (!shared) return 1;
    if (!lab_guest_protect(shared, 0, 16384, LAB_GUEST_RW)) return 1;
    PlatThread *threads[4] = {0};
    unsigned created = 0;
    for (; created < 4; ++created) {
        threads[created] = plat_thread_new(worker, (void *)(uintptr_t)created, "checked-memory");
        if (!threads[created]) { ++failures; break; }
    }
    for (unsigned i = 0; i < created; ++i) plat_thread_join(threads[i]);
    failures += check(!concurrent_failures, "guest concurrent checked-copy serialization");
    failures += check(lab_guest_free(shared) && lab_guest_free(NULL), "guest final ownership cleanup");
    return failures != 0;
}
