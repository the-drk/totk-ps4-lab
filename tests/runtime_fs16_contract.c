// Cross the pinned host registry, dispatcher and fs_host I/O loops with real
// POSIX files and watched pages. RomFS is a separate synthetic fixture.
#define _POSIX_C_SOURCE 200809L
#include "runtime_fs16_contract.h"
#include "native_fs16.h"
#include "native_image16.h"
#include "native_invalidate16.h"
#include "fs.h"
#include "platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "fs16 line %d: %s\n", __LINE__, #x); abort(); } } while (0)
enum { PAGE = LAB_VM16_PAGE, SPAN = 6 * PAGE };
static LabFs16 binding;
static uint64_t read_addr, exact_addr, write_addr;
static void counted(Cpu *cpu) { lab_fs16_read(&binding, cpu); }
static void exact(Cpu *cpu) { lab_fs16_read_exact(&binding, cpu); }
static void write_file(Cpu *cpu) { lab_fs16_write(&binding, cpu); }

void test_fs16_register(void) {
    // Separate slots leave the original host-buffer tests intact.
    read_addr = hostfn_register(LAB_FS16_READ, counted);
    exact_addr = hostfn_register(LAB_FS16_READ_EXACT, exact);
    write_addr = hostfn_register(LAB_FS16_WRITE, write_file);
}

static uint32_t read_counted(Cpu *c, uint64_t out, uint64_t h, uint64_t off, uint64_t dst, uint64_t n) {
    return (uint32_t)rt_call(c, read_addr, 5, out, h, off, dst, n);
}
static uint32_t read_exact(Cpu *c, uint64_t h, uint64_t off, uint64_t dst, uint64_t n) {
    return (uint32_t)rt_call(c, exact_addr, 4, h, off, dst, n);
}

static uint32_t write_guest(Cpu *c, uint64_t h, uint64_t off, uint64_t src, uint64_t n, uint64_t option) {
    return (uint32_t)rt_call(c, write_addr, 5, h, off, src, n, option);
}

typedef struct {
    unsigned mask;
    int calls;
} Coverage;

static int accept(void *context, const uintptr_t *logical, size_t count) {
    Coverage *coverage = context;
    CHECK(coverage->calls == 0);
    ++coverage->calls;
    uintptr_t base = (uintptr_t)lab_vm16_base(binding.vm);
    size_t i = 0;
    for (unsigned page = 0; page < SPAN / PAGE; ++page)
        if (coverage->mask & (1u << page))
            for (unsigned j = 0; j < PAGE; j += 4096) {
                CHECK(i < count && logical[i] == base + page * PAGE + j);
                ++i;
            }
    CHECK(i == count);
    return 1;
}

static void drain(unsigned mask) {
    Coverage coverage = {mask, 0};
    CHECK(lab_native_invalidate16(binding.vm, binding.epoch, accept, &coverage));
    CHECK(coverage.calls == !!mask);
    uintptr_t page;
    CHECK(!lab_vm16_written(binding.vm, 0, SPAN, &page, 1, 0));
}

static pthread_t coordinator;
static int probe, finished;
static const uint8_t *expected;
static unsigned thaws;

static void *invalidate_during_read(void *unused) {
    (void)unused;
    drain(0x13); // payload spans pages 0 and 1, count is on page 4
    const unsigned char *base = lab_vm16_base(binding.vm);
    CHECK(!memcmp(base + PAGE - 7, expected, 32));
    CHECK(*(const uint64_t *)(base + 4 * PAGE) == 32);
    __atomic_store_n(&finished, 1, __ATOMIC_RELEASE);
    return NULL;
}

void test_fs16_thaw(uint64_t address, uint64_t bytes) {
    if (!binding.vm) return; // existing host-buffer fixture
    lab_fs16_thaw(&binding, address, bytes);
    ++thaws;
    if (probe) {
        probe = 0;
        CHECK(!pthread_create(&coordinator, NULL, invalidate_during_read, NULL));
        // Wait for actual admission closure while the read still owns its
        // lease. A regular blocking entry here would wait on this very task.
        while (lab_vm_epoch_try_enter(binding.epoch)) {
            lab_vm_epoch_leave(binding.epoch);
            CHECK(!__atomic_load_n(&finished, __ATOMIC_ACQUIRE));
            plat_yield();
        }
        CHECK(!__atomic_load_n(&finished, __ATOMIC_ACQUIRE));
    }
}

