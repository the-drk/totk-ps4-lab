// Real filesystem overrides run on the pinned scheduler with guest storage.
#define _POSIX_C_SOURCE 200809L
#include "fs.h"
#include "kernel.h"
#include "runtime_kernel16_loader.h"
#include "native_vm16.h"
#ifdef LAB_SYNTHETIC_LOADER
#include "runtime_kernel16_session.h"
int lab_run_session, lab_rejected_session;
#endif
#include "platform.h"
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "kernel storage line %d: %s\n", __LINE__, #expr); abort(); \
} } while (0)
#define TIMEOUT_NS UINT64_C(5000000000)
#define U(pointer) ((uint64_t)(uintptr_t)(pointer))

enum { MOUNT, UNMOUNT, WRITE, OPEN, SIZE, READ, CLOSE, COMMIT, CALLS };
static const char *const symbols[CALLS] = {
    "_ZN2nn2fs13MountSaveDataEPKcRKNS_7account3UidE",
    "_ZN2nn2fs7UnmountEPKc",
    "_ZN2nn2fs24CreateAndWriteFileAtOnceEPKcPKvm",
    "_ZN2nn2fs8OpenFileEPNS0_10FileHandleEPKci",
    "_ZN2nn2fs11GetFileSizeEPlNS0_10FileHandleE",
    "_ZN2nn2fs8ReadFileEPmNS0_10FileHandleElPvm",
    "_ZN2nn2fs9CloseFileENS0_10FileHandleE",
    "_ZN2nn2fs6CommitEPKc",
};
enum { PAYLOAD = LAB_VM16_PAGE + 53, STACK_BYTES = 64 * 1024 };
typedef struct {
    uint64_t uid[2], file, received;
    int64_t size;
    char mount[8], path[32];
    unsigned char payload[PAYLOAD];
    unsigned char readback[PAYLOAD];
} GuestStorage;

extern char lab_fs_profile[PLAT_PATH_MAX];
extern char lab_fs_temp[PLAT_PATH_MAX];
extern int test_fs_cleanup_dir(const char *path);
void lab_kernel16_ipc(Cpu *cpu);
static char directory[] = "/tmp/lab-kernel-storage-XXXXXX";
static uint64_t calls[CALLS], peer_entry;
static atomic_uintptr_t gated_destination;
static atomic_int read_entered, peer_completed;
static int keep_profile, restore_profile, ps4_storage_faults, expect_first_save;

#ifdef LAB_KERNEL_PS4_STORAGE
static atomic_uint wrong_fstat_sizes, wrong_listing_sizes, denied_links;
enum { RUN_COMMIT, EXIT_BEFORE_READY, EXIT_AFTER_READY };
static int interruption;
static atomic_int armed_interruption;

static int inject_size(int rc, struct stat *info, atomic_uint *counter) {
    if (!rc && ps4_storage_faults && S_ISREG(info->st_mode)
            && info->st_size >= 0 && info->st_size <= INT64_MAX - 3) {
        info->st_size += 3;
        atomic_fetch_add(counter, 1);
    }
    return rc;
}

int __real_fstat(int fd, struct stat *info);
int __wrap_fstat(int fd, struct stat *info) {
    return inject_size(__real_fstat(fd, info), info, &wrong_fstat_sizes);
}

int __real_fstatat(int dir, const char *path, struct stat *info, int flags);
int __wrap_fstatat(int dir, const char *path, struct stat *info, int flags) {
    return inject_size(__real_fstatat(dir, path, info, flags), info, &wrong_listing_sizes);
}

int __real_link(const char *from, const char *to);
int __wrap_link(const char *from, const char *to) {
    if (!ps4_storage_faults) return __real_link(from, to);
    atomic_fetch_add(&denied_links, 1);
    errno = ENOSYS;
    return -1;
}

static _Noreturn void stop_at_publication(int stage) {
    static const char before[] = "PASS interrupted before ready publication\n";
    static const char after[] = "PASS interrupted after ready publication\n";
    CHECK(atomic_load(&denied_links));
    if (stage == EXIT_BEFORE_READY) {
        (void)write(STDOUT_FILENO, before, sizeof(before) - 1);
        _exit(81);
    }
    (void)write(STDOUT_FILENO, after, sizeof(after) - 1);
    _exit(82);
}

