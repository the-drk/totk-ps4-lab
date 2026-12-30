// TEST ONLY: explicit fixtures for dependencies outside the dispatcher slice.
// Never linked into the adapter archive, aggregate diagnostic or game runtime.
#include "host.h"
#include "loadwin.h"
#include <stdio.h>
#include <stdlib.h>

int lab_dispatch_mode, lab_dispatch_ab, lab_dispatch_checkpoints;
int *lab_dispatch_pending;
void rt_log_raw(const char *text, size_t bytes) { (void)fwrite(text, 1, bytes, stderr); }
void rt_vlogf(const char *fmt, va_list ap) { (void)vfprintf(stderr, fmt, ap); }
void rt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt); rt_vlogf(fmt, ap); va_end(ap);
    (void)fputc('\n', stderr);
}
#ifndef LAB_PINNED_KERNEL
void kern_free_cores_note(void) { /* no guest scheduler in this test process */ }
#endif
void lw_fatal(const char *text) { (void)text; /* stderr is the test diagnostic sink */ }
int rt_kwork(void) { return lab_dispatch_mode; }
int rt_ab(void) { return lab_dispatch_ab; }
#ifndef LAB_PINNED_KERNEL
void kern_checkpoint(void) {
    // Exercising dispatcher routing only, not kernel preemption semantics.
    if (!lab_dispatch_pending || !*lab_dispatch_pending) abort();
    ++lab_dispatch_checkpoints;
    *lab_dispatch_pending = 0;
}
#endif
