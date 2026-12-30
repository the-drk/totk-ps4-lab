#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "native_io_queue16.h"
#include "native_image16.h"
#include "native_invalidate16.h"
#include "platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "IO16 queue line %d: %s\n", __LINE__, #x); abort(); } } while (0)

static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int hold, entered, fail_pread;

static void checked(int rc) { if (rc) abort(); }

int64_t __real_plat_file_pread(PlatFile *f, void *buf, uint32_t n, uint64_t off);
int64_t __wrap_plat_file_pread(PlatFile *f, void *buf, uint32_t n, uint64_t off) {
    checked(pthread_mutex_lock(&gate));
    entered = 1;
    checked(pthread_cond_broadcast(&changed));
    while (hold) checked(pthread_cond_wait(&changed, &gate));
    int inject = fail_pread;
    checked(pthread_mutex_unlock(&gate));
    if (inject) return -1;
    return __real_plat_file_pread(f, buf, n, off);
}

static void block_worker(void) {
    checked(pthread_mutex_lock(&gate));
    hold = 1;
    entered = 0;
    checked(pthread_mutex_unlock(&gate));
}

static void await_worker(void) {
    checked(pthread_mutex_lock(&gate));
    while (!entered) checked(pthread_cond_wait(&changed, &gate));
    checked(pthread_mutex_unlock(&gate));
}

static void unblock_worker(void) {
    checked(pthread_mutex_lock(&gate));
    hold = 0;
    checked(pthread_cond_broadcast(&changed));
    checked(pthread_mutex_unlock(&gate));
}

static int finish(LabIoQueue16 *q, LabIo16Ticket ticket, int64_t expected_bytes) {
    LabIo16Status status;
    return lab_io16_wait(q, ticket, UINT64_C(10000000000), &status) == 1
        && status.state == LAB_IO16_DONE
        && status.bytes_read == expected_bytes
        && lab_io16_release(q, ticket);
}

typedef struct {
    LabVmEpoch *epoch;
    int entered;
} CoordinatorArg;

static void *coordinator_wait(void *raw) {
    CoordinatorArg *arg = raw;
    lab_vm_epoch_begin(arg->epoch);
    __atomic_store_n(&arg->entered, 1, __ATOMIC_RELEASE);
    lab_vm_epoch_end(arg->epoch);
    return NULL;
}

typedef struct {
    LabIoQueue16 *queue;
    const char *path;
    LabNativeVm16 *vm;
    LabVmEpoch *epoch;
    unsigned id;
} ProducerArg;

static void *producer(void *raw) {
    ProducerArg *arg = raw;
    for (unsigned round = 0; round < 50; ++round) {
        LabIo16Ticket ticket = lab_io16_submit(arg->queue, arg->path,
            (uint64_t)arg->id * 64u, arg->vm, arg->epoch,
            (size_t)arg->id * LAB_VM16_PAGE + 7u, 64u);
        REQUIRE(ticket && finish(arg->queue, ticket, 64));
    }
    return NULL;
}

static int invalidate(void *context, const uintptr_t *logical, size_t count) {
    LabNativeVm16 *vm = context;
    uintptr_t dirty[4];
    REQUIRE(count == 16);
    REQUIRE(lab_vm16_written(vm, 0, lab_vm16_size(vm), dirty, 4, 0) == 4);
    for (size_t i = 0; i < count; ++i)
        REQUIRE(logical[i] == (uintptr_t)lab_vm16_base(vm) + i * 4096);
    return 1;
}

