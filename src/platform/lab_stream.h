// Original bounded synthetic streaming bridge, NOT game RomFS or a VM pager.
#ifndef TOTK_LAB_STREAM_H
#define TOTK_LAB_STREAM_H
#include "lab_guest_memory.h"
#include "platform.h"
typedef enum {
    LAB_STREAM_OK, LAB_STREAM_INVALID, LAB_STREAM_IO, LAB_STREAM_EOF,
    LAB_STREAM_CHANGED, LAB_STREAM_MEMORY, LAB_STREAM_DENIED
} LabStreamResult;
#ifdef __cplusplus
extern "C" {
#endif
// Stage the entire requested range, verify observable handle identity, then
// perform one checked guest write. Max 1 MiB. Failures leave guest bytes/dirty
// state unchanged. Caller owns a live handle and excludes close throughout.
// Identity checks detect some mutations, not a coherent snapshot or file lock.
LabStreamResult lab_stream_read(PlatFile *file, uint64_t file_offset,
    LabGuestMemory *memory, uint64_t guest_offset, size_t bytes);
#ifdef __cplusplus
}
#endif
#endif
