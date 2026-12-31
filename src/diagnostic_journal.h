// Original bounded diagnostic journal; caller serializes access.
#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct LabJournal {
    int fd, failed;
    size_t bytes;
} LabJournal;
#define LAB_JOURNAL_INIT {-1, 0, 0}
#define LAB_JOURNAL_LIMIT (1024u * 1024u)
int lab_journal_open(LabJournal *journal, const char *path);
int lab_journal_open_new(LabJournal *journal, const char *path);
int lab_journal_append(LabJournal *journal, const char *line);
int lab_journal_flush(LabJournal *journal);
int lab_journal_close(LabJournal *journal);
#ifdef __cplusplus
}
#endif
