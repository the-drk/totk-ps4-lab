#ifndef LAB_RESIDENT_WRITEBACK_H
#define LAB_RESIDENT_WRITEBACK_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for a writeback queue with resident coalescing. Partial
// overlaps stay in submission order. Exact repeats inside one submission
// sequence share the final contents of the same resident slot, even with other
// entries between them. A non-resident append never coalesces. This is a
// synthetic pointer-free-lifetime model, not the NVN residency path or a GPU
// copy-back implementation.
enum { LAB_WRITEBACK_MAX_CAPACITY = 8192 };

typedef enum {
    LAB_WRITEBACK_OK,
    LAB_WRITEBACK_INVALID,
    LAB_WRITEBACK_FULL,
} LabWritebackResult;

typedef struct {
    const uint8_t *src;
    uint64_t addr;
    uint32_t len;
    uint32_t seq;
} LabWriteback;

typedef struct {
    LabWriteback *entries;
    uint32_t capacity;
    uint32_t count;
    uint32_t coalesced;
} LabWritebackQueue;

LabWritebackResult lab_writeback_init(LabWritebackQueue *queue,
    LabWriteback *storage, uint32_t capacity);

// Append a resident writeback. An exact repeat of src, addr, len and seq in
// the trailing run for that sequence is coalesced without an append.
LabWritebackResult lab_writeback_append_resident(LabWritebackQueue *queue,
    const LabWriteback *entry);

// Append a non-resident writeback without coalescing.
LabWritebackResult lab_writeback_append(LabWritebackQueue *queue,
    const LabWriteback *entry);

#endif
