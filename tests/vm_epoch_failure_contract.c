// Hosted lifecycle controls; separate from the synchronization-only TSan suite.
#include "vm_epoch.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
static LabVmEpoch *epoch;
static void *wrong_owner(void *unused) {
    (void)unused;
    lab_vm_epoch_end(epoch);
    return NULL;
}
int main(void) {
    for (unsigned mode = 0; mode < 5; ++mode) {
        pid_t pid = fork();
        if (pid < 0) abort();
        if (!pid) {
            struct sigaction action = {.sa_handler = SIG_DFL};
            if (sigemptyset(&action.sa_mask) || sigaction(SIGABRT, &action, NULL)) _Exit(60);
            epoch = lab_vm_epoch_new();
            if (!epoch) _Exit(61);
            if (mode == 0) lab_vm_epoch_leave(epoch);
            if (mode == 1) lab_vm_epoch_end(epoch);
            if (mode == 2) { lab_vm_epoch_enter(epoch); lab_vm_epoch_free(epoch); }
            if (mode == 3) { lab_vm_epoch_begin(epoch); lab_vm_epoch_free(epoch); }
            if (mode == 4) {
                lab_vm_epoch_begin(epoch);
                pthread_t other;
                if (pthread_create(&other, NULL, wrong_owner, NULL) || pthread_join(other, NULL)) _Exit(62);
            }
            _Exit(63);
        }
        int status;
        if (waitpid(pid, &status, 0) != pid || !WIFSIGNALED(status) || WTERMSIG(status) != SIGABRT) {
            fprintf(stderr, "epoch lifecycle mode=%u status=%d\n", mode, status);
            abort();
        }
    }
    puts("PASS epoch lifecycle: unmatched leave/end, free leased/closed, foreign-owner end all abort");
    return 0;
}
