// Opt-in bridge for the single pinned dispatch.c instance in a process.
#ifndef LAB_NATIVE_REROUTE16_H
#define LAB_NATIVE_REROUTE16_H
#include "dispatch.h"
#include <stddef.h>

typedef struct {
    uint64_t pc;
    GuestFn expected, replacement;
} LabReroute16;

// Initialize via rt_dispatch_init or hostfn_seal before starting any worker.
// Acquire once per outer task. Keep the lease across nested rt_call, indirect
// jumps, fiber suspension and migration. Do not re-enter on resume. Discard
// cached lookups before leaving. try_enter returns 0 when admission is closed.
void lab_reroute16_enter(void);
int lab_reroute16_try_enter(void);
void lab_reroute16_leave(void);

// Coordinator only, outside any dispatch lease. Duplicate PCs, empty slots,
// NULL functions and stale expected values are rejected. The caller owns the
// lifetime and executable provenance of replacements. Returns 0 on rejection
// with no slot changes. A failure to restore a sealed table is fatal.
int lab_reroute16_apply(const LabReroute16 *changes, size_t count);
#endif