int main(void) {
    char path[] = "/tmp/rpl-io16-queue-XXXXXX";
    int fd = mkstemp(path);
    REQUIRE(fd >= 0);
    unsigned char source[2 * LAB_VM16_PAGE];
    for (size_t i = 0; i < sizeof(source); ++i)
        source[i] = (unsigned char)((i * 29u + i / 256u) ^ 0x5au);
    REQUIRE(write(fd, source, sizeof(source)) == (ssize_t)sizeof(source) && !close(fd));

    LabVmEpoch *epoch = lab_vm_epoch_new();
    LabNativeImageSegment16 segments[] = {
        {{0, 4 * LAB_VM16_PAGE, LAB_VM16_RW}, source, sizeof(source)},
        {{4 * LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_READ}, source, 8}
    };
    LabNativeVm16 *vm = lab_native_image16_load_watched(0, 6 * LAB_VM16_PAGE, segments, 2);
    LabIoQueue16 *q = lab_io16_queue_new();
    REQUIRE(epoch && vm && q);
    uintptr_t pages[4];
    unsigned char *base = lab_vm16_base(vm);
    REQUIRE(!memcmp(base, source, sizeof(source)));
    REQUIRE(!lab_vm16_written(vm, 0, lab_vm16_size(vm), pages, 4, 0));
    // Reject writes straddling the sealed image boundary or entering a hole.
    REQUIRE(finish(q, lab_io16_submit(q, path, 0, vm, epoch, 4 * LAB_VM16_PAGE - 1, 2), -1));
    REQUIRE(finish(q, lab_io16_submit(q, path, 0, vm, epoch, 5 * LAB_VM16_PAGE, 1), -1));
    REQUIRE(base[4 * LAB_VM16_PAGE - 1] == 0 && !memcmp(base + 4 * LAB_VM16_PAGE, source, 8));
    REQUIRE(!lab_vm16_written(vm, 0, lab_vm16_size(vm), pages, 4, 0));

    // Invalid ticket and argument rejections leave state untouched.
    LabIo16Status status = {LAB_IO16_CANCELLED, -99}, saved = status;
    REQUIRE(!lab_io16_poll(q, 0, &status) && !memcmp(&status, &saved, sizeof(status)));
    REQUIRE(lab_io16_wait(q, UINT64_MAX, 0, &status) == -1 && !memcmp(&status, &saved, sizeof(status)));
    REQUIRE(!lab_io16_submit(q, path, 0, vm, epoch, 0, 0));
    REQUIRE(!lab_io16_submit(q, path, UINT64_MAX, vm, epoch, 0, 1));
    REQUIRE(!lab_io16_submit(q, "/no-such-rpl-io16-fixture", 0, vm, epoch, 0, 1));
    REQUIRE(!lab_io16_submit(q, NULL, 0, vm, epoch, 0, 1));

    // Cross-page async read, coordinator lease wait, and conservative dirty drain.
    block_worker();
    LabIo16Ticket first = lab_io16_submit(q, path, 100u, vm, epoch, LAB_VM16_PAGE - 5u, 17u);
    REQUIRE(first);
    await_worker();
    REQUIRE(lab_io16_poll(q, first, &status) && status.state == LAB_IO16_RUNNING);
    REQUIRE(!lab_io16_cancel(q, first) && !lab_io16_release(q, first));
    status = saved;
    REQUIRE(lab_io16_wait(q, first, 1000000u, &status) == 0 && !memcmp(&status, &saved, sizeof(status)));

    CoordinatorArg coord_arg = {epoch, 0};
    pthread_t coord;
    REQUIRE(!pthread_create(&coord, NULL, coordinator_wait, &coord_arg));
    plat_sleep_ns(10000000u);
    // Coordinator cannot enter while the async transfer holds its completion lease.
    REQUIRE(__atomic_load_n(&coord_arg.entered, __ATOMIC_ACQUIRE) == 0);

    unblock_worker();
    REQUIRE(!pthread_join(coord, NULL));
    REQUIRE(__atomic_load_n(&coord_arg.entered, __ATOMIC_ACQUIRE) == 1);
    REQUIRE(finish(q, first, 17));

    lab_vm_epoch_begin(epoch);
    REQUIRE(!memcmp((unsigned char *)lab_vm16_base(vm) + LAB_VM16_PAGE - 5u, source + 100u, 17u));
    REQUIRE(lab_vm16_written(vm, 0, 4 * LAB_VM16_PAGE, pages, 4, 1) == 2);
    REQUIRE(pages[0] == (uintptr_t)lab_vm16_base(vm) && pages[1] == pages[0] + LAB_VM16_PAGE);
    lab_vm_epoch_end(epoch);

    // Capacity saturation, queued cancellation, and zero dirty mutation on cancel.
    block_worker();
    LabIo16Ticket batch[LAB_IO16_CAPACITY];
    for (unsigned i = 0; i < LAB_IO16_CAPACITY; ++i) {
        batch[i] = lab_io16_submit(q, path, 0, vm, epoch, 2 * LAB_VM16_PAGE + i, 1u);
        REQUIRE(batch[i]);
        if (!i) await_worker();
    }
    REQUIRE(!lab_io16_submit(q, path, 0, vm, epoch, 0, 1)); // Queue is full.
    REQUIRE(lab_io16_cancel(q, batch[3]) && !lab_io16_cancel(q, batch[3]));
    REQUIRE(lab_io16_wait(q, batch[3], 0, &status) == 1 && status.state == LAB_IO16_CANCELLED);
    REQUIRE(!lab_io16_submit(q, path, 0, vm, epoch, 0, 1)); // Cancelled slot still occupied.
    REQUIRE(lab_io16_release(q, batch[3]) && !lab_io16_release(q, batch[3]));
    LabIo16Ticket replacement = lab_io16_submit(q, path, 5u, vm, epoch, 3 * LAB_VM16_PAGE, 9u);
    REQUIRE(replacement > batch[LAB_IO16_CAPACITY - 1]);
    // Cancel all remaining queued entries so only batch[0] and replacement run.
    for (unsigned i = 1; i < LAB_IO16_CAPACITY; ++i) {
        if (i != 3) {
            REQUIRE(lab_io16_cancel(q, batch[i]));
            REQUIRE(lab_io16_wait(q, batch[i], 0, &status) == 1 && status.state == LAB_IO16_CANCELLED);
            REQUIRE(lab_io16_release(q, batch[i]));
        }
    }
    unblock_worker();
    REQUIRE(finish(q, batch[0], 1));
    REQUIRE(finish(q, replacement, 9));
    lab_vm_epoch_begin(epoch);
    REQUIRE(lab_vm16_written(vm, 0, 4 * LAB_VM16_PAGE, pages, 4, 1) == 2);
    REQUIRE(pages[0] == (uintptr_t)lab_vm16_base(vm) + 2 * LAB_VM16_PAGE);
    REQUIRE(pages[1] == (uintptr_t)lab_vm16_base(vm) + 3 * LAB_VM16_PAGE);
    lab_vm_epoch_end(epoch);

    // Permission refusal on worker leaves zero dirty bits and returns -1.
    REQUIRE(lab_vm16_protect(vm, LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_READ));
    LabIo16Ticket denied = lab_io16_submit(q, path, 0, vm, epoch, LAB_VM16_PAGE - 4u, 8u);
    REQUIRE(denied && finish(q, denied, -1));
    lab_vm_epoch_begin(epoch);
    REQUIRE(lab_vm16_written(vm, 0, 4 * LAB_VM16_PAGE, pages, 4, 0) == 0);
    lab_vm_epoch_end(epoch);
    REQUIRE(lab_vm16_protect(vm, LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_RW));

    // IO failure after prepare_write still releases lease and preserves conservative dirty mark.
    checked(pthread_mutex_lock(&gate)); fail_pread = 1; checked(pthread_mutex_unlock(&gate));
    LabIo16Ticket failed = lab_io16_submit(q, path, 0, vm, epoch, 0, 8u);
    REQUIRE(failed && finish(q, failed, -1));
    checked(pthread_mutex_lock(&gate)); fail_pread = 0; checked(pthread_mutex_unlock(&gate));
    lab_vm_epoch_begin(epoch);
    REQUIRE(lab_vm16_written(vm, 0, 4 * LAB_VM16_PAGE, pages, 4, 1) == 1);
    REQUIRE(pages[0] == (uintptr_t)lab_vm16_base(vm));
    lab_vm_epoch_end(epoch);

    // EOF and short reads preserve conservative dirtiness and release leases.
    LabIo16Ticket eof = lab_io16_submit(q, path, sizeof(source), vm, epoch, LAB_VM16_PAGE, 8u);
    REQUIRE(eof && finish(q, eof, 0));
    LabIo16Ticket short_read = lab_io16_submit(q, path, sizeof(source) - 3u, vm, epoch, 2 * LAB_VM16_PAGE, 8u);
    REQUIRE(short_read && finish(q, short_read, 3));
    lab_vm_epoch_begin(epoch);
    REQUIRE(!memcmp((unsigned char *)lab_vm16_base(vm) + 2 * LAB_VM16_PAGE, source + sizeof(source) - 3u, 3u));
    REQUIRE(lab_vm16_written(vm, 0, 4 * LAB_VM16_PAGE, pages, 4, 1) == 2);
    lab_vm_epoch_end(epoch);

    // Concurrent producers across 4 threads (200 transfers) + dirty16 expansion check.
    ProducerArg pargs[4];
    pthread_t threads[4];
    for (unsigned i = 0; i < 4; ++i) {
        pargs[i] = (ProducerArg){q, path, vm, epoch, i};
        REQUIRE(!pthread_create(&threads[i], NULL, producer, &pargs[i]));
    }
    for (unsigned i = 0; i < 4; ++i) REQUIRE(!pthread_join(threads[i], NULL));
    lab_vm_epoch_begin(epoch);
    for (unsigned i = 0; i < 4; ++i)
        REQUIRE(!memcmp((unsigned char *)lab_vm16_base(vm) + (size_t)i * LAB_VM16_PAGE + 7u,
            source + (size_t)i * 64u, 64u));
    REQUIRE(lab_vm16_written(vm, 0, lab_vm16_size(vm), pages, 4, 0) == 4);
    lab_vm_epoch_end(epoch);
    REQUIRE(lab_native_invalidate16(vm, epoch, invalidate, vm));
    REQUIRE(!lab_vm16_written(vm, 0, lab_vm16_size(vm), pages, 4, 0));

    // Shutdown cancels queued work, finishes running work, and releases all leases.
    block_worker();
    LabIo16Ticket running = lab_io16_submit(q, path, 0, vm, epoch, 0, 16u);
    REQUIRE(running);
    await_worker();
    LabIo16Ticket queued = lab_io16_submit(q, path, 0, vm, epoch, 3 * LAB_VM16_PAGE, 16u);
    REQUIRE(queued && !unlink(path));
    unblock_worker();
    lab_io16_queue_free(q);
    lab_io16_queue_free(NULL);
    // Epoch free aborts if any lease remained leaked after queue destruction.
    lab_vm_epoch_free(epoch);
    REQUIRE(lab_vm16_free(vm));
    puts("PASS VM16 async IO queue: completion-scoped leases, cancellation without dirtiness, 200 concurrent transfers and clean shutdown");
    return 0;
}