void test_fs16_io(Cpu *cpu, uint64_t file, uint64_t rom, const uint8_t *data, size_t size) {
    const int32_t flush = 1;
    LabNativeImageSegment16 segments[] = {
        {{0, 2 * PAGE, LAB_VM16_RW}, NULL, 0},
        {{2 * PAGE, PAGE, LAB_VM16_READ}, &flush, sizeof(flush)},
        {{3 * PAGE, PAGE, LAB_VM16_NONE}, NULL, 0},
        {{4 * PAGE, PAGE, LAB_VM16_RW}, NULL, 0}
    };
    LabNativeVm16 *vm = lab_native_image16_load_watched(0, SPAN, segments, 4);
    LabVmEpoch *epoch = lab_vm_epoch_new();
    CHECK(size >= 64 && lab_fs16_init(&binding, vm, epoch));
    unsigned char *base = lab_vm16_base(vm);
    uintptr_t start = (uintptr_t)base, dst = start + PAGE - 7, out = start + 4 * PAGE;
    uint64_t *got = (uint64_t *)out;
    drain(0);

    // A bad second output must not unprotect or dirty a valid first output.
    uint64_t denied[] = {0, start - 1, start + 2 * PAGE, start + 3 * PAGE,
                         start + 5 * PAGE, start + SPAN, UINT64_MAX};
    for (size_t i = 0; i < sizeof(denied) / sizeof(*denied); ++i) {
        CHECK(read_counted(cpu, out, file, 0, denied[i], 8) == FS_R_INVALID_ARGUMENT);
        CHECK(read_counted(cpu, denied[i], file, 0, dst, 8) == FS_R_INVALID_ARGUMENT);
    }
    CHECK(read_counted(cpu, out + 1, file, 0, dst, 8) == FS_R_INVALID_ARGUMENT);
    CHECK(read_exact(cpu, file, 0, start + 2 * PAGE - 1, 2) == FS_R_INVALID_ARGUMENT);
    CHECK(read_exact(cpu, file, 0, start + 5 * PAGE - 1, 2) == FS_R_INVALID_ARGUMENT);
    CHECK(read_exact(cpu, file, INT64_MAX, dst, 1) == FS_R_INVALID_ARGUMENT);
    CHECK(read_exact(cpu, file, UINT64_MAX, dst, 1) == FS_R_INVALID_ARGUMENT);
    CHECK(read_exact(cpu, file, 0, dst, UINT64_MAX) == FS_R_INVALID_ARGUMENT);
    CHECK(read_counted(cpu, out, 0, 0, dst, 32) == FS_R_INVALID_ARGUMENT);
    CHECK(!thaws && !*got && !memcmp(base + 2 * PAGE, &flush, sizeof(flush)));
    drain(0);

    // Pause after the runtime's mem_thaw but before pread. A reset here would
    // rearm the kernel buffer early and lose the subsequent count publication.
    expected = data + 13;
    probe = 1;
    CHECK(!read_counted(cpu, out, file, 13, dst, 32));
    CHECK(!probe && !pthread_join(coordinator, NULL));
    CHECK(finished && thaws == 1 && *got == 32 && !memcmp((void *)dst, data + 13, 32));
    drain(0);

    // Short read followed by the pinned loop's EOF retry. The untouched tail
    // retains its previous contents but both requested pages are invalidated.
    CHECK(!read_counted(cpu, out, file, size - 3, dst, 32));
    CHECK(*got == 3 && !memcmp((void *)dst, data + size - 3, 3));
    CHECK(!memcmp((void *)(dst + 3), data + 16, 29));
    CHECK(thaws == 3);
    drain(0x13);
    CHECK(read_exact(cpu, file, size, dst, 32) == FS_R_OUT_OF_RANGE);
    CHECK(thaws == 4 && *got == 3);
    drain(0x03);
    CHECK(!read_counted(cpu, out, file, 0, 0, 0) && !*got && thaws == 4);
    drain(0x10);
    CHECK(!read_exact(cpu, file, 0, start, 64) && !memcmp(base, data, 64));
    drain(0x01);

    // When the scalar aliases payload bytes, the final count wins.
    CHECK(!read_counted(cpu, start + 8, file, 0, start, 24));
    CHECK(*(uint64_t *)(base + 8) == 24 && !memcmp(base, data, 8));
    CHECK(!memcmp(base + 16, data + 16, 8));
    drain(0x01);

    // The synthetic RomFS copies directly and never invokes mem_thaw.
    unsigned before = thaws;
    CHECK(!read_counted(cpu, out, rom, 0, dst, 32) && *got == 19);
    CHECK(!memcmp((void *)dst, "hello-romfs-fixture", 19) && thaws == before);
    drain(0x13);
    // The option is dereferenced by fs_host after the last write. Reject an
    // invalid option without changing any bytes, even with a valid payload.
    uintptr_t sealed = start + 2 * PAGE;
    CHECK(write_guest(cpu, file, 0, 0, 1, 0) == FS_R_INVALID_ARGUMENT);
    CHECK(write_guest(cpu, file, 0, dst, 16, sealed + 1) == FS_R_INVALID_ARGUMENT);
    CHECK(write_guest(cpu, file, 0, dst, 16, sealed + PAGE) == FS_R_INVALID_ARGUMENT);
    CHECK(write_guest(cpu, file, 0, sealed + PAGE - 1, 2, 0) == FS_R_INVALID_ARGUMENT);
    CHECK(write_guest(cpu, file, 0, start + 5 * PAGE, 1, 0) == FS_R_INVALID_ARGUMENT);
    CHECK(write_guest(cpu, file, INT64_MAX, dst, 2, 0) == FS_R_INVALID_ARGUMENT);
    CHECK(write_guest(cpu, file, size, dst, 1, 0) == FS_R_APPEND_REQUIRED);
    drain(0);
    CHECK(!read_exact(cpu, file, 0, start + 64, 16));
    CHECK(!memcmp(base + 64, data, 16));
    drain(0x01);

    // Real pwrite and flush from a span crossing RW into READ, with the
    // option itself on the sealed page. Neither page should become dirty.
    CHECK(!write_guest(cpu, file, 0, sealed - 4, 8, sealed));
    CHECK(!write_guest(cpu, file, 8, dst, 19, 0));
    drain(0);
    CHECK(!read_counted(cpu, out, file, 0, start, 27) && *got == 27);
    CHECK(!memcmp(base, base + 2 * PAGE - 4, 8));
    CHECK(!memcmp(base + 8, "hello-romfs-fixture", 19));
    drain(0x11);
    binding = (LabFs16){0};
    lab_vm_epoch_free(epoch);
    CHECK(lab_vm16_free(vm));
    puts("PASS watched runtime ReadFile/WriteFile: guest ranges, completion lease, EOF, flush and invalidation");
}
