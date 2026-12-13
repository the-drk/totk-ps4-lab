// TEST ONLY loader/scheduler observations; no loader or virtual-core semantics.
#include "host.h"
#include "dispatch.h"
#include <stdlib.h>
unsigned rt_trace;
int kern_host_track, lab_loader_count;
_Thread_local int lab_away, lab_back, lab_left;
int ldr_count(void) { return lab_loader_count; }
const char *ldr_describe(uint64_t address, char *buffer, int bytes) {
    return rt_guest_name(address, buffer, bytes);
}
int kern_core_away(void) { ++lab_away; return 1; }
void kern_core_back(int *away) { if (*away != 1) abort(); ++lab_back; *away = 0; }
void kern_host_left(void *thread) {
    int *state = thread;
    if (!state[0] || state[1]) abort();
    state[0] = 0;
    ++lab_left;
}
