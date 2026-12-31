// Original, asset-free smoke test. This is not a Switch runtime or game executable.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>

#ifdef TOTK_LAB_PS4
#include "ps4_kit.h"
#endif

namespace {
std::atomic<unsigned> counter{0};

void* worker(void*) {
    for (unsigned i = 0; i < 10000; ++i) {
        counter.fetch_add(1, std::memory_order_relaxed);
    }
    return nullptr;
}

int run_probe(bool report) {
    const long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0) {
        std::puts("FAIL page-size query");
        return 1;
    }
    // No fixed addresses, executable mappings, deliberate faults or large reservations.
    const auto size = static_cast<std::size_t>(page_size);
    void* memory = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED) {
        std::puts("FAIL anonymous mapping");
        return 1;
    }
    std::memset(memory, 0x5a, size);
    const bool memory_ok = static_cast<unsigned char*>(memory)[size - 1] == 0x5a;
    const int unmap_result = munmap(memory, size);
    if (!memory_ok || unmap_result != 0) {
        std::puts("FAIL mapping readback/unmap");
        return 1;
    }
    pthread_t thread;
    counter.store(0, std::memory_order_relaxed);
    if (pthread_create(&thread, nullptr, worker, nullptr) != 0) {
        std::puts("FAIL thread creation");
        return 1;
    }
    if (pthread_join(thread, nullptr) != 0 || counter.load() != 10000) {
        std::puts("FAIL thread join/atomic result");
        return 1;
    }
    if (report) std::printf("PASS asset-free probe: page_bytes=%ld atomic_count=%u\n",
                            page_size, counter.load());
    return 0;
}

int run_soak(unsigned seconds) {
    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::seconds;
    const auto start = Clock::now();
    auto next_report = start + Seconds(10);
    unsigned iterations = 0;
    auto now = start;
    do {
        if (run_probe(false)) return 1;
        ++iterations;
        usleep(100000);
        now = Clock::now();
        if (now >= next_report) {
            std::printf("soak_progress elapsed_s=%lld iterations=%u\n",
                static_cast<long long>(std::chrono::duration_cast<Seconds>(now - start).count()), iterations);
            std::fflush(stdout);
            next_report = now + Seconds(10);
        }
    } while (now < start + Seconds(seconds));
    std::printf("PASS platform soak elapsed_s=%lld iterations=%u\n",
        static_cast<long long>(std::chrono::duration_cast<Seconds>(now - start).count()), iterations);
    return 0;
}
}

int main(int argc, char **argv) {
    unsigned soak_seconds = 0;
#ifdef LAB_PLATFORM_SOAK
    soak_seconds = 900;
    (void)argc;
    (void)argv;
#else
    if (argc == 2 && !std::strcmp(argv[1], "--short-soak")) soak_seconds = 1;
    else if (argc != 1) return 2;
#endif
    std::puts("totk-ps4-lab platform probe v0.1.0; NO GAME RUNTIME LINKED");
#ifdef TOTK_LAB_PS4
    // Measured clock: about 1600 MHz, or about 2130 on a Pro with Boost Mode.
    std::printf("machine cpu_mhz=%u\n", ps4_kit_cpu_mhz());
#endif
    const int result = soak_seconds ? run_soak(soak_seconds) : run_probe(true);
    std::fflush(stdout);
#ifdef TOTK_LAB_PS4
    // Preserve the kit's shell-managed termination; do not tear down system modules manually.
    ps4_kit_exit(result);
#else
    return result;
#endif
}
