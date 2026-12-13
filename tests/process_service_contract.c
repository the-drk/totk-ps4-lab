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
    check(plat_setenv(name, "second") && !strcmp(getenv(name), "second"));
    check(plat_setenv(name, NULL) && !getenv(name));
    uint64_t before = plat_process_cpu_ns();
    volatile uint64_t work = 1;
    for (unsigned i = 0; i < 1000000; ++i) work = work * 1664525 + 1013904223;
    uint64_t after = plat_process_cpu_ns();
    check(before && after >= before && work);
    puts("PASS process identity, environment validation/replace/remove and CPU clock");
    return 0;
}
