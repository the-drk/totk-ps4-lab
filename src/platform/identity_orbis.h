#pragma once
#include <stddef.h>
#include <stdint.h>

// ABI used by ps4-kit e06a015 in runtime/ps4_runtime.cpp. The public SDK
// declarations may be untyped. Keep the local names out of its namespace.
typedef struct {
    void *address;
    uint32_t bytes;
    int32_t protection;
} LabModuleSegment;
typedef struct {
    size_t size;
    char name[256];
    LabModuleSegment segments[4];
    uint32_t count;
    uint8_t fingerprint[20];
} LabModuleInfo;
_Static_assert(sizeof(LabModuleInfo) == 352 && offsetof(LabModuleInfo, count) == 328,
               "unexpected module query ABI");
extern int32_t lab_module_list(int32_t *, size_t, size_t *) __asm__("sceKernelGetModuleList");
extern int32_t lab_module_info(int32_t, LabModuleInfo *) __asm__("sceKernelGetModuleInfo");
extern void *lab_self(void) __asm__("scePthreadSelf");
extern int lab_affinity(void *, uint64_t *) __asm__("scePthreadGetaffinity");
