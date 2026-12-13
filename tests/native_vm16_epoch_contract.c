#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "native_vm16.h"
#include "vm_epoch.h"
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ucontext.h>
enum { WRITERS = 4, ROUNDS = 200 };
static LabNativeVm16 *vm;
static LabVmEpoch *epoch;
static unsigned ending, ready;
static uint64_t completed[WRITERS];
static void fault(int signal, siginfo_t *info, void *raw) {
    ucontext_t *context = raw;
#if defined(__ORBIS__)
    int write = (context->uc_mcontext.mc_err & 2) != 0;
#else
    int write = (context->uc_mcontext.gregs[REG_ERR] & 2) != 0;
#endif
    if (signal != SIGSEGV || !lab_vm16_write_fault(vm, (uintptr_t)info->si_addr, write)) _Exit(92);
}
static void *writer(void *raw) {
    size_t index = (size_t)(uintptr_t)raw;
    uint64_t *value = (uint64_t *)((unsigned char *)lab_vm16_base(vm) + index * LAB_VM16_PAGE);
    __atomic_add_fetch(&ready, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&ending, __ATOMIC_ACQUIRE)) {
        lab_vm_epoch_enter(epoch);
        for (unsigned i = 0; i < 100; ++i) ++*value;
        ++completed[index]; // Epoch leave publishes both ordinary values.
        lab_vm_epoch_leave(epoch);
    }
    return NULL;
}
int main(void) {
    epoch = lab_vm_epoch_new();
    vm = lab_vm16_reserve(0, WRITERS * LAB_VM16_PAGE, 1);
    if (!epoch || !vm || !lab_vm16_commit(vm, 0, WRITERS * LAB_VM16_PAGE)) abort();
    struct sigaction action, old;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = fault; action.sa_flags = SA_SIGINFO;
    if (sigemptyset(&action.sa_mask) || sigaction(SIGSEGV, &action, &old)) abort();
    pthread_t threads[WRITERS];
    for (uintptr_t i = 0; i < WRITERS; ++i) if (pthread_create(&threads[i], NULL, writer, (void *)i)) abort();
    while (__atomic_load_n(&ready, __ATOMIC_ACQUIRE) != WRITERS) {}
    uint64_t previous[WRITERS] = {0};
    for (unsigned round = 0; round < ROUNDS; ++round) {
        lab_vm_epoch_begin(epoch);
        uintptr_t pages[WRITERS];
        uint64_t count = lab_vm16_written(vm, 0, WRITERS * LAB_VM16_PAGE, pages, WRITERS, 1);
        if (count > WRITERS) abort();
        for (size_t i = 0; i < WRITERS; ++i) {
            uint64_t value = *(uint64_t *)((unsigned char *)lab_vm16_base(vm) + i * LAB_VM16_PAGE);
            if (value != completed[i] * 100 || completed[i] < previous[i]) abort();
            unsigned reported = 0;
            for (size_t j = 0; j < count; ++j)
                if (pages[j] == (uintptr_t)lab_vm16_base(vm) + i * LAB_VM16_PAGE) ++reported;
            if (reported != (completed[i] != previous[i])) abort();
            previous[i] = completed[i];
        }
        if (lab_vm16_written(vm, 0, WRITERS * LAB_VM16_PAGE, pages, WRITERS, 0)) abort();
        lab_vm_epoch_end(epoch);
    }
    __atomic_store_n(&ending, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < WRITERS; ++i) if (pthread_join(threads[i], NULL)) abort();
    if (sigaction(SIGSEGV, &old, NULL) || !lab_vm16_free(vm)) abort();
    lab_vm_epoch_free(epoch);
    puts("PASS VM16 epochs: four direct-pointer writers, 200 quiescent resets, exact per-epoch dirty oracle and ordinary-data publication");
    return 0;
}
