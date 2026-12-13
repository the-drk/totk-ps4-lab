// A separate translation unit proves the linker tables span object boundaries.
#include "host.h"
static void foreign_override(Cpu *cpu) { cpu->x[0] += 313; }
static void foreign_observer(Cpu *cpu) { cpu->x[0] += 719; }
HOST_OVERRIDE("lab.foreign", foreign_override);
HOST_OBSERVER("lab.foreign-observer", foreign_observer);
