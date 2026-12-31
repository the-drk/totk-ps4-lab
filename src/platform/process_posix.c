// Original portable process services. No child launching or loader guesses.
#include "platform.h"
#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/random.h>
#endif

static _Atomic uint64_t g_process_start_ns;

static uint64_t monotonic_ns(void) {
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) || value.tv_sec < 0
        || value.tv_nsec < 0 || value.tv_nsec >= 1000000000L) return 0;
    uint64_t seconds = (uint64_t)value.tv_sec, fraction = (uint64_t)value.tv_nsec;
    if (seconds > (UINT64_MAX - fraction) / UINT64_C(1000000000)) return 0;
    return seconds * UINT64_C(1000000000) + fraction;
}

__attribute__((constructor))
static void process_start_init(void) {
    uint64_t expected = 0;
    uint64_t now = monotonic_ns();
    if (now) atomic_compare_exchange_strong(&g_process_start_ns, &expected, now);
}

_Noreturn void plat_exit(int code) { _Exit(code); }
size_t plat_getenv(const char *name, char *out, size_t cap) {
    if (!name || !*name || !out || !cap) return 0;
    const char *value = getenv(name);
    if (!value || !*value) return 0;
    size_t length = strlen(value);
    if (length >= cap) return 0;
    memcpy(out, value, length + 1);
    return length;
}
int plat_setenv(const char *name, const char *value) {
    if (!name || !*name) return 0;
    // Environment mutation must occur before concurrent readers/worker startup.
    return (value ? setenv(name, value, 1) : unsetenv(name)) == 0;
}
uint32_t plat_process_id(void) {
    pid_t pid = getpid();
    if (pid <= 0 || (uintmax_t)pid > UINT32_MAX) abort();
    return (uint32_t)pid;
}
uint64_t plat_process_cpu_ns(void) {
    struct timespec value;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &value) || value.tv_sec < 0
        || value.tv_nsec < 0 || value.tv_nsec >= 1000000000L) return 0;
    uint64_t seconds = (uint64_t)value.tv_sec, fraction = (uint64_t)value.tv_nsec;
    if (seconds > (UINT64_MAX - fraction) / UINT64_C(1000000000)) return 0;
    return seconds * UINT64_C(1000000000) + fraction;
}
uint64_t plat_process_uptime_ns(void) {
    uint64_t now = monotonic_ns();
    if (!now) return 0;
    uint64_t start = atomic_load(&g_process_start_ns);
    if (!start) {
        uint64_t expected = 0;
        if (!atomic_compare_exchange_strong(&g_process_start_ns, &expected, now))
            start = expected;
        else
            start = now;
    }
    return now >= start ? now - start : 0;
}
int plat_random(void *out, size_t n) {
    if (!n) return 1;
    if (!out) return 0;
#ifdef __linux__
    uint8_t *dst = (uint8_t *)out;
    size_t done = 0;
    while (done < n) {
        size_t chunk = n - done;
        if (chunk > 256) chunk = 256;
        ssize_t got = getrandom(dst + done, chunk, 0);
        if (got < 0) {
            if (errno == EINTR) continue;
            return 0;
        }
        if (got == 0) return 0;
        done += (size_t)got;
    }
    return 1;
#else
    // Fail explicitly until an Orbis/non-Linux CSPRNG is verified.
    (void)out;
    (void)n;
    return 0;
#endif
}
