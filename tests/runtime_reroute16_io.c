// A migrated guest call round-trips a small watched image through the pinned
// temporary mount. Setup and cleanup use host pointers on the main stack.
#define _POSIX_C_SOURCE 200809L
#include "runtime_reroute16_io.h"
#include "runtime_fs16_contract.h"
#include "native_fs16.h"
#include "native_image16.h"
#include "native_invalidate16.h"
#include "fs.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "migration I/O line %d: %s\n", __LINE__, #x); abort(); } } while (0)
enum { PAGE = LAB_VM16_PAGE };
extern char lab_fs_profile[PLAT_PATH_MAX];
static const char payload[] = "migration across the native page boundary";
static const char mount[] = "temp", path[] = "temp:/migration";
static LabFs16 fs;
static uint64_t mount_fn, create_fn, open_fn, close_fn, unmount_fn, read_fn, write_fn;
static uint64_t handle, base;
static void read_guest(Cpu *c) { lab_fs16_read(&fs, c); }
static void write_guest(Cpu *c) { lab_fs16_write(&fs, c); }
void test_fs16_thaw(uint64_t addr, uint64_t bytes) { lab_fs16_thaw(&fs, addr, bytes); }

static uint64_t register_override(const char *name) {
    GuestFn fn = hostfn_override(name);
    CHECK(fn);
    return hostfn_register(name, fn);
}

void migration_io_register(void) {
    strcpy(lab_fs_profile, "/tmp/lab-reroute16-XXXXXX");
    CHECK(mkdtemp(lab_fs_profile));
    fs_init();
    mount_fn = register_override("_ZN2nn2fs21MountTemporaryStorageEPKc");
    create_fn = register_override("_ZN2nn2fs10CreateFileEPKcl");
    open_fn = register_override("_ZN2nn2fs8OpenFileEPNS0_10FileHandleEPKci");
    close_fn = register_override("_ZN2nn2fs9CloseFileENS0_10FileHandleE");
    unmount_fn = register_override("_ZN2nn2fs7UnmountEPKc");
    read_fn = hostfn_register(LAB_FS16_READ, read_guest);
    write_fn = hostfn_register(LAB_FS16_WRITE, write_guest);
}

void migration_io_open(void) {
    LabNativeImageSegment16 segments[] = {
        {{0, PAGE, LAB_VM16_READ}, payload, sizeof(payload)},
        {{PAGE, 3 * PAGE, LAB_VM16_RW}, NULL, 0}
    };
    LabNativeVm16 *vm = lab_native_image16_load_watched(0, 4 * PAGE, segments, 2);
    CHECK(lab_fs16_init(&fs, vm, lab_vm_epoch_new()));
    base = (uintptr_t)lab_vm16_base(vm);
    Cpu cpu = {0};
    CHECK(!rt_call(&cpu, mount_fn, 1, (uint64_t)(uintptr_t)mount));
    CHECK(!rt_call(&cpu, create_fn, 2, (uint64_t)(uintptr_t)path, (uint64_t)sizeof(payload)));
    CHECK(!rt_call(&cpu, open_fn, 3, (uint64_t)(uintptr_t)&handle, (uint64_t)(uintptr_t)path,
                   (uint64_t)(FS_OPEN_READ | FS_OPEN_WRITE)));
}

void migration_io_write(Cpu *cpu) {
    CHECK(!rt_call(cpu, write_fn, 5, handle, UINT64_C(0), base, (uint64_t)sizeof(payload), UINT64_C(0)));
    uintptr_t page;
    CHECK(!lab_vm16_written(fs.vm, 0, 4 * PAGE, &page, 1, 0));
}

void migration_io_read(Cpu *cpu) {
    uint64_t dest = base + 2 * PAGE - 7, out = base + 3 * PAGE;
    CHECK(!rt_call(cpu, read_fn, 5, out, handle, UINT64_C(0), dest, (uint64_t)sizeof(payload)));
    lab_vm_epoch_enter(fs.epoch);
    CHECK(*(uint64_t *)(uintptr_t)out == sizeof(payload));
    CHECK(!memcmp((void *)(uintptr_t)dest, payload, sizeof(payload)));
    lab_vm_epoch_leave(fs.epoch);
}

static int invalidate(void *context, const uintptr_t *pages, size_t count) {
    CHECK(count == 12);
    for (size_t i = 0; i < count; ++i) CHECK(pages[i] == base + PAGE + 4096 * i);
    ++*(int *)context;
    return 1;
}

void migration_io_close(void) {
    Cpu cpu = {0};
    rt_call(&cpu, close_fn, 1, handle);
    rt_call(&cpu, unmount_fn, 1, (uint64_t)(uintptr_t)mount);
    int calls = 0;
    CHECK(lab_native_invalidate16(fs.vm, fs.epoch, invalidate, &calls) && calls == 1);
    lab_vm_epoch_free(fs.epoch);
    CHECK(lab_vm16_free(fs.vm));
    CHECK(test_fs_cleanup_dir(lab_fs_profile));
}
