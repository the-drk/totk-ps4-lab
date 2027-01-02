// Three unmodified pinned runtime units: fs_host.c + hostfn.c + dispatch.c,
// linked with real production src/platform/ adapters and test-only RomFS/loader fixtures.
#define _POSIX_C_SOURCE 200809L
#include "fs.h"
#include "host.h"
#include "runtime_fs16_contract.h"
#include "platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern char lab_fs_profile[PLAT_PATH_MAX];
extern char lab_fs_temp[PLAT_PATH_MAX];
extern uint64_t lab_mem_thaw_calls;
extern uint64_t lab_mem_commit_calls;

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "fs_host contract line %d: %s\n", __LINE__, #x); return 1; } } while (0)

typedef struct { char name[769]; uint8_t pad0[3]; int8_t type; uint8_t pad1[3]; int64_t size; } DirectoryEntry;
typedef struct { int32_t index; uint8_t reserved[0x1c]; } CacheStorageInfo;
typedef struct { int64_t time[3]; uint8_t is_local_time, pad[7]; } FileTimeStampRaw;

#define S_OPEN_FILE "_ZN2nn2fs8OpenFileEPNS0_10FileHandleEPKci"
#define S_FILE_SIZE "_ZN2nn2fs11GetFileSizeEPlNS0_10FileHandleE"
#define S_CLOSE_FILE "_ZN2nn2fs9CloseFileENS0_10FileHandleE"
#define S_ENTRY_TYPE "_ZN2nn2fs12GetEntryTypeEPNS0_18DirectoryEntryTypeEPKc"
#define S_READ_FILE "_ZN2nn2fs8ReadFileEPmNS0_10FileHandleElPvm"
#define S_READ_EXACT "_ZN2nn2fs8ReadFileENS0_10FileHandleElPvm"
#define S_WRITE_FILE "_ZN2nn2fs9WriteFileENS0_10FileHandleElPKvmRKNS0_11WriteOptionE"
#define S_SET_FILE_SIZE "_ZN2nn2fs11SetFileSizeENS0_10FileHandleEl"
#define S_FLUSH_FILE "_ZN2nn2fs9FlushFileENS0_10FileHandleE"
#define S_CREATE_FILE "_ZN2nn2fs10CreateFileEPKcl"
#define S_DELETE_FILE "_ZN2nn2fs10DeleteFileEPKc"
#define S_RENAME_FILE "_ZN2nn2fs10RenameFileEPKcS2_"
#define S_CREATE_DIRECTORY "_ZN2nn2fs15CreateDirectoryEPKc"
#define S_DELETE_RECURSIVE "_ZN2nn2fs26DeleteDirectoryRecursivelyEPKc"
#define S_OPEN_DIRECTORY "_ZN2nn2fs13OpenDirectoryEPNS0_15DirectoryHandleEPKci"
#define S_READ_DIRECTORY "_ZN2nn2fs13ReadDirectoryEPlPNS0_14DirectoryEntryENS0_15DirectoryHandleEl"
#define S_CLOSE_DIRECTORY "_ZN2nn2fs14CloseDirectoryENS0_15DirectoryHandleE"
#define S_ENTRY_COUNT "_ZN2nn2fs22GetDirectoryEntryCountEPlNS0_15DirectoryHandleE"
#define S_DELETE_DIRECTORY "_ZN2nn2fs15DeleteDirectoryEPKc"
#define S_CLEAN_RECURSIVE "_ZN2nn2fs25CleanDirectoryRecursivelyEPKc"
#define S_RENAME_DIRECTORY "_ZN2nn2fs15RenameDirectoryEPKcS2_"
#define S_READ_AT_ONCE "_ZN2nn2fs14ReadFileAtOnceEPKcPvm"
#define S_WRITE_AT_ONCE "_ZN2nn2fs24CreateAndWriteFileAtOnceEPKcPKvm"
#define S_OPEN_MODE "_ZN2nn2fs15GetFileOpenModeENS0_10FileHandleE"
#define S_QUERY_RANGE "_ZN2nn2fs10QueryRangeEPNS0_14QueryRangeInfoENS0_10FileHandleEll"
#define S_TIME_STAMP "_ZN2nn2fs24GetFileTimeStampForDebugEPNS0_13FileTimeStampEPKc"
#define S_TIME_STAMP_RAW "_ZN2nn2fs27GetFileTimeStampRawForDebugEPNS0_16FileTimeStampRawEPKc"
#define S_FREE_SPACE "_ZN2nn2fs16GetFreeSpaceSizeEPlPKc"
#define S_TOTAL_SPACE "_ZN2nn2fs17GetTotalSpaceSizeEPlPKc"
#define S_IS_MOUNTED "_ZN2nn2fs9IsMountedEPKc"
#define S_IS_PATH_MOUNTED "_ZN2nn2fs13IsPathMountedEPKc"
#define S_MOUNT_SAVE "_ZN2nn2fs13MountSaveDataEPKcRKNS_7account3UidE"
#define S_MOUNT_SAVE_RO "_ZN2nn2fs21MountSaveDataReadOnlyEPKcNS_13ApplicationIdERKNS_7account3UidE"
#define S_SAVE_EXISTS "_ZN2nn2fs18IsSaveDataExistingENS_13ApplicationIdERKNS_7account3UidE"
#define S_SAVE_EXISTS_UID "_ZN2nn2fs18IsSaveDataExistingERKNS_7account3UidE"
#define S_SAVE_EXISTS_OUT "_ZN2nn2fs18IsSaveDataExistingEPbRKNS_7account3UidE"
#define S_MOUNT_TEMP "_ZN2nn2fs21MountTemporaryStorageEPKc"
#define S_MOUNT_SDCARD "_ZN2nn2fs11MountSdCardEPKc"
#define S_UNMOUNT "_ZN2nn2fs7UnmountEPKc"
#define S_COMMIT "_ZN2nn2fs6CommitEPKc"
#define S_COMMIT_SAVE "_ZN2nn2fs14CommitSaveDataEPKc"
#define S_CREATE_CACHE "_ZN2nn2fs18CreateCacheStorageEill"
#define S_DELETE_CACHE "_ZN2nn2fs18DeleteCacheStorageEi"
#define S_MOUNT_CACHE "_ZN2nn2fs17MountCacheStorageEPKci"
#define S_MOUNT_CACHE0 "_ZN2nn2fs17MountCacheStorageEPKc"
#define S_OPEN_CACHE_LIST "_ZN2nn2fs20OpenCacheStorageListEPNS0_22CacheStorageListHandleE"
#define S_READ_CACHE_LIST "_ZN2nn2fs20ReadCacheStorageListEPiPNS0_16CacheStorageInfoENS0_22CacheStorageListHandleEi"
#define S_CLOSE_CACHE_LIST "_ZN2nn2fs21CloseCacheStorageListENS0_22CacheStorageListHandleE"

