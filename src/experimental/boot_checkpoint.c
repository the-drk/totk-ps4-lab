#include "boot_checkpoint.h"
#include <inttypes.h>
#include <stdio.h>

bool lab_boot_open_rehearsal(LabBootCheckpoint *boot, const char *path) {
    if (!lab_journal_open_new(&boot->journal, path)) return false;
    if (lab_journal_append(&boot->journal, "{\"schema\":1,\"scope\":\"synthetic\",\"event\":\"begin\"}")
        && lab_journal_flush(&boot->journal))
        return true;
    lab_journal_close(&boot->journal);
    return false;
}

static bool write_checkpoint(LabBootCheckpoint *boot, unsigned checkpoint, uint64_t ns,
                             uint64_t memory, const char *event, int result) {
    if (boot->failed || checkpoint >= LAB_BOOT_CHECKPOINTS || checkpoint != boot->next
        || ns < boot->last_ns)
        return false;
    char line[192];
    int size = snprintf(line, sizeof(line),
        "{\"event\":\"%s\",\"id\":\"B%02u\",\"elapsed_ns\":%" PRIu64
        ",\"memory_bytes\":%" PRIu64 ",\"result\":%d}",
        event, checkpoint, ns, memory, result);
    if (size < 0 || (size_t)size >= sizeof(line) || !lab_journal_append(&boot->journal, line)
        || !lab_journal_flush(&boot->journal)) {
        boot->failed = true;
        return false;
    }
    boot->last_ns = ns;
    return true;
}

bool lab_boot_enter(LabBootCheckpoint *boot, unsigned checkpoint, uint64_t ns, uint64_t memory) {
    if (boot->entered || !write_checkpoint(boot, checkpoint, ns, memory, "enter", 0))
        return false;
    boot->entered = true;
    return true;
}

bool lab_boot_finish(LabBootCheckpoint *boot, unsigned checkpoint, uint64_t ns, uint64_t memory,
                     int result) {
    if (!boot->entered || !write_checkpoint(boot, checkpoint, ns, memory, "finish", result))
        return false;
    boot->entered = false;
    boot->failed = result != 0;
    if (!boot->failed) ++boot->next;
    return true;
}
