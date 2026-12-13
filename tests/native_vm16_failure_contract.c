#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "native_vm16.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL failure control line %d: %s\n", __LINE__, #x); abort(); } } while (0)
static unsigned fail_allocation, fail_mapping, fail_protection;
static unsigned maps, unmaps;
static unsigned protections;
static unsigned fail_unmapping;
void *__real_calloc(size_t, size_t);
void *__real_mmap(void *, size_t, int, int, int, off_t);
int __real_munmap(void *, size_t);
int __real_mprotect(void *, size_t, int);
void *__wrap_calloc(size_t count, size_t size) {
    if (fail_allocation && !--fail_allocation) return NULL;
    return __real_calloc(count, size);
}
void *__wrap_mmap(void *at, size_t bytes, int prot, int flags, int fd, off_t offset) {
    if (fail_mapping) { errno = ENOMEM; return MAP_FAILED; }
    void *result = __real_mmap(at, bytes, prot, flags, fd, offset);
    if (result != MAP_FAILED) ++maps;
    return result;
}
int __wrap_munmap(void *at, size_t bytes) {
    if (fail_unmapping) { errno = EINVAL; return -1; }
    int result = __real_munmap(at, bytes);
    if (!result) ++unmaps;
    return result;
}
int __wrap_mprotect(void *at, size_t bytes, int prot) {
    ++protections;
    if (fail_protection) { errno = ENOMEM; return -1; }
    return __real_mprotect(at, bytes, prot);
}
static void fatal_mutations(void) {
    for (unsigned mode = 0; mode < 4; ++mode) {
        pid_t pid = fork();
        REQUIRE(pid >= 0);
        if (!pid) {
            struct sigaction action = {.sa_handler = SIG_DFL};
            REQUIRE(!sigemptyset(&action.sa_mask) && !sigaction(SIGABRT, &action, NULL));
            LabNativeVm16 *vm = lab_vm16_reserve(0, 2 * LAB_VM16_PAGE, 1);
            REQUIRE(vm && lab_vm16_commit(vm, 0, 2 * LAB_VM16_PAGE));
            REQUIRE(lab_vm16_write_fault(vm, (uintptr_t)lab_vm16_base(vm), 1));
            uintptr_t pages[2];
            if (mode == 0) {
                fail_protection = 1;
                (void)lab_vm16_protect(vm, 0, 2 * LAB_VM16_PAGE, LAB_VM16_NONE);
            } else if (mode == 1) {
                fail_protection = 1;
                (void)lab_vm16_written(vm, 0, 2 * LAB_VM16_PAGE, pages, 2, 1);
            } else if (mode == 2) {
                fail_mapping = 1;
                (void)lab_vm16_decommit(vm, 0, LAB_VM16_PAGE);
            } else {
                fail_protection = 1;
                (void)lab_vm16_prepare_write(vm, 0, LAB_VM16_PAGE);
            }
            _Exit(50); // Ambiguous mutation failure must never return normally.
        }
        int status;
        REQUIRE(waitpid(pid, &status, 0) == pid);
        REQUIRE(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
    }
}
int main(void) {
    fail_allocation = 1;
    REQUIRE(!lab_vm16_reserve(0, LAB_VM16_PAGE, 0));
    fail_allocation = 2;
    REQUIRE(!lab_vm16_reserve(0, LAB_VM16_PAGE, 0));
    fail_allocation = 3;
    REQUIRE(!lab_vm16_reserve(0, LAB_VM16_PAGE, 1));
    fail_allocation = 0; fail_mapping = 1;
    REQUIRE(!lab_vm16_reserve(0, LAB_VM16_PAGE, 0));
    fail_mapping = 0;
    LabNativeVm16 *vm = lab_vm16_reserve(0, 2 * LAB_VM16_PAGE, 1);
    REQUIRE(vm);
    size_t end;
    fail_protection = 1;
    REQUIRE(!lab_vm16_commit(vm, 0, LAB_VM16_PAGE));
    REQUIRE(lab_vm16_state(vm, 0, &end) == LAB_VM16_RESERVED && end == 2 * LAB_VM16_PAGE);
    fail_protection = 0;
    REQUIRE(lab_vm16_commit(vm, 0, LAB_VM16_PAGE));
    // A failed write-unprotect does not consume the fault: router must fail
    // closed. Dirty is conservatively retained as an attempted write.
    fail_protection = 1;
    REQUIRE(!lab_vm16_write_fault(vm, (uintptr_t)lab_vm16_base(vm), 1));
    uintptr_t page;
    REQUIRE(lab_vm16_written(vm, 0, LAB_VM16_PAGE, &page, 1, 0) == 1);
    fail_protection = 0;
    REQUIRE(lab_vm16_write_fault(vm, (uintptr_t)lab_vm16_base(vm), 1));
    REQUIRE(lab_vm16_written(vm, 0, LAB_VM16_PAGE, &page, 1, 1) == 1);
    fail_unmapping = 1;
    REQUIRE(!lab_vm16_free(vm));
    REQUIRE(lab_vm16_size(vm) == 2 * LAB_VM16_PAGE);
    fail_unmapping = 0;
    REQUIRE(lab_vm16_free(vm));
    vm = lab_vm16_reserve(0, 128 * LAB_VM16_PAGE, 1);
    REQUIRE(vm && lab_vm16_commit(vm, 0, 128 * LAB_VM16_PAGE));
    for (size_t i = 0; i < 128; ++i)
        REQUIRE(lab_vm16_write_fault(vm, (uintptr_t)lab_vm16_base(vm) + i * LAB_VM16_PAGE, 1));
    uintptr_t pages[128];
    unsigned before = protections;
    REQUIRE(lab_vm16_written(vm, 0, 128 * LAB_VM16_PAGE, pages, 63, 1) == 63);
    REQUIRE(protections == before + 1); // One contiguous run, not 63 syscalls.
    before = protections;
    REQUIRE(lab_vm16_written(vm, 0, 128 * LAB_VM16_PAGE, pages, 128, 1) == 65);
    REQUIRE(protections == before + 1 && pages[0] == (uintptr_t)lab_vm16_base(vm) + 63 * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_free(vm));
    REQUIRE(maps && unmaps >= maps);
    fatal_mutations();
    puts("PASS VM16 failure controls: both metadata allocations, mapping, first commit and write-unprotect errors, retained state and conservative dirty mark");
    return 0;
}
