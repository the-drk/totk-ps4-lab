// One isolated process per real upstream fatal path. Parent verifies diagnostics.
#include "host.h"
#include "dispatch.h"
#include <stdlib.h>
#include <string.h>
static void target(Cpu *c) { (void)c; }
int main(int argc, char **argv) {
    if (argc != 2) return 90;
    const char *mode = argv[1];
    uint64_t starts[] = {0x100000, 0x100004};
    GuestFn functions[] = {target, target};
    RtModule modules[] = {{"synthetic", 0x100000, 0x1000, starts, functions, 2},
        {"overlap", 0x100800, 0x1000, starts, functions, 0}};
    if (!strcmp(mode, "zero-modules")) rt_dispatch_init(modules, 0);
    else if (!strcmp(mode, "too-many-modules")) rt_dispatch_init(modules, 17);
    else if (!strcmp(mode, "empty")) { modules[0].count = 0; rt_dispatch_init(modules, 1); }
    else if (!strcmp(mode, "duplicate")) { starts[1] = starts[0]; rt_dispatch_init(modules, 1); }
    else if (!strcmp(mode, "unsorted")) { starts[1] = starts[0] - 4; rt_dispatch_init(modules, 1); }
    else if (!strcmp(mode, "misaligned")) { starts[0]++; rt_dispatch_init(modules, 1); }
    else if (!strcmp(mode, "outside")) { starts[1] = 0x101000; rt_dispatch_init(modules, 1); }
    else if (!strcmp(mode, "null-function")) { functions[1] = NULL; rt_dispatch_init(modules, 1); }
    else if (!strcmp(mode, "overlap")) rt_dispatch_init(modules, 2);
    else if (!strcmp(mode, "huge-span")) {
        starts[1] = UINT64_C(0x50000000); modules[0].size = UINT64_C(0x50000000);
        rt_dispatch_init(modules, 1);
    } else if (!strcmp(mode, "host-inside")) {
        rt_register_host(starts[0] + 8, target); rt_dispatch_init(modules, 1);
    } else if (!strcmp(mode, "host-zero")) rt_register_host(0, target);
    else if (!strcmp(mode, "host-misaligned")) rt_register_host(1, target);
    else if (!strcmp(mode, "host-null")) rt_register_host(0x900000, NULL);
    else if (!strcmp(mode, "host-duplicate")) {
        rt_register_host(0x900000, target); rt_register_host(0x900000, target);
    } else if (!strcmp(mode, "host-full")) {
        for (unsigned i = 0; i <= 4096; ++i) rt_register_host(0x900000 + i * 4, target);
    } else if (!strcmp(mode, "before-init")) {
        Cpu c = {0}; c.pc = starts[0]; rt_dispatch(&c);
    } else {
        rt_dispatch_init(modules, 1);
        if (!strcmp(mode, "double-init")) rt_dispatch_init(modules, 1);
        else if (!strcmp(mode, "register-late")) rt_register_host(0x900000, target);
        else {
            Cpu c = {0};
            if (!strcmp(mode, "missing-misaligned")) c.pc = starts[0] + 1;
            else if (!strcmp(mode, "missing-hole")) c.pc = starts[0] + 8;
            else if (!strcmp(mode, "missing-outside")) c.pc = 0x800000;
            else return 91;
            rt_dispatch(&c);
        }
    }
    return 92; // No negative test may satisfy the parent by returning success.
}
