#include "pipeline_warmup.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "pipeline warmup contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    const uint64_t build = UINT64_C(0x1111), next_build = UINT64_C(0x2222);
    const uint64_t driver = UINT64_C(0x3333), other_driver = UINT64_C(0x4444);
    const uint64_t shader = UINT64_C(0x5555), other_shader = UINT64_C(0x6666);
    const uint64_t state = UINT64_C(0x7777), other_state = UINT64_C(0x8888);
    const char recipe[] = "fixed-state-recipe";
    CHECK(lab_pipeline_hash_bytes(recipe, sizeof(recipe) - 1)
        == lab_pipeline_hash_bytes(recipe, sizeof(recipe) - 1));
    CHECK(lab_pipeline_hash_bytes(recipe, sizeof(recipe) - 1)
        != lab_pipeline_hash_bytes("fixed-state-recipf", sizeof(recipe) - 1));

    LabPipelineWarmup warmup;
    lab_pipeline_warmup_init(&warmup, build);
    LabPipelineKey key = lab_pipeline_key(build, driver, shader, state);
    uint32_t recipe_id = 0;
    CHECK(lab_pipeline_warmup_enqueue(&warmup, &key));
    CHECK(lab_pipeline_warmup_enqueue(&warmup, &key) && warmup.coalesced == 1
        && warmup.enqueued == 1 && warmup.queued == 1);
    LabPipelineKey queued = {0};
    CHECK(!lab_pipeline_warmup_lookup(&warmup, &key, &recipe_id));
    CHECK(lab_pipeline_warmup_next(&warmup, &queued) && warmup.queued == 0);
    CHECK(queued.build == build && queued.driver == driver && queued.shader == shader
        && queued.state == state && warmup.consumed == 1);
    CHECK(lab_pipeline_warmup_publish(&warmup, &queued, 41) && warmup.misses == 1);
    CHECK(lab_pipeline_warmup_lookup(&warmup, &key, &recipe_id) && recipe_id == 41
        && warmup.cached == 1 && warmup.hits == 1);
    // A stale build, driver, shader or state recipe must not hit.
    CHECK(!lab_pipeline_warmup_lookup(&warmup,
        &(LabPipelineKey){next_build, driver, shader, state}, &recipe_id));
    CHECK(!lab_pipeline_warmup_lookup(&warmup,
        &(LabPipelineKey){build, other_driver, shader, state}, &recipe_id));
    CHECK(!lab_pipeline_warmup_lookup(&warmup,
        &(LabPipelineKey){build, driver, other_shader, state}, &recipe_id));
    CHECK(!lab_pipeline_warmup_lookup(&warmup,
        &(LabPipelineKey){build, driver, shader, other_state}, &recipe_id));
    puts("PASS pipeline cache key identity and miss lookup");

    // Queue bound: fill the queue with distinct recipes and refuse overflow.
    lab_pipeline_warmup_rebind(&warmup, build);
    for (unsigned i = 0; i < LAB_PIPELINE_WARMUP_QUEUE; ++i) {
        LabPipelineKey queued_key = lab_pipeline_key(build, driver, shader + i, state);
        CHECK(lab_pipeline_warmup_enqueue(&warmup, &queued_key));
    }
    LabPipelineKey overflow = lab_pipeline_key(build, driver, shader + 100, state);
    CHECK(!lab_pipeline_warmup_enqueue(&warmup, &overflow) && warmup.rejected == 1
        && warmup.queued == LAB_PIPELINE_WARMUP_QUEUE);
    for (unsigned i = 0; i < LAB_PIPELINE_WARMUP_QUEUE; ++i) {
        CHECK(lab_pipeline_warmup_next(&warmup, &queued) && queued.shader == shader + i);
        CHECK(lab_pipeline_warmup_publish(&warmup, &queued, 100 + i));
    }
    CHECK(!lab_pipeline_warmup_next(&warmup, &queued) && warmup.queued == 0);
    puts("PASS pipeline bounded warmup queue refusal and order");

    // Rebind to a new build: queued work and old recipes are stale.
    LabPipelineKey old_key = lab_pipeline_key(build, driver, shader, state);
    CHECK(lab_pipeline_warmup_enqueue(&warmup, &old_key));
    lab_pipeline_warmup_rebind(&warmup, next_build);
    CHECK(!lab_pipeline_warmup_enqueue(&warmup, &old_key) && warmup.rejected == 2);
    CHECK(!lab_pipeline_warmup_lookup(&warmup, &old_key, &recipe_id));
    LabPipelineKey new_key = lab_pipeline_key(next_build, driver, shader, state);
    CHECK(lab_pipeline_warmup_lookup(&warmup, &new_key, &recipe_id) == false);
    CHECK(lab_pipeline_warmup_publish(&warmup, &old_key, 9) == false
        && warmup.rejected == 3);
    CHECK(lab_pipeline_warmup_enqueue(&warmup, &new_key));
    CHECK(lab_pipeline_warmup_next(&warmup, &queued) && queued.build == next_build);
    CHECK(lab_pipeline_warmup_publish(&warmup, &queued, 77));
    CHECK(lab_pipeline_warmup_lookup(&warmup, &new_key, &recipe_id) && recipe_id == 77);
    puts("PASS pipeline cache rejects stale build recipes");

    // Bounded cache evicts the oldest recipe first.
    lab_pipeline_warmup_rebind(&warmup, build);
    for (unsigned i = 0; i < LAB_PIPELINE_CACHE_SLOTS + 3; ++i) {
        LabPipelineKey slot_key = lab_pipeline_key(build, driver, shader + i, state);
        CHECK(lab_pipeline_warmup_publish(&warmup, &slot_key, i));
    }
    CHECK(warmup.cached == LAB_PIPELINE_CACHE_SLOTS && warmup.evicted == 3);
    CHECK(!lab_pipeline_warmup_lookup(&warmup,
        &(LabPipelineKey){build, driver, shader + 0, state}, &recipe_id));
    CHECK(!lab_pipeline_warmup_lookup(&warmup,
        &(LabPipelineKey){build, driver, shader + 2, state}, &recipe_id));
    CHECK(lab_pipeline_warmup_lookup(&warmup,
        &(LabPipelineKey){build, driver, shader + 3, state}, &recipe_id) && recipe_id == 3);
    CHECK(lab_pipeline_warmup_lookup(&warmup,
        &(LabPipelineKey){build, driver, shader + LAB_PIPELINE_CACHE_SLOTS + 2, state},
        &recipe_id) && recipe_id == LAB_PIPELINE_CACHE_SLOTS + 2);
    puts("PASS pipeline bounded cache eviction");
    // Saturate with predictions, promote an existing key and introduce
    // required work. The newest prediction loses its slot.
    lab_pipeline_warmup_init(&warmup, build);
    for (unsigned i = 0; i < LAB_PIPELINE_WARMUP_QUEUE; ++i) {
        LabPipelineKey prediction = lab_pipeline_key(build, driver, shader + i, state);
        CHECK(lab_pipeline_warmup_request(&warmup, &prediction, LAB_PIPELINE_PREDICTED));
    }
    LabPipelineKey predicted = lab_pipeline_key(build, driver, shader + 2, state);
    CHECK(lab_pipeline_warmup_request(&warmup, &predicted, LAB_PIPELINE_RESOURCE_HINT));
    CHECK(lab_pipeline_warmup_request(&warmup, &predicted, LAB_PIPELINE_PREDICTED));
    CHECK(lab_pipeline_warmup_enqueue(&warmup, &overflow));
    CHECK(warmup.promoted == 1 && warmup.coalesced == 2 && warmup.displaced == 1);
    CHECK(lab_pipeline_warmup_next(&warmup, &queued) && queued.shader == overflow.shader);
    CHECK(lab_pipeline_warmup_next(&warmup, &queued) && queued.shader == shader + 2);
    for (unsigned i = 0; i < 2; ++i)
        CHECK(lab_pipeline_warmup_next(&warmup, &queued) && queued.shader == shader + i);
    CHECK(!lab_pipeline_warmup_next(&warmup, &queued));

    // A full queue of required work refuses speculative and required overflow.
    for (unsigned i = 0; i < LAB_PIPELINE_WARMUP_QUEUE; ++i) {
        LabPipelineKey required = lab_pipeline_key(build, driver, shader + i, state);
        CHECK(lab_pipeline_warmup_enqueue(&warmup, &required));
    }
    CHECK(!lab_pipeline_warmup_request(&warmup, &overflow, LAB_PIPELINE_RESOURCE_HINT));
    CHECK(!lab_pipeline_warmup_enqueue(&warmup, &overflow));
    CHECK(!lab_pipeline_warmup_request(&warmup, &overflow, (LabPipelinePriority)99));
    CHECK(warmup.rejected == 3 && warmup.displaced == 1);
    for (unsigned i = 0; i < LAB_PIPELINE_WARMUP_QUEUE; ++i)
        CHECK(lab_pipeline_warmup_next(&warmup, &queued) && queued.shader == shader + i);

    printf("PASS pipeline warmup contract: warmup_queue=%u cache_slots=%u\n",
        (unsigned)LAB_PIPELINE_WARMUP_QUEUE, (unsigned)LAB_PIPELINE_CACHE_SLOTS);
    return 0;
}
