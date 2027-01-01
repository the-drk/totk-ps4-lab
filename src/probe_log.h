#ifndef LAB_PROBE_LOG_H
#define LAB_PROBE_LOG_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

// Mirror probe output into a bounded, per-launch file. The lab probes call
// these functions from the main thread. Existing stdout/stderr stay active.
void lab_probe_log_start(const char *name);
void lab_probe_log_close(void);
int lab_probe_printf(const char *format, ...) __attribute__((format(printf, 1, 2)));
int lab_probe_fprintf(FILE *stream, const char *format, ...) __attribute__((format(printf, 2, 3)));
int lab_probe_puts(const char *line);

#ifdef __cplusplus
}
#endif
#endif
