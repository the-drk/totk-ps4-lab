// Concurrent checked readers must never observe intermediate vector segments.
#include "platform/lab_guest_memory.h"
#include "platform.h"
#include <stdio.h>
#include <string.h>

static LabGuestMemory *memory;
static volatile int32_t failures;
static unsigned char a[4096], b[4096];
static void writer(void *raw) {
    uintptr_t id = (uintptr_t)raw;
    const unsigned char *pattern = id ? b : a;
    LabGuestWrite writes[] = {{0, pattern, 4096}, {4096, pattern, 4096},
        {8192, pattern, 4096}, {12288, pattern, 4096}};
    for (unsigned i = 0; i < 3000; ++i)
        if (!lab_guest_writev(memory, writes, 4)) plat_inc32(&failures);
}
static void reader(void *raw) {
    (void)raw;
    unsigned char out[16384];
    for (unsigned i = 0; i < 3000; ++i) {
        if (!lab_guest_read(memory, 0, out, sizeof(out))) { plat_inc32(&failures); continue; }
        unsigned char value = out[0];
        if (value != 0x35 && value != 0xca) plat_inc32(&failures);
        for (size_t j = 1; j < sizeof(out); ++j)
            if (out[j] != value) { plat_inc32(&failures); break; }
    }
}
static void snapshotter(void *raw) {
    (void)raw;
    unsigned char dirty[4];
    for (unsigned i = 0; i < 3000; ++i) {
        if (!lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1)) plat_inc32(&failures);
        for (unsigned j = 1; j < 4; ++j)
            if (dirty[j] != dirty[0]) { plat_inc32(&failures); break; }
    }
}
int main(void) {
    memory = lab_guest_new(16384);
    memset(a, 0x35, sizeof(a)); memset(b, 0xca, sizeof(b));
    if (!memory || !lab_guest_protect(memory, 0, 16384, LAB_GUEST_RW)) return 1;
    LabGuestWrite initial[] = {{0, a, 4096}, {4096, a, 4096}, {8192, a, 4096}, {12288, a, 4096}};
    if (!lab_guest_writev(memory, initial, 4)) return 1;
    PlatThreadFn functions[] = {writer, writer, reader, reader, snapshotter};
    PlatThread *threads[5];
    for (uintptr_t i = 0; i < 5; ++i) {
        threads[i] = plat_thread_new(functions[i], (void *)(uintptr_t)(i == 1), "vector-atomic");
        if (!threads[i]) return 1;
    }
    for (unsigned i = 0; i < 5; ++i) plat_thread_join(threads[i]);
    int ok = !failures && lab_guest_free(memory);
    printf("%s vector commit visibility: 6000 writes, 6000 whole-region reads, 3000 dirty snapshots\n", ok ? "PASS" : "FAIL");
    return !ok;
}
