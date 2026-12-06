// Original implementation of the small monotonic-time subset of the pinned
// PC platform contract. Not a complete Orbis backend; hardware timing is unverified.
#include "platform.h"
#include <errno.h>
#include <stdlib.h>

uint64_t plat_now_ns(void) {
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0) abort();
    return (uint64_t)value.tv_sec * UINT64_C(1000000000) + (uint64_t)value.tv_nsec;
}

uint64_t plat_counter(void) { return plat_now_ns(); }
uint64_t plat_counter_hz(void) { return UINT64_C(1000000000); }

// Use relative sleeps and recheck a monotonic deadline. This avoids Linux-only
// clock_nanosleep and does not busy-spin or assume a timer-resolution guarantee.
void plat_wait_ns(uint64_t ns) {
    uint64_t start = plat_now_ns();
    uint64_t elapsed = 0;
    while (elapsed < ns) {
        uint64_t remaining = ns - elapsed;
        // Bound the conversion so very large requests cannot overflow time_t.
        if (remaining > UINT64_C(1000000000)) remaining = UINT64_C(1000000000);
        struct timespec delay = {(time_t)(remaining / UINT64_C(1000000000)),
                                 (long)(remaining % UINT64_C(1000000000))};
        if (nanosleep(&delay, NULL) != 0 && errno != EINTR) abort();
        elapsed = plat_now_ns() - start;
    }
}

void plat_sleep_ns(uint64_t ns) { plat_wait_ns(ns); }
void plat_sleep_ms(uint32_t ms) { plat_wait_ns((uint64_t)ms * UINT64_C(1000000)); }