static const char *const symbols[] = {
    S_OPEN_FILE, S_FILE_SIZE, S_CLOSE_FILE, S_ENTRY_TYPE, S_READ_FILE, S_READ_EXACT,
    S_WRITE_FILE, S_SET_FILE_SIZE, S_FLUSH_FILE, S_CREATE_FILE, S_DELETE_FILE,
    S_RENAME_FILE, S_CREATE_DIRECTORY, S_DELETE_RECURSIVE, S_OPEN_DIRECTORY,
    S_READ_DIRECTORY, S_CLOSE_DIRECTORY, S_ENTRY_COUNT, S_DELETE_DIRECTORY,
    S_CLEAN_RECURSIVE, S_RENAME_DIRECTORY, S_READ_AT_ONCE, S_WRITE_AT_ONCE,
    S_OPEN_MODE, S_QUERY_RANGE, S_TIME_STAMP, S_TIME_STAMP_RAW, S_FREE_SPACE,
    S_TOTAL_SPACE, S_IS_MOUNTED, S_IS_PATH_MOUNTED, S_MOUNT_SAVE, S_MOUNT_SAVE_RO,
    S_SAVE_EXISTS, S_SAVE_EXISTS_UID, S_SAVE_EXISTS_OUT, S_MOUNT_TEMP,
    S_MOUNT_SDCARD, S_UNMOUNT, S_COMMIT, S_COMMIT_SAVE, S_CREATE_CACHE,
    S_DELETE_CACHE, S_MOUNT_CACHE, S_MOUNT_CACHE0, S_OPEN_CACHE_LIST,
    S_READ_CACHE_LIST, S_CLOSE_CACHE_LIST
};

enum { NSYMS = sizeof(symbols) / sizeof(symbols[0]) };
static uint64_t addrs[NSYMS];
static Cpu *cpu;

static void dummy_guest_fn(Cpu *c) { (void)c; }
static const uint64_t dummy_addrs[1] = {0x08000000u};
static const GuestFn dummy_fns[1] = {dummy_guest_fn};
static const RtModule dummy_mod = {
    .name = "synthetic_fs_host_mod",
    .base = 0x08000000u,
    .size = 0x1000u,
    .addrs = dummy_addrs,
    .fns = dummy_fns,
    .count = 1,
};

int rt_linked_modules(RtModule *out, int max) {
    if (!out || max <= 0) return 0;
    out[0] = dummy_mod;
    return 1;
}

