#include "descriptor_plan.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "descriptor plan contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static unsigned rng;
static unsigned next(void) {
    rng = rng * 1664525u + 1013904223u;
    return rng;
}

// Simple two-pass reference: regular bindings first, then deferred bindings.
static uint32_t reference_plan(const LabBinding *binds, uint32_t count,
    uint8_t set, uint8_t *out) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < count; i++) {
        const LabBinding *b = &binds[i];
        if (b->set != set) continue;
        if ((b->type == LAB_DESCRIPTOR_COMBINED_IMAGE_SAMPLER
                && b->binding >= 32)
            || (b->type == LAB_DESCRIPTOR_UNIFORM_BUFFER && b->binding < 17)
            || b->type == LAB_DESCRIPTOR_STORAGE_BUFFER)
            out[n++] = (uint8_t)i;
    }
    for (uint32_t i = 0; i < count; i++) {
        const LabBinding *b = &binds[i];
        if (b->set != set || b->type != LAB_DESCRIPTOR_UNIFORM_BUFFER) continue;
        if (b->binding == 18 || b->binding == 19 || b->binding == 20)
            out[n++] = (uint8_t)i;
    }
    return n;
}

int main(void) {
    unsigned cases = 0, total_regular = 0, total_deferred = 0, total_ignored = 0;
    const uint16_t boundary[] = {0, 16, 17, 18, 19, 20, 21, 31, 32, 95};
    for (unsigned seed = 0; seed < 80; seed++) {
        for (uint32_t count = 0; count <= LAB_DESCRIPTOR_MAX_BINDINGS; count++) {
            for (uint8_t set = 0; set < 2; set++) {
                LabBinding binds[LAB_DESCRIPTOR_MAX_BINDINGS];
                LabBinding original[LAB_DESCRIPTOR_MAX_BINDINGS];
                rng = seed;
                for (uint32_t i = 0; i < count; i++) {
                    binds[i].set = (uint8_t)((next() >> 16) % 3);
                    binds[i].binding = (uint16_t)((next() >> 16) % 100);
                    binds[i].type = (uint8_t)((next() >> 16) % 5);
                    original[i] = binds[i];
                }
                for (uint32_t i = 0; i < count && i < 10; i++) {
                    binds[i].binding = boundary[i];
                    binds[i].type = (uint8_t)(seed % 5);
                    binds[i].set = set;
                    original[i] = binds[i];
                }
                uint8_t expected[LAB_DESCRIPTOR_MAX_BINDINGS];
                uint32_t n = reference_plan(binds, count, set, expected);
                LabDescriptorPlan plan;
                plan.nregular = 0xFFFFFFFFu;
                plan.ndeferred = 0xFFFFFFFFu;
                CHECK(lab_descriptor_plan(binds, count, set, &plan)
                    == LAB_DESCRIPTOR_OK);
                CHECK(plan.nregular + plan.ndeferred == n);
                for (uint32_t i = 0; i < n; i++) {
                    uint8_t actual = i < plan.nregular ? plan.regular[i]
                        : plan.deferred[i - plan.nregular];
                    CHECK(actual == expected[i]);
                }
                for (uint32_t i = 0; i < count; i++) {
                    CHECK(binds[i].set == original[i].set);
                    CHECK(binds[i].binding == original[i].binding);
                    CHECK(binds[i].type == original[i].type);
                }
                total_regular += plan.nregular;
                total_deferred += plan.ndeferred;
                total_ignored += count - plan.nregular - plan.ndeferred;
                // Rebuilding with another set clears the previous counts.
                uint8_t other = (uint8_t)(set ^ 1u);
                CHECK(lab_descriptor_plan(binds, 0, other, &plan)
                    == LAB_DESCRIPTOR_OK);
                CHECK(plan.nregular == 0 && plan.ndeferred == 0);
                cases++;
            }
        }
    }
    puts("PASS descriptor plan matches two-pass reference across random and boundary bindings");

    LabBinding sample[3] = {
        {.set = 1, .binding = 32, .type = LAB_DESCRIPTOR_COMBINED_IMAGE_SAMPLER},
        {.set = 1, .binding = 18, .type = LAB_DESCRIPTOR_UNIFORM_BUFFER},
        {.set = 1, .binding = 4, .type = LAB_DESCRIPTOR_UNIFORM_BUFFER},
    };
    LabDescriptorPlan plan;
    CHECK(lab_descriptor_plan(sample, 3, 1, &plan) == LAB_DESCRIPTOR_OK);
    CHECK(plan.nregular == 2 && plan.ndeferred == 1);
    CHECK(plan.regular[0] == 0 && plan.regular[1] == 2);
    CHECK(plan.deferred[0] == 1);
    puts("PASS descriptor plan regular and deferred order");

    unsigned rejected = 0;
    CHECK(lab_descriptor_plan(NULL, 3, 0, &plan) == LAB_DESCRIPTOR_INVALID);
    CHECK(plan.nregular == 0 && plan.ndeferred == 0);
    CHECK(lab_descriptor_plan(sample, 3, 0, NULL) == LAB_DESCRIPTOR_INVALID);
    CHECK(lab_descriptor_plan(sample, LAB_DESCRIPTOR_MAX_BINDINGS + 1, 0, &plan)
        == LAB_DESCRIPTOR_INVALID);
    CHECK(plan.nregular == 0 && plan.ndeferred == 0);
    CHECK(lab_descriptor_plan(NULL, 0, 0, &plan) == LAB_DESCRIPTOR_OK);
    CHECK(plan.nregular == 0 && plan.ndeferred == 0);
    rejected += 3;
    puts("PASS descriptor plan invalid-input rejections");

    printf("PASS descriptor plan contract: cases=%u regular=%u deferred=%u "
        "ignored=%u rejected=%u\n", cases, total_regular, total_deferred,
        total_ignored, rejected);
    return 0;
}
