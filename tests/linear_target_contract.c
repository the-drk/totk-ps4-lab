#include "linear_target.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "linear target contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static uint64_t align_up(uint64_t value, uint64_t alignment) {
    if (alignment == 0) return value;
    return (value + alignment - 1) / alignment * alignment;
}

int main(void) {
    const uint64_t row_bytes[] = {2, 126, 128, 254, 256, 512, 520, 1024};
    const uint64_t alignments[] = {0, 32, 128, 256};
    const uint32_t height = 260;
    unsigned cases = 0, rejected = 0;

    for (unsigned a = 0; a < sizeof(alignments) / sizeof(alignments[0]); a++) {
        for (unsigned w = 0; w < sizeof(row_bytes) / sizeof(row_bytes[0]); w++) {
            for (unsigned explicit_stride = 0; explicit_stride < 2; explicit_stride++) {
                const uint64_t row = row_bytes[w];
                const uint64_t alignment = alignments[a];
                const uint64_t source_stride = explicit_stride
                    ? row + 176 : align_up(row, alignment);
                const uint8_t *src = malloc((size_t)(source_stride * height));
                uint8_t *dst = malloc((size_t)(row * height));
                CHECK(src && dst);
                memset((void *)src, 0xCD, (size_t)(source_stride * height));
                memset(dst, 0xEE, (size_t)(row * height));
                for (uint32_t y = 0; y < height; y++) {
                    for (uint64_t lane = 0; lane < row / 2; lane++) {
                        uint16_t value = (uint16_t)(11000 + y * 31 + lane);
                        memcpy((uint8_t *)src + (size_t)y * source_stride + lane * 2,
                            &value, 2);
                    }
                }
                LabLinearTexture texture = {
                    explicit_stride ? LAB_LINEAR_FLAG_EXPLICIT_STRIDE
                                    : LAB_LINEAR_FLAG_RENDER_TARGET,
                    explicit_stride ? source_stride : 123456u,
                };
                uint64_t stride = 0, total = 0;
                CHECK(lab_linear_source_stride(&texture, row, height, alignment,
                    &stride, &total) == LAB_LINEAR_OK);
                CHECK(stride == source_stride && total == source_stride * height);
                CHECK(lab_linear_upload(dst, row, height, src, source_stride * height,
                    &texture, alignment) == LAB_LINEAR_OK);
                for (uint32_t y = 0; y < height; y++) {
                    for (uint64_t lane = 0; lane < row / 2; lane++) {
                        uint16_t value = 0;
                        memcpy(&value, dst + (size_t)y * row + lane * 2, 2);
                        CHECK(value == (uint16_t)(11000 + y * 31 + lane));
                    }
                }
                free((void *)src);
                free(dst);
                cases++;
            }
        }
    }
    puts("PASS linear target packed and padded uploads");

    // A render-target flag ignores the builder stride and uses alignment.
    LabLinearTexture target = {LAB_LINEAR_FLAG_RENDER_TARGET
        | LAB_LINEAR_FLAG_EXPLICIT_STRIDE, 123456u};
    uint64_t stride = 0, total = 0;
    CHECK(lab_linear_source_stride(&target, 128, 4, 128, &stride, &total)
        == LAB_LINEAR_OK && stride == 128 && total == 512);
    CHECK(lab_linear_source_stride(&target, 130, 4, 128, &stride, &total)
        == LAB_LINEAR_OK && stride == 256 && total == 1024);
    CHECK(lab_linear_source_stride(&target, 130, 4, 0, &stride, &total)
        == LAB_LINEAR_OK && stride == 130 && total == 520);
    puts("PASS linear render target ignores builder stride");

    // An ordinary linear texture honors an explicit builder stride.
    LabLinearTexture ordinary = {LAB_LINEAR_FLAG_EXPLICIT_STRIDE, 512};
    CHECK(lab_linear_source_stride(&ordinary, 128, 4, 256, &stride, &total)
        == LAB_LINEAR_OK && stride == 512 && total == 2048);
    LabLinearTexture packed = {0, 123456u};
    CHECK(lab_linear_source_stride(&packed, 128, 4, 256, &stride, &total)
        == LAB_LINEAR_OK && stride == 256 && total == 1024);
    puts("PASS linear ordinary explicit stride and aligned fallback");

    CHECK(lab_linear_source_stride(NULL, 128, 4, 256, &stride, &total)
        == LAB_LINEAR_INVALID);
    CHECK(lab_linear_source_stride(&ordinary, 128, 4, 256, NULL, &total)
        == LAB_LINEAR_INVALID);
    CHECK(lab_linear_source_stride(&ordinary, 128, 4, 256, &stride, NULL)
        == LAB_LINEAR_INVALID);
    CHECK(lab_linear_source_stride(&ordinary, 0, 4, 256, &stride, &total)
        == LAB_LINEAR_INVALID);
    CHECK(lab_linear_source_stride(&ordinary, 128, 0, 256, &stride, &total)
        == LAB_LINEAR_INVALID);
    CHECK(lab_linear_source_stride(&ordinary, 128, LAB_LINEAR_MAX_HEIGHT + 1, 256,
        &stride, &total) == LAB_LINEAR_INVALID);
    ordinary.builder_stride = 64;
    CHECK(lab_linear_source_stride(&ordinary, 128, 4, 256, &stride, &total)
        == LAB_LINEAR_INVALID);
    ordinary.builder_stride = 0;
    CHECK(lab_linear_source_stride(&ordinary, 128, 4, 256, &stride, &total)
        == LAB_LINEAR_INVALID);
    LabLinearTexture overflow = {0, 0};
    CHECK(lab_linear_source_stride(&overflow, UINT64_MAX, 2, 256, &stride, &total)
        == LAB_LINEAR_INVALID);
    CHECK(lab_linear_upload(NULL, 128, 4, (const uint8_t *)"", 4096, &packed, 256)
        == LAB_LINEAR_INVALID);
    CHECK(lab_linear_upload((uint8_t *)"", 128, 4, NULL, 4096, &packed, 256)
        == LAB_LINEAR_INVALID);
    uint8_t src[1024] = {0}, dst[512] = {0};
    CHECK(lab_linear_upload(dst, 128, 4, src, sizeof(src) - 1, &packed, 256)
        == LAB_LINEAR_SHORT);
    rejected += 12;
    puts("PASS linear target bounds, stride and short-source rejections");

    printf("PASS linear target contract: cases=%u render_target_ignored=1 "
        "explicit_honored=1 rejected=%u\n", cases, rejected);
    return 0;
}
