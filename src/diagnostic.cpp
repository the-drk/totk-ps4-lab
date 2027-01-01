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
#include "diagnostic_journal.h"
#ifdef TOTK_LAB_PS4
#include "ps4_kit.h"
#include "diagnostic_screen.h"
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
LabJournal journal = LAB_JOURNAL_INIT;
bool journal_failed = false;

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
    if (journal.fd >= 0 && !lab_journal_append(&journal, line)) journal_failed = true;
}

void checkpoint() {
    if (journal.fd >= 0 && !lab_journal_flush(&journal)) journal_failed = true;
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
    bool screen_failed = false;
    const char *path = nullptr;
#ifdef TOTK_LAB_PS4
    (void)argc;
    (void)argv;
    screen_failed = !lab_screen_open();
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
    if (path && !lab_journal_open(&journal, path)) journal_failed = true;
    char begin[160];
    std::snprintf(begin, sizeof(begin), "{\"schema\":5,\"event\":\"begin\",\"app\":\"totk-ps4-lab\","
        "\"game_runtime\":false,\"start_bytes\":%zu}", journal.bytes);
    emit(begin);
    if (screen_failed) emit("{\"event\":\"error\",\"reason\":\"display_open\"}");
    pthread_t guard;
    if (pthread_create(&guard, nullptr, watchdog, nullptr)) {
        emit("{\"event\":\"error\",\"reason\":\"watchdog_start\"}");
        (void)lab_journal_close(&journal);
        return 1;
    }
    checkpoint(); // Watchdog covers a blocked persistence call too.
    struct Suite { const char *name; int (*run)(); };
    const Suite suites[] = {
        {"time", lab_time_test}, {"allocation", lab_alloc_test},
        {"threads", lab_thread_test}, {"synchronization", lab_sync_test},
        {"events", lab_event_test}, {"bounded_vm", lab_vm_test},
        {"cpu_platform", lab_cpu_test}, {"thread_lifecycle", lab_lifecycle_test},
        {"checked_guest_memory", lab_guest_memory_test}, {"memory_tracking", lab_memory_tracking_test},
        {"recursive_mutex", lab_rmutex_test}
    };
    unsigned failures = screen_failed ? 1 : 0;
    unsigned completed = 0;
    char line[256];
    for (const Suite &suite : suites) {
        std::snprintf(line, sizeof(line), "{\"event\":\"suite_begin\",\"name\":\"%s\"}", suite.name);
        emit(line);
        checkpoint(); // Persist which suite was entered before calling it.
#ifdef TOTK_LAB_PS4
        if (!screen_failed && !lab_screen_update(suite.name, completed, failures, journal_failed)) {
            screen_failed = true;
            ++failures;
            emit("{\"event\":\"error\",\"reason\":\"display_update\"}");
        }
#endif
        const int result = suite.run();
        ++completed;
        failures += result != 0;
        std::snprintf(line, sizeof(line),
            "{\"event\":\"suite_end\",\"name\":\"%s\",\"result\":%d}", suite.name, result);
        emit(line);
        checkpoint();
    }
    if (negative) ++failures;
    std::snprintf(line, sizeof(line),
        "{\"event\":\"summary\",\"suites\":%u,\"failures\":%u,\"negative_control\":%s,\"journal_error\":%s}",
        completed, failures, negative ? "true" : "false", journal_failed ? "true" : "false");
    emit(line);
    checkpoint();
    finished.store(true, std::memory_order_release);
    if (pthread_join(guard, nullptr)) ++failures;
    if (!lab_journal_close(&journal)) journal_failed = true;
    if (journal_failed) {
        // A flush/close failure after the summary must still be externally visible.
        emit("{\"event\":\"error\",\"reason\":\"journal_persistence\"}");
    }
    const int status = failures || journal_failed ? 1 : 0;
#ifdef TOTK_LAB_PS4
    if (!screen_failed) {
        if (!lab_screen_update("FINISHED - EXITING IN 20 SECONDS", completed, failures, journal_failed)) {
            emit("{\"event\":\"error\",\"reason\":\"display_final\"}");
            ps4_kit_exit(1);
        }
        sleep(20);
    }
    ps4_kit_exit(status);
#else
    return status;
#endif
}
