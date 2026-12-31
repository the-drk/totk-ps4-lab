#include "nvn_texture_lifetime.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "nvn texture lifetime contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(void) {
    LabNvnState state;
    LabNvnTextureDesc desc = {128, 256, 0x25, 1};
    LabNvnTextureDesc small = {64, 256, 0x25, 1};
    LabNvnTextureDesc other = {32, 128, 0x25, 1};
    LabNvnTextureDesc bad;
    unsigned rejected = 0;
    uint32_t physical = 0, virtual_pool = 0, extra = 0;
    const uint64_t pool_size = 0x7800000ull;
    const uint64_t pool_storage = 0x300000000ull;

    lab_nvn_init(&state);
    CHECK(lab_nvn_pool_create(NULL, pool_storage, pool_size, &physical)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_pool_create(&state, 0, pool_size, &physical)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_pool_create(&state, pool_storage, 0, &physical)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_pool_create(&state, UINT64_MAX, 2, &physical)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_pool_create(&state, pool_storage, pool_size, NULL)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_pool_create_virtual(NULL, pool_size, &virtual_pool)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_pool_create_virtual(&state, 0, &virtual_pool)
        == LAB_NVN_INVALID);
    rejected += 7;
    CHECK(lab_nvn_pool_create(&state, pool_storage, pool_size, &physical)
        == LAB_NVN_OK && physical == 0);
    CHECK(lab_nvn_pool_create_virtual(&state, pool_size, &virtual_pool)
        == LAB_NVN_OK && virtual_pool == 1);
    CHECK(state.pools[physical].used && state.pools[physical].mapped
        && !state.pools[physical].is_virtual
        && state.pools[physical].storage == pool_storage
        && state.pools[physical].size == pool_size);
    CHECK(state.pools[virtual_pool].used && !state.pools[virtual_pool].mapped
        && state.pools[virtual_pool].is_virtual
        && state.pools[virtual_pool].storage == 0
        && state.pools[virtual_pool].size == pool_size);
    CHECK(lab_nvn_object_init(&state, 0, &desc, virtual_pool, 0, 0x1000)
        == LAB_NVN_NOT_READY);
    rejected++;
    puts("PASS NVN physical and unmapped virtual pools");

    CHECK(lab_nvn_pool_map_virtual(&state, virtual_pool, physical, 0, pool_size)
        == LAB_NVN_OK);
    CHECK(state.pools[virtual_pool].mapped
        && state.pools[virtual_pool].storage == pool_storage);
    CHECK(lab_nvn_pool_map_virtual(&state, virtual_pool, physical, 0,
        pool_size / 2) == LAB_NVN_INVALID
        && state.pools[virtual_pool].storage == pool_storage
        && state.pools[virtual_pool].mapped);
    CHECK(lab_nvn_pool_map_virtual(&state, virtual_pool, physical, pool_size,
        pool_size) == LAB_NVN_INVALID
        && state.pools[virtual_pool].storage == pool_storage);
    CHECK(lab_nvn_pool_map_virtual(&state, virtual_pool, physical,
        pool_size - 0x1000, pool_size) == LAB_NVN_INVALID
        && state.pools[virtual_pool].storage == pool_storage);
    CHECK(lab_nvn_pool_map_virtual(&state, physical, physical, 0, pool_size)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_pool_map_virtual(&state, virtual_pool, virtual_pool, 0,
        pool_size) == LAB_NVN_INVALID);
    CHECK(lab_nvn_pool_map_virtual(&state, 2, physical, 0, pool_size)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_pool_map_virtual(NULL, virtual_pool, physical, 0, pool_size)
        == LAB_NVN_INVALID);
    rejected += 7;
    CHECK(lab_nvn_pool_create(&state, 0x400000000ull, 0x1000, &extra)
        == LAB_NVN_FULL);
    rejected++;
    puts("PASS NVN virtual pool alias and bounds");

    CHECK(lab_nvn_object_init(NULL, 0, &desc, physical, 0, 0x1000)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_init(&state, LAB_NVN_MAX_OBJECTS, &desc, physical, 0,
        0x1000) == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_init(&state, 0, NULL, physical, 0, 0x1000)
        == LAB_NVN_INVALID);
    bad = desc;
    bad.width = 0;
    CHECK(lab_nvn_object_init(&state, 0, &bad, physical, 0, 0x1000)
        == LAB_NVN_INVALID);
    bad = desc;
    bad.height = LAB_NVN_MAX_DIMENSION + 1;
    CHECK(lab_nvn_object_init(&state, 0, &bad, physical, 0, 0x1000)
        == LAB_NVN_INVALID);
    bad = desc;
    bad.layers = 0;
    CHECK(lab_nvn_object_init(&state, 0, &bad, physical, 0, 0x1000)
        == LAB_NVN_INVALID);
    bad = desc;
    bad.layers = LAB_NVN_MAX_LAYERS + 1;
    CHECK(lab_nvn_object_init(&state, 0, &bad, physical, 0, 0x1000)
        == LAB_NVN_INVALID);
    bad = desc;
    bad.format = 0;
    CHECK(lab_nvn_object_init(&state, 0, &bad, physical, 0, 0x1000)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_init(&state, 0, &desc, 2, 0, 0x1000)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_init(&state, 0, &desc, physical,
        pool_size - 0x100, 0x1000) == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_init(&state, 0, &desc, physical, pool_size, 0x1000)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_init(&state, 0, &desc, physical, 0, 0)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_init(&state, 0, &desc, physical, UINT64_MAX, 1)
        == LAB_NVN_INVALID);
    rejected += 13;
    puts("PASS NVN object description and pool range validation");

    CHECK(lab_nvn_object_init(&state, 0, &desc, virtual_pool, 0x4000, 0x10000)
        == LAB_NVN_OK);
    CHECK(lab_nvn_object_init(&state, 1, &desc, virtual_pool, 0x20000, 0x10000)
        == LAB_NVN_OK);
    CHECK(lab_nvn_object_init(&state, 2, &small, physical, 0, 0x1000)
        == LAB_NVN_OK);
    CHECK(state.objects[0].texture == 1 && state.objects[1].texture == 1
        && state.objects[2].texture == 2);
    CHECK(state.textures[0].used && state.textures[0].refs == 2
        && state.textures[0].owners == 2 && !state.textures[0].finalized);
    CHECK(state.textures[1].used && state.textures[1].refs == 1
        && state.textures[1].owners == 1 && !state.textures[1].finalized);
    CHECK(lab_nvn_object_texture(&state, 0) == &state.textures[0]
        && lab_nvn_object_texture(&state, 1) == &state.textures[0]);
    CHECK(lab_nvn_object_texture(&state, 3) == NULL);
    CHECK(lab_nvn_object_init(&state, 0, &desc, virtual_pool, 0x3000, 0x1000)
        == LAB_NVN_OK);
    CHECK(state.textures[0].refs == 2 && state.textures[0].owners == 2);
    puts("PASS NVN shared texture descriptions and same-description reinit");

    CHECK(lab_nvn_object_copy(&state, 2, 3) == LAB_NVN_OK);
    CHECK(state.objects[3].used && !state.objects[3].finalized
        && state.objects[3].texture == 2);
    CHECK(state.textures[1].refs == 1 && state.textures[1].owners == 1);
    CHECK(lab_nvn_slot_register(&state, 0, 2) == LAB_NVN_OK
        && state.textures[1].refs == 2);
    CHECK(lab_nvn_slot_register(&state, 1, 2) == LAB_NVN_OK
        && state.textures[1].refs == 3);
    CHECK(lab_nvn_slot_register(&state, 1, 2) == LAB_NVN_OK
        && state.textures[1].refs == 3);
    CHECK(lab_nvn_slot_register(&state, 1, 1) == LAB_NVN_OK);
    CHECK(state.textures[1].refs == 2 && state.textures[1].owners == 1
        && !state.textures[1].finalized);
    CHECK(state.textures[0].refs == 3 && state.textures[0].owners == 2);
    puts("PASS NVN descriptor slot references and replacement");

    CHECK(lab_nvn_object_finalize(&state, 2) == LAB_NVN_OK);
    CHECK(!state.objects[2].used && state.objects[2].finalized
        && state.objects[2].texture == 0);
    CHECK(state.textures[1].finalized && state.textures[1].owners == 0
        && state.textures[1].refs == 1 && state.textures[1].used);
    CHECK(lab_nvn_object_finalize(&state, 3) == LAB_NVN_OK);
    CHECK(!state.objects[3].used && state.objects[3].texture == 0);
    CHECK(state.textures[1].refs == 1 && state.textures[1].finalized);
    CHECK(state.destroys == 0 && state.retired == 0);
    CHECK(lab_nvn_slot_clear(&state, 0) == LAB_NVN_OK);
    CHECK(state.textures[1].refs == 0 && state.textures[1].used
        && state.textures[1].retire_frame == 2 && state.retired == 1);
    CHECK(state.destroys == 0);
    lab_nvn_advance_frame(&state, 1);
    CHECK(state.frame == 1 && state.destroys == 0 && state.textures[1].used);
    lab_nvn_advance_frame(&state, 1);
    CHECK(state.frame == 2 && state.destroys == 1
        && !state.textures[1].used && state.textures[1].retire_frame == 0);
    puts("PASS NVN owner finalize, shallow-copy finalize and deferred release");

    CHECK(lab_nvn_object_init(&state, 1, &other, physical, 0, 0x1000)
        == LAB_NVN_OK);
    CHECK(state.textures[0].refs == 2 && state.textures[0].owners == 1
        && !state.textures[0].finalized);
    CHECK(state.objects[1].texture == 2 && state.textures[1].used
        && state.textures[1].refs == 1 && state.textures[1].owners == 1
        && state.textures[1].desc.width == other.width);
    CHECK(lab_nvn_object_finalize(&state, 0) == LAB_NVN_OK);
    CHECK(state.textures[0].finalized && state.textures[0].owners == 0
        && state.textures[0].refs == 1);
    CHECK(lab_nvn_slot_register(&state, 1, 1) == LAB_NVN_OK);
    CHECK(state.textures[0].refs == 0 && state.textures[0].retire_frame == 4
        && state.retired == 2);
    CHECK(state.textures[1].refs == 2 && state.textures[1].owners == 1);
    lab_nvn_advance_frame(&state, 2);
    CHECK(state.frame == 4 && state.destroys == 2 && !state.textures[0].used);
    CHECK(lab_nvn_slot_clear(&state, 1) == LAB_NVN_OK);
    CHECK(state.textures[1].refs == 1 && state.textures[1].owners == 1);
    CHECK(lab_nvn_object_finalize(&state, 1) == LAB_NVN_OK);
    CHECK(state.textures[1].refs == 0 && state.textures[1].owners == 0
        && state.textures[1].finalized && state.textures[1].retire_frame == 6
        && state.retired == 3);
    lab_nvn_advance_frame(&state, 1);
    CHECK(state.destroys == 2 && state.textures[1].used);
    lab_nvn_advance_frame(&state, 1);
    CHECK(state.frame == 6 && state.destroys == 3 && !state.textures[1].used);
    puts("PASS NVN changed-description reinit and full deferred teardown");

    CHECK(lab_nvn_object_finalize(&state, 0) == LAB_NVN_INVALID);
    CHECK(lab_nvn_slot_register(&state, 0, 2) == LAB_NVN_INVALID);
    CHECK(lab_nvn_slot_register(&state, 0, 0) == LAB_NVN_INVALID);
    CHECK(lab_nvn_slot_clear(&state, 0) == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_copy(&state, 3, 2) == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_copy(&state, 0, 0) == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_copy(NULL, 0, 1) == LAB_NVN_INVALID);
    CHECK(lab_nvn_slot_register(&state, LAB_NVN_MAX_SLOTS, 0)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_slot_register(&state, 0, LAB_NVN_MAX_OBJECTS)
        == LAB_NVN_INVALID);
    CHECK(lab_nvn_slot_clear(NULL, 0) == LAB_NVN_INVALID);
    rejected += 10;
    puts("PASS NVN finalized object and slot rejections");

    LabNvnState full;
    lab_nvn_init(&full);
    uint32_t pool = 0;
    CHECK(lab_nvn_pool_create(&full, 0x500000000ull, 0x100000, &pool)
        == LAB_NVN_OK);
    const LabNvnTextureDesc distinct[4] = {
        {8, 256, 0x25, 1}, {16, 256, 0x25, 1},
        {32, 256, 0x25, 1}, {64, 256, 0x25, 1},
    };
    for (uint32_t i = 0; i < 4; i++)
        CHECK(lab_nvn_object_init(&full, i, &distinct[i], pool, 0, 0x1000)
            == LAB_NVN_OK);
    for (uint32_t i = 0; i < 4; i++)
        CHECK(full.textures[i].used && full.textures[i].refs == 1
            && full.textures[i].owners == 1);
    CHECK(lab_nvn_object_init(&full, 0, &distinct[0], pool, 0x100, 0x1000)
        == LAB_NVN_OK && full.textures[0].refs == 1
        && full.textures[0].owners == 1);
    CHECK(lab_nvn_object_finalize(&full, 3) == LAB_NVN_OK);
    CHECK(full.textures[3].used && full.textures[3].refs == 0
        && full.textures[3].finalized && full.textures[3].retire_frame == 2);
    LabNvnTextureDesc fifth = {128, 256, 0x25, 1};
    CHECK(lab_nvn_object_init(&full, 3, &fifth, pool, 0, 0x1000)
        == LAB_NVN_FULL);
    CHECK(!full.objects[3].used && full.textures[3].used);
    CHECK(lab_nvn_object_init(&full, 2, &fifth, 1, 0, 0x1000)
        == LAB_NVN_INVALID);
    lab_nvn_advance_frame(&full, 2);
    CHECK(full.destroys == 1 && !full.textures[3].used);
    CHECK(lab_nvn_object_init(&full, 3, &fifth, pool, 0, 0x1000)
        == LAB_NVN_OK);
    CHECK(full.objects[3].used && full.textures[3].used
        && full.textures[3].refs == 1 && full.textures[3].owners == 1);
    CHECK(lab_nvn_object_copy(&full, 0, 3) == LAB_NVN_INVALID);
    CHECK(lab_nvn_object_copy(&full, 1, 2) == LAB_NVN_INVALID);
    rejected += 4;
    puts("PASS NVN texture table full refusal and deferred slot reuse");

    printf("PASS nvn texture lifetime contract: retired=%llu destroyed=%llu "
        "rejected=%u\n", (unsigned long long)(state.retired + full.retired),
        (unsigned long long)(state.destroys + full.destroys), rejected);
    return 0;
}