int __real_plat_fs_rename(const char *from, const char *to, int durable);
int __wrap_plat_fs_rename(const char *from, const char *to, int durable) {
    int stage = atomic_load(&armed_interruption);
    size_t prefix = strlen(lab_fs_profile);
    if (!stage || !durable || strncmp(from, lab_fs_profile, prefix)
            || strcmp(from + prefix, "/save-tx/new") || strncmp(to, lab_fs_profile, prefix)
            || strncmp(to + prefix, "/save-tx/ready-", sizeof("/save-tx/ready-") - 1))
        return __real_plat_fs_rename(from, to, durable);
    if (stage == EXIT_BEFORE_READY) stop_at_publication(stage);
    CHECK(__real_plat_fs_rename(from, to, durable) == PLAT_FS_OK);
    stop_at_publication(stage);
}
#endif

static uint64_t svc(Cpu *cpu, unsigned id, uint64_t x0, uint64_t x1, uint64_t x2, uint64_t x3) {
    cpu->x[0] = x0; cpu->x[1] = x1; cpu->x[2] = x2; cpu->x[3] = x3;
    rt_svc(cpu, id, cpu->pc);
    return cpu->x[0];
}

static void peer(Cpu *cpu) {
    uint64_t started = plat_now_ns();
    while (!atomic_load(&read_entered)) {
        CHECK(plat_now_ns() - started < TIMEOUT_NS);
        svc(cpu, 0x0b, 1000000, 0, 0, 0);
    }
    CHECK(svc(cpu, 0x10, 0, 0, 0, 0) == 0);
    lab_kernel16_ipc(cpu);
    atomic_store(&peer_completed, 1);
    svc(cpu, 0x0a, 0, 0, 0, 0);
    abort();
}

int64_t __real_plat_file_pread(PlatFile *file, void *buffer, uint32_t count, uint64_t offset);
int64_t __wrap_plat_file_pread(PlatFile *file, void *buffer, uint32_t count, uint64_t offset) {
    if (U(buffer) == atomic_load(&gated_destination)) {
        CHECK(count == PAYLOAD && !offset && kern_cpu() && !kern_core_away());
        CHECK(!atomic_exchange(&read_entered, 1));
        uint64_t started = plat_now_ns();
        while (!atomic_load(&peer_completed)) {
            CHECK(plat_now_ns() - started < TIMEOUT_NS);
            plat_yield();
        }
    }
    return __real_plat_file_pread(file, buffer, count, offset);
}

void lab_kernel16_storage_init(const char *base, int restore) {
    keep_profile = base != NULL;
    restore_profile = restore;
#ifdef LAB_KERNEL_PS4_STORAGE
    const char *faults = getenv("LAB_KERNEL_PS4_STORAGE");
    ps4_storage_faults = faults && !strcmp(faults, "1");
    const char *stop = getenv("LAB_KERNEL_PS4_INTERRUPT");
    if (stop && !strcmp(stop, "before-ready")) interruption = EXIT_BEFORE_READY;
    if (stop && !strcmp(stop, "after-ready")) interruption = EXIT_AFTER_READY;
    const char *first = getenv("LAB_KERNEL_PS4_EXPECT_FIRST");
    expect_first_save = first && !strcmp(first, "1");
    CHECK(!interruption || (ps4_storage_faults && keep_profile && (lab_run_session ? restore_profile : !restore_profile)));
    CHECK(!expect_first_save || (ps4_storage_faults && restore_profile));
#endif
    if (!base) base = mkdtemp(directory);
    CHECK(base && plat_fs_kind(base) == PLAT_FS_DIR);
    CHECK(snprintf(lab_fs_profile, sizeof(lab_fs_profile), "%s/profile", base) < PLAT_PATH_MAX);
    CHECK(snprintf(lab_fs_temp, sizeof(lab_fs_temp), "%s/tmp", base) < PLAT_PATH_MAX);
    if (restore_profile) {
        CHECK(plat_fs_kind(lab_fs_profile) == PLAT_FS_DIR);
        CHECK(plat_fs_kind(lab_fs_temp) == PLAT_FS_DIR);
    } else {
        CHECK(plat_fs_kind(lab_fs_profile) == PLAT_FS_MISSING);
        CHECK(plat_fs_mkdir(lab_fs_temp) == PLAT_FS_OK);
    }
    for (unsigned i = 0; i < CALLS; ++i) {
        GuestFn fn = hostfn_override(symbols[i]);
        CHECK(fn);
        calls[i] = hostfn_register(symbols[i], fn);
    }
    peer_entry = hostfn_register("lab.kernel.storage.peer", peer);
}

