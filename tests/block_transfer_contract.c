#include "block_transfer.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "block transfer line %d\n", __LINE__); return 1; } } while (0)

int main(void) {
    LabBlockTransfer p;
    unsigned cases = 0;
    for (unsigned b = 8; b <= 16; b *= 2)
    for (unsigned w = 1; w <= 17; ++w)
    for (unsigned h = 1; h <= 13; ++h)
    for (unsigned n = 1; n <= 4; ++n)
    for (unsigned pad = 0; pad < 4; ++pad) {
        unsigned x = (w - 1) / 4 + 1, y = (h - 1) / 4 + 1;
        unsigned r = (x + (pad & 1)) * b, l = (y + (pad & 2)) * r;
        CHECK(lab_block_transfer(&p, w, h, n, b, pad & 1 ? r : 0, pad & 2 ? l : 0, l * n));
        CHECK(p.row == r && p.layer == l && p.allocation == l * n);
        CHECK(p.row_texels == r / b * 4 && p.layer_rows == l / r * 4);
        CHECK(p.span == l * n - (pad & 2) * r - (pad & 1) * b);
        CHECK(!lab_block_transfer(&p, w, h, n, b, r, l, l * n - 1));
        CHECK(!p.row && !p.layer && !p.allocation && !p.span);
        cases++;
    }
    CHECK(lab_block_transfer(&p, 9, 5, 3, 16, 64, 256, 768));
    CHECK(p.span == 624 && p.allocation == 768);
    CHECK(!lab_block_transfer(&p, 9, 5, 3, 16, 49, 0, 768));
    CHECK(!lab_block_transfer(&p, 9, 5, 3, 16, 32, 0, 768));
    CHECK(!lab_block_transfer(&p, 9, 5, 3, 16, 64, 160, 768));
    CHECK(!lab_block_transfer(&p, 9, 5, 3, 16, 64, 64, 768));
    CHECK(!lab_block_transfer(&p, 9, 5, 3, 16, -1, 0, 768));
    CHECK(!lab_block_transfer(&p, 9, 5, 0, 16, 0, 0, 768));
    CHECK(!lab_block_transfer(&p, UINT32_MAX, 1, 1, 8, 0, 0, UINT64_MAX));
    CHECK(!lab_block_transfer(&p, 1, UINT32_MAX, 1, 8, 0, 0, UINT64_MAX));
    CHECK(!lab_block_transfer(&p, 1, 1, UINT32_MAX, 8, 16, INT64_C(1)<<33, UINT64_MAX));
    printf("PASS layered transfer layouts=%u\n", cases);
    return 0;
}
