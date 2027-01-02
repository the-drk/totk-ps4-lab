#include "native_commit16.h"
#include "platform.h"

static LabNativeVm16 *regions[LAB_COMMIT16_MAX_REGIONS];
static size_t region_count;

int lab_commit16_bind(LabNativeVm16 *const *selected, size_t count) {
    if (region_count || !selected || !count || count > LAB_COMMIT16_MAX_REGIONS)
        return 0;
    for (size_t i = 0; i < count; ++i) {
        if (!selected[i]) return 0;
        for (size_t j = 0; j < i; ++j)
            if (selected[j] == selected[i]) return 0;
    }
    for (size_t i = 0; i < count; ++i)
        regions[i] = selected[i];
    region_count = count;
    return 1;
}

void lab_commit16_clear(void) {
    for (size_t i = 0; i < region_count; ++i)
        regions[i] = NULL;
    region_count = 0;
}

int plat_mem_commit(uint64_t address, size_t bytes) {
    // Reject partial native pages rather than widening guest permissions.
    if (!bytes || address % LAB_VM16_PAGE || bytes % LAB_VM16_PAGE)
        return 0;
    for (size_t i = 0; i < region_count; ++i) {
        LabNativeVm16 *vm = regions[i];
        uint64_t base = (uintptr_t)lab_vm16_base(vm);
        if (address >= base && address - base < lab_vm16_size(vm))
            return lab_vm16_commit(vm, (size_t)(address - base), bytes);
    }
    return 0;
}
