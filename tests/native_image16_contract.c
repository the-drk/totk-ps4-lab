#include "native_image16.h"
#include "native_vm16.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static void check(int ok) { if (!ok) abort(); }

static void check_relr(void) {
    enum { PAGE = LAB_VM16_PAGE };
#if defined(__ORBIS__)
    const uintptr_t exact = 0;
#else
    const uintptr_t exact = UINT64_C(0x63000000);
#endif
    const uint64_t bias = UINT64_C(0x100000000);
    uint64_t data[2 * PAGE / sizeof(uint64_t)] = {0};
    data[PAGE / 8 - 1] = 7;
    data[0] = UINT64_MAX;
    LabNativeImageSegment16 segments[] = {
        {{0, 2 * PAGE, LAB_VM16_READ}, data, sizeof(data)},
        {{3 * PAGE, PAGE, LAB_VM16_NONE}, NULL, 0},
    };
    // Direct word at the end of page 0, then low and high bitmap bits on
    // page 1, a second bitmap, and a later direct entry.
    uint64_t entries[] = {PAGE - 8, UINT64_C(0x8000000000000003), 3, PAGE + 1024};
    const uint64_t invalid[][2] = {
        {3, PAGE}, {PAGE - 4, PAGE}, {PAGE - 8, PAGE - 8},
        {PAGE - 8, 2 * PAGE}, {PAGE - 8, 3 * PAGE}, {PAGE - 8, 4 * PAGE},
        {PAGE - 8, 0}, {0, PAGE}, {2 * PAGE - 8, 3},
        {PAGE - 8, UINT64_MAX - 7},
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i)
        check(!lab_native_image16_new_relr(exact, 4 * PAGE, segments, 2, bias, invalid[i], 2));
    check(!lab_native_image16_new_relr(exact, 4 * PAGE, segments, 2, bias, NULL, 1));
    LabNativeImage16 *image = lab_native_image16_new_relr(exact, 4 * PAGE, segments, 2, bias,
        entries, sizeof(entries) / sizeof(*entries));
    check(image != NULL);
    const uint64_t *words = lab_native_image16_base(image);
    check((!exact || (uintptr_t)words == exact) && words[0] == UINT64_MAX);
    check(words[PAGE / 8 - 1] == bias + 7 && words[PAGE / 8] == bias);
    check(words[PAGE / 8 + 61] == 0 && words[PAGE / 8 + 62] == bias);
    check(words[PAGE / 8 + 63] == bias && words[PAGE / 8 + 128] == bias);
    check(data[PAGE / 8 - 1] == 7 && data[PAGE / 8] == 0);
    lab_native_image16_free(image);
}

int main(void) {
    check_relr();
    const unsigned char data[] = {1, 2, 3, 4};
    LabNativeImageSegment16 segments[] = {
        {{0, LAB_VM16_PAGE, LAB_VM16_READ}, data, sizeof(data)},
        {{LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_RW}, data, sizeof(data)}
    };
    LabNativeImage16 *image = lab_native_image16_new(0, 3 * LAB_VM16_PAGE, segments, 2);
    check(image != NULL);
    const unsigned char *base = lab_native_image16_base(image);
    for (size_t page = 0; page < 2; ++page) {
        check(!memcmp(base + page * LAB_VM16_PAGE, data, sizeof(data)));
        for (size_t i = sizeof(data); i < LAB_VM16_PAGE; ++i) check(base[page * LAB_VM16_PAGE + i] == 0);
    }
    ((unsigned char *)base)[LAB_VM16_PAGE] = 42;
    check(!lab_native_image16_new((uintptr_t)base, 3 * LAB_VM16_PAGE, segments, 2));
    check(base[0] == 1 && base[LAB_VM16_PAGE] == 42); // collision never overwrites
    lab_native_image16_free(image);
    // Span two bitmap words and a partial third. Leave sparse holes between
    // the initial read-only segment, cross-page payload and final guard.
    enum { PAGE = LAB_VM16_PAGE, BYTES = 129 * PAGE };
    LabNativeImageSegment16 watched[] = {
        {{128 * PAGE, PAGE, LAB_VM16_NONE}, data, sizeof(data)},
        {{63 * PAGE, PAGE - 2, LAB_VM16_RW}, NULL, 0},
        {{64 * PAGE - 2, PAGE + 2, LAB_VM16_RW}, data, sizeof(data)},
        segments[0]
    };
    LabNativeVm16 *vm = lab_native_image16_load_watched(0, BYTES, watched, 4);
    check(vm != NULL);
    unsigned char *address = lab_vm16_base(vm);
    uintptr_t dirty[3];
    check(!lab_vm16_written(vm, 0, BYTES, dirty, 3, 0));
    check(!memcmp(address, data, sizeof(data)) && !memcmp(address + 64 * PAGE - 2, data, sizeof(data)));
    check(!lab_vm16_prepare_write(vm, 0, 1));
    check(!lab_vm16_prepare_write(vm, 65 * PAGE - 1, 2));
    check(!lab_vm16_prepare_write(vm, 128 * PAGE, 1));
    check(!lab_vm16_written(vm, 0, BYTES, dirty, 3, 0));
    check(lab_vm16_prepare_write(vm, 64 * PAGE - 1, 2));
    address[64 * PAGE - 1] = 42;
    address[64 * PAGE] = 43;
    check(lab_vm16_written(vm, 0, BYTES, dirty, 3, 1) == 2);
    check(dirty[0] == (uintptr_t)address + 63 * PAGE && dirty[1] == (uintptr_t)address + 64 * PAGE);
    check(!lab_vm16_written(vm, 0, BYTES, dirty, 3, 0));
    check(lab_vm16_free(vm));
    segments[0].segment.bytes = 4096; // incompatible, incompletely owned native page
    check(!lab_native_image16_new(0, 3 * LAB_VM16_PAGE, segments, 2));
    segments[0].segment.bytes = LAB_VM16_PAGE;
    segments[0].data_bytes = LAB_VM16_PAGE + 1;
    check(!lab_native_image16_new(0, 3 * LAB_VM16_PAGE, segments, 2));
    puts("PASS native data image: preflight ownership, copy/zero/seal, reservation holes, collision refusal and clean watched handoff");
    return 0;
}