static void read_file(Cpu *cpu, GuestStorage *guest) {
    CHECK(rt_call(cpu, calls[READ], 5, U(&guest->received), guest->file, UINT64_C(0),
        U(guest->readback), (uint64_t)sizeof(guest->readback)) == 0);
    CHECK(guest->received == PAYLOAD && !memcmp(guest->readback, guest->payload, PAYLOAD));
}

static void open_save_file(Cpu *cpu, GuestStorage *guest) {
    CHECK(!rt_call(cpu, calls[OPEN], 3, U(&guest->file), U(guest->path), (uint64_t)FS_OPEN_READ));
    CHECK(!rt_call(cpu, calls[SIZE], 2, U(&guest->size), guest->file));
    CHECK(guest->size == PAYLOAD);
}

static void commit_save_file(Cpu *cpu, GuestStorage *guest) {
    CHECK(!rt_call(cpu, calls[WRITE], 3, U(guest->path), U(guest->payload), (uint64_t)PAYLOAD));
    CHECK(fs_save_busy());
    CHECK(!rt_call(cpu, calls[COMMIT], 1, U(guest->mount)));
    fs_save_flush();
    CHECK(!fs_save_busy());
    rt_call(cpu, calls[UNMOUNT], 1, U(guest->mount));
    CHECK(!rt_call(cpu, calls[MOUNT], 2, U(guest->mount), U(guest->uid)));
}

#ifdef LAB_SYNTHETIC_LOADER
// Discover the last committed generation through the guest filesystem. Never
// skip a missing predecessor or silently reseed an existing profile.
static int session(Cpu *cpu, GuestStorage *guest) {
    _Static_assert((int)PAYLOAD == (int)SESSION_BYTES, "snapshot size");
    unsigned generation = 0;
    for (unsigned i = 1; i <= SESSION_LIMIT; ++i) {
        snprintf(guest->path, sizeof(guest->path), "save:/session%u.bin", i);
        uint64_t result = rt_call(cpu, calls[OPEN], 3, U(&guest->file), U(guest->path),
                                  (uint64_t)FS_OPEN_READ);
        if (result == FS_R_PATH_NOT_FOUND) continue;
        CHECK(!result);
        CHECK(!rt_call(cpu, calls[SIZE], 2, U(&guest->size), guest->file));
        int valid = i == generation + 1 && guest->size == PAYLOAD;
        if (valid) {
            CHECK(!rt_call(cpu, calls[READ], 5, U(&guest->received), guest->file, UINT64_C(0),
                           U(guest->readback), (uint64_t)PAYLOAD));
            valid = guest->received == PAYLOAD && lab_session_valid(guest->readback, i);
        }
        rt_call(cpu, calls[CLOSE], 1, guest->file);
        if (!valid) return 0;
        generation = i;
    }
    if (!!generation != restore_profile) return 0;
    if (generation < SESSION_LIMIT) {
        lab_session_advance(guest->payload, guest->readback, generation);
        snprintf(guest->path, sizeof(guest->path), "save:/session%u.bin", generation + 1);
#ifdef LAB_KERNEL_PS4_STORAGE
        atomic_store(&armed_interruption, interruption);
#endif
        commit_save_file(cpu, guest);
#ifdef LAB_KERNEL_PS4_STORAGE
        CHECK(!interruption);
#endif
        open_save_file(cpu, guest);
        read_file(cpu, guest);
        rt_call(cpu, calls[CLOSE], 1, guest->file);
        printf("PASS session resumed=%u committed=%u\n", generation, generation + 1);
    } else {
        puts("PASS session complete read-only");
    }
    return 1;
}
#endif

