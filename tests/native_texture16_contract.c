#include "native_invalidate16.h"
#include "native_texture16.h"
#include "resource_cache.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "native texture line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void) {
    enum { PAGE = LAB_VM16_PAGE, SIZE = 4 * PAGE };
    LabVmEpoch *epoch = lab_vm_epoch_new();
    LabNativeVm16 *vm = lab_vm16_reserve(0, SIZE, 1);
    CHECK(epoch && vm && lab_vm16_commit(vm, 0, SIZE));
    uintptr_t base = (uintptr_t)lab_vm16_base(vm);
    LabTextureCache cache;
    lab_texture_cache_init(&cache);
    LabLinearTextures bindings = {&cache, 1, 0};
    LabTextureEntry *image, *alias;
    CHECK(lab_texture_cache_acquire(&cache, base, 256, 64, 1, &image) == LAB_TEXTURE_OK);
    CHECK(lab_texture_cache_acquire(&cache, base + PAGE / 2, 128, 64, 2, &alias) == LAB_TEXTURE_OK);
    CHECK(lab_texture_cache_submit_upload(&cache, base) == LAB_TEXTURE_OK);
    LabTextureRect rects[LAB_TEXTURE_MAX_RECTS];
    uint32_t count;
    CHECK(lab_texture_cache_upload(&cache, alias->address, rects, 2, &count) == LAB_TEXTURE_OK);

    // Decode a synthetic resource into two adjacent watched pages while the
    // previous GPU copy is busy. Never use the destination outside its lease.
    uint8_t backing[64];
    for (unsigned i = 0; i < sizeof backing; ++i) backing[i] = (uint8_t)(i + 1);
    LabResourceEntry entry = {1, 0, sizeof backing, lab_resource_checksum(backing, sizeof backing)};
    LabResourceManifest manifest = {7, &entry, 1};
    LabResourceCache resources;
    lab_resource_cache_init(&resources, 7, LAB_RESOURCE_READ_ONE, sizeof backing);
    lab_vm_epoch_enter(epoch);
    size_t offset = PAGE * 2 - 32;
    CHECK(lab_vm16_prepare_write(vm, offset, sizeof backing));
    uint8_t *dst = (uint8_t *)lab_vm16_base(vm) + offset;
    CHECK(lab_resource_read(&resources, 7, &manifest, backing, sizeof backing,
        1, dst, sizeof backing) == LAB_RESOURCE_OK && !memcmp(dst, backing, sizeof backing));
    lab_vm_epoch_leave(epoch);

    CHECK(!lab_native_invalidate16(vm, epoch, lab_linear_textures_invalidate, &bindings));
    CHECK(!image->dirty_count && !alias->dirty_count);
    uintptr_t dirty[4];
    CHECK(lab_vm16_written(vm, 0, SIZE, dirty, 4, 0) == 2);
    CHECK(lab_texture_cache_acquire(&cache, base + PAGE / 2, 128, 64, 1, &alias) == LAB_TEXTURE_OK);
    CHECK(lab_texture_cache_upload(&cache, alias->address, rects, 2, &count) == LAB_TEXTURE_OK);
    CHECK(lab_native_invalidate16(vm, epoch, lab_linear_textures_invalidate, &bindings));
    CHECK(!lab_vm16_written(vm, 0, SIZE, dirty, 4, 0));
    CHECK(lab_texture_cache_plan_upload(&cache, base, rects, 2, &count) == LAB_TEXTURE_BUSY);
    CHECK(lab_texture_cache_end_use(&cache, base) == LAB_TEXTURE_OK);
    CHECK(lab_texture_cache_plan_upload(&cache, base, rects, 2, &count) == LAB_TEXTURE_OK);
    CHECK(count == 1 && rects[0].y == 16 && rects[0].h == 32 && rects[0].w == 256);
    CHECK(lab_texture_cache_plan_upload(&cache, alias->address, rects, 2, &count) == LAB_TEXTURE_OK);
    CHECK(count == 1 && rects[0].y == 16 && rects[0].h == 48 && rects[0].w == 128);
    CHECK(lab_vm16_free(vm));
    lab_vm_epoch_free(epoch);

    lab_texture_cache_init(&cache);
    bindings.pitch = 8192;
    CHECK(lab_texture_cache_acquire(&cache, 4096, 1, 2, 1, &image) == LAB_TEXTURE_OK);
    CHECK(lab_texture_cache_upload(&cache, 4096, rects, 2, &count) == LAB_TEXTURE_OK);
    uintptr_t padding = 8192, bad[] = {4096, 4096};
    CHECK(lab_linear_textures_invalidate(&bindings, &padding, 1) && !image->dirty_count);
    CHECK(!lab_linear_textures_invalidate(&bindings, bad, 2) && !image->dirty_count);
    CHECK(lab_texture_cache_acquire(&cache, UINTPTR_MAX - 1, 1, 1, 1, &alias) == LAB_TEXTURE_OK);
    CHECK(!lab_linear_textures_invalidate(&bindings, bad, 1) && !image->dirty_count);
    puts("PASS native resource to linear texture aliases, rejected batch retry and busy ownership");
    return 0;
}
