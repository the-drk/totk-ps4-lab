// Contract tests for the wall-clock, UTC conversion and temp-dir adapter (src/platform/clock_posix.c).
#include "platform.h"
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(void) {
    const uint64_t a = plat_unix_time_ns(), b = plat_unix_time_ns();
    CHECK(a > UINT64_C(1600000000) * 1000000000);   // after Sep 2020: the clock is really wall time
    CHECK(b >= a - UINT64_C(1000000000));            // may step, but not wildly in a test

    struct tm t;
    CHECK(plat_gmtime(0, &t) && t.tm_year == 70 && t.tm_mon == 0 && t.tm_mday == 1 && t.tm_hour == 0);
    CHECK(plat_gmtime(86399, &t) && t.tm_hour == 23 && t.tm_min == 59 && t.tm_sec == 59);
    CHECK(plat_gmtime(951782400, &t) && t.tm_year == 100 && t.tm_mon == 1 && t.tm_mday == 29);   // 2000-02-29
    CHECK(plat_gmtime(-1, &t) && t.tm_year == 69 && t.tm_mon == 11 && t.tm_mday == 31 && t.tm_sec == 59);
    CHECK(plat_gmtime(INT64_MAX, &t) == 0);
    CHECK(plat_gmtime(INT64_MIN, &t) == 0);
    CHECK(plat_gmtime(0, NULL) == 0);

    char dir[512];
    CHECK(plat_temp_dir(dir, sizeof dir) == 1);
    const size_t n = strlen(dir);
    CHECK(n > 0 && (n == 1 || dir[n - 1] != '/'));
    char tiny[2];
    CHECK(plat_temp_dir(tiny, 1) == 0 && tiny[0] == 0);
    CHECK(plat_temp_dir(NULL, 8) == 0 && plat_temp_dir(dir, 0) == 0);

    printf("%s clock adapter: unix time, UTC conversion, temp dir (%s); failures=%d\n",
           failures ? "FAIL" : "PASS", dir, failures);
    return failures != 0;
}
