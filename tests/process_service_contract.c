#include "platform.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    check(plat_process_id() == (uint32_t)getpid());
    check(!plat_setenv(NULL, "value") && !plat_setenv("", "value"));
    check(!plat_setenv("invalid=name", "value"));
    char name[80];
    check(snprintf(name, sizeof(name), "RPL_PROCESS_TEST_%u", plat_process_id()) > 0);
    check(plat_setenv(name, "first") && !strcmp(getenv(name), "first"));
    char value[16] = {0};
    check(!plat_getenv(NULL, value, sizeof(value)) && !plat_getenv("", value, sizeof(value)));
    check(!plat_getenv(name, NULL, sizeof(value)) && !plat_getenv(name, value, 0));
    check(!plat_getenv("RPL_UNSET_ENV_VAR_TEST", value, sizeof(value)));
    check(plat_getenv(name, value, sizeof(value)) == 5 && !strcmp(value, "first"));
    check(!plat_getenv(name, value, 5)); // Missing NUL room must fail.
    check(plat_getenv(name, value, 6) == 5 && !strcmp(value, "first"));
    check(plat_setenv(name, "") && !plat_getenv(name, value, sizeof(value)));
    check(plat_setenv(name, "second") && !strcmp(getenv(name), "second"));
    check(plat_getenv(name, value, sizeof(value)) == 6 && !strcmp(value, "second"));
    check(plat_setenv(name, NULL) && !getenv(name) && !plat_getenv(name, value, sizeof(value)));
    uint64_t before = plat_process_cpu_ns();
    volatile uint64_t work = 1;
    for (unsigned i = 0; i < 1000000; ++i) work = work * 1664525 + 1013904223;
    uint64_t after = plat_process_cpu_ns();
    check(before && after >= before && work);
    puts("PASS process identity, environment get/set/remove validation and CPU clock");
    return 0;
}
