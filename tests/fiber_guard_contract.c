// Isolated hosted controls for both stack guards and invalid fiber lifecycle.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "platform.h"
#include "fiber_fault.h"
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
static PlatFiber *child_fiber;
static void overflow(void *raw) {
    uintptr_t bottom, top;
    if (!lab_fiber_stack_bounds(&bottom, &top)) _Exit(40);
    // Address the actual guard rather than an arbitrary address outside the
    // mapping. Neither boundary may be consumed by stack growth.
    *(volatile unsigned char *)((uintptr_t)raw ? top : bottom - 1) = 1;
    _Exit(30);
}
static void returning(void *raw) { (void)raw; }
static void fault(int signal, siginfo_t *info, void *raw) {
    (void)raw;
    if (signal != SIGSEGV || lab_fiber_grow_fault((uintptr_t)info->si_addr)) _Exit(31);
    _Exit(77); // Expected rejected guard fault, without invoking crash machinery.
}
static int child(unsigned mode) {
    struct sigaction action = {.sa_handler = SIG_DFL};
    if (sigemptyset(&action.sa_mask) || sigaction(SIGABRT, &action, NULL)) return 32;
    if (mode == 0 || mode == 4) {
        action.sa_sigaction = fault; action.sa_flags = SA_SIGINFO | SA_ONSTACK;
        if (sigaction(SIGSEGV, &action, NULL)) return 33;
        if (!plat_intr_self()) return 34; // Owns guarded alternate signal stack.
    }
    PlatFiber *self = plat_fiber_self();
    if (!self) return 35;
    if (mode == 1) { plat_fiber_free(self); return 36; }
    if (mode == 2) { plat_fiber_switch(self); return 37; }
    child_fiber = plat_fiber_new(65536, mode == 0 || mode == 4 ? overflow : returning,
        (void *)(uintptr_t)(mode == 4));
    if (!child_fiber) return 38;
    plat_fiber_switch(child_fiber);
    return 39;
}
int main(void) {
    if (lab_fiber_grow_fault(0) || lab_fiber_committed_bytes()) abort();
    for (unsigned mode = 0; mode < 5; ++mode) {
        pid_t pid = fork();
        if (pid < 0) abort();
        if (!pid) _Exit(child(mode));
        int status;
        if (waitpid(pid, &status, 0) != pid) abort();
        int expected = mode == 0 || mode == 4 ? WIFEXITED(status) && WEXITSTATUS(status) == 77
                                : WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
        if (!expected) { fprintf(stderr, "fiber control mode=%u status=%d\n", mode, status); abort(); }
    }
    puts("PASS fiber controls: below-stack access rejected, free-current/self-switch/returning-entry abort, no-fiber growth refusal");
    return 0;
}
