#include "platform.h"
#include "identity_orbis.h"
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "identity line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static LabModuleInfo info;
static int unavailable, overflow, failed;

void *lab_self(void) { return &info; }
int lab_affinity(void *thread, uint64_t *mask) {
    *mask = overflow ? 0x100 : 0x55;
    return unavailable || thread != &info;
}
int32_t lab_module_list(int32_t *handles, size_t limit, size_t *count) {
    if (limit < 2) return -1;
    handles[0] = 3;
    handles[1] = 4;
    *count = overflow ? limit + 1 : 2;
    return unavailable;
}
int32_t lab_module_info(int32_t id, LabModuleInfo *out) {
    if (id != 4 || failed || out->size != sizeof info) return -1;
    *out = info;
    return 0;
}

static size_t calls, fail_call;
int getentropy(void *dst, size_t bytes) {
    if (bytes > 256 || ++calls == fail_call) return -1;
    memset(dst, (int)calls, bytes);
    return 0;
}

int main(void) {
    uint8_t data[513] = {0};
    CHECK(plat_random(data, sizeof data) && calls == 3);
    CHECK(data[0] == 1 && data[256] == 2 && data[512] == 3);
    fail_call = 5;
    CHECK(!plat_random(data, sizeof data) && calls == 5);
    info = (LabModuleInfo){.size = sizeof info, .count = 2, .name = "/app0/eboot.bin",
        .segments = {{(void *)&plat_exe_base, 1, 5}, {(void *)4096, 128, 1}}};
    char name[64] = "unchanged";
    uintptr_t base = 777;
    CHECK(plat_cpu_count() == 8 && plat_cpu_usable() == 4);
    CHECK(plat_exe_base() == 4096);
    CHECK(!plat_exe_path(name, 2) && !plat_module_of(4096, name, 9, &base));
    CHECK(!strcmp(name, "unchanged") && base == 777);
    CHECK(plat_exe_path(name, sizeof name) && !strcmp(name, "/app0/eboot.bin"));
    CHECK(plat_module_of(4223, name, sizeof name, &base) && base == 4096 && !strcmp(name, "eboot.bin"));
    CHECK(!plat_module_of(4224, name, sizeof name, &base));
    CHECK(!plat_module_of(4095, name, sizeof name, &base));
    unavailable = 1;
    CHECK(!plat_cpu_usable() && !plat_exe_base());
    unavailable = 0;
    overflow = 1;
    CHECK(!plat_cpu_usable() && !plat_exe_base());
    overflow = 0;
    failed = 1;
    CHECK(!plat_exe_base());
    failed = 0;
    info.count = 5;
    CHECK(!plat_exe_base());
    info.count = 2;
    info.segments[1].address = (void *)(UINTPTR_MAX - 10);
    CHECK(!plat_exe_base());
    info.segments[1].address = (void *)4096;
    strcpy(info.name, "library.prx");
    CHECK(!plat_exe_base() && !plat_exe_path(name, sizeof name));
    memset(info.name, 'x', sizeof info.name);
    CHECK(!plat_module_of(4096, name, sizeof name, &base));
    puts("PASS simulated Orbis module segments and affinity");
    return 0;
}
