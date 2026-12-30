#include "native_reroute16.h"
#include "native_vm16.h"
#include "vm_epoch.h"
#include "platform.h"
#include <stdlib.h>

// Only the pinned dispatcher object sees the three private symbol renames.
// Keep both table and epoch alive for its process lifetime. Other allocations
// and protection requests continue through the ordinary platform adapter.
extern int lab_rt16_raw_reroute(uint64_t pc, GuestFn fn);
enum { SLOT_PAGE = 4096 };
static LabNativeVm16 *table;
static LabVmEpoch *epoch;
static int sealed;

// Accessed only by the exclusive coordinator during a pinned reroute call.
static struct {
    uintptr_t page;
    unsigned transitions;
} request;

void *lab_rt16_table_alloc(size_t bytes) {
    if (table || !bytes || bytes % LAB_VM16_PAGE) return NULL;
    LabNativeVm16 *vm = lab_vm16_reserve(0, bytes, 0);
    if (!vm) return NULL;
    if (!lab_vm16_commit(vm, 0, bytes) || !(epoch = lab_vm_epoch_new())) {
        if (!lab_vm16_free(vm)) abort();
        return NULL;
    }
    table = vm;
    return lab_vm16_base(vm);
}

int lab_rt16_table_protect(uint64_t addr, uint64_t bytes, int prot) {
    if (!table) return 0;
    if (!sealed) {
        if (addr != (uintptr_t)lab_vm16_base(table) || bytes != lab_vm16_size(table)
            || prot != PLAT_PROT_READ) return 0;
        sealed = lab_vm16_protect(table, 0, bytes, LAB_VM16_READ);
        return sealed;
    }
    // A transaction already owns and opened the full native page. Acknowledge
    // only the exact expected logical RW/READ pair. The upstream caller ignores
    // its second return value, so the coordinator checks both transitions.
    if (!request.page || addr != request.page || bytes != SLOT_PAGE ||
        request.transitions >= 2 ||
        prot != (request.transitions ? PLAT_PROT_READ : PLAT_PROT_RW)) return 0;
    ++request.transitions;
    return 1;
}

void lab_reroute16_enter(void) {
    if (!sealed) abort();
    lab_vm_epoch_enter(epoch);
}
int lab_reroute16_try_enter(void) {
    return sealed && lab_vm_epoch_try_enter(epoch);
}
void lab_reroute16_leave(void) { lab_vm_epoch_leave(epoch); }

static int compare_pc(const void *a, const void *b) {
    const LabReroute16 *x = a, *y = b;
    return (x->pc > y->pc) - (x->pc < y->pc);
}

// One uint32_t slot per four guest bytes. Compute offsets relative to the
// first function, which need not be aligned to either page size.
static size_t page_offset(uint64_t pc, uint64_t lo, size_t page) {
    return (pc - lo) & ~(page - 1);
}

static int change_slot(uint64_t pc, uint64_t lo, GuestFn fn) {
    request.page = (uintptr_t)lab_vm16_base(table) + page_offset(pc, lo, SLOT_PAGE);
    request.transitions = 0;
    int ok = lab_rt16_raw_reroute(pc, fn);
    request.page = 0;
    if (request.transitions != (ok ? 2u : 0u)) abort();
    if (ok && rt_dispatch_lookup(pc) != fn) abort();
    return ok;
}

static int apply(const LabReroute16 *changes, size_t count, int compare) {
    if (!sealed) return 0;
    if (!count) return 1;
    RtDispatchStats stats = rt_dispatch_stats();
    if (!changes || count > stats.functions || count > SIZE_MAX / sizeof(*changes)) return 0;
    LabReroute16 *work = malloc(count * sizeof(*work));
    if (!work) return 0;
    for (size_t i = 0; i < count; ++i) work[i] = changes[i];
    qsort(work, count, sizeof(*work), compare_pc);

    int result = 0;
    size_t opened = 0;
    lab_vm_epoch_begin(epoch);
    for (size_t i = 0; i < count; ++i) {
        uint64_t pc = work[i].pc;
        if ((pc & 3) || pc < stats.lo || pc >= stats.hi || !work[i].replacement
            || (i && pc == work[i - 1].pc)) goto done;
        // Host registrations can occupy gaps between modules. Only a nonzero
        // flat-table slot is a valid patch target, even if lookup succeeds.
        const uint32_t *slots = lab_vm16_base(table);
        if (!slots[(pc - stats.lo) / sizeof(*slots)]) goto done;
        GuestFn old = rt_dispatch_lookup(pc);
        if (!old || (compare && old != work[i].expected)) goto done;
        work[i].expected = old;
    }
    // Acquire every native page before changing the first slot. Keep the
    // sorted prefix length so partial opens can be unwound without allocation.
    for (; opened < count; ++opened) {
        size_t offset = page_offset(work[opened].pc, stats.lo, LAB_VM16_PAGE);
        if (opened && offset == page_offset(work[opened - 1].pc, stats.lo, LAB_VM16_PAGE)) continue;
        if (!lab_vm16_protect(table, offset, LAB_VM16_PAGE, LAB_VM16_RW)) goto done;
    }
    for (size_t i = 0; i < count; ++i) {
        if (!change_slot(work[i].pc, stats.lo, work[i].replacement)) {
            // The pinned code owns host-anchor reachability checks. Restore
            // every earlier slot if a later replacement cannot be represented.
            while (i) {
                --i;
                if (!change_slot(work[i].pc, stats.lo, work[i].expected)) abort();
            }
            goto done;
        }
    }
    result = 1;
done:
    for (size_t i = 0; i < opened; ++i) {
        size_t offset = page_offset(work[i].pc, stats.lo, LAB_VM16_PAGE);
        if (i && offset == page_offset(work[i - 1].pc, stats.lo, LAB_VM16_PAGE)) continue;
        if (!lab_vm16_protect(table, offset, LAB_VM16_PAGE, LAB_VM16_READ)) abort();
    }
    lab_vm_epoch_end(epoch);
    free(work);
    return result;
}

int lab_reroute16_apply(const LabReroute16 *changes, size_t count) {
    return apply(changes, count, 1);
}

// Preserve the pinned single-slot entry point for callers at quiescent setup.
int rt_dispatch_reroute(uint64_t pc, GuestFn fn) {
    LabReroute16 change = {pc, NULL, fn};
    return apply(&change, 1, 0);
}
