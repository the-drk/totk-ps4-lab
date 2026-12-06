// Original asset-free suite runner. No game runtime, graphics or save access.
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef TOTK_LAB_PS4
#include "ps4_kit.h"
extern "C" int sceKernelDebugOutText(int channel, const char *text);
#endif

extern "C" {
int lab_time_test(void);
int lab_alloc_test(void);
int lab_thread_test(void);
int lab_sync_test(void);
int lab_event_test(void);
int lab_vm_test(void);
int lab_cpu_test(void);
int lab_lifecycle_test(void);
int lab_guest_memory_test(void);
int lab_memory_tracking_test(void);
int lab_rmutex_test(void);
}

namespace {
std::atomic<bool> finished{false};
int journal = -1;
bool journal_failed = false;
std::size_t journal_bytes = 0;
constexpr std::size_t journal_limit = 1024 * 1024;

[[noreturn]] void stop(int status) {
#ifdef TOTK_LAB_PS4
    ps4_kit_exit(status);
#else
    _exit(status); // Watchdog must not run process teardown on live workers.
#endif
}

void emit(const char *line) {
    std::puts(line);
    std::fflush(stdout);
#ifdef TOTK_LAB_PS4
    sceKernelDebugOutText(0, line);
#endif
    if (journal < 0) return;
    const std::size_t size = std::strlen(line);
    if (journal_bytes + size + 1 > journal_limit) { journal_failed = true; return; }
    char buffer[512];
    if (size + 1 > sizeof(buffer)) { journal_failed = true; return; }
    std::memcpy(buffer, line, size);
    buffer[size] = '\n';
    std::size_t written = 0;
    while (written < size + 1) {
        const ssize_t count = write(journal, buffer + written, size + 1 - written);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { journal_failed = true; return; }
        written += static_cast<std::size_t>(count);
    }
    journal_bytes += written;
}

bool open_journal(const char *path) {
    journal = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (journal < 0) return false;
    struct stat info{};
    if (fstat(journal, &info) || !S_ISREG(info.st_mode) || info.st_size < 0
        || static_cast<uint64_t>(info.st_size) > journal_limit) {
        close(journal);
        journal = -1;
        return false;
    }
    journal_bytes = static_cast<std::size_t>(info.st_size);
    return true;
}

void *watchdog(void *) {
    struct timespec start{};
    if (clock_gettime(CLOCK_MONOTONIC, &start)) stop(124);
    while (!finished.load(std::memory_order_acquire)) {
        struct timespec now{};
        if (clock_gettime(CLOCK_MONOTONIC, &now) || now.tv_sec - start.tv_sec >= 120) {
            // No journal lock or stdio here: a hung suite may own either.
            static const char message[] = "FAIL diagnostic watchdog expired\n";
            (void)write(STDERR_FILENO, message, sizeof(message) - 1);
            stop(124);
        }
        struct timespec delay{0, 100000000};
        nanosleep(&delay, nullptr);
    }
    return nullptr;
}
}

int main(int argc, char **argv) {
    bool negative = false;
    const char *path = nullptr;
#ifdef TOTK_LAB_PS4
    (void)argc;
    (void)argv;
    // Distinct laboratory path only; no game/save directories or arbitrary paths.
    if (mkdir("/data/totk-ps4-lab", 0700) && errno != EEXIST) journal_failed = true;
    struct stat directory{};
    if (lstat("/data/totk-ps4-lab", &directory) || !S_ISDIR(directory.st_mode))
        journal_failed = true;
    if (!journal_failed) path = "/data/totk-ps4-lab/diagnostic.jsonl";
#else
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--negative-control")) negative = true;
        else if (!std::strcmp(argv[i], "--report") && i + 1 < argc) path = argv[++i];
        else return 2;
    }
#endif
    if (path && !open_journal(path)) journal_failed = true;
    emit("{\"schema\":4,\"event\":\"begin\",\"app\":\"totk-ps4-lab\",\"game_runtime\":false}");
    pthread_t guard;
    if (pthread_create(&guard, nullptr, watchdog, nullptr)) {
        emit("{\"event\":\"error\",\"reason\":\"watchdog_start\"}");
        if (journal >= 0) close(journal);
        return 1;
    }
    struct Suite { const char *name; int (*run)(); };
    const Suite suites[] = {
        {"time", lab_time_test}, {"allocation", lab_alloc_test},
        {"threads", lab_thread_test}, {"synchronization", lab_sync_test},
        {"events", lab_event_test}, {"bounded_vm", lab_vm_test},
        {"cpu_platform", lab_cpu_test}, {"thread_lifecycle", lab_lifecycle_test},
        {"checked_guest_memory", lab_guest_memory_test}, {"memory_tracking", lab_memory_tracking_test},
        {"recursive_mutex", lab_rmutex_test}
    };
    unsigned failures = 0;
    char line[256];
    for (const Suite &suite : suites) {
        std::snprintf(line, sizeof(line), "{\"event\":\"suite_begin\",\"name\":\"%s\"}", suite.name);
        emit(line);
        const int result = suite.run();
        failures += result != 0;
        std::snprintf(line, sizeof(line),
            "{\"event\":\"suite_end\",\"name\":\"%s\",\"result\":%d}", suite.name, result);
        emit(line);
    }
    if (negative) ++failures;
    std::snprintf(line, sizeof(line),
        "{\"event\":\"summary\",\"suites\":11,\"failures\":%u,\"negative_control\":%s,\"journal_error\":%s}",
        failures, negative ? "true" : "false", journal_failed ? "true" : "false");
    emit(line);
    finished.store(true, std::memory_order_release);
    if (pthread_join(guard, nullptr)) ++failures;
    if (journal >= 0 && close(journal)) journal_failed = true;
    const int status = failures || journal_failed ? 1 : 0;
#ifdef TOTK_LAB_PS4
    ps4_kit_exit(status);
#else
    return status;
#endif
}