static uint64_t U(const void *p) { return (uint64_t)(uintptr_t)p; }

static uint64_t call_fs(const char *sym, const uint64_t a[6]) {
    for (int i = 0; i < NSYMS; ++i) {
        if (!strcmp(symbols[i], sym)) {
            for (int r = 0; r < 19; ++r) cpu->x[r] = 0xdead0000u + (uint64_t)r;
            return rt_call(cpu, addrs[i], 6, a[0], a[1], a[2], a[3], a[4], a[5]);
        }
    }
    abort();
}
#define CALL(sym, ...) call_fs(sym, (const uint64_t[6]){__VA_ARGS__})
#define RES(sym, ...) ((uint32_t)CALL(sym, __VA_ARGS__))

static int commit_sync(const char *mount) {
    if (RES(S_COMMIT, U(mount)) != 0) return 0;
    fs_save_flush();
    return 1;
}

enum { BEFORE_READY = 1, AFTER_READY, AFTER_OLD, AFTER_INSTALL, AFTER_BACKUP };
static int interrupt_commit;
// Returned (not fatal) rename errors: one commit point, or every durable rename
// as the PS4 adapter currently behaves (ENOTSUP).
enum { FAIL_EVERY_RENAME = 9 };
static int fail_commit, failed_renames;
// The rename happens, then reports failure, as a failed directory sync does.
static int publish_then_fail;
static int fail_superseded_cleanup, cleanup_failures;

// Two closers of one handle meet just before the lock that releases the slot.
static _Thread_local int racing_close;
static pthread_barrier_t close_barrier;
static int null_closes;

void __real_plat_mutex_lock(PlatMutex *mutex);
void __wrap_plat_mutex_lock(PlatMutex *mutex) {
    if (racing_close) {
        racing_close = 0;
        pthread_barrier_wait(&close_barrier);
    }
    __real_plat_mutex_lock(mutex);
}

void __real_plat_file_close(PlatFile *file);
void __wrap_plat_file_close(PlatFile *file) {
    if (!file) __atomic_add_fetch(&null_closes, 1, __ATOMIC_RELAXED);
    __real_plat_file_close(file);
}

int __real_plat_fs_unlink(const char *path);
int __wrap_plat_fs_unlink(const char *path) {
    static const char held[] = "/save-tx/ready-0000000001/slot_00/b.bin";
    size_t length = strlen(path);
    if (fail_superseded_cleanup && length >= sizeof(held) - 1 &&
        !strcmp(path + length - (sizeof(held) - 1), held)) {
        ++cleanup_failures;
        return PLAT_FS_BUSY;
    }
    return __real_plat_fs_unlink(path);
}

int __real_plat_fs_rename(const char *from, const char *to, int durable);
int __wrap_plat_fs_rename(const char *from, const char *to, int durable) {
    const char *source = strrchr(from, '/');
    const char *destination = strrchr(to, '/');
    int phase = 0;
    if ((interrupt_commit || fail_commit) && durable && source && destination) {
        if (!strcmp(source, "/new") && !strncmp(destination, "/ready-", 7))
            phase = AFTER_READY;
        else if (!strcmp(destination, "/old"))
            phase = AFTER_OLD;
        else if (!strncmp(source, "/ready-", 7))
            phase = AFTER_INSTALL;
        else if (!strcmp(source, "/old") && strstr(to, "/save-backup/"))
            phase = AFTER_BACKUP;
    }
    if (phase == AFTER_READY && interrupt_commit == BEFORE_READY) _Exit(80 + BEFORE_READY);
    if (durable && publish_then_fail) {
        (void)__real_plat_fs_rename(from, to, durable);
        return PLAT_FS_ERROR;
    }
    if (durable && fail_commit && (fail_commit == FAIL_EVERY_RENAME || phase == fail_commit)) {
        failed_renames++;
        return PLAT_FS_ERROR;
    }
    int result = __real_plat_fs_rename(from, to, durable);
    if (phase && phase == interrupt_commit && result == PLAT_FS_OK) _Exit(80 + phase);
    return result;
}

static void *close_thread(void *argument) {
    racing_close = 1;
    hostfn_override(S_CLOSE_FILE)(argument);
    return NULL;
}

static int close_race(uint64_t handle) {
    static _Alignas(64) Cpu cpus[2];
    pthread_t threads[2];
    REQUIRE(!pthread_barrier_init(&close_barrier, NULL, 2));
    for (int i = 0; i < 2; ++i) {
        cpus[i] = *cpu;
        cpus[i].x[0] = handle;
        REQUIRE(!pthread_create(&threads[i], NULL, close_thread, &cpus[i]));
    }
    for (int i = 0; i < 2; ++i) REQUIRE(!pthread_join(threads[i], NULL));
    // Reached only when neither closer was rejected.
    printf("double close accepted null_closes=%d\n", null_closes);
    return 0;
}

