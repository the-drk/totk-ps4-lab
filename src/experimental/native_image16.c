#include "native_image16.h"
#include "native_vm16.h"
#include <stdlib.h>
#include <string.h>
struct LabNativeImage16 { LabNativeVm16 *vm; };
LabNativeImage16 *lab_native_image16_new(uintptr_t exact, size_t bytes,
    const LabNativeImageSegment16 *segments, size_t count) {
    if (!bytes || bytes % LAB_VM16_PAGE || !segments || !count
        || count > SIZE_MAX / sizeof(LabNativeSegment16)) return NULL;
    size_t pages = bytes / LAB_VM16_PAGE;
    if (pages > SIZE_MAX / sizeof(int)) return NULL;
    LabNativeSegment16 *layout = malloc(count * sizeof(*layout));
    int *permissions = malloc(pages * sizeof(*permissions));
    LabNativeImage16 *image = calloc(1, sizeof(*image));
    if (!layout || !permissions || !image) goto failed;
    for (size_t i = 0; i < count; ++i) {
        if (segments[i].data_bytes > segments[i].segment.bytes
            || (segments[i].data_bytes && !segments[i].data)) goto failed;
        layout[i] = segments[i].segment;
    }
    if (!lab_native_layout16(bytes, layout, count, permissions, pages)) goto failed;
    image->vm = lab_vm16_reserve(exact, bytes, 0);
    if (!image->vm) goto failed;
    for (size_t i = 0; i < pages; ++i)
        if (permissions[i] != LAB_VM16_RESERVED && !lab_vm16_commit(image->vm, i * LAB_VM16_PAGE, LAB_VM16_PAGE)) goto failed;
    unsigned char *base = lab_vm16_base(image->vm);
    for (size_t i = 0; i < count; ++i)
        if (segments[i].data_bytes) memcpy(base + layout[i].offset, segments[i].data, segments[i].data_bytes);
    for (size_t i = 0; i < pages; ++i)
        if (permissions[i] != LAB_VM16_RESERVED
            && !lab_vm16_protect(image->vm, i * LAB_VM16_PAGE, LAB_VM16_PAGE, permissions[i])) goto failed;
    free(layout); free(permissions);
    return image;
failed:
    if (image && image->vm && !lab_vm16_free(image->vm)) abort();
    free(image); free(layout); free(permissions);
    return NULL;
}
const void *lab_native_image16_base(const LabNativeImage16 *image) {
    return image ? lab_vm16_base(image->vm) : NULL;
}
void lab_native_image16_free(LabNativeImage16 *image) {
    if (!image) return;
    if (!lab_vm16_free(image->vm)) abort();
    free(image);
}
