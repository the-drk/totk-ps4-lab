#ifndef LAB_FILE_READ_INTERNAL_H
#define LAB_FILE_READ_INTERNAL_H

#include "platform.h"

typedef enum { LAB_FILE_READ_OK, LAB_FILE_READ_EOF, LAB_FILE_READ_ERROR } LabFileReadResult;

static inline int lab_file_id_equal(const PlatFileId *a, const PlatFileId *b) {
    return a->volume == b->volume && a->file_id == b->file_id && a->size == b->size
        && a->write_time == b->write_time && a->create_time == b->create_time;
}

/* The caller validates the complete offset range and owns the open handle. */
static inline LabFileReadResult lab_file_read_exact(PlatFile *file, uint64_t offset,
    unsigned char *buffer, size_t bytes) {
    while (bytes) {
        uint32_t chunk = bytes > 65536 ? 65536 : (uint32_t)bytes;
        int64_t got = plat_file_pread(file, buffer, chunk, offset);
        if (got < 0 || got > chunk) return LAB_FILE_READ_ERROR;
        if (!got) return LAB_FILE_READ_EOF;
        buffer += (size_t)got;
        offset += (uint64_t)got;
        bytes -= (size_t)got;
    }
    return LAB_FILE_READ_OK;
}

#endif