static int recovery_command(const char *command, const char *argument) {
    const char *paths[] = {"save:/slot_00/a.bin", "save:/slot_00/b.bin"};
    const char *initial[] = {"old-a", "old-b"};
    const char *updated[] = {"new-a", "new-b"};
    const char *later[] = {"3rd-a", "3rd-b"};
    if (!strcmp(command, "verify-held")) fail_superseded_cleanup = 1;
    // Startup recovery runs at mount, so the persistent fault is armed first.
    if (!strcmp(command, "verify-stuck")) fail_commit = AFTER_BACKUP;
    uint64_t uid[2];
    account_uid(uid);
    REQUIRE(RES(S_MOUNT_SAVE, U("save"), U(uid)) == 0);
    if (!strcmp(command, "seed")) {
        REQUIRE(RES(S_CREATE_DIRECTORY, U("save:/slot_00")) == 0);
        for (size_t i = 0; i < 2; ++i)
            REQUIRE(RES(S_WRITE_AT_ONCE, U(paths[i]), U(initial[i]), 5) == 0);
        REQUIRE(commit_sync("save") && !fs_save_busy());
    } else if (!strcmp(command, "double-close")) {
        uint64_t handle = 0;
        REQUIRE(RES(S_OPEN_FILE, U(&handle), U(paths[0]), FS_OPEN_READ) == 0);
        return close_race(handle);
    } else if (!strcmp(command, "interrupt") || !strcmp(command, "fail")) {
        int fail = !strcmp(command, "fail");
        REQUIRE(argument[1] == '\0' && argument[0] >= '1' && argument[0] <= (fail ? '9' : '5'));
        int32_t flush = 1;
        for (size_t i = 0; i < 2; ++i) {
            uint64_t handle = 0;
            REQUIRE(RES(S_OPEN_FILE, U(&handle), U(paths[i]), FS_OPEN_WRITE) == 0);
            REQUIRE(RES(S_WRITE_FILE, handle, 0, U(updated[i]), 5, U(&flush)) == 0);
            CALL(S_CLOSE_FILE, handle);
        }
        // Published to the commit worker through the runtime's thread launch.
        if (fail) fail_commit = argument[0] - '0';
        else interrupt_commit = argument[0] - '0';
        REQUIRE(commit_sync("save"));
        if (fail) {
            // The guest was told Commit succeeded even though a rename failed.
            // Only a failure before the ready rename leaves the save dirty.
            REQUIRE(failed_renames > 0);
            REQUIRE(!!fs_save_busy() == (fail_commit == AFTER_READY || fail_commit == FAIL_EVERY_RENAME));
            CALL(S_UNMOUNT, U("save"));
            return 0;
        }
        fprintf(stderr, "save interruption point %d was not reached\n", interrupt_commit);
        return 1;
    } else if (!strcmp(command, "backup-stuck") || !strcmp(command, "stacked")) {
        // Two commits. backup-stuck: the backup rename fails both times.
        // stacked: the first commit stays in ready; the second publishes its
        // renames with errors while the older generation cannot be removed.
        int stuck = !strcmp(command, "backup-stuck");
        for (int round = 0; round < 2; ++round) {
            if (stuck) {
                fail_commit = AFTER_BACKUP;
            } else {
                fail_commit = round ? 0 : AFTER_OLD;
                publish_then_fail = round;
                fail_superseded_cleanup = round;
            }
            for (size_t i = 0; i < 2; ++i) {
                REQUIRE(RES(S_DELETE_FILE, U(paths[i])) == 0);
                REQUIRE(RES(S_WRITE_AT_ONCE, U(paths[i]), U(round ? later[i] : updated[i]), 5) == 0);
            }
            REQUIRE(commit_sync("save"));
        }
        REQUIRE(failed_renames > 0);
        if (!stuck) REQUIRE(cleanup_failures > 0);
    } else if (!strcmp(command, "unsynced") || !strcmp(command, "supersede")) {
        int unsynced = !strcmp(command, "unsynced");
        publish_then_fail = unsynced;
        for (int round = 0; round < 2; ++round) {
            if (!unsynced) {
                // Leave the first generation ready. During the second commit
                // allow installation but deny deletion of one older file.
                fail_commit = round ? 0 : AFTER_OLD;
                fail_superseded_cleanup = round;
            }
            for (size_t i = 0; i < 2; ++i) {
                REQUIRE(RES(S_DELETE_FILE, U(paths[i])) == 0);
                REQUIRE(RES(S_WRITE_AT_ONCE, U(paths[i]), U(round ? later[i] : updated[i]), 5) == 0);
            }
            // Both commits report success to the guest.
            REQUIRE(commit_sync("save"));
        }
        if (!unsynced) REQUIRE(failed_renames > 0 && cleanup_failures > 0);
    } else {
        REQUIRE(!strcmp(command, "verify") || !strcmp(command, "verify-held") ||
                !strcmp(command, "verify-stuck"));
        REQUIRE(!strcmp(argument, "old") || !strcmp(argument, "new") || !strcmp(argument, "later"));
        const char **expected = !strcmp(argument, "old") ? initial :
            !strcmp(argument, "new") ? updated : later;
        for (size_t i = 0; i < 2; ++i) {
            char bytes[5];
            REQUIRE(RES(S_READ_AT_ONCE, U(paths[i]), U(bytes), sizeof(bytes)) == 0);
            REQUIRE(!memcmp(bytes, expected[i], sizeof(bytes)));
        }
        REQUIRE(!fs_save_busy());
        if (fail_superseded_cleanup) REQUIRE(cleanup_failures > 0);
    }
    CALL(S_UNMOUNT, U("save"));
    return 0;
}

