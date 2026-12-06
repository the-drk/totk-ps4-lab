// Original event semantics layered on the pinned lock/condition contract.
#include "platform.h"

void plat_event_init(PlatEvent *event, int manual, int initially_set) {
    // Initialization is single-threaded, before publication. No reinitialization.
    event->m.p = NULL;
    event->c.p = NULL;
    event->manual = manual != 0;
    event->set = initially_set != 0;
    plat_mutex_init(&event->m);
    plat_cond_init(&event->c);
}

void plat_event_set(PlatEvent *event) {
    plat_mutex_lock(&event->m);
    event->set = 1; // Repeated sets coalesce; this is not a semaphore.
    if (event->manual) plat_cond_broadcast(&event->c);
    else plat_cond_signal(&event->c);
    plat_mutex_unlock(&event->m);
}

void plat_event_reset(PlatEvent *event) {
    plat_mutex_lock(&event->m);
    event->set = 0;
    plat_mutex_unlock(&event->m);
}

void plat_event_wait(PlatEvent *event) {
    plat_mutex_lock(&event->m);
    while (!event->set) plat_cond_wait(&event->c, &event->m);
    if (!event->manual) event->set = 0;
    plat_mutex_unlock(&event->m);
}

int plat_event_wait_ns(PlatEvent *event, uint64_t ns) {
    uint64_t start = plat_now_ns();
    plat_mutex_lock(&event->m);
    while (!event->set) {
        uint64_t elapsed = plat_now_ns() - start;
        if (elapsed >= ns) {
            plat_mutex_unlock(&event->m);
            return 0;
        }
        // Recompute remaining time from the ORIGINAL start, including time spent
        // acquiring the mutex. Spurious wakeups never restart the timeout.
        (void)plat_cond_wait_ns(&event->c, &event->m, ns - elapsed);
    }
    if (!event->manual) event->set = 0;
    plat_mutex_unlock(&event->m);
    return 1;
}
