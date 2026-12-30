// VM-boundary fault injection: never publish a partly constructed image.
#include "native_image16.h"
#include "native_vm16.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include <errno.h>
static unsigned stage, fail_at, commits, protects, reserves, releases;
static uintptr_t last_base;
static size_t last_bytes;
LabNativeVm16 *__real_lab_vm16_reserve(uintptr_t, size_t, int);
int __real_lab_vm16_commit(LabNativeVm16 *, size_t, size_t);
int __real_lab_vm16_protect(LabNativeVm16 *, size_t, size_t, int);
int __real_lab_vm16_free(LabNativeVm16 *);
LabNativeVm16 *__wrap_lab_vm16_reserve(uintptr_t exact, size_t bytes, int watch) {
    ++reserves;
    if (stage == 1) return NULL;
    LabNativeVm16 *vm = __real_lab_vm16_reserve(exact, bytes, watch);
    if (vm) { last_base = (uintptr_t)lab_vm16_base(vm); last_bytes = bytes; }
    return vm;
}
int __wrap_lab_vm16_commit(LabNativeVm16 *vm, size_t offset, size_t bytes) {
    if (++commits == fail_at && stage == 2) return 0;
    return __real_lab_vm16_commit(vm, offset, bytes);
}
int __wrap_lab_vm16_protect(LabNativeVm16 *vm, size_t offset, size_t bytes, int permission) {
    if (++protects == fail_at && stage == 3) return 0;
    return __real_lab_vm16_protect(vm, offset, bytes, permission);
}
int __wrap_lab_vm16_free(LabNativeVm16 *vm) {
    ++releases;
    return __real_lab_vm16_free(vm);
}
static void check(int ok) { if (!ok) abort(); }
static void check_unmapped(void) {
    // Linux mincore checks mapping existence without touching stale pointers.
    long page = sysconf(_SC_PAGESIZE); check(page > 0);
    unsigned char residency;
    for (size_t offset = 0; offset < last_bytes; offset += (size_t)page) {
        errno = 0;
        check(mincore((void *)(last_base + offset), (size_t)page, &residency) == -1 && errno == ENOMEM);
    }
}
int main(void) {
    unsigned char data[] = {1, 2, 3};
    LabNativeImageSegment16 segments[] = {
        {{0, LAB_VM16_PAGE, LAB_VM16_READ}, data, sizeof(data)},
        {{2 * LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_RW}, data, sizeof(data)}
    };
    // The untouched middle page stays reserved throughout construction.
    for (stage = 1; stage <= 3; ++stage) {
        for (fail_at = 1; fail_at <= (stage == 1 ? 1u : 2u); ++fail_at) {
            commits = protects = reserves = releases = 0; last_base = 0;
            check(!lab_native_image16_new(0, 3 * LAB_VM16_PAGE, segments, 2));
            check(reserves == 1 && releases == (stage != 1));
            if (stage != 1) check_unmapped();
            commits = protects = reserves = releases = 0; last_base = 0;
            check(!lab_native_image16_load_watched(0, 3 * LAB_VM16_PAGE, segments, 2));
            check(reserves == 1 && releases == (stage != 1));
            if (stage != 1) check_unmapped();
        }
    }
    stage = 0; reserves = releases = 0;
    segments[0].segment.bytes = LAB_VM16_PAGE - 1;
    check(!lab_native_image16_new(0, 3 * LAB_VM16_PAGE, segments, 2));
    check(!reserves && !releases); // invalid ownership rejected before VM side effects
    segments[0].segment.bytes = LAB_VM16_PAGE;
    LabNativeImage16 *image = lab_native_image16_new(0, 3 * LAB_VM16_PAGE, segments, 2);
    check(image && reserves == 1 && !releases);
    lab_native_image16_free(image); check(releases == 1); check_unmapped();
    puts("PASS image failures: reserve, both commits, both seals, preflight no-mutation and complete unmapping");
    return 0;
}
