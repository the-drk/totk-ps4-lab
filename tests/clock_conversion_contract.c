#include "platform.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    struct tm value;
    check(plat_gmtime(0, &value) && value.tm_year == 70 && value.tm_mon == 0 && value.tm_mday == 1);
    check(plat_gmtime(-1, &value) && value.tm_year == 69 && value.tm_sec == 59);
    check(plat_gmtime(951782400, &value) && value.tm_year == 100 && value.tm_mon == 1 && value.tm_mday == 29);
    check(!plat_gmtime(0, NULL));
    memset(&value, 0x7f, sizeof(value));
    check(!plat_gmtime(INT64_MAX, &value));
    struct tm zero = {0};
    check(!memcmp(&zero, &value, sizeof(value)));
    check(plat_localtime(0, &value)); // Actual host timezone, not assumed UTC.
    uint64_t first = plat_unix_time_ns();
    check(first != 0);
    plat_local_time(&value);
    check(value.tm_mon >= 0 && value.tm_mon < 12);
    const char *previous_tz = getenv("TZ");
    char *saved_tz = previous_tz ? strdup(previous_tz) : NULL;
    check(!previous_tz || saved_tz != NULL);
    check(!setenv("TZ", "UTC0", 1) && plat_tz_west() == 0);
    check(!setenv("TZ", "EST5", 1) && plat_tz_west() == 18000);
    check(!setenv("TZ", "IST-5:30", 1) && plat_tz_west() == -19800);
    check(!setenv("TZ", "EST5EDT,M3.2.0,M11.1.0", 1) && plat_tz_west() == 18000);
    check(!setenv("TZ", "AEST-10AEDT,M10.1.0,M4.1.0/3", 1) && plat_tz_west() == -36000);
    if (saved_tz) { check(!setenv("TZ", saved_tz, 1)); free(saved_tz); }
    else check(!unsetenv("TZ"));
    tzset();
    puts("PASS realtime conversion: epoch, negative, leap-day, overflow, local clock and tz_west");
    return 0;
}
