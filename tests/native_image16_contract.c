#include "native_image16.h"
#include "native_vm16.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static void check(int ok) { if (!ok) abort(); }
int main(void) {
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
