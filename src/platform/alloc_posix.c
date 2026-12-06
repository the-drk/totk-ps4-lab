// Original aligned-allocation adapter. Allocation/free stay in the same CRT/kit.
#include "platform.h"
#include <stdlib.h>

void *plat_aligned_alloc(size_t size, size_t align) {
    // Reject unsupported/ambiguous requests before asking the allocator. Do not
    // round size (and risk overflow); posix_memalign accepts non-multiple sizes.
    if (!size || !align || (align & (align - 1)) || align < sizeof(void *)
        || size > (size_t)PTRDIFF_MAX || align > (size_t)PTRDIFF_MAX) return NULL;
    void *memory = NULL;
    if (posix_memalign(&memory, align, size) != 0) return NULL;
    return memory;
}

void plat_aligned_free(void *memory) { free(memory); }
