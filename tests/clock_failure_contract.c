#include "platform.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
static struct timespec injected;
static int failure;
int __wrap_clock_gettime(clockid_t clock, struct timespec *out) {
    if (clock != CLOCK_REALTIME) abort();
    if (failure) { errno = EIO; return -1; }
    *out = injected;
    return 0;
}
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    failure = 1; check(!plat_unix_time_ns()); failure = 0;
    injected.tv_sec = -1; check(!plat_unix_time_ns());
    injected.tv_sec = 1; injected.tv_nsec = -1; check(!plat_unix_time_ns());
    injected.tv_nsec = 1000000000; check(!plat_unix_time_ns());
    injected.tv_nsec = 0; check(plat_unix_time_ns() == UINT64_C(1000000000));
    injected.tv_sec = (time_t)(UINT64_MAX / UINT64_C(1000000000));
    injected.tv_nsec = (long)(UINT64_MAX % UINT64_C(1000000000));
    check(plat_unix_time_ns() == UINT64_MAX);
    ++injected.tv_nsec; check(!plat_unix_time_ns());
    injected.tv_sec = INT64_MAX; injected.tv_nsec = 0; check(!plat_unix_time_ns());
    puts("PASS realtime errors: syscall, invalid timespec, exact UINT64_MAX and overflow");
    return 0;
}
