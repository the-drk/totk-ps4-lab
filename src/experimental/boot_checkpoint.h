// One process and one caller per run. Every record is flushed before advancing.
#pragma once
#include "../diagnostic_journal.h"
#include <stdbool.h>
#include <stdint.h>

enum { LAB_BOOT_CHECKPOINTS = 14 };

typedef struct {
    LabJournal journal;
    uint64_t last_ns;
    unsigned next;
    bool entered, failed;
} LabBootCheckpoint;

#define LAB_BOOT_CHECKPOINT_INIT {LAB_JOURNAL_INIT, 0, 0, false, false}

// Use a fresh file per launch and monotonic elapsed nanoseconds within a run.
// The current entry point is for rehearsals. Memory is a caller-supplied byte count.
bool lab_boot_open_rehearsal(LabBootCheckpoint *boot, const char *path);
bool lab_boot_enter(LabBootCheckpoint *boot, unsigned checkpoint, uint64_t ns, uint64_t memory);
bool lab_boot_finish(LabBootCheckpoint *boot, unsigned checkpoint, uint64_t ns, uint64_t memory,
                     int result);
