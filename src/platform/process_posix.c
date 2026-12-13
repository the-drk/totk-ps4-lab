// Original portable process services. No child launching or loader guesses.
#include "platform.h"
#include <stdlib.h>
#include <unistd.h>

_Noreturn void plat_exit(int code) { _Exit(code); }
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
