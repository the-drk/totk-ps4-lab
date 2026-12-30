#include "native_patch16.h"
#include <stdlib.h>
#include <string.h>

enum { PATCH_UNTOUCHED = 0, PATCH_WAS_READ = 1, PATCH_WAS_RW = 2 };

static void reseal_read_pages(LabNativeVm16 *vm, const unsigned char *pages, size_t limit) {
    for (size_t i = 0; i < limit; ++i)
        if (pages[i] == PATCH_WAS_READ
            && !lab_vm16_protect(vm, i * LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_READ))
            abort();
}

int lab_patch16_apply(LabNativeVm16 *vm, LabVmEpoch *epoch,
    const LabPatch16Span *spans, size_t count) {
    if (!vm || !epoch || (count && !spans)) return 0;
    if (!count) return 1;
    size_t vm_bytes = lab_vm16_size(vm);
    if (!vm_bytes || vm_bytes % LAB_VM16_PAGE) return 0;
    for (size_t i = 0; i < count; ++i)
        if (!spans[i].bytes || !spans[i].data || spans[i].offset >= vm_bytes
            || spans[i].bytes > vm_bytes - spans[i].offset)
            return 0;
    size_t page_count = vm_bytes / LAB_VM16_PAGE;
    unsigned char *pages = calloc(page_count, 1);
    if (!pages) return 0;
    lab_vm_epoch_begin(epoch);
    int result = 0;
    for (size_t i = 0; i < count; ++i) {
        size_t first = spans[i].offset / LAB_VM16_PAGE;
        size_t end = (spans[i].offset + spans[i].bytes - 1) / LAB_VM16_PAGE + 1;
        for (size_t p = first; p < end;) {
            size_t run_end = 0;
            int perm = lab_vm16_state(vm, p * LAB_VM16_PAGE, &run_end);
            if (perm != LAB_VM16_READ && perm != LAB_VM16_RW) goto done;
            size_t stop = run_end / LAB_VM16_PAGE;
            if (stop > end) stop = end;
            unsigned char tag = perm == LAB_VM16_READ ? PATCH_WAS_READ : PATCH_WAS_RW;
            for (; p < stop; ++p) pages[p] = tag;
        }
    }
    for (size_t i = 0; i < page_count; ++i) {
        if (pages[i] == PATCH_WAS_READ
            && !lab_vm16_protect(vm, i * LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_RW)) {
            reseal_read_pages(vm, pages, i);
            goto done;
        }
    }
    unsigned char *base = lab_vm16_base(vm);
    for (size_t i = 0; i < count; ++i) {
        if (!lab_vm16_prepare_write(vm, spans[i].offset, spans[i].bytes)) abort();
        memcpy(base + spans[i].offset, spans[i].data, spans[i].bytes);
    }
    reseal_read_pages(vm, pages, page_count);
    result = 1;
done:
    lab_vm_epoch_end(epoch);
    free(pages);
    return result;
}
