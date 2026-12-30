#include "native_patch16.h"
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "Patch16 line %d: %s\n", __LINE__, #x); abort(); } } while (0)

enum { READERS = 4 };
static LabNativeVm16 *vm;
static LabVmEpoch *epoch;
static unsigned ending;
static uint64_t reader_rounds[READERS];

static void *reader(void *raw) {
    size_t id = (size_t)(uintptr_t)raw;
    const unsigned char *base = lab_vm16_base(vm);
    while (!__atomic_load_n(&ending, __ATOMIC_ACQUIRE)) {
        lab_vm_epoch_enter(epoch);
        // Cross-page atomic view: READ tail on page 0 and RW head on page 1
        // must always match the same batch generation (0xAA or 0x55).
        unsigned char a[8], b[8];
        memcpy(a, base + LAB_VM16_PAGE - 4u, 4u);
        memcpy(a + 4u, base + LAB_VM16_PAGE, 4u);
        unsigned char fill = a[0];
        REQUIRE(fill == 0xAAu || fill == 0x55u);
        for (unsigned i = 0; i < 8; ++i) REQUIRE(a[i] == fill);
        memcpy(b, base + 2u * LAB_VM16_PAGE, 8u);
        for (unsigned i = 0; i < 8; ++i) REQUIRE(b[i] == 0x33u);
        __atomic_add_fetch(&reader_rounds[id], 1, __ATOMIC_RELEASE);
        lab_vm_epoch_leave(epoch);
    }
    return NULL;
}

