// Original wall-clock and temporary-directory adapter: plat_unix_time_ns, plat_gmtime, plat_temp_dir
// from the pinned runtime's platform.h. Contract: tests/clock_contract.c.
//
// Not done here: plat_localtime / plat_local_time (a time zone database is a console fact, unverified),
// plat_exe_base / plat_module_of / plat_run_self / plat_commit_info (loader and process facts).
#define _GNU_SOURCE
#include "platform.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

uint64_t plat_unix_time_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_REALTIME, &t) != 0 || t.tv_sec < 0) return 0;   // 0 = clock unavailable
    return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec;
}

// Proleptic Gregorian UTC. 0 when the year does not fit struct tm; *out is zeroed on failure.
int plat_gmtime(int64_t unix_s, struct tm *out) {
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    time_t t = (time_t)unix_s;
    if ((int64_t)t != unix_s) return 0;
    struct tm tmp;
    if (!gmtime_r(&t, &tmp)) return 0;
    *out = tmp;
    return 1;
}

#ifndef TOTK_LAB_TEMP_DIR
#define TOTK_LAB_TEMP_DIR "/tmp"   // a kit build overrides this once the console's writable path is verified
#endif

// No trailing separator; 0 when it does not fit cap (out is then an empty string).
int plat_temp_dir(char *out, size_t cap) {
    if (!out || !cap) return 0;
    out[0] = 0;
#ifndef TOTK_LAB_PS4
    const char *dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = TOTK_LAB_TEMP_DIR;
#else
    const char *dir = TOTK_LAB_TEMP_DIR;
#endif
    size_t n = strlen(dir);
    while (n > 1 && dir[n - 1] == '/') --n;
    if (n + 1 > cap) return 0;
    memcpy(out, dir, n);
    out[n] = 0;
    return 1;
}
