#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "native_vm16.h"
#include "vm_epoch.h"
#include "native_dirty16.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "IO contract line %d: %s\n", __LINE__, #x); abort(); } } while (0)
static LabNativeVm16 *vm;
static LabVmEpoch *epoch;
static int descriptors[2];
static unsigned submitted;
static void *io_worker(void *unused) {
    (void)unused;
    lab_vm_epoch_enter(epoch);
    REQUIRE(lab_vm16_prepare_write(vm, LAB_VM16_PAGE - 3, 9));
    __atomic_store_n(&submitted, 1, __ATOMIC_RELEASE);
    unsigned char *destination = (unsigned char *)lab_vm16_base(vm) + LAB_VM16_PAGE - 3;
    REQUIRE(read(descriptors[0], destination, 9) == 9);
    // The lease extends across blocking kernel IO until actual completion.
    lab_vm_epoch_leave(epoch);
    return NULL;
}
int main(void) {
    epoch = lab_vm_epoch_new();
    vm = lab_vm16_reserve(0, 3 * LAB_VM16_PAGE, 1);
    REQUIRE(epoch && vm && lab_vm16_commit(vm, 0, 3 * LAB_VM16_PAGE));
    uintptr_t pages[3];
    REQUIRE(!lab_vm16_prepare_write(vm, SIZE_MAX, 1));
    REQUIRE(!lab_vm16_prepare_write(vm, 0, 0));
    REQUIRE(!lab_vm16_prepare_write(vm, 3 * LAB_VM16_PAGE - 1, 2));
    REQUIRE(lab_vm16_protect(vm, LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_READ));
    REQUIRE(!lab_vm16_prepare_write(vm, LAB_VM16_PAGE - 3, 9));
    REQUIRE(lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, pages, 3, 0) == 0);
    REQUIRE(lab_vm16_protect(vm, LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_RW));
    REQUIRE(!pipe(descriptors));
    pthread_t worker;
    REQUIRE(!pthread_create(&worker, NULL, io_worker, NULL));
    while (!__atomic_load_n(&submitted, __ATOMIC_ACQUIRE)) {}
    const unsigned char source[9] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    REQUIRE(write(descriptors[1], source, sizeof(source)) == (ssize_t)sizeof(source));
    lab_vm_epoch_begin(epoch); // Waits until the worker's kernel write completes.
    REQUIRE(!memcmp((unsigned char *)lab_vm16_base(vm) + LAB_VM16_PAGE - 3, source, sizeof(source)));
    REQUIRE(lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, pages, 3, 1) == 2);
    REQUIRE(pages[0] == (uintptr_t)lab_vm16_base(vm) && pages[1] == pages[0] + LAB_VM16_PAGE);
    lab_vm_epoch_end(epoch);
    REQUIRE(!pthread_join(worker, NULL));
    // Short IO retains conservative dirty coverage, including untouched bytes.
    REQUIRE(lab_vm16_prepare_write(vm, LAB_VM16_PAGE, LAB_VM16_PAGE + 1));
    REQUIRE(write(descriptors[1], source, 1) == 1);
    REQUIRE(read(descriptors[0], (unsigned char *)lab_vm16_base(vm) + LAB_VM16_PAGE,
                 LAB_VM16_PAGE + 1) == 1);
    REQUIRE(lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, pages, 3, 1) == 2);
    REQUIRE(pages[0] == (uintptr_t)lab_vm16_base(vm) + LAB_VM16_PAGE
        && pages[1] == (uintptr_t)lab_vm16_base(vm) + 2 * LAB_VM16_PAGE);
    // A downstream cache transaction must finish invalidating each bounded
    // report before resetting it. Drain overflow under one closed epoch.
    REQUIRE(lab_vm16_prepare_write(vm, 0, 3 * LAB_VM16_PAGE));
    lab_vm_epoch_begin(epoch);
    unsigned invalidated[12] = {0};
    size_t drained = 0;
    while (lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, pages, 1, 0)) {
        uintptr_t logical[4], reset_page;
        REQUIRE(lab_native_dirty16_expand(pages, 1, (uintptr_t)lab_vm16_base(vm),
            3 * LAB_VM16_PAGE, logical, 4) == 4);
        for (size_t i = 0; i < 4; ++i) {
            size_t index = (logical[i] - (uintptr_t)lab_vm16_base(vm)) / 4096;
            REQUIRE(index < 12 && !invalidated[index]);
            invalidated[index] = 1;
        }
        REQUIRE(lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, &reset_page, 1, 1) == 1);
        REQUIRE(reset_page == pages[0]);
        REQUIRE(++drained <= 3);
    }
    REQUIRE(drained == 3);
    for (size_t i = 0; i < 12; ++i) REQUIRE(invalidated[i] == 1);
    lab_vm_epoch_end(epoch);
    REQUIRE(!close(descriptors[0]) && !close(descriptors[1]));
    REQUIRE(lab_vm16_free(vm)); lab_vm_epoch_free(epoch);
    puts("PASS VM16 kernel IO: pipe read into watched native pointers, cross-page preparation, full-range permission refusal, completion lease and short-read conservative dirtiness");
    return 0;
}
