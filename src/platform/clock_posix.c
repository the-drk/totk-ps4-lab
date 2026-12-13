// Original wall-clock conversion subset; no assumed console timezone or temp path.
#include "platform.h"
#include <string.h>

uint64_t plat_unix_time_ns(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) || now.tv_sec < 0 || now.tv_nsec < 0
        || now.tv_nsec >= 1000000000L) return 0;
    uint64_t seconds = (uint64_t)now.tv_sec, fraction = (uint64_t)now.tv_nsec;
    if (seconds > (UINT64_MAX - fraction) / UINT64_C(1000000000)) return 0;
    return seconds * UINT64_C(1000000000) + fraction;
}

static int convert(int64_t seconds, struct tm *out, int local) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    time_t native = (time_t)seconds;
    if ((int64_t)native != seconds) return 0;
    struct tm value;
    if (!(local ? localtime_r(&native, &value) : gmtime_r(&native, &value))) return 0;
    *out = value;
    return 1;
}
int plat_gmtime(int64_t seconds, struct tm *out) { return convert(seconds, out, 0); }
int plat_localtime(int64_t seconds, struct tm *out) { return convert(seconds, out, 1); }
void plat_local_time(struct tm *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    time_t now = time(NULL);
    if (now != (time_t)-1) (void)plat_localtime((int64_t)now, out);
}
