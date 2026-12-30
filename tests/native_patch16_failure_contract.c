#include "native_patch16.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int fail_on_call, calls;
int __real_lab_vm16_protect(LabNativeVm16 *vm, size_t offset, size_t bytes, int permission);
int __wrap_lab_vm16_protect(LabNativeVm16 *vm, size_t offset, size_t bytes, int permission) {
    if (fail_on_call && ++calls == fail_on_call) return 0;
    return __real_lab_vm16_protect(vm, offset, bytes, permission);
}

static int expect_abort(void (*child_fn)(void)) {
    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) abort();
    if (!pid) { child_fn(); _exit(0); }
    int status = 0;
    if (waitpid(pid, &status, 0) != pid) abort();
    return WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
}

static LabNativeVm16 *child_vm;
static LabVmEpoch *child_epoch;
static const unsigned char payload[4] = {0x99, 0x88, 0x77, 0x66};
static const LabPatch16Span two_pages[2] = {{0, payload, 4u}, {LAB_VM16_PAGE, payload, 4u}};

static void fail_reseal_child(void) {
    fail_on_call = 3; // open page 0, open page 1, fail resealing page 0 -> must abort
    calls = 0;
    (void)lab_patch16_apply(child_vm, child_epoch, two_pages, 2);
}

int main(void) {
    LabVmEpoch *epoch = lab_vm_epoch_new();
    LabNativeVm16 *vm = lab_vm16_reserve(0, 2 * LAB_VM16_PAGE, 0);
    if (!epoch || !vm || !lab_vm16_commit(vm, 0, 2 * LAB_VM16_PAGE)) abort();
    unsigned char *base = lab_vm16_base(vm);
    memset(base, 0x42, 4u);
    memset(base + LAB_VM16_PAGE, 0x43, 4u);
    if (!lab_vm16_protect(vm, 0, 2 * LAB_VM16_PAGE, LAB_VM16_READ)) abort();

    // Open failure on second READ page rolls first page back to READ with bytes intact.
    fail_on_call = 2;
    calls = 0;
    if (lab_patch16_apply(vm, epoch, two_pages, 2)) abort();
    fail_on_call = 0;
    size_t end = 0;
    if (lab_vm16_state(vm, 0, &end) != LAB_VM16_READ || end != 2 * LAB_VM16_PAGE) abort();
    for (unsigned i = 0; i < 4; ++i)
        if (base[i] != 0x42u || base[LAB_VM16_PAGE + i] != 0x43u) abort();

    // Reseal failure after writing must abort rather than exposing writable READ pages.
    child_vm = vm;
    child_epoch = epoch;
    if (!expect_abort(fail_reseal_child)) abort();

    lab_vm_epoch_free(epoch);
    if (!lab_vm16_free(vm)) abort();
    puts("PASS native patch16 failure controls: open rollback preserves READ/bytes, reseal failure aborts");
    return 0;
}