int main(void) {
    epoch = lab_vm_epoch_new();
    // Layout: page 0 READ, page 1 RW, page 2 READ (untouched neighbor), page 3 NONE, page 4 RESERVED.
    vm = lab_vm16_reserve(0, 5 * LAB_VM16_PAGE, 0);
    REQUIRE(epoch && vm && lab_vm16_commit(vm, 0, 4 * LAB_VM16_PAGE));
    unsigned char *base = lab_vm16_base(vm);
    memset(base + LAB_VM16_PAGE - 4u, 0xAA, 8u);
    memset(base + 2u * LAB_VM16_PAGE, 0x33, 8u);
    REQUIRE(lab_vm16_protect(vm, 0, LAB_VM16_PAGE, LAB_VM16_READ));
    REQUIRE(lab_vm16_protect(vm, 2u * LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_READ));
    REQUIRE(lab_vm16_protect(vm, 3u * LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_NONE));

    // Invalid batch rejections must leave permissions and bytes unchanged.
    const unsigned char bad_bytes[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    REQUIRE(!lab_patch16_apply(NULL, epoch, NULL, 0));
    REQUIRE(!lab_patch16_apply(vm, NULL, NULL, 0));
    REQUIRE(!lab_patch16_apply(vm, epoch, NULL, 1));
    REQUIRE(lab_patch16_apply(vm, epoch, NULL, 0));
    LabPatch16Span bad[] = {
        {0, bad_bytes, 4u},
        {3u * LAB_VM16_PAGE, bad_bytes, 4u}, // hits LAB_VM16_NONE
    };
    REQUIRE(!lab_patch16_apply(vm, epoch, bad, 2));
    bad[1].offset = 4u * LAB_VM16_PAGE; // hits LAB_VM16_RESERVED
    REQUIRE(!lab_patch16_apply(vm, epoch, bad, 2));
    bad[1].offset = 5u * LAB_VM16_PAGE - 2u; bad[1].bytes = 4u; // overflows VM
    REQUIRE(!lab_patch16_apply(vm, epoch, bad, 2));
    bad[1].offset = 0; bad[1].bytes = 0; // zero bytes
    REQUIRE(!lab_patch16_apply(vm, epoch, bad, 2));
    bad[1].bytes = 4u; bad[1].data = NULL;
    REQUIRE(!lab_patch16_apply(vm, epoch, bad, 2));
    for (unsigned i = 0; i < 4; ++i) REQUIRE(base[i] == 0);
    size_t end = 0;
    REQUIRE(lab_vm16_state(vm, 0, &end) == LAB_VM16_READ && end == LAB_VM16_PAGE);
    REQUIRE(lab_vm16_state(vm, LAB_VM16_PAGE, &end) == LAB_VM16_RW && end == 2u * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_state(vm, 2u * LAB_VM16_PAGE, &end) == LAB_VM16_READ && end == 3u * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_state(vm, 3u * LAB_VM16_PAGE, &end) == LAB_VM16_NONE && end == 4u * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_state(vm, 4u * LAB_VM16_PAGE, &end) == LAB_VM16_RESERVED && end == 5u * LAB_VM16_PAGE);

    // Concurrent readers across 200 READ/RW cross-page patch transactions.
    pthread_t threads[READERS];
    for (uintptr_t i = 0; i < READERS; ++i)
        REQUIRE(!pthread_create(&threads[i], NULL, reader, (void *)i));
    unsigned char fill = 0xAAu;
    for (unsigned round = 0; round < 200; ++round) {
        fill = fill == 0xAAu ? 0x55u : 0xAAu;
        unsigned char payload[8];
        memset(payload, fill, sizeof(payload));
        LabPatch16Span span = {LAB_VM16_PAGE - 4u, payload, sizeof(payload)};
        REQUIRE(lab_patch16_apply(vm, epoch, &span, 1));
        uint64_t before[READERS];
        for (unsigned i = 0; i < READERS; ++i)
            before[i] = __atomic_load_n(&reader_rounds[i], __ATOMIC_ACQUIRE);
        for (unsigned i = 0; i < READERS; ++i)
            while (__atomic_load_n(&reader_rounds[i], __ATOMIC_ACQUIRE) == before[i]) sched_yield();
    }
    __atomic_store_n(&ending, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < READERS; ++i) REQUIRE(!pthread_join(threads[i], NULL));

    // Verify READ pages resealed back to LAB_VM16_READ and RW stayed LAB_VM16_RW.
    REQUIRE(lab_vm16_state(vm, 0, &end) == LAB_VM16_READ && end == LAB_VM16_PAGE);
    REQUIRE(lab_vm16_state(vm, LAB_VM16_PAGE, &end) == LAB_VM16_RW && end == 2u * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_state(vm, 2u * LAB_VM16_PAGE, &end) == LAB_VM16_READ && end == 3u * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_state(vm, 3u * LAB_VM16_PAGE, &end) == LAB_VM16_NONE && end == 4u * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_state(vm, 4u * LAB_VM16_PAGE, &end) == LAB_VM16_RESERVED && end == 5u * LAB_VM16_PAGE);

    lab_vm_epoch_free(epoch);
    REQUIRE(lab_vm16_free(vm));

    // Watched VM case: READ page patched cleanly without faulting, and dirty bits set.
    LabVmEpoch *wepoch = lab_vm_epoch_new();
    LabNativeVm16 *wvm = lab_vm16_reserve(0, 2 * LAB_VM16_PAGE, 1);
    REQUIRE(wepoch && wvm && lab_vm16_commit(wvm, 0, 2 * LAB_VM16_PAGE));
    REQUIRE(lab_vm16_protect(wvm, 0, LAB_VM16_PAGE, LAB_VM16_READ));
    const unsigned char msg[4] = {0x11, 0x22, 0x33, 0x44};
    LabPatch16Span wspan = {LAB_VM16_PAGE - 2u, msg, sizeof(msg)};
    REQUIRE(lab_patch16_apply(wvm, wepoch, &wspan, 1));
    unsigned char *wbase = lab_vm16_base(wvm);
    REQUIRE(!memcmp(wbase + LAB_VM16_PAGE - 2u, msg, sizeof(msg)));
    REQUIRE(lab_vm16_state(wvm, 0, &end) == LAB_VM16_READ && end == LAB_VM16_PAGE);
    REQUIRE(lab_vm16_state(wvm, LAB_VM16_PAGE, &end) == LAB_VM16_RW && end == 2u * LAB_VM16_PAGE);
    uintptr_t dirty[2];
    REQUIRE(lab_vm16_written(wvm, 0, 2 * LAB_VM16_PAGE, dirty, 2, 1) == 2);
    lab_vm_epoch_free(wepoch);
    REQUIRE(lab_vm16_free(wvm));
    puts("PASS native patch16: protected READ/RW transactions, 4 readers, 200 cross-page batches, neighbor isolation, watched VM");
    return 0;
}
