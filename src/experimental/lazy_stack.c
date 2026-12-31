#include "lazy_stack.h"

static void clear_stack(LabLazyStack *stack) {
    *stack = (LabLazyStack){0};
}

bool lab_lazy_stack_create(LabLazyStack *stack, size_t request_bytes, size_t limit_bytes) {
    if (!stack) return false;
    clear_stack(stack);
    if (!request_bytes || request_bytes > limit_bytes
        || request_bytes % LAB_LAZY_STACK_CHUNK) return false;
    stack->reserved_bytes = request_bytes;
    stack->active = true;
    stack->lazy = request_bytes >= LAB_LAZY_STACK_LAZY_THRESHOLD;
    if (stack->lazy) {
        stack->committed_chunks = LAB_LAZY_STACK_INITIAL_COMMIT / LAB_LAZY_STACK_CHUNK;
        stack->committed_bytes = LAB_LAZY_STACK_INITIAL_COMMIT;
    } else {
        stack->committed_chunks = (unsigned)(request_bytes / LAB_LAZY_STACK_CHUNK);
        stack->committed_bytes = request_bytes;
    }
    return true;
}

bool lab_lazy_stack_touch(LabLazyStack *stack, size_t depth_from_top, size_t bytes) {
    if (!stack || !stack->active || !bytes || depth_from_top < bytes
        || depth_from_top > stack->reserved_bytes) return false;
    if (!stack->lazy) return true;
    // The deep end of the range decides how many chunks from the top are
    // needed. Skipped chunks are committed with the range.
    size_t high_chunk = (depth_from_top - 1) / LAB_LAZY_STACK_CHUNK;
    unsigned needed = (unsigned)(high_chunk + 1);
    unsigned total = (unsigned)(stack->reserved_bytes / LAB_LAZY_STACK_CHUNK);
    if (needed > total) needed = total;
    if (needed > stack->committed_chunks) {
        stack->committed_chunks = needed;
        stack->committed_bytes = (size_t)needed * LAB_LAZY_STACK_CHUNK;
    }
    return true;
}

void lab_lazy_stack_release(LabLazyStack *stack) {
    if (stack) clear_stack(stack);
}
