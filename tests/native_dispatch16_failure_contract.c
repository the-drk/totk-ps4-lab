// Inject protection failures at the explicit VM boundary; no live readers here.
#include "native_dispatch16.h"
#include "native_vm16.h"
#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
static unsigned calls, fail_at;
int __real_lab_vm16_protect(LabNativeVm16 *, size_t, size_t, int);
int __wrap_lab_vm16_protect(LabNativeVm16 *vm, size_t offset, size_t bytes, int permission) {
    if (++calls == fail_at) return 0;
    return __real_lab_vm16_protect(vm, offset, bytes, permission);
}
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    enum { OTHER = LAB_VM16_PAGE / sizeof(uint32_t), SLOTS = OTHER * 2 };
    uint32_t *initial = calloc(SLOTS, sizeof(*initial)); check(initial != NULL);
    initial[0] = initial[OTHER] = 1;
    LabDispatch16 *table = lab_dispatch16_new(initial, SLOTS); free(initial); check(table != NULL);
    LabDispatch16Patch batch[] = {{0, 1, 2}, {OTHER, 1, 2}};
    for (unsigned failure = 1; failure <= 2; ++failure) {
        calls = 0; fail_at = failure;
        check(!lab_dispatch16_patch(table, batch, 2));
        const uint32_t *slots = lab_dispatch16_enter(table);
        check(slots[0] == 1 && slots[OTHER] == 1);
        lab_dispatch16_leave(table);
    }
    // First reseal fails after both pages were opened and slot values changed.
    // Continuing would violate the security/lifetime contract: require abort.
    pid_t child = fork(); check(child >= 0);
    if (!child) { calls = 0; fail_at = 3; (void)lab_dispatch16_patch(table, batch, 2); _Exit(93); }
    int status; check(waitpid(child, &status, 0) == child);
    check(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
    fail_at = 0;
    check(lab_dispatch16_patch(table, batch, 2));
    lab_dispatch16_free(table);
    puts("PASS native dispatch failure policy: opening rollback preserves slots; reseal failure aborts before publication");
    return 0;
}
