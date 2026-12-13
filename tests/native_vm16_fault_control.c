// Hosted child controls: validate actual CPU permissions, not just metadata.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "native_vm16.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
static int child(unsigned mode) {
    LabNativeVm16 *vm = lab_vm16_reserve(0, 3 * LAB_VM16_PAGE, 0);
    if (!vm || !lab_vm16_commit(vm, 0, LAB_VM16_PAGE)) return 20;
    volatile unsigned char *base = lab_vm16_base(vm);
    base[0] = 7;
    if (mode == 4) {
        if (!lab_vm16_commit(vm, LAB_VM16_PAGE, LAB_VM16_PAGE)
            || !lab_vm16_protect(vm, 0, 2 * LAB_VM16_PAGE, LAB_VM16_READ)
            || !lab_vm16_protect(vm, 0, LAB_VM16_PAGE, LAB_VM16_RW)) return 27;
        base[0] = 10; // native patch page is writable
        base[LAB_VM16_PAGE] = 11; // neighboring native page must remain sealed
        return 28;
    }
    if (mode == 0) { base[LAB_VM16_PAGE] = 9; return 21; }
    if (mode == 1) {
        if (!lab_vm16_protect(vm, 0, LAB_VM16_PAGE, LAB_VM16_READ)) return 22;
        base[0] = 8; return 23;
    }
    if (mode == 2) {
        if (!lab_vm16_protect(vm, 0, LAB_VM16_PAGE, LAB_VM16_NONE)) return 24;
        return base[0];
    }
    if (!lab_vm16_decommit(vm, 0, LAB_VM16_PAGE)) return 25;
    return base[0];
}
int main(void) {
    for (unsigned mode = 0; mode < 5; ++mode) {
        pid_t pid = fork();
        if (pid < 0) abort();
        if (!pid) {
            // ASan's fatal-signal handler must not convert this expected kernel
            // SIGSEGV into a sanitizer exit. Child changes never affect parent.
            struct sigaction action = {.sa_handler = SIG_DFL};
            if (sigemptyset(&action.sa_mask) || sigaction(SIGSEGV, &action, NULL)) _Exit(26);
            _Exit(child(mode));
        }
        int status;
        if (waitpid(pid, &status, 0) != pid || !WIFSIGNALED(status)
            || WTERMSIG(status) != SIGSEGV) {
            fprintf(stderr, "VM16 fault control mode=%u status=%d\n", mode, status);
            abort();
        }
    }
    puts("PASS VM16 hardware permission controls: reserved write, read-only write, NONE read, decommitted read and sealed neighbor write all SIGSEGV");
    return 0;
}
