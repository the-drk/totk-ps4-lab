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
    segments[0].segment.bytes = 4096; // incompatible, incompletely owned native page
    check(!lab_native_image16_new(0, 3 * LAB_VM16_PAGE, segments, 2));
    segments[0].segment.bytes = LAB_VM16_PAGE;
    segments[0].data_bytes = LAB_VM16_PAGE + 1;
    check(!lab_native_image16_new(0, 3 * LAB_VM16_PAGE, segments, 2));
    puts("PASS native data image: preflight ownership, copy/zero/seal, reservation holes and collision refusal");
    return 0;
}
