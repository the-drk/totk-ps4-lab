#include "native_dispatch16.h"
#include "native_vm16.h"
#include "vm_epoch.h"
#include <stdlib.h>
#include <string.h>

struct LabDispatch16 {
    LabNativeVm16 *vm;
    LabVmEpoch *epoch;
    size_t count, pages;
};
LabDispatch16 *lab_dispatch16_new(const uint32_t *slots, size_t count) {
    if (!slots || !count || count > (SIZE_MAX - (LAB_VM16_PAGE - 1)) / sizeof(*slots)) return NULL;
    size_t bytes = (count * sizeof(*slots) + LAB_VM16_PAGE - 1) / LAB_VM16_PAGE * LAB_VM16_PAGE;
    LabDispatch16 *table = calloc(1, sizeof(*table));
    if (!table) return NULL;
    table->epoch = lab_vm_epoch_new();
    table->vm = lab_vm16_reserve(0, bytes, 0);
    if (!table->epoch || !table->vm || !lab_vm16_commit(table->vm, 0, bytes)) goto failed;
    memcpy(lab_vm16_base(table->vm), slots, count * sizeof(*slots));
    if (!lab_vm16_protect(table->vm, 0, bytes, LAB_VM16_READ)) goto failed;
    table->count = count;
    table->pages = bytes / LAB_VM16_PAGE;
    return table;
failed:
    if (table->vm && !lab_vm16_free(table->vm)) abort();
    lab_vm_epoch_free(table->epoch);
    free(table);
    return NULL;
}
const uint32_t *lab_dispatch16_enter(LabDispatch16 *table) {
    if (!table) abort();
    lab_vm_epoch_enter(table->epoch);
    return lab_vm16_base(table->vm);
}
void lab_dispatch16_leave(LabDispatch16 *table) {
    if (!table) abort();
    lab_vm_epoch_leave(table->epoch);
}
static void reseal(LabDispatch16 *table, const unsigned char *pages, size_t limit) {
    for (size_t i = 0; i < limit; ++i)
        if (pages[i] && !lab_vm16_protect(table->vm, i * LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_READ)) abort();
}
int lab_dispatch16_patch(LabDispatch16 *table, const LabDispatch16Patch *patches, size_t count) {
    if (!table || (count && !patches) || count > table->count) return 0;
    if (!count) return 1;
    unsigned char *pages = calloc(table->pages, 1);
    if (!pages) return 0;
    for (size_t i = 0; i < count; ++i) {
        if (patches[i].slot >= table->count || !patches[i].expected || !patches[i].replacement) goto invalid;
        for (size_t j = 0; j < i; ++j) if (patches[i].slot == patches[j].slot) goto invalid;
        pages[patches[i].slot * sizeof(uint32_t) / LAB_VM16_PAGE] = 1;
    }
    lab_vm_epoch_begin(table->epoch);
    uint32_t *slots = lab_vm16_base(table->vm);
    int result = 0;
    for (size_t i = 0; i < count; ++i)
        if (slots[patches[i].slot] != patches[i].expected) goto done;
    // Open all pages before modifying any slot. An open failure rolls protections
    // back, not slot values; no reader observes an intermediate state.
    for (size_t i = 0; i < table->pages; ++i) {
        if (pages[i] && !lab_vm16_protect(table->vm, i * LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_RW)) {
            reseal(table, pages, i);
            goto done;
        }
    }
    for (size_t i = 0; i < count; ++i) slots[patches[i].slot] = patches[i].replacement;
    reseal(table, pages, table->pages);
    result = 1;
done:
    lab_vm_epoch_end(table->epoch);
    free(pages);
    return result;
invalid:
    free(pages);
    return 0;
}
void lab_dispatch16_free(LabDispatch16 *table) {
    if (!table) return;
    lab_vm_epoch_free(table->epoch);
    if (!lab_vm16_free(table->vm)) abort();
    free(table);
}
