// Interruption adapter details shared with its contract test. The API itself is plat_intr_* in platform.h.
#ifndef TOTK_LAB_INTR_H
#define TOTK_LAB_INTR_H
#include <signal.h>
// Host build only: the real-time signal that stops a thread. Not available in a kit build, which has no
// interruption (docs/SCHEDULER-CONTRACT.md section 4, I6).
#define LAB_INTR_SIGNAL (SIGRTMIN + 4)
// How long plat_intr_stop waits for the target to stop, in nanoseconds (the upstream runtime's figure).
#define LAB_INTR_STOP_TIMEOUT_NS 200000u
#endif
