#include "platform.h"
#include <string.h>
#include <stdio.h>

int main(void) {
    int failures = 0;
    const size_t sizes[] = {1, 7, 65, 4097, 16385};
    const size_t alignments[] = {sizeof(void *), 16, 64, 4096, 16384};
    for (size_t a = 0; a < sizeof(alignments) / sizeof(*alignments); ++a) {
        for (size_t s = 0; s < sizeof(sizes) / sizeof(*sizes); ++s) {
            unsigned char *memory = plat_aligned_alloc(sizes[s], alignments[a]);
            if (!memory) { ++failures; continue; }
            failures += (uintptr_t)memory % alignments[a] != 0;
            memset(memory, 0x5a, sizes[s]);
            failures += memory[0] != 0x5a || memory[sizes[s] - 1] != 0x5a;
            plat_aligned_free(memory);
        }
    }
    const size_t invalid[][2] = {{0, 16}, {16, 0}, {16, 3}, {16, 1},
                                 {SIZE_MAX, 16}, {16, SIZE_MAX}};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
        void *memory = plat_aligned_alloc(invalid[i][0], invalid[i][1]);
        if (memory) { ++failures; plat_aligned_free(memory); }
    }
    plat_aligned_free(NULL);
    printf("%s aligned allocation, bounds and invalid requests: failures=%d\n",
           failures ? "FAIL" : "PASS", failures);
    return failures != 0;
}
