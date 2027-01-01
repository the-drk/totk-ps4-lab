// Run through the same service providers linked into the native diagnostic.
#include "platform.h"
#include <string.h>
#include <sys/stat.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "services line %d: %s\n", __LINE__, #x); return __LINE__; } } while (0)

int main(void) {
    uint32_t usable = plat_cpu_usable();
    CHECK(usable && usable <= plat_cpu_count());
    char path[PLAT_PATH_MAX], name[256];
    CHECK(plat_exe_path(path, sizeof path) && path[0] == '/');
    uintptr_t base = 0;
    CHECK(plat_module_of((uintptr_t)&plat_process_id, name, sizeof name, &base));
    const char *leaf = strrchr(path, '/');
    CHECK(leaf && !strcmp(leaf + 1, name) && base && base == plat_exe_base());
    CHECK(!plat_module_of(0, name, sizeof name, &base));
    CHECK(plat_process_id() && plat_thread_id());
    uint8_t random[257];
    CHECK(plat_random(random, sizeof random));
    uint64_t start = plat_process_uptime_ns(), now = plat_now_ns();
    plat_sleep_ms(2);
    CHECK(plat_now_ns() > now && plat_process_uptime_ns() > start);
    CHECK(plat_unix_time_ns() && plat_counter_hz() && plat_counter());
    struct tm utc;
    CHECK(plat_gmtime(951782400, &utc) && utc.tm_year == 100 && utc.tm_mon == 1 && utc.tm_mday == 29);
    struct stat info;
    CHECK(plat_temp_dir(path, sizeof path) && !stat(path, &info) && S_ISDIR(info.st_mode));
    puts("PASS module, CPU, clock, process and temporary directory services");
    return 0;
}
