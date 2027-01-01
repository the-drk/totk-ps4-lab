#ifndef LAB_RUNTIME_KERNEL16_LOADER_H
#define LAB_RUNTIME_KERNEL16_LOADER_H

// Hosted fixture only. Main owns the mapping until all guest threads exit.
#ifdef LAB_SYNTHETIC_LOADER
const char *lab_kernel16_load(const char *fixture);
unsigned lab_kernel16_shift(void);
void lab_kernel16_unload(void);
#else
static inline unsigned lab_kernel16_shift(void) { return 8; }
#endif
#endif
