#include "native_image16.h"
#include "native_vm16.h"
#include <stdlib.h>
#include <string.h>
struct LabNativeImage16 { LabNativeVm16 *vm; };

static int relocate_word(LabNativeVm16 *vm, const int *permissions,
    uint64_t offset, uint64_t bias) {
    if (!lab_vm16_can_write(vm, offset, sizeof(uint64_t)) ||
        permissions[offset / LAB_VM16_PAGE] == LAB_VM16_NONE) return 0;
    unsigned char *target = (unsigned char *)lab_vm16_base(vm) + offset;
    uint64_t value;
    memcpy(&value, target, sizeof(value));
    if (value > UINT64_MAX - bias) return 0;
    value += bias;
    memcpy(target, &value, sizeof(value));
    return 1;
}

static int apply_relr(LabNativeVm16 *vm, const int *permissions, uint64_t bias,
    const uint64_t *entries, size_t count) {
    uint64_t next = 0;
    for (size_t i = 0; i < count; ++i) {
        uint64_t entry = entries[i];
        if (!(entry & 1)) {
            if (entry % sizeof(uint64_t) || entry < next ||
                !relocate_word(vm, permissions, entry, bias)) return 0;
            next = entry + sizeof(uint64_t);
            continue;
        }
        if (!i || next > UINT64_MAX - 63 * sizeof(uint64_t)) return 0;
        uint64_t bits = entry >> 1;
        while (bits) {
            unsigned bit = (unsigned)__builtin_ctzll(bits);
            if (!relocate_word(vm, permissions, next + bit * sizeof(uint64_t), bias)) return 0;
            bits &= bits - 1;
        }
        next += 63 * sizeof(uint64_t);
    }
    return 1;
}

static LabNativeVm16 *build_image(uintptr_t exact, size_t bytes,
    const LabNativeImageSegment16 *segments, size_t count, int watch,
    uint64_t bias, const uint64_t *entries, size_t entry_count) {
    if (!bytes || bytes % LAB_VM16_PAGE || !segments || !count
        || count > SIZE_MAX / sizeof(LabNativeSegment16)
        || (entry_count && (!entries || entry_count > bytes / sizeof(*entries)))) return NULL;
    size_t pages = bytes / LAB_VM16_PAGE;
    if (pages > SIZE_MAX / sizeof(int)) return NULL;
    LabNativeSegment16 *layout = malloc(count * sizeof(*layout));
    int *permissions = malloc(pages * sizeof(*permissions));
    LabNativeVm16 *vm = NULL;
    if (!layout || !permissions) goto failed;
    for (size_t i = 0; i < count; ++i) {
        if (segments[i].data_bytes > segments[i].segment.bytes
            || (segments[i].data_bytes && !segments[i].data)) goto failed;
        layout[i] = segments[i].segment;
    }
    if (!lab_native_layout16(bytes, layout, count, permissions, pages)) goto failed;
    vm = lab_vm16_reserve(exact, bytes, watch);
    if (!vm) goto failed;
    // Commit contiguous owned ranges without crossing reservation holes.
    for (size_t i = 0; i < pages;) {
        if (permissions[i] == LAB_VM16_RESERVED) { ++i; continue; }
        size_t end = i + 1;
        while (end < pages && permissions[end] != LAB_VM16_RESERVED) ++end;
        if (!lab_vm16_commit(vm, i * LAB_VM16_PAGE, (end - i) * LAB_VM16_PAGE)) goto failed;
        i = end;
    }
    unsigned char *base = lab_vm16_base(vm);
    for (size_t i = 0; i < count; ++i) {
        size_t n = segments[i].data_bytes;
        if (!n) continue;
        if (watch && !lab_vm16_prepare_write(vm, layout[i].offset, n)) goto failed;
        memcpy(base + layout[i].offset, segments[i].data, n);
    }
    if (!apply_relr(vm, permissions, bias, entries, entry_count)) goto failed;
    for (size_t i = 0; i < pages;) {
        size_t end = i + 1;
        while (end < pages && permissions[end] == permissions[i]) ++end;
        if (permissions[i] != LAB_VM16_RESERVED &&
            !lab_vm16_protect(vm, i * LAB_VM16_PAGE, (end - i) * LAB_VM16_PAGE, permissions[i])) goto failed;
        i = end;
    }
    if (watch) {
        // Discard only initialization writes before publishing. Reset by bitmap
        // word so sparse images need no proportional scratch allocation.
        uintptr_t scratch[64];
        for (size_t i = 0; i < pages; i += 64) {
            size_t n = pages - i < 64 ? pages - i : 64;
            if (lab_vm16_written(vm, i * LAB_VM16_PAGE, n * LAB_VM16_PAGE, scratch, n, 1) > n)
                goto failed;
        }
    }
    free(layout); free(permissions);
    return vm;
failed:
    if (vm && !lab_vm16_free(vm)) abort();
    free(layout); free(permissions);
    return NULL;
}
LabNativeVm16 *lab_native_image16_load_watched(uintptr_t exact, size_t bytes,
    const LabNativeImageSegment16 *segments, size_t count) {
    return build_image(exact, bytes, segments, count, 1, 0, NULL, 0);
}
LabNativeImage16 *lab_native_image16_new(uintptr_t exact, size_t bytes,
    const LabNativeImageSegment16 *segments, size_t count) {
    return lab_native_image16_new_relr(exact, bytes, segments, count, 0, NULL, 0);
}
LabNativeImage16 *lab_native_image16_new_relr(uintptr_t exact, size_t bytes,
    const LabNativeImageSegment16 *segments, size_t count, uint64_t bias,
    const uint64_t *entries, size_t entry_count) {
    LabNativeImage16 *image = malloc(sizeof(*image));
    if (!image) return NULL;
    image->vm = build_image(exact, bytes, segments, count, 0, bias, entries, entry_count);
    if (!image->vm) { free(image); return NULL; }
    return image;
}
const void *lab_native_image16_base(const LabNativeImage16 *image) {
    return image ? lab_vm16_base(image->vm) : NULL;
}
void lab_native_image16_free(LabNativeImage16 *image) {
    if (!image) return;
    if (!lab_vm16_free(image->vm)) abort();
    free(image);
}
