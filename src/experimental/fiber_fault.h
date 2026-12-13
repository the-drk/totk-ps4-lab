#ifndef LAB_FIBER_FAULT_H
#define LAB_FIBER_FAULT_H
#include <stddef.h>
#include <stdint.h>
// Called by a separately owned fault router on the native thread's alternate
// stack. Only expands the currently executing owned fiber, never either guard.
// No allocation or locks; platform mprotect-in-handler remains a console gate.
int lab_fiber_grow_fault(uintptr_t address);
// Diagnostic snapshot: calling fiber's currently accessible stack bytes.
size_t lab_fiber_committed_bytes(void);
int lab_fiber_stack_bounds(uintptr_t *bottom, uintptr_t *top);
#endif
