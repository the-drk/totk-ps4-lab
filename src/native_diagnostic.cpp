// Separate opt-in executable: experimental faults/fibers never enter the basic
// diagnostic package. Suite-entry records survive a crash in a candidate.
#include "diagnostic_journal.h"
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <sys/stat.h>
#include <atomic>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#ifdef TOTK_LAB_PS4
#include "ps4_kit.h"
#include "diagnostic_screen.h"
#endif
extern "C" int lab_native_vm16_test(void);
extern "C" int lab_native_image16_test(void);
extern "C" int lab_fiber_test(void);
extern "C" int lab_thread_identity_test(void);
extern "C" int lab_native_vm16_epoch_test(void);
extern "C" int lab_native_vm16_dispatch_test(void);
extern "C" int lab_native_texture16_test(void);
extern "C" int lab_media_playback_test(void);
extern "C" int lab_native_recovery_test(void);
extern "C" int lab_native_services_test(void);
namespace {
std::atomic<bool> done{false};
void *watchdog(void *) {
    struct timespec start{}, now{};
    if (clock_gettime(CLOCK_MONOTONIC, &start)) _exit(124);
    while (!done.load(std::memory_order_acquire)) {
        if (clock_gettime(CLOCK_MONOTONIC, &now) || now.tv_sec - start.tv_sec >= 120) {
            static const char message[] = "FAIL native diagnostic watchdog\n";
            if (write(STDERR_FILENO, message, sizeof(message) - 1) < 0) {}
#ifdef TOTK_LAB_PS4
            ps4_kit_exit(124);
#else
            _exit(124);
#endif
        }
        struct timespec pause{0, 100000000};
        nanosleep(&pause, nullptr);
    }
    return nullptr;
}
}
int main(int argc, char **argv) {
#ifdef TOTK_LAB_PS4
    (void)argc;
    (void)argv;
#else
    if (argc != 1 && (argc != 3 || std::strcmp(argv[1], "--report"))) return 2;
#endif
    pthread_t guard;
    if (pthread_create(&guard, nullptr, watchdog, nullptr)) return 1;
    LabJournal journal = LAB_JOURNAL_INIT;
    bool persistence_error = false;
#ifdef TOTK_LAB_PS4
    if (mkdir("/data/totk-ps4-lab", 0700) && errno != EEXIST) persistence_error = true;
    struct stat info{};
    if (lstat("/data/totk-ps4-lab", &info) || !S_ISDIR(info.st_mode)) persistence_error = true;
    if (!persistence_error && !lab_journal_open(&journal, "/data/totk-ps4-lab/native-diagnostic.jsonl"))
        persistence_error = true;
    bool display_ok = lab_screen_open();
#else
    if (argc == 3 && !lab_journal_open(&journal, argv[2])) persistence_error = true;
    bool display_ok = true;
#endif
    auto record = [&](const char *line) {
        std::puts(line);
        std::fflush(stdout);
        if (journal.fd >= 0 && (!lab_journal_append(&journal, line) || !lab_journal_flush(&journal)))
            persistence_error = true;
    };
    char line[192];
    std::snprintf(line, sizeof(line), "{\"schema\":6,\"event\":\"begin\",\"app\":\"native-candidates\","
        "\"experimental\":true,\"game_runtime\":false,\"start_bytes\":%zu}", journal.bytes);
    record(line);
    const struct { const char *name; int (*run)(); } suites[] = {
        {"native_vm16", lab_native_vm16_test},
        {"native_image16", lab_native_image16_test},
        {"migrating_fibers", lab_fiber_test},
        {"thread_identity", lab_thread_identity_test},
        {"native_vm16_epoch", lab_native_vm16_epoch_test},
        {"native_vm16_dispatch", lab_native_vm16_dispatch_test},
        {"native_texture16", lab_native_texture16_test},
        {"media_playback", lab_media_playback_test},
        {"native_recovery", lab_native_recovery_test},
        {"native_services", lab_native_services_test},
    };
    constexpr unsigned total = sizeof(suites) / sizeof(suites[0]);
    unsigned completed = 0, failures = display_ok ? 0 : 1;
    for (const auto &suite : suites) {
        if (failures || persistence_error) break;
        std::snprintf(line, sizeof(line), "{\"event\":\"suite_begin\",\"name\":\"%s\"}", suite.name);
        record(line);
#ifdef TOTK_LAB_PS4
        if (display_ok && !lab_screen_update(suite.name, completed, failures, persistence_error, total)) {
            display_ok = false;
            ++failures;
        }
#endif
        if (failures || persistence_error) break;
        const int result = suite.run();
        ++completed;
        failures += result != 0;
        std::snprintf(line, sizeof(line), "{\"event\":\"suite_end\",\"name\":\"%s\",\"result\":%d}", suite.name, result);
        record(line);
    }
    std::snprintf(line, sizeof(line), "{\"event\":\"summary\",\"suites\":%u,\"expected_suites\":%u,\"failures\":%u,\"journal_error\":%s}",
        completed, total, failures, persistence_error ? "true" : "false");
    record(line);
    if (!lab_journal_close(&journal)) persistence_error = true;
#ifdef TOTK_LAB_PS4
    if (display_ok && !lab_screen_update("NATIVE CANDIDATES FINISHED", completed, failures, persistence_error, total)) ++failures;
    if (display_ok) sleep(20);
#endif
    done.store(true, std::memory_order_release);
    if (pthread_join(guard, nullptr)) ++failures;
#ifdef TOTK_LAB_PS4
    ps4_kit_exit(failures || persistence_error ? 1 : 0);
#else
    return failures || persistence_error ? 1 : 0;
#endif
}
