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
    puts("PASS realtime conversion: epoch, negative, leap-day, overflow and local clock");
    return 0;
}
