#ifndef LAB_LAZY_STACK_H
#define LAB_LAZY_STACK_H

#include <stdbool.h>
#include <stddef.h>

// Hosted policy model for the PS4 reference platform layer's lazy thread-stack
// backing. It does not create mappings and does not change the fiber stacks.
enum {
    LAB_LAZY_STACK_CONSOLE_LIMIT = 64 * 1024 * 1024,
    LAB_LAZY_STACK_GUEST_REQUEST_LIMIT = 256 * 1024 * 1024,
    LAB_LAZY_STACK_LAZY_THRESHOLD = 32 * 1024 * 1024,
    LAB_LAZY_STACK_INITIAL_COMMIT = 256 * 1024,
    LAB_LAZY_STACK_CHUNK = 64 * 1024,
};

typedef struct {
    size_t reserved_bytes;
    size_t committed_bytes;
    unsigned committed_chunks;
    bool active;
    bool lazy;
} LabLazyStack;

// Reserve a stack of request_bytes. Requests above limit_bytes are rejected.
// A chunk-aligned request at or above the lazy threshold starts committed for
// the top 256 KiB; smaller requests are committed in full. Guard space stays
// outside the reserved and committed bytes.
bool lab_lazy_stack_create(LabLazyStack *stack, size_t request_bytes, size_t limit_bytes);

// Record stack use at depth_from_top bytes below the top for bytes. The range
// must fit the stack. On a lazy stack this commits the touched chunk and all
// chunks above it. Rejects invalid, inactive or out-of-range use.
bool lab_lazy_stack_touch(LabLazyStack *stack, size_t depth_from_top, size_t bytes);

// Release committed backing. The stack must not be used after release.
void lab_lazy_stack_release(LabLazyStack *stack);

#endif
