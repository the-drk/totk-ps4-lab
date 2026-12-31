#include "lab_stream.h"
#include "file_read_internal.h"
#include "lab_vm.h"
#include <stdlib.h>

LabStreamResult lab_stream_read(PlatFile *file, uint64_t file_offset,
    LabGuestMemory *memory, uint64_t guest_offset, size_t bytes) {
    LabStreamSegment segment = {file_offset, guest_offset, bytes};
    return lab_stream_readv(file, memory, &segment, 1);
}

LabStreamResult lab_stream_readv(PlatFile *file, LabGuestMemory *memory,
    const LabStreamSegment *segments, size_t count) {
    if (!file || !memory || !segments || !count || count > LAB_GUEST_MAX_SEGMENTS)
        return LAB_STREAM_INVALID;
    // Copy request descriptors once; callers still must exclude simultaneous
    // mutation during this copy. Staged data never aliases caller buffers.
    LabStreamSegment requests[LAB_GUEST_MAX_SEGMENTS];
    size_t bytes = 0;
    for (size_t i = 0; i < count; ++i) {
        requests[i] = segments[i];
        const LabStreamSegment *r = &requests[i];
        if (!r->bytes || r->bytes > LAB_VM_MAX_BYTES - bytes || r->file_offset > INT64_MAX
            || r->bytes > (uint64_t)INT64_MAX - r->file_offset
            || r->guest_offset > UINT64_MAX - r->bytes) return LAB_STREAM_INVALID;
        bytes += r->bytes;
    }
    PlatFileId before, after;
    if (!plat_file_id(file, &before)) return LAB_STREAM_IO;
    for (size_t i = 0; i < count; ++i)
        if (requests[i].file_offset > before.size
            || requests[i].bytes > before.size - requests[i].file_offset) return LAB_STREAM_EOF;
    unsigned char *staging = malloc(bytes);
    if (!staging) return LAB_STREAM_MEMORY;
    LabStreamResult status = LAB_STREAM_OK;
    size_t staged = 0;
    LabGuestWrite writes[LAB_GUEST_MAX_SEGMENTS];
    for (size_t i = 0; i < count; ++i) {
        writes[i] = (LabGuestWrite){requests[i].guest_offset, staging + staged, requests[i].bytes};
        LabFileReadResult result = lab_file_read_exact(file, requests[i].file_offset,
            staging + staged, requests[i].bytes);
        if (result != LAB_FILE_READ_OK) {
            status = result == LAB_FILE_READ_EOF ? LAB_STREAM_EOF : LAB_STREAM_IO;
            goto done;
        }
        staged += requests[i].bytes;
    }
    if (!plat_file_id(file, &after)) { status = LAB_STREAM_IO; goto done; }
    if (!lab_file_id_equal(&before, &after)) { status = LAB_STREAM_CHANGED; goto done; }
    if (!lab_guest_writev(memory, writes, count)) status = LAB_STREAM_DENIED;
done:
    free(staging);
    return status;
}
