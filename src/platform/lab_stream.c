#include "lab_stream.h"
#include "lab_vm.h"
#include <stdlib.h>

static int same(const PlatFileId *a, const PlatFileId *b) {
    return a->volume == b->volume && a->file_id == b->file_id && a->size == b->size
        && a->write_time == b->write_time && a->create_time == b->create_time;
}

LabStreamResult lab_stream_read(PlatFile *file, uint64_t file_offset,
    LabGuestMemory *memory, uint64_t guest_offset, size_t bytes) {
    if (!file || !memory || !bytes || bytes > LAB_VM_MAX_BYTES
        || file_offset > INT64_MAX || bytes > (uint64_t)INT64_MAX - file_offset
        || guest_offset > UINT64_MAX - bytes) return LAB_STREAM_INVALID;
    PlatFileId before, after;
    if (!plat_file_id(file, &before)) return LAB_STREAM_IO;
    if (file_offset > before.size || bytes > before.size - file_offset) return LAB_STREAM_EOF;
    unsigned char *staging = malloc(bytes);
    if (!staging) return LAB_STREAM_MEMORY;
    LabStreamResult status = LAB_STREAM_OK;
    size_t offset = 0;
    while (offset < bytes) {
        size_t remaining = bytes - offset;
        uint32_t count = (uint32_t)(remaining > 65536 ? 65536 : remaining);
        int64_t result = plat_file_pread(file, staging + offset, count, file_offset + offset);
        if (result < 0 || result > count) { status = LAB_STREAM_IO; goto done; }
        if (!result) { status = LAB_STREAM_EOF; goto done; }
        offset += (size_t)result;
    }
    if (!plat_file_id(file, &after)) { status = LAB_STREAM_IO; goto done; }
    if (!same(&before, &after)) { status = LAB_STREAM_CHANGED; goto done; }
    if (!lab_guest_write(memory, guest_offset, staging, bytes)) status = LAB_STREAM_DENIED;
done:
    free(staging);
    return status;
}
