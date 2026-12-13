// Each fatal path executes in its own process through unmodified hostfn.c.
#include "host.h"
#include "dispatch.h"
#include <string.h>
#include <stdio.h>
extern int lab_loader_count;
static void target(Cpu *c) { (void)c; }
int rt_linked_modules(RtModule *out, int max) {
    static const uint64_t starts[] = {0x100000};
    static const GuestFn functions[] = {target};
    if (max < 1) return 0;
    out[0] = (RtModule){"synthetic-reject", 0x100000, 0x1000, starts, functions, 1};
    return 1;
}
int main(int argc, char **argv) {
    if (argc != 2) return 90;
    Cpu cpu = {0};
    const char *mode = argv[1];
    if (!strcmp(mode, "empty-linker-tables")) {
        // This executable deliberately links no section-contributing fixtures.
        if (hostfn_table_size(0) || hostfn_table_size(1)
            || hostfn_table_name(0, 0) || hostfn_table_name(1, 0)
            || hostfn_override("missing") || hostfn_observer("missing")) return 93;
        return 0;
    }
    if (!strcmp(mode, "null-name")) hostfn_register(NULL, target);
    else if (!strcmp(mode, "null-function")) hostfn_register("test", NULL);
    else if (!strcmp(mode, "late-register")) { hostfn_seal(); hostfn_register("late", target); }
    else if (!strcmp(mode, "late-override")) { lab_loader_count = 1; hostfn_add_override("late", target); }
    else if (!strcmp(mode, "override-full")) {
        for (unsigned i = 0; i < 65; ++i) hostfn_add_override("synthetic", target);
    } else if (!strcmp(mode, "negative-args")) rt_call(&cpu, 0x100000, -1);
    else if (!strcmp(mode, "excess-args")) rt_call(&cpu, 0x100000, 9);
    else if (!strcmp(mode, "original-outside")) rt_original(&cpu);
    else if (!strcmp(mode, "original-unaligned")) { cpu.pc = RT_HOSTFN_BASE + 1; rt_original(&cpu); }
    else if (!strcmp(mode, "original-plain")) {
        cpu.pc = hostfn_register("plain", target); rt_original(&cpu);
    } else if (!strcmp(mode, "sentinel")) { hostfn_seal(); cpu.pc = RT_RET_HOST; rt_dispatch(&cpu); }
    else if (!strcmp(mode, "bad-entry")) {
        uint64_t addr = hostfn_register("plain", target);
        hostfn_seal();
        GuestFn entry = rt_dispatch_lookup(addr);
        cpu.pc = addr + 1;
        entry(&cpu); // reach hostfn's own validation, not dispatch's alignment guard
    } else if (!strcmp(mode, "slots-full")) {
        char names[4097][32];
        for (unsigned i = 0; i < 4097; ++i) {
            snprintf(names[i], sizeof(names[i]), "synthetic-%u", i);
            hostfn_register(names[i], target);
        }
    } else return 91;
    return 92;
}
