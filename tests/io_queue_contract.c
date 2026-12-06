// Synthetic async I/O: a wrapper gates the worker, never alters queue internals.
#include "platform/lab_io_queue.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int hold, entered;
static int watch_join, join_entered;
static LabStreamResult injected;
static uint64_t order[16];
static unsigned order_count;
static int record_order;
static unsigned char source[65536], output[65536];
static unsigned char model[65536];
static LabIoQueue *queue;
static LabGuestMemory *memory;
static char path[128];
static volatile int32_t failures;
static void checked(int rc) { if (rc) abort(); }
int __real_pthread_join(pthread_t, void **);
int __wrap_pthread_join(pthread_t thread, void **result) {
    checked(pthread_mutex_lock(&gate));
    if (watch_join) { join_entered = 1; checked(pthread_cond_broadcast(&changed)); }
    checked(pthread_mutex_unlock(&gate));
    return __real_pthread_join(thread, result);
}
LabStreamResult __real_lab_stream_read(PlatFile *, uint64_t, LabGuestMemory *, uint64_t, size_t);
LabStreamResult __wrap_lab_stream_read(PlatFile *f, uint64_t from, LabGuestMemory *m,
                                      uint64_t to, size_t n) {
    checked(pthread_mutex_lock(&gate));
    entered = 1;
    checked(pthread_cond_broadcast(&changed));
    while (hold) checked(pthread_cond_wait(&changed, &gate));
    if (record_order) {
        if (order_count == 16) abort();
        order[order_count++] = to;
    }
    LabStreamResult fault = injected;
    checked(pthread_mutex_unlock(&gate));
    return fault ? fault : __real_lab_stream_read(f, from, m, to, n);
}
static void block_worker(void) {
    checked(pthread_mutex_lock(&gate)); hold = 1; entered = 0;
    checked(pthread_mutex_unlock(&gate));
}
static void await_worker(void) {
    checked(pthread_mutex_lock(&gate));
    while (!entered) checked(pthread_cond_wait(&changed, &gate));
    checked(pthread_mutex_unlock(&gate));
}
static void unblock_worker(void) {
    checked(pthread_mutex_lock(&gate)); hold = 0;
    checked(pthread_cond_broadcast(&changed));
    checked(pthread_mutex_unlock(&gate));
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static int finish(LabIoTicket ticket, LabStreamResult result) {
    LabIoStatus status;
    return lab_io_wait(queue, ticket, UINT64_C(10000000000), &status) == 1
        && status.state == LAB_IO_DONE && status.result == result && lab_io_release(queue, ticket);
}
static void producer(void *raw) {
    uintptr_t id = (uintptr_t)raw;
    for (unsigned iteration = 0; iteration < 200; ++iteration) {
        LabIoTicket ticket = lab_io_submit(queue, path, id * 4096, memory, id * 4096, 4096);
        if (!ticket || !finish(ticket, LAB_STREAM_OK)) { plat_inc32(&failures); return; }
    }
}
static void destroy_queue(void *raw) {
    lab_io_queue_free(raw);
}
int main(void) {
    strcpy(path, "/tmp/totk-queue-XXXXXX");
    int fd = mkstemp(path);
    REQUIRE(fd >= 0);
    for (size_t i = 0; i < sizeof(source); ++i) source[i] = (unsigned char)(i * 19 + i / 4096);
    REQUIRE(write(fd, source, sizeof(source)) == sizeof(source) && !close(fd));
    memory = lab_guest_new(sizeof(source));
    queue = lab_io_queue_new();
    REQUIRE(memory && queue && lab_guest_protect(memory, 0, sizeof(source), LAB_GUEST_RW));
    LabIoStatus status = {LAB_IO_CANCELLED, LAB_STREAM_CHANGED}, saved = status;
    REQUIRE(!lab_io_poll(queue, 0, &status) && !memcmp(&status, &saved, sizeof(status)));
    REQUIRE(lab_io_wait(queue, UINT64_MAX, 0, &status) == -1
        && !memcmp(&status, &saved, sizeof(status)));
    REQUIRE(!lab_io_submit(queue, path, 0, memory, 0, 0));
    REQUIRE(!lab_io_submit(queue, path, UINT64_MAX, memory, 0, 1));
    REQUIRE(!lab_io_submit(queue, path, 0, memory, UINT64_MAX, 1));
    REQUIRE(!lab_io_submit(queue, "/no-such-totk-lab-fixture", 0, memory, 0, 1));
    block_worker();
    checked(pthread_mutex_lock(&gate)); record_order = 1; order_count = 0;
    checked(pthread_mutex_unlock(&gate));
    LabIoTicket tickets[LAB_IO_CAPACITY];
    tickets[0] = lab_io_submit(queue, path, 0, memory, 0, 4096);
    REQUIRE(tickets[0]); await_worker();
    REQUIRE(lab_io_poll(queue, tickets[0], &status) && status.state == LAB_IO_RUNNING);
    REQUIRE(!lab_io_cancel(queue, tickets[0]) && !lab_io_release(queue, tickets[0]));
    status = saved;
    REQUIRE(lab_io_wait(queue, tickets[0], 1000000, &status) == 0
        && !memcmp(&status, &saved, sizeof(status)));
    for (unsigned i = 1; i < LAB_IO_CAPACITY; ++i) {
        tickets[i] = lab_io_submit(queue, path, i * 4096, memory, i * 4096, 4096);
        REQUIRE(tickets[i] > tickets[i - 1]);
    }
    REQUIRE(!lab_io_submit(queue, path, 0, memory, 0, 1));
    REQUIRE(lab_io_cancel(queue, tickets[3]) && !lab_io_cancel(queue, tickets[3]));
    REQUIRE(lab_io_wait(queue, tickets[3], 0, &status) == 1 && status.state == LAB_IO_CANCELLED);
    REQUIRE(!lab_io_submit(queue, path, 0, memory, 0, 1)); // cancelled result still owns slot
    REQUIRE(lab_io_release(queue, tickets[3]) && !lab_io_release(queue, tickets[3]));
    LabIoTicket replacement = lab_io_submit(queue, path, 8 * 4096, memory, 8 * 4096, 4096);
    REQUIRE(replacement > tickets[7] && !lab_io_poll(queue, tickets[3], &status));
    unblock_worker();
    for (unsigned i = 0; i < LAB_IO_CAPACITY; ++i)
        if (i != 3) REQUIRE(finish(tickets[i], LAB_STREAM_OK));
    REQUIRE(finish(replacement, LAB_STREAM_OK));
    checked(pthread_mutex_lock(&gate)); record_order = 0;
    REQUIRE(order_count == 8);
    const unsigned expected_order[] = {0, 1, 2, 4, 5, 6, 7, 8};
    for (unsigned i = 0; i < 8; ++i) REQUIRE(order[i] == expected_order[i] * 4096);
    checked(pthread_mutex_unlock(&gate));
    REQUIRE(lab_guest_read(memory, 0, output, sizeof(output)));
    for (size_t i = 0; i < sizeof(output); ++i) {
        int written = i / 4096 < 9 && i / 4096 != 3;
        REQUIRE(output[i] == (written ? source[i] : 0));
    }
    unsigned char dirty[16];
    REQUIRE(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1));
    for (unsigned i = 0; i < 16; ++i) REQUIRE(dirty[i] == (i < 9 && i != 3));
    // Every stream error propagates as a terminal result, without poisoning the worker.
    for (int result = LAB_STREAM_INVALID; result <= LAB_STREAM_DENIED; ++result) {
        checked(pthread_mutex_lock(&gate)); injected = (LabStreamResult)result;
        checked(pthread_mutex_unlock(&gate));
        LabIoTicket t = lab_io_submit(queue, path, 0, memory, 0, 64);
        REQUIRE(t && finish(t, (LabStreamResult)result));
    }
    checked(pthread_mutex_lock(&gate)); injected = LAB_STREAM_OK;
    checked(pthread_mutex_unlock(&gate));
    REQUIRE(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 0));
    for (unsigned i = 0; i < 16; ++i) REQUIRE(!dirty[i]);
    REQUIRE(finish(lab_io_submit(queue, path, sizeof(source), memory, 0, 1), LAB_STREAM_EOF));
    REQUIRE(lab_guest_protect(memory, 4096, 4096, LAB_GUEST_READ));
    REQUIRE(finish(lab_io_submit(queue, path, 0, memory, 4095, 2), LAB_STREAM_DENIED));
    REQUIRE(lab_guest_protect(memory, 4096, 4096, LAB_GUEST_RW));
    // Permissions are evaluated at commit, not at submission; no stale granted
    // access survives a permission change while the worker is parked.
    block_worker();
    LabIoTicket protected = lab_io_submit(queue, path, 0, memory, 8192, 4096);
    REQUIRE(protected); await_worker();
    REQUIRE(lab_guest_protect(memory, 8192, 4096, LAB_GUEST_READ));
    unblock_worker();
    REQUIRE(finish(protected, LAB_STREAM_DENIED));
    REQUIRE(lab_guest_protect(memory, 8192, 4096, LAB_GUEST_RW));
    PlatThread *producers[4];
    for (uintptr_t i = 0; i < 4; ++i) {
        producers[i] = plat_thread_new(producer, (void *)i, "queue-producer");
        REQUIRE(producers[i]);
    }
    for (unsigned i = 0; i < 4; ++i) plat_thread_join(producers[i]);
    REQUIRE(!failures && lab_guest_read(memory, 0, output, 16384) && !memcmp(source, output, 16384));
    // Submit a scatter request while another request holds the sole worker.
    // Reusing the caller descriptors must not redirect the accepted transfer.
    block_worker();
    LabIoTicket barrier = lab_io_submit(queue, path, 0, memory, 0, 1);
    REQUIRE(barrier); await_worker();
    LabStreamSegment vector[] = {{0, 32768, 4096}, {4096, 49152, 4096}, {8192, 32768, 8}};
    LabIoTicket scatter = lab_io_submitv(queue, path, memory, vector, 3);
    REQUIRE(scatter);
    memset(vector, 0xff, sizeof(vector));
    unblock_worker();
    REQUIRE(finish(barrier, LAB_STREAM_OK) && finish(scatter, LAB_STREAM_OK));
    REQUIRE(lab_guest_read(memory, 32768, output, 4096));
    REQUIRE(!memcmp(output, source + 8192, 8) && !memcmp(output + 8, source + 8, 4088));
    REQUIRE(lab_guest_read(memory, 49152, output, 4096) && !memcmp(output, source + 4096, 4096));
    REQUIRE(!lab_io_submitv(queue, path, memory, NULL, 1));
    REQUIRE(!lab_io_submitv(queue, path, memory, vector, 0));
    REQUIRE(!lab_io_submitv(queue, path, memory, vector, LAB_GUEST_MAX_SEGMENTS + 1));
    REQUIRE(!lab_io_submitv(queue, path, memory, vector, 3));
    // Independent queue/commit oracle: each round gates the first request,
    // fills every slot, cancels a seeded subset, then compares ordered overlapping
    // commits and the exact union of dirty pages against a plain byte model.
    REQUIRE(lab_guest_read(memory, 0, model, sizeof(model)));
    REQUIRE(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1));
    uint32_t seed = 0x618371;
    for (unsigned round = 0; round < 250; ++round) {
        uint64_t from[LAB_IO_CAPACITY], to[LAB_IO_CAPACITY];
        size_t bytes[LAB_IO_CAPACITY];
        int cancelled[LAB_IO_CAPACITY] = {0};
        unsigned char expected_dirty[16] = {0};
        block_worker();
        for (unsigned i = 0; i < LAB_IO_CAPACITY; ++i) {
            seed = seed * 1664525u + 1013904223u; bytes[i] = 1 + seed % 4096;
            seed = seed * 1664525u + 1013904223u; from[i] = seed % (sizeof(source) - bytes[i] + 1);
            seed = seed * 1664525u + 1013904223u; to[i] = seed % (sizeof(source) - bytes[i] + 1);
            tickets[i] = lab_io_submit(queue, path, from[i], memory, to[i], bytes[i]);
            REQUIRE(tickets[i]);
            if (!i) await_worker();
        }
        REQUIRE(!lab_io_submit(queue, path, 0, memory, 0, 1));
        for (unsigned i = 1; i < LAB_IO_CAPACITY; ++i) {
            seed = seed * 1664525u + 1013904223u;
            if (seed & 4) { REQUIRE(lab_io_cancel(queue, tickets[i])); cancelled[i] = 1; }
        }
        for (unsigned i = 0; i < LAB_IO_CAPACITY; ++i) {
            if (cancelled[i]) continue;
            memcpy(model + to[i], source + from[i], bytes[i]);
            for (size_t page = to[i] / 4096; page <= (to[i] + bytes[i] - 1) / 4096; ++page)
                expected_dirty[page] = 1;
        }
        unblock_worker();
        for (unsigned i = 0; i < LAB_IO_CAPACITY; ++i) {
            if (!cancelled[i]) REQUIRE(finish(tickets[i], LAB_STREAM_OK));
            else {
                REQUIRE(lab_io_wait(queue, tickets[i], 0, &status) == 1 && status.state == LAB_IO_CANCELLED);
                REQUIRE(lab_io_release(queue, tickets[i]));
            }
        }
        REQUIRE(lab_guest_read(memory, 0, output, sizeof(output)) && !memcmp(output, model, sizeof(model)));
        REQUIRE(lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1)
            && !memcmp(dirty, expected_dirty, sizeof(dirty)));
    }
    // Queue owns an open handle, not a pathname to resolve later.
    block_worker();
    LabIoTicket first = lab_io_submit(queue, path, 0, memory, 0, 1);
    REQUIRE(first); await_worker();
    LabIoTicket pinned = lab_io_submit(queue, path, 4096, memory, 4096, 4096);
    REQUIRE(pinned && !unlink(path));
    unblock_worker();
    REQUIRE(finish(first, LAB_STREAM_OK) && finish(pinned, LAB_STREAM_OK));
    lab_io_queue_free(queue);
    // Shutdown cancels queued work but safely waits for an already-running read.
    strcpy(path, "/tmp/totk-queue-XXXXXX"); fd = mkstemp(path);
    REQUIRE(fd >= 0 && write(fd, source, sizeof(source)) == sizeof(source) && !close(fd));
    queue = lab_io_queue_new(); REQUIRE(queue);
    memset(output, 0, sizeof(output));
    REQUIRE(lab_guest_write(memory, 0, output, sizeof(output))
        && lab_guest_dirty_snapshot(memory, dirty, sizeof(dirty), 1));
    block_worker();
    first = lab_io_submit(queue, path, 0, memory, 0, 4096);
    REQUIRE(first); await_worker();
    REQUIRE(lab_io_submit(queue, path, 4096, memory, 4096, 4096));
    checked(pthread_mutex_lock(&gate)); watch_join = 1; join_entered = 0;
    checked(pthread_mutex_unlock(&gate));
    PlatThread *destroyer = plat_thread_new(destroy_queue, queue, "queue-close");
    REQUIRE(destroyer);
    // free reaches native join only after cancelling every queued request.
    checked(pthread_mutex_lock(&gate));
    while (!join_entered) checked(pthread_cond_wait(&changed, &gate));
    watch_join = 0;
    checked(pthread_mutex_unlock(&gate));
    unblock_worker(); plat_thread_join(destroyer);
    REQUIRE(lab_guest_read(memory, 0, output, 8192) && !memcmp(output, source, 4096));
    for (unsigned i = 4096; i < 8192; ++i) REQUIRE(output[i] == 0);
    REQUIRE(lab_guest_free(memory) && !unlink(path));
    lab_io_queue_free(NULL);
    puts("PASS bounded I/O queue: ownership, cancellation, stale tickets, errors, 800 concurrent submissions, shutdown");
    return 0;
}
