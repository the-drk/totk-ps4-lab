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

static int64_t tm_utc_seconds(const struct tm *tm) {
    int64_t year = (int64_t)tm->tm_year + 1900;
    int64_t previous = year - 1;
    int64_t days = previous * 365 + previous / 4 - previous / 100 + previous / 400
        - 719162 + tm->tm_yday;
    return days * 86400 + (int64_t)tm->tm_hour * 3600
        + (int64_t)tm->tm_min * 60 + tm->tm_sec;
}

long plat_tz_west(void) {
    tzset();
    const time_t jan = 43200; // 1970-01-01 12:00:00 UTC
    const time_t jul = (time_t)181 * 86400 + 43200; // 1970-07-01 12:00:00 UTC
    struct tm local_tm, utc_tm;
    if (!localtime_r(&jan, &local_tm) || !gmtime_r(&jan, &utc_tm)) return 0;
    if (local_tm.tm_isdst > 0) {
        struct tm jul_local, jul_utc;
        if (localtime_r(&jul, &jul_local) && gmtime_r(&jul, &jul_utc) && jul_local.tm_isdst == 0) {
            local_tm = jul_local;
            utc_tm = jul_utc;
        }
    }
    return (long)(tm_utc_seconds(&utc_tm) - tm_utc_seconds(&local_tm));
}
