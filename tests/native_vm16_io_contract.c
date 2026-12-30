#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "native_vm16.h"
#include "vm_epoch.h"
#include "native_dirty16.h"
#include "native_io16.h"
#include "native_invalidate16.h"
#include <pthread.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "IO contract line %d: %s\n", __LINE__, #x); abort(); } } while (0)
static LabNativeVm16 *vm;
static LabVmEpoch *epoch;
static int descriptors[2];
static unsigned submitted;
static int read_failure, read_retries;
ssize_t __real_pread(int, void *, size_t, off_t);
ssize_t __wrap_pread(int fd, void *buffer, size_t bytes, off_t offset) {
    if (read_failure == 1) { errno = EIO; return -1; }
    if (read_failure == 2 && !read_retries++) { errno = EINTR; return -1; }
    return __real_pread(fd, buffer, bytes, offset);
}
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
typedef struct {
    uintptr_t base;
    size_t accepted;
    int reject;
} Cache;

static int accept_batch(void *context, const uintptr_t *logical, size_t count) {
    Cache *cache = context;
    REQUIRE(count && count % 4 == 0);
    for (size_t i = 0; i < count; ++i) {
        size_t unit = cache->accepted + i;
        // Every other native page was dirtied. Do not invalidate clean gaps.
        REQUIRE(logical[i] == cache->base + (unit / 4) * 2 * LAB_VM16_PAGE + (unit % 4) * 4096);
    }
    if (cache->reject && cache->accepted) return 0;
    cache->accepted += count;
    return 1;
}

static void test_invalidation_retry(void) {
    enum { DIRTY = 35, BYTES = 2 * DIRTY * LAB_VM16_PAGE };
    LabNativeVm16 *memory = lab_vm16_reserve(0, BYTES, 1);
    REQUIRE(memory && lab_vm16_commit(memory, 0, BYTES));
    Cache cache = {(uintptr_t)lab_vm16_base(memory), 0, 1};
    for (size_t i = 0; i < DIRTY; ++i)
        REQUIRE(lab_vm16_prepare_write(memory, i * 2 * LAB_VM16_PAGE, 1));
    REQUIRE(!lab_native_invalidate16(memory, epoch, NULL, &cache));
    REQUIRE(!lab_native_invalidate16(memory, epoch, accept_batch, &cache));
    REQUIRE(cache.accepted > 0 && cache.accepted < DIRTY * 4);
    uintptr_t remaining[DIRTY];
    lab_vm_epoch_enter(epoch); // Rejection must reopen admission.
    size_t pending = lab_vm16_written(memory, 0, BYTES, remaining, DIRTY, 0);
    REQUIRE(pending == DIRTY - cache.accepted / 4);
    for (size_t i = 0; i < pending; ++i)
        REQUIRE(remaining[i] == cache.base + (i + cache.accepted / 4) * 2 * LAB_VM16_PAGE);
    lab_vm_epoch_leave(epoch);
    cache.reject = 0;
    REQUIRE(lab_native_invalidate16(memory, epoch, accept_batch, &cache));
    REQUIRE(cache.accepted == DIRTY * 4);
    REQUIRE(!lab_vm16_written(memory, 0, BYTES, remaining, DIRTY, 0));
    REQUIRE(lab_native_invalidate16(memory, epoch, accept_batch, &cache));
    REQUIRE(cache.accepted == DIRTY * 4 && lab_vm16_free(memory));
}

int main(void) {
    epoch = lab_vm_epoch_new();
    REQUIRE(epoch);
    test_invalidation_retry();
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
    // Exercise the real platform positional reader through the explicit native
    // consumer, not a synthetic memcpy or a silent widening of plat_mem APIs.
    char path[] = "/tmp/rpl-native-io-XXXXXX";
    int fd = mkstemp(path);
    REQUIRE(fd >= 0 && write(fd, source, sizeof(source)) == (ssize_t)sizeof(source) && !close(fd));
    PlatFile *file = plat_file_open(path);
    REQUIRE(file && !unlink(path));
    REQUIRE(lab_vm16_protect(vm, LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_READ));
    REQUIRE(lab_native_io16_read(file, 0, vm, epoch, LAB_VM16_PAGE - 3, 9) == -1);
    REQUIRE(!lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, pages, 3, 0));
    REQUIRE(lab_vm16_protect(vm, LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_RW));
    REQUIRE(lab_native_io16_read(file, UINT64_MAX, vm, epoch, 0, 1) == -1);
    REQUIRE(lab_native_io16_read(file, 0, vm, epoch, SIZE_MAX, 1) == -1);
    REQUIRE(lab_native_io16_read(file, 0, vm, epoch, 0, 0) == -1);
    REQUIRE(!lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, pages, 3, 0));
    lab_vm_epoch_enter(epoch);
    // Read-only inspection holds a lease until comparison is complete.
    unsigned char before[9];
    memcpy(before, (unsigned char *)lab_vm16_base(vm) + LAB_VM16_PAGE - 3, 9);
    lab_vm_epoch_leave(epoch);
    REQUIRE(lab_native_io16_read(file, 2, vm, epoch, LAB_VM16_PAGE - 3, 9) == 7);
    lab_vm_epoch_begin(epoch);
    unsigned char *destination = (unsigned char *)lab_vm16_base(vm) + LAB_VM16_PAGE - 3;
    REQUIRE(!memcmp(destination, source + 2, 7) && !memcmp(destination + 7, before + 7, 2));
    REQUIRE(lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, pages, 3, 1) == 2);
    lab_vm_epoch_end(epoch);
    REQUIRE(lab_native_io16_read(file, sizeof(source), vm, epoch, 0, 1) == 0);
    lab_vm_epoch_begin(epoch);
    REQUIRE(lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, pages, 3, 1) == 1);
    lab_vm_epoch_end(epoch);
    read_failure = 1;
    REQUIRE(lab_native_io16_read(file, 0, vm, epoch, 2 * LAB_VM16_PAGE, 9) == -1);
    lab_vm_epoch_begin(epoch); // Failure must release the task lease too.
    REQUIRE(lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, pages, 3, 1) == 1
        && pages[0] == (uintptr_t)lab_vm16_base(vm) + 2 * LAB_VM16_PAGE);
    lab_vm_epoch_end(epoch);
    read_failure = 2;
    REQUIRE(lab_native_io16_read(file, 0, vm, epoch, 2 * LAB_VM16_PAGE, 9) == 9 && read_retries > 0);
    read_failure = 0;
    lab_vm_epoch_begin(epoch);
    REQUIRE(!memcmp((unsigned char *)lab_vm16_base(vm) + 2 * LAB_VM16_PAGE, source, 9));
    REQUIRE(lab_vm16_written(vm, 0, 3 * LAB_VM16_PAGE, pages, 3, 1) == 1);
    lab_vm_epoch_end(epoch);
    plat_file_close(file);
    REQUIRE(!close(descriptors[0]) && !close(descriptors[1]));
    REQUIRE(lab_vm16_free(vm)); lab_vm_epoch_free(epoch);
    puts("PASS VM16 kernel IO: pipe read into watched native pointers, cross-page preparation, full-range permission refusal, completion lease and short-read conservative dirtiness");
    return 0;
}