int main(int argc, char **argv) {
    char temporary[] = "/tmp/rpl-fs-host-XXXXXX";
    REQUIRE(argc == 1 || (argc == 4 && argv[3][0]));
    const char *base = argc == 1 ? mkdtemp(temporary) : argv[1];
    REQUIRE(base != NULL);
    REQUIRE(snprintf(lab_fs_profile, sizeof(lab_fs_profile), "%s/profile", base) < (int)sizeof(lab_fs_profile));
    REQUIRE(snprintf(lab_fs_temp, sizeof(lab_fs_temp), "%s/tmp", base) < (int)sizeof(lab_fs_temp));
    if (argc == 1 || !strcmp(argv[2], "seed"))
        REQUIRE(plat_fs_mkdir(lab_fs_temp) == PLAT_FS_OK);

    fs_init();
    for (int i = 0; i < NSYMS; ++i) {
        GuestFn fn = hostfn_override(symbols[i]);
        REQUIRE(fn != NULL);
        addrs[i] = hostfn_register(symbols[i], fn);
    }
    test_fs16_register();
    hostfn_seal();
    cpu = plat_aligned_alloc(sizeof(*cpu), 64);
    REQUIRE(cpu != NULL);
    memset(cpu, 0, sizeof(*cpu));
    rt_fpcr_threshold(cpu);
    uint8_t *stack = mem_kernel_alloc(0x10000, 16);
    REQUIRE(stack != NULL);
    cpu->sp = (uint64_t)(uintptr_t)stack + 0x10000;
    cpu->excl_addr = ~UINT64_C(0);
    for (int r = 19; r < 30; ++r) cpu->x[r] = 0x1900u + (uint64_t)r;
    cpu->pc = 0x12345u; cpu->x[30] = 0x67890u; cpu->tpidr = 0x4242u;

    if (argc == 4) {
        int result = recovery_command(argv[2], argv[3]);
        mem_kernel_free(stack, 0x10000);
        plat_aligned_free(cpu);
        return result;
    }

    uint64_t uid[2], other[2];
    account_uid(uid);
    other[0] = uid[0] ^ 1u; other[1] = uid[1];
    REQUIRE(RES(S_MOUNT_SAVE, U("save"), U(other)) == FS_R_TARGET_NOT_FOUND);
    REQUIRE(RES(S_MOUNT_SAVE, U("save"), U(uid)) == 0);
    REQUIRE(RES(S_MOUNT_SAVE, U("save"), U(uid)) == FS_R_ALREADY_EXISTS);
    REQUIRE((CALL(S_SAVE_EXISTS, UINT64_C(0x0100f2c0115b6000), U(uid)) & 0xff) == 1);
    REQUIRE((CALL(S_SAVE_EXISTS_UID, U(other)) & 0xff) == 0);
    uint8_t exists_flag = 0;
    REQUIRE(RES(S_SAVE_EXISTS_OUT, U(&exists_flag), U(uid)) == 0 && exists_flag == 1);
    REQUIRE(RES(S_SAVE_EXISTS_OUT, 0, U(uid)) == FS_R_NULLPTR);
    REQUIRE(!fs_save_busy());

    // Create, write, flush, resize, read, and verify save transaction commit + backup + hard links.
    uint8_t data[32768], back[32768];
    for (size_t i = 0; i < sizeof(data); ++i) data[i] = (uint8_t)(i * 11u + (i >> 7));
    uint64_t h = 0, got = 0;
    int64_t fsize = -1;
    int32_t no_flush = 0, flush = 1;
    REQUIRE(RES(S_CREATE_DIRECTORY, U("save:/slot_00")) == 0);
    REQUIRE(RES(S_CREATE_FILE, U("save:/slot_00/progress.sav"), 0) == 0 && fs_save_busy());
    REQUIRE(RES(S_CREATE_FILE, U("save:/slot_00/progress.sav"), 0) == FS_R_ALREADY_EXISTS);
    REQUIRE(RES(S_OPEN_FILE, U(&h), U("save:/slot_00/progress.sav"), FS_OPEN_WRITE) == 0);
    REQUIRE(RES(S_WRITE_FILE, h, 0, U(data), 16, U(&no_flush)) == FS_R_APPEND_REQUIRED);
    CALL(S_CLOSE_FILE, h);
    REQUIRE(RES(S_OPEN_FILE, U(&h), U("save:/slot_00/progress.sav"), FS_OPEN_WRITE | FS_OPEN_APPEND) == 0);
    REQUIRE(RES(S_WRITE_FILE, h, 0, U(data), sizeof(data) / 2, U(&no_flush)) == 0);
    REQUIRE(RES(S_WRITE_FILE, h, sizeof(data) / 2, U(data + sizeof(data) / 2), sizeof(data) / 2, U(&flush)) == 0);
    REQUIRE(RES(S_FILE_SIZE, U(&fsize), h) == 0 && fsize == (int64_t)sizeof(data));
    REQUIRE(RES(S_READ_FILE, U(&got), h, 0, U(back), 16) == FS_R_OPEN_MODE);
    REQUIRE(RES(S_FLUSH_FILE, h) == 0);
    CALL(S_CLOSE_FILE, h);

    // Unmount without Commit discards uncommitted working-copy file.
    CALL(S_UNMOUNT, U("save"));
    REQUIRE(RES(S_OPEN_FILE, U(&h), U("save:/slot_00/progress.sav"), FS_OPEN_READ) == FS_R_PATH_NOT_FOUND);
    REQUIRE(RES(S_MOUNT_SAVE, U("save"), U(uid)) == 0);
    int type = -1;
    REQUIRE(RES(S_ENTRY_TYPE, U(&type), U("save:/slot_00/progress.sav")) == FS_R_PATH_NOT_FOUND);

    // Commit two files, then update only one to verify backup rotation and hard-link preservation.
    REQUIRE(RES(S_CREATE_DIRECTORY, U("save:/slot_00")) == 0);
    REQUIRE(RES(S_WRITE_AT_ONCE, U("save:/slot_00/a.sav"), U(data), 4096) == 0);
    REQUIRE(RES(S_WRITE_AT_ONCE, U("save:/slot_00/b.sav"), U(data + 4096), 4096) == 0);
    REQUIRE(lab_mem_commit_calls > 0);
    REQUIRE(commit_sync("save") && !fs_save_busy());
    char slot_name[64] = "";
    REQUIRE(fs_save_commits(slot_name, sizeof(slot_name)) == 1 && !strcmp(slot_name, "slot_00"));

    // Modify a.sav in subsequent generations; b.sav remains unchanged and hard-linked.
    for (unsigned gen = 0; gen < 3; ++gen) {
        data[0] = (uint8_t)(0x40u + gen);
        REQUIRE(RES(S_OPEN_FILE, U(&h), U("save:/slot_00/a.sav"), FS_OPEN_READ | FS_OPEN_WRITE) == 0);
        REQUIRE(RES(S_WRITE_FILE, h, 0, U(data), 64, U(&flush)) == 0);
        CALL(S_CLOSE_FILE, h);
        REQUIRE(RES(S_COMMIT_SAVE, U("save")) == 0);
        fs_save_flush();
    }
    char committed_b[PLAT_PATH_MAX * 2];
    REQUIRE(snprintf(committed_b, sizeof(committed_b), "%s/save/%016llx%016llx/slot_00/b.sav",
        lab_fs_profile, (unsigned long long)uid[1], (unsigned long long)uid[0]) < (int)sizeof(committed_b));
    REQUIRE(plat_fs_links(committed_b) >= 2);

    // fs_save_copy_slot + fs_save_read_from quick-load redirection.
    char copied_slot[PLAT_PATH_MAX * 2];
    REQUIRE(snprintf(copied_slot, sizeof(copied_slot), "%s/copied_slot", base) < (int)sizeof(copied_slot));
    REQUIRE(fs_save_copy_slot("slot_00", copied_slot) == 0);
    fs_save_read_from(copied_slot);
    memset(back, 0, 4096);
    REQUIRE(RES(S_READ_AT_ONCE, U("save:/slot_00/a.sav"), U(back), 4096) == 0);
    REQUIRE(lab_mem_thaw_calls > 0 && !memcmp(back, data, 4096));
    REQUIRE(fs_save_read_from_hits() >= 1);
    fs_save_read_from(NULL);

    // Read-only save mount refuses writes and serves committed bytes.
    REQUIRE(RES(S_MOUNT_SAVE_RO, U("ro"), UINT64_C(0x0100f2c0115b6000), U(uid)) == 0);
    memset(back, 0, 4096);
    REQUIRE(RES(S_READ_AT_ONCE, U("ro:/slot_00/a.sav"), U(back), 4096) == 0 && !memcmp(back, data, 4096));
    REQUIRE(RES(S_OPEN_FILE, U(&h), U("ro:/slot_00/a.sav"), FS_OPEN_WRITE) == FS_R_UNSUPPORTED_OPEN);
    REQUIRE(RES(S_CREATE_FILE, U("ro:/x"), 0) == FS_R_UNSUPPORTED_OPEN);
    CALL(S_UNMOUNT, U("ro"));

    // Directory operations, resize, rename, delete, timestamps, and space queries on save:/
    REQUIRE(RES(S_CREATE_DIRECTORY, U("save:/dir")) == 0);
    REQUIRE(RES(S_CREATE_DIRECTORY, U("save:/dir/sub")) == 0);
    REQUIRE(RES(S_CREATE_FILE, U("save:/dir/file.bin"), 10) == 0);
    REQUIRE(RES(S_OPEN_FILE, U(&h), U("save:/dir/file.bin"), FS_OPEN_READ | FS_OPEN_WRITE) == 0);
    REQUIRE((CALL(S_OPEN_MODE, h) & 0xffffffffu) == (FS_OPEN_READ | FS_OPEN_WRITE));
    REQUIRE(RES(S_SET_FILE_SIZE, h, 256) == 0 && RES(S_FILE_SIZE, U(&fsize), h) == 0 && fsize == 256);
    uint8_t range_info[0x40];
    memset(range_info, 0xff, sizeof(range_info));
    REQUIRE(RES(S_QUERY_RANGE, U(range_info), h, 0, 64) == 0);
    for (size_t i = 0; i < sizeof(range_info); ++i) REQUIRE(range_info[i] == 0);
    REQUIRE(RES(S_QUERY_RANGE, U(range_info), h, 300, 1) == FS_R_OUT_OF_RANGE);
    CALL(S_CLOSE_FILE, h);

    uint64_t d = 0;
    int64_t count = -1;
    DirectoryEntry ents[4];
    REQUIRE(RES(S_OPEN_DIRECTORY, U(&d), U("save:/dir"), 3) == 0);
    REQUIRE(RES(S_ENTRY_COUNT, U(&count), d) == 0 && count == 2);
    REQUIRE(RES(S_READ_DIRECTORY, U(&count), U(ents), d, 4) == 0 && count == 2);
    CALL(S_CLOSE_DIRECTORY, d);
    REQUIRE(RES(S_OPEN_DIRECTORY, U(&d), U("save:/dir"), 0) == FS_R_DIR_OPEN_MODE);

    FileTimeStampRaw ts = {0};
    uint8_t ts_dbg[0x20];
    memset(ts_dbg, 0xee, sizeof(ts_dbg));
    int64_t now_s = (int64_t)time(NULL);
    REQUIRE(RES(S_TIME_STAMP_RAW, U(&ts), U("save:/dir/file.bin")) == 0);
    REQUIRE(ts.time[0] > now_s - 86400 && ts.time[0] < now_s + 86400 && !ts.is_local_time);
    REQUIRE(RES(S_TIME_STAMP, U(ts_dbg), U("save:/dir/file.bin")) == 0 && ts_dbg[0x19] == 0xee);

    int64_t free_b = -1, total_b = -1;
    REQUIRE(RES(S_FREE_SPACE, U(&free_b), U("save")) == 0 && free_b > 0);
    REQUIRE(RES(S_TOTAL_SPACE, U(&total_b), U("save:/")) == 0 && total_b >= free_b);
    REQUIRE(RES(S_FREE_SPACE, U(&free_b), U("save:/dir")) == FS_R_INVALID_MOUNT_NAME);

    REQUIRE(RES(S_RENAME_FILE, U("save:/dir/file.bin"), U("save:/dir/sub/moved.bin")) == 0);
    REQUIRE(RES(S_RENAME_DIRECTORY, U("save:/dir/sub"), U("save:/dir/sub2")) == 0);
    REQUIRE(RES(S_DELETE_DIRECTORY, U("save:/dir")) == FS_R_NOT_EMPTY);
    REQUIRE(RES(S_CLEAN_RECURSIVE, U("save:/dir")) == 0);
    REQUIRE(RES(S_DELETE_DIRECTORY, U("save:/dir")) == 0);

    // Invalid paths and RomFS delegation checks.
    REQUIRE(RES(S_CREATE_FILE, U("save:/../bad"), 0) == FS_R_INVALID_PATH);
    REQUIRE(RES(S_CREATE_FILE, U("save:/a\\b"), 0) == FS_R_INVALID_PATH);
    REQUIRE(RES(S_CREATE_FILE, U("nomount:/x"), 0) == FS_R_PATH_NOT_FOUND);
    REQUIRE(romfs_mount("rom") == 0);
    REQUIRE(RES(S_OPEN_FILE, U(&h), U("rom:/hello.txt"), FS_OPEN_READ) == 0);
    memset(back, 0, 64);
    REQUIRE(RES(S_READ_EXACT, h, 0, U(back), 19) == 0 && !memcmp(back, "hello-romfs-fixture", 19));
    uint64_t save_file = 0;
    REQUIRE(RES(S_OPEN_FILE, U(&save_file), U("save:/slot_00/a.sav"), FS_OPEN_READ | FS_OPEN_WRITE) == 0);
    test_fs16_io(cpu, save_file, h, data, 4096);
    CALL(S_CLOSE_FILE, save_file);
    CALL(S_CLOSE_FILE, h);
    REQUIRE(RES(S_CREATE_FILE, U("rom:/blocked"), 0) == FS_R_ROMFS_WRITE);
    REQUIRE(RES(S_OPEN_DIRECTORY, U(&d), U("rom:/"), 3) == 0);
    REQUIRE(RES(S_READ_DIRECTORY, U(&count), U(ents), d, 4) == 0 && count == 2);
    CALL(S_CLOSE_DIRECTORY, d);
    CALL(S_UNMOUNT, U("rom"));

    // Temporary, cache, and SD card mounts.
    REQUIRE(RES(S_MOUNT_TEMP, U("temp")) == 0);
    REQUIRE((CALL(S_IS_MOUNTED, U("temp")) & 0xff) == 1 && (CALL(S_IS_PATH_MOUNTED, U("temp:/x")) & 0xff) == 1);
    REQUIRE(RES(S_WRITE_AT_ONCE, U("temp:/t.bin"), U(data), 128) == 0);
    REQUIRE(RES(S_CREATE_CACHE, 2, 1 << 20, 1 << 20) == 0);
    REQUIRE(RES(S_CREATE_CACHE, 0, 1 << 20, 1 << 20) == 0);
    uint64_t list_h = 0;
    int32_t ncache = -1;
    CacheStorageInfo infos[4];
    REQUIRE(RES(S_OPEN_CACHE_LIST, U(&list_h)) == 0);
    REQUIRE(RES(S_READ_CACHE_LIST, U(&ncache), U(infos), list_h, 4) == 0 && ncache == 2);
    CALL(S_CLOSE_CACHE_LIST, list_h);
    REQUIRE(RES(S_MOUNT_CACHE, U("cache"), 2) == 0 && RES(S_MOUNT_CACHE0, U("cache0")) == 0);
    CALL(S_UNMOUNT, U("cache0"));
    CALL(S_UNMOUNT, U("cache"));
    REQUIRE(RES(S_DELETE_CACHE, 2) == 0 && RES(S_DELETE_CACHE, 0) == 0);
    CALL(S_UNMOUNT, U("temp"));
    REQUIRE(RES(S_MOUNT_SDCARD, U("sd")) == 0 && RES(S_CREATE_FILE, U("sd:/log.txt"), 4) == 0);
    REQUIRE(RES(S_DELETE_FILE, U("sd:/log.txt")) == 0);
    CALL(S_UNMOUNT, U("sd"));
    CALL(S_UNMOUNT, U("save"));

    // Documented policy boundary: file_posix.c rejects directory readonly changes.
    REQUIRE(!plat_file_set_readonly(lab_fs_temp, 1));

    // Verify guest Cpu state preserved across all real fs_host host calls.
    REQUIRE(cpu->pc == 0x12345u && cpu->x[30] == 0x67890u && cpu->tpidr == 0x4242u);
    REQUIRE(cpu->sp == (uint64_t)(uintptr_t)stack + 0x10000);
    for (int r = 19; r < 30; ++r) REQUIRE(cpu->x[r] == 0x1900u + (uint64_t)r);

    mem_kernel_free(stack, 0x10000);
    plat_aligned_free(cpu);
    REQUIRE(test_fs_cleanup_dir(base));
    puts("PASS real fs_host + hostfn + dispatch: save tx, backups, hard links, mounts, dir/file ops, RomFS delegation");
    return 0;
}