void lab_kernel16_storage_run(Cpu *cpu) {
    CHECK(svc(cpu, 0x10, 0, 0, 0, 0) == 0);
    GuestStorage *guest = mem_kernel_alloc(sizeof(*guest), LAB_VM16_PAGE);
    void *stack = mem_kernel_alloc(STACK_BYTES, LAB_VM16_PAGE);
    account_uid(guest->uid);
    strcpy(guest->mount, "save");
    strcpy(guest->path, "save:/synthetic.bin");
    unsigned shift = lab_kernel16_shift();
    for (size_t i = 0; i < sizeof(guest->payload); ++i)
        guest->payload[i] = (unsigned char)(i ^ (i >> shift));

    CHECK(!rt_call(cpu, calls[MOUNT], 2, U(guest->mount), U(guest->uid)));
    if (!restore_profile) {
        commit_save_file(cpu, guest);
        if (ps4_storage_faults) {
            strcpy(guest->path, "save:/added.bin");
            guest->payload[0] ^= 0xff;
#ifdef LAB_KERNEL_PS4_STORAGE
            if (!lab_run_session) atomic_store(&armed_interruption, interruption);
#endif
            commit_save_file(cpu, guest);
#ifdef LAB_KERNEL_PS4_STORAGE
            CHECK(!interruption);
#endif
            guest->payload[0] ^= 0xff;
            strcpy(guest->path, "save:/synthetic.bin");
        }
    }
    open_save_file(cpu, guest);

    cpu->x[4] = 48; // Below the main thread's priority.
    cpu->x[5] = 0;  // The same virtual core.
    CHECK(!svc(cpu, 0x08, 0, peer_entry, 0, U(stack) + STACK_BYTES));
    uint32_t thread = (uint32_t)cpu->x[1];
    atomic_store(&gated_destination, (uintptr_t)guest->readback);
    CHECK(!svc(cpu, 0x09, thread, 0, 0, 0));
    read_file(cpu, guest);
    atomic_store(&gated_destination, 0);
    CHECK(atomic_load(&read_entered) && atomic_load(&peer_completed));
    CHECK(svc(cpu, 0x10, 0, 0, 0, 0) == 0);
    CHECK(!svc(cpu, 0x18, 0, U(&thread), 1, TIMEOUT_NS));
    CHECK(kern_thread_state(thread) == KERN_THREAD_EXITED);
    CHECK(!svc(cpu, 0x16, thread, 0, 0, 0));
    CHECK(kern_thread_state(thread) == -1);

    rt_call(cpu, calls[CLOSE], 1, guest->file);
    if (ps4_storage_faults) {
        strcpy(guest->path, "save:/added.bin");
        if (expect_first_save) {
            CHECK(rt_call(cpu, calls[OPEN], 3, U(&guest->file), U(guest->path),
                (uint64_t)FS_OPEN_READ) == FS_R_PATH_NOT_FOUND);
        } else {
            guest->payload[0] ^= 0xff;
            open_save_file(cpu, guest);
            read_file(cpu, guest);
            rt_call(cpu, calls[CLOSE], 1, guest->file);
        }
    }
#ifdef LAB_SYNTHETIC_LOADER
    if (lab_run_session && !session(cpu, guest)) {
        lab_rejected_session = 1;
        puts("REJECT session snapshot");
    }
#endif
    rt_call(cpu, calls[UNMOUNT], 1, U(guest->mount));
    CHECK(!fs_save_busy());
    mem_kernel_free(stack, STACK_BYTES);
    mem_kernel_free(guest, sizeof(*guest));
    puts("PASS save readback with IPC progress on the same guest core");
    if (restore_profile) puts("PASS fresh runtime read the committed profile");
}

void lab_kernel16_storage_cleanup(void) {
    if (!keep_profile) CHECK(test_fs_cleanup_dir(directory));
#ifdef LAB_KERNEL_PS4_STORAGE
    if (ps4_storage_faults) {
        CHECK(atomic_load(&wrong_fstat_sizes) && atomic_load(&wrong_listing_sizes));
        CHECK(restore_profile || atomic_load(&denied_links));
        printf("PASS PS4 storage fault profile fstat=%u fstatat=%u link_enosys=%u\n",
            atomic_load(&wrong_fstat_sizes), atomic_load(&wrong_listing_sizes),
            atomic_load(&denied_links));
    }
#endif
}
